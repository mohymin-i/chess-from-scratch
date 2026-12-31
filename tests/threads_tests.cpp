// Searching with several threads: the table they share, and what a search promises however many there are. Worth
// running under ThreadSanitizer too (CHESS_SANITIZE_THREADS in CMakeLists.txt).
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "board.h"
#include "bot.h"
#include "game.h"
#include "movegen.h"
#include "san.h"
#include "search.h"
#include "test_framework.h"
#include "transposition.h"

namespace {
constexpr const char* MIDDLEGAME = "r2q1rk1/1b2bppp/p1n1pn2/1pp5/3P4/1BN1PN2/PP2QPPP/R1BR2K1 w - - 0 12";

std::uint64_t scramble(std::uint64_t x) {
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

// An entry that can be recognized as belonging to `key`; `version` tells apart several for the same key.
TranspositionTable::Entry entryFor(std::uint64_t key, int version) {
    const std::uint64_t bits = scramble(key + static_cast<std::uint64_t>(version));
    TranspositionTable::Entry e;
    e.score = static_cast<int>(bits % 60'000) - 30'000;
    e.move = Move::fromRaw(static_cast<std::uint16_t>((bits >> 20) | 1)); // not the null move
    e.depth = static_cast<int>((bits >> 40) % 100);
    e.bound = BOUND_EXACT; // always replaces what's there
    return e;
}

bool same(const TranspositionTable::Entry& a, const TranspositionTable::Entry& b) {
    return a.score == b.score && a.move == b.move && a.depth == b.depth && a.bound == b.bound;
}
} // namespace

TEST(table_remembers_what_it_was_given) {
    TranspositionTable table(1);
    CHECK_EQ(table.size(), std::size_t{65'536}); // 16 bytes each
    CHECK(!table.probe(0).has_value());
    CHECK(!table.probe(12'345).has_value());
    const Move move = *moveFromUci(Board(), "e2e4");
    for (const int score : {0, 1, -1, 32'000, -32'000, 32'128, -32'128}) {
        for (const Bound bound : {BOUND_UPPER, BOUND_LOWER, BOUND_EXACT}) {
            table.clear();
            table.store(0x123456789ABCDEFULL, {score, move, 17, bound});
            const auto entry = table.probe(0x123456789ABCDEFULL);
            CHECK(entry.has_value());
            CHECK(same(*entry, {score, move, 17, bound}));
        }
    }
    // Another position in the same slot isn't mistaken for this one.
    CHECK(!table.probe(0x123456789ABCDEFULL + table.size()).has_value());
    table.clear();
    CHECK(!table.probe(0x123456789ABCDEFULL).has_value());
}

TEST(table_replaces_shallow_results) {
    TranspositionTable table(1);
    const Move first = *moveFromUci(Board(), "e2e4");
    const Move second = *moveFromUci(Board(), "d2d4");
    table.store(7, {10, first, 9, BOUND_LOWER});
    table.store(7, {20, second, 6, BOUND_LOWER}); // much shallower: ignored
    CHECK_EQ(table.probe(7)->score, 10);
    table.store(7, {20, second, 7, BOUND_LOWER}); // nearly as deep, and newer
    CHECK_EQ(table.probe(7)->score, 20);
    table.store(7, {30, Move(), 1, BOUND_EXACT}); // exact scores always count, and the known move is kept
    CHECK_EQ(table.probe(7)->score, 30);
    CHECK(table.probe(7)->move == second);
    table.store(7, {0, first, 400, BOUND_LOWER});
    CHECK_EQ(table.probe(7)->depth, 255);
    table.store(7 + table.size(), {-5, Move(), 1, BOUND_UPPER}); // a different position takes the slot
    CHECK(!table.probe(7).has_value());
    CHECK(table.probe(7 + table.size())->move.isNull());
}

// Four threads read and write a handful of slots as fast as they can. A reader may find nothing, but whatever it finds
// has to be one of the entries stored for that very position.
TEST(table_never_mixes_up_threads) {
    TranspositionTable table(1);
    constexpr int KEYS = 32;
    constexpr int VERSIONS = 4;
    std::vector<std::uint64_t> keys;
    for (int i = 0; i < KEYS; ++i) {
        // Eight positions for each of four slots.
        keys.push_back((scramble(static_cast<std::uint64_t>(i) + 1) & ~std::uint64_t{table.size() - 1}) | (i % 4));
    }
    std::atomic<int> wrong{0};
    std::atomic<int> found{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&, t] {
            std::uint64_t random = static_cast<std::uint64_t>(t) + 99;
            for (int i = 0; i < 50'000; ++i) {
                random = scramble(random + 0x9E3779B97F4A7C15ULL);
                const std::uint64_t key = keys[random % KEYS];
                if (random & 1024) {
                    table.store(key, entryFor(key, static_cast<int>(random >> 32) & (VERSIONS - 1)));
                } else if (const auto entry = table.probe(key)) {
                    ++found;
                    bool known = false;
                    for (int v = 0; v < VERSIONS; ++v) known = known || same(*entry, entryFor(key, v));
                    if (!known) ++wrong;
                }
            }
        });
    }
    for (std::thread& t : threads) t.join();
    CHECK_EQ(wrong.load(), 0);
    CHECK(found.load() > 0);
}

TEST(threads_find_the_same_tactics) {
    for (const int threads : {2, 4}) {
        Searcher searcher(4, threads);
        CHECK_EQ(searcher.threads(), threads);
        SearchLimits limits;
        limits.maxDepth = 6;
        // Mate in two, and the shortest one.
        const Board mate = Board::fromFen("7k/8/5K2/8/8/8/8/6R1 w - - 0 1");
        const SearchResult r = searcher.search(mate, {}, limits);
        CHECK(search::isMateScore(r.score));
        CHECK_EQ(search::mateInMoves(r.score), 2);
        // A free queen.
        const Board queen = Board::fromFen("r3k2r/ppp2ppp/2n5/3q4/8/2N5/PPP2PPP/R2QK2R w KQkq - 0 1");
        CHECK(searcher.search(queen, {}, limits).bestMove.to() == D5);
        // No moves, and only one move.
        CHECK(searcher.search(Board::fromFen("R5k1/5ppp/8/8/8/8/8/6K1 b - - 0 1"), {}, limits).bestMove.isNull());
        const SearchResult forced = searcher.search(Board::fromFen("Rk6/8/1K6/8/8/8/8/8 b - - 0 1"), {}, limits);
        CHECK_EQ(toUci(forced.bestMove), std::string("b8a8"));
    }
}

TEST(threads_report_legal_lines_and_every_depth) {
    Searcher searcher(4, 3);
    const Board board = Board::fromFen(MIDDLEGAME);
    std::vector<int> depths;
    std::uint64_t nodes = 0;
    bool growing = true;
    SearchLimits limits;
    limits.maxDepth = 8;
    limits.onDepth = [&](const SearchResult& r) {
        depths.push_back(r.depth);
        growing = growing && r.nodes >= nodes && !r.pv.empty() && r.pv[0] == r.bestMove;
        nodes = r.nodes;
        Board b = board;
        for (const Move m : r.pv) {
            MoveList legal;
            generateLegal(b, legal);
            CHECK(legal.contains(m));
            b.makeMove(m);
        }
    };
    const SearchResult r = searcher.search(board, {}, limits);
    CHECK(depths == (std::vector<int>{1, 2, 3, 4, 5, 6, 7, 8}));
    CHECK(growing);
    CHECK_EQ(r.depth, 8);
    CHECK(r.nodes >= nodes);
}

TEST(threads_stop_when_told) {
    Searcher searcher(4, 4);
    const Board board = Board::fromFen(MIDDLEGAME);
    // The node limit counts every thread, give or take what they did since they last reported.
    SearchLimits nodes;
    nodes.maxNodes = 60'000;
    const SearchResult counted = searcher.search(board, {}, nodes);
    CHECK(counted.nodes >= 60'000);
    CHECK(!counted.bestMove.isNull());
    // With one move to play the threads aren't started, and don't count what they did last time.
    const SearchResult forced = searcher.search(Board::fromFen("Rk6/8/1K6/8/8/8/8/8 b - - 0 1"), {}, nodes);
    CHECK(forced.nodes < 5'000);
    // From another thread, in the middle of a search without any limit.
    std::atomic<bool> stop{false};
    SearchLimits endless;
    endless.stop = &stop;
    endless.onDepth = [&](const SearchResult& r) {
        if (r.depth == 5) stop = true;
    };
    const SearchResult stopped = searcher.search(board, {}, endless);
    CHECK(stopped.depth >= 5 && stopped.depth < 64);
    CHECK(!stopped.bestMove.isNull());
}

TEST(threads_do_not_change_a_search_with_one) {
    const Board board = Board::fromFen(MIDDLEGAME);
    SearchLimits limits;
    limits.maxDepth = 7;
    Searcher plain(4);
    CHECK_EQ(plain.threads(), 1);
    const SearchResult expected = plain.search(board, {}, limits);
    // One that has used several threads before gives the same answer once it's back to one and has forgotten it all.
    Searcher searcher(4, 4);
    searcher.search(board, {}, limits);
    searcher.setThreads(1);
    searcher.clear();
    const SearchResult r = searcher.search(board, {}, limits);
    CHECK_EQ(r.nodes, expected.nodes);
    CHECK_EQ(r.score, expected.score);
    CHECK(r.pv == expected.pv);
    searcher.setThreads(-3);
    CHECK_EQ(searcher.threads(), 1);
    searcher.setThreads(100'000);
    CHECK_EQ(searcher.threads(), search::MAX_THREADS);
}

TEST(threads_share_a_new_table) {
    Searcher searcher(4, 3);
    searcher.setHashSize(1);
    SearchLimits limits;
    limits.maxDepth = 6;
    const auto moves = searcher.candidateMoves(Board::fromFen(MIDDLEGAME), {}, 6, 40, limits);
    CHECK(!moves.empty());
    CHECK(moves.front().score - moves.back().score <= 40);
    searcher.clear();
    CHECK_EQ(searcher.search(Board(), {}, limits).depth, 6);
}

// Levels 1 to 5 think a fixed amount on one thread, so they play the same and keep their rating on any computer.
TEST(threads_are_for_the_strongest_bot) {
    CHECK(search::defaultThreads() >= 1 && search::defaultThreads() <= 8);
    for (const BotSettings& bot : builtInBots()) {
        CHECK_EQ(bot.validated().threads, bot.level == 6 ? search::defaultThreads() : 1);
    }
    BotSettings many;
    many.threads = 100'000;
    CHECK_EQ(many.validated().threads, search::MAX_THREADS);

    BotSettings zenith = *findBot("Zenith");
    zenith.threads = 4;
    zenith.moveTimeMs = 60;
    zenith.hashMegabytes = 4;
    Bot bot(zenith, 5);
    Game game;
    for (int ply = 0; ply < 12; ++ply) CHECK(game.play(bot.chooseMove(game)));
}
