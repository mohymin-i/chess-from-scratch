#include "tamerlane.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "tamerlane_search.h"
#include "test_framework.h"

using namespace std::string_literals;
namespace tl = tamerlane;
using tl::Kind;

namespace {

tl::Square sq(const char* name) { return tl::squareFromString(name); }
tl::Move mv(const char* from, const char* to) {
    return {static_cast<std::uint8_t>(sq(from)), static_cast<std::uint8_t>(sq(to))};
}

// Where the piece on `from` can legally go, sorted and joined: "a4 c4 d1".
std::string movesFrom(const tl::Position& p, const char* from) {
    tl::MoveList legal;
    p.legalMoves(legal);
    std::vector<std::string> to;
    for (const tl::Move m : legal)
        if (m.from == sq(from)) to.push_back(tl::squareToString(m.to));
    std::sort(to.begin(), to.end());
    std::string out;
    for (const std::string& s : to) out += (out.empty() ? "" : " ") + s;
    return out;
}

int legalCount(const tl::Position& p) {
    tl::MoveList legal;
    p.legalMoves(legal);
    return legal.size();
}

// A nearly empty board: kings out of the way on k1 and a10, and `placement` text for the rest.
tl::Position at(const std::string& text) { return tl::Position::fromText(text); }

// Whether `by` attacks `target`, worked out the long way: put an enemy there and see whether anything takes it.
bool attackedTheLongWay(const tl::Position& p, tl::Square target, Color by) {
    tl::MoveList moves;
    tl::Position turned = p.sideToMove() == by ? p : p.afterNull();
    turned.pseudoMoves(moves, true);
    for (const tl::Move m : moves)
        if (m.to == target) return true;
    return false;
}

} // namespace

TEST(tamerlane_square_names) {
    CHECK_EQ(tl::squareToString(sq("a1")), "a1"s);
    CHECK_EQ(sq("k10"), 109);
    CHECK_EQ(sq("l2"), tl::WHITE_CITADEL);
    CHECK_EQ(sq("z9"), tl::BLACK_CITADEL);
    for (int s = 0; s < tl::NUM_SQUARES; ++s) CHECK_EQ(tl::squareFromString(tl::squareToString(s)), s);
    for (const char* bad : {"", "a", "a0", "a11", "l1", "z1", "A1", "a100", "a1 "}) CHECK_EQ(sq(bad), tl::NO_SQUARE);
}

TEST(tamerlane_start_positions) {
    for (int i = 0; i < tl::NUM_SETUPS; ++i) {
        const tl::Position p = tl::Position::start(static_cast<tl::Setup>(i));
        int count[2] = {0, 0};
        std::multiset<Kind> kinds[2];
        for (int s = 0; s < tl::NUM_SQUARES; ++s) {
            if (const auto piece = p.at(s)) {
                ++count[static_cast<int>(piece->color)];
                kinds[static_cast<int>(piece->color)].insert(piece->kind);
                // Black's army is White's turned around.
                const auto opposite = p.at(109 - s);
                CHECK(opposite && opposite->kind == piece->kind && opposite->color != piece->color);
            }
        }
        CHECK_EQ(count[0], 28);
        CHECK_EQ(count[1], 28);
        for (const Kind twice : {Kind::Giraffe, Kind::Picket, Kind::Knight, Kind::Rook, Kind::Elephant, Kind::Camel,
                                 Kind::WarEngine}) {
            CHECK_EQ(kinds[0].count(twice), std::size_t{2});
        }
        for (int k = static_cast<int>(Kind::PawnOfKings); k <= static_cast<int>(Kind::PawnOfPawns); ++k) {
            CHECK_EQ(kinds[0].count(static_cast<Kind>(k)), std::size_t{1});
        }
        CHECK(!p.inCheck(Color::White) && !p.inCheck(Color::Black));
        CHECK(tl::Position::fromText(p.toText()) == p);
    }
    // The usual arrangement, counted by hand: 11 pawn steps, three moves for each knight, two for the general, two for
    // each camel and one for the king.
    const tl::Position p = tl::Position::start();
    CHECK_EQ(legalCount(p), 24);
    CHECK_EQ(movesFrom(p, "b2"), "a4 c4 d1"s);
    CHECK_EQ(movesFrom(p, "e2"), "d1 f1"s);
    CHECK_EQ(movesFrom(p, "c1"), "b4 d4"s);
    CHECK_EQ(movesFrom(p, "f2"), "f1"s);
    CHECK(p.at(sq("e2"))->kind == Kind::General && p.at(sq("g2"))->kind == Kind::Vizier);
    CHECK(p.at(sq("g9"))->kind == Kind::General && p.at(sq("e9"))->kind == Kind::Vizier);
}

TEST(tamerlane_how_the_pieces_move) {
    const auto on = [](const char* piece) { return at("k10/11/11/11/11/4"s + piece + "6/11/11/11/10K w - -- m 0 1"); };
    CHECK_EQ(movesFrom(on("G"), "e5"), "d4 d6 f4 f6"s);
    CHECK_EQ(movesFrom(on("V"), "e5"), "d5 e4 e6 f5"s);
    CHECK_EQ(movesFrom(on("N"), "e5"), "c4 c6 d3 d7 f3 f7 g4 g6"s);
    CHECK_EQ(movesFrom(on("E"), "e5"), "c3 c7 g3 g7"s);
    CHECK_EQ(movesFrom(on("W"), "e5"), "c5 e3 e7 g5"s);
    CHECK_EQ(movesFrom(on("C"), "e5"), "b4 b6 d2 d8 f2 f8 h4 h6"s);
    CHECK_EQ(movesFrom(on("R"), "e5"), "a5 b5 c5 d5 e1 e10 e2 e3 e4 e6 e7 e8 e9 f5 g5 h5 i5 j5 k5"s);
    CHECK_EQ(movesFrom(on("T"), "e5"), "a1 a9 b2 b8 c3 c7 g3 g7 h2 h8 i1 i9 j10"s); // not d4, d6, f4 or f6
    CHECK_EQ(movesFrom(on("S"), "e5"), "d4 d5 d6 e4 e6 f4 f5 f6"s);
    CHECK_EQ(movesFrom(on("R'"), "e5"), "e6"s);
    // One square diagonally, then three or more straight on.
    CHECK_EQ(movesFrom(on("Z"), "e5"), "a4 a6 d1 d10 d9 f1 f10 f9 i4 i6 j4 j6 k4 k6"s);
}

TEST(tamerlane_only_jumpers_jump) {
    // The giraffe on a1 is stopped by anything on its way, and takes what stands at the end.
    CHECK_EQ(movesFrom(at("k10/11/11/11/11/11/11/11/11/Z9K w - -- m 0 1"), "a1"), "b10 b5 b6 b7 b8 b9 e2 f2 g2 h2 i2 j2 k2"s);
    CHECK_EQ(movesFrom(at("k10/11/11/11/1n9/11/11/11/11/Z9K w - -- m 0 1"), "a1"), "b5 b6 e2 f2 g2 h2 i2 j2 k2"s);
    CHECK_EQ(movesFrom(at("k10/11/11/11/11/11/1n9/11/11/Z9K w - -- m 0 1"), "a1"), "e2 f2 g2 h2 i2 j2 k2"s);
    CHECK_EQ(movesFrom(at("k10/11/11/11/11/11/11/11/1n9/Z9K w - -- m 0 1"), "a1"), ""s);
    // A picket's first square must be empty; it can't even take there.
    CHECK_EQ(movesFrom(at("k10/11/11/11/11/11/11/11/1n9/T9K w - -- m 0 1"), "a1"), ""s);
    CHECK_EQ(movesFrom(at("k10/11/11/11/11/11/11/2n8/11/T9K w - -- m 0 1"), "a1"), "c3"s);
    // Elephants, camels, war engines and knights don't care.
    CHECK_EQ(movesFrom(at("k10/11/11/11/11/11/11/1N9/PN9/E9K w - -- m 0 1"), "a1"), "c3"s);
    CHECK_EQ(movesFrom(at("k10/11/11/11/11/11/11/11/PN9/W9K w - -- m 0 1"), "a1"), "a3 c1"s);
}

TEST(tamerlane_pawns) {
    // One step only, even at the start; taking diagonally.
    CHECK_EQ(movesFrom(tl::Position::start(), "a3"), "a4"s);
    const tl::Position p = at("k10/11/11/11/11/3n1n5/4R'6/11/11/10K w - -- m 0 1");
    CHECK_EQ(movesFrom(p, "e4"), "d5 e5 f5"s);
    // Each becomes the piece it belongs to, without a choice.
    const char* const pawns[] = {"K'", "G'", "V'", "Z'", "T'", "N'", "R'", "E'", "C'", "W'"};
    const Kind pieces[] = {Kind::Prince, Kind::General, Kind::Vizier, Kind::Giraffe, Kind::Picket,
                           Kind::Knight, Kind::Rook,    Kind::Elephant, Kind::Camel, Kind::WarEngine};
    for (int i = 0; i < 10; ++i) {
        const tl::Position before = at("k10/4"s + pawns[i] + "6/11/11/11/11/11/11/11/10K w - -- m 0 1");
        const tl::Position after = before.after(mv("e9", "e10"));
        CHECK(after.at(sq("e10")) == (tl::Piece{pieces[i], Color::White}));
        CHECK(!after.at(sq("e9")));
    }
    const tl::Position black = at("k10/11/11/11/11/11/11/11/4z'6/10K b - -- m 0 1");
    CHECK(black.after(mv("e2", "e1")).at(sq("e1")) == (tl::Piece{Kind::Giraffe, Color::Black}));
}

TEST(tamerlane_a_second_royal_piece_is_a_spare_life) {
    // Alone, the king must get out of the rook's way. With a prince, he needn't.
    CHECK_EQ(movesFrom(at("k10/11/11/11/11/11/11/11/11/r9K w - -- m 0 1"), "k1"), "j2 k2"s);
    const tl::Position spare = at("k10/11/11/11/11/4S6/11/11/11/r9K w - -- m 0 1");
    CHECK(!spare.inCheck(Color::White));
    CHECK_EQ(movesFrom(spare, "k1"), "j1 j2 k2"s);
    CHECK_EQ(movesFrom(spare, "e5"), "d4 d5 d6 e4 e6 f4 f5 f6"s);
    // The king is taken like any piece, and the prince takes over: now he is the one who can be mated.
    const tl::Position taken = spare.after(mv("e5", "e4")).after(mv("a1", "k1"));
    CHECK_EQ(taken.royalCount(Color::White), 1);
    CHECK_EQ(taken.loneRoyal(Color::White), sq("e4"));
    CHECK(!taken.inCheck(Color::White));
    CHECK(taken.after(mv("e4", "e3")).after(mv("k1", "k3")).inCheck(Color::White));
}

TEST(tamerlane_being_stuck_loses) {
    // The king on a1 isn't attacked, but every square around it is, and it's White's only piece.
    const tl::Game stuck(at("10k/11/11/11/11/11/11/1rn8/11/K10 w - -- m 0 1"));
    CHECK(!stuck.position().inCheck(Color::White));
    CHECK(stuck.status() == (GameStatus{GameResult::BlackWins, GameEndReason::Stalemate}));
    const tl::Game mated(at("10k/11/11/11/11/rr9/11/11/11/K10 w - -- m 0 1"));
    CHECK(mated.position().inCheck(Color::White));
    CHECK(mated.status() == (GameStatus{GameResult::BlackWins, GameEndReason::Checkmate}));
    const tl::Game free(at("10k/11/11/11/11/1r9/11/11/11/K10 w - -- m 0 1"));
    CHECK_EQ(movesFrom(free.position(), "a1"), "a2"s);
    CHECK(!free.status().isOver());
}

TEST(tamerlane_king_changes_places_once) {
    // In check from the rook with no way out by itself: every swap that leaves the king safe is allowed.
    const tl::Position p = at("k10/11/11/11/11/2N8/11/11/9PP/r9K w K -- m 0 1");
    CHECK(p.inCheck(Color::White));
    CHECK(p.canSwapKing(Color::White));
    CHECK_EQ(movesFrom(p, "k1"), "c5 j2 k2"s);
    const tl::Position swapped = p.after(mv("k1", "c5"));
    CHECK(swapped.at(sq("c5")) == (tl::Piece{Kind::King, Color::White}));
    CHECK(swapped.at(sq("k1")) == (tl::Piece{Kind::Knight, Color::White}));
    CHECK(!swapped.canSwapKing(Color::White));
    // Not without the right, and not when he isn't in check and there are other moves.
    CHECK_EQ(movesFrom(at("k10/11/11/11/11/2N8/11/11/9PP/r9K w - -- m 0 1"), "k1"), ""s);
    CHECK_EQ(movesFrom(at("k10/11/11/11/11/2N8/11/11/9PP/10K w K -- m 0 1"), "k1"), "j1"s);
    // But stuck with nothing else to play, he may: the pawn is blocked and every square around the king is attacked.
    const tl::Position stuck = at("10k/11/11/11/11/6n4/6R'4/1rn8/11/K10 w K -- m 0 1");
    CHECK(!stuck.inCheck(Color::White));
    CHECK_EQ(movesFrom(stuck, "a1"), "g4"s);
}

TEST(tamerlane_a_pawn_swapped_to_the_last_rank_promotes) {
    const tl::Position p = at("r9K/11/11/11/11/2R'8/11/11/11/k10 w K -- m 0 1");
    CHECK(p.inCheck(Color::White));
    const tl::Position swapped = p.after(mv("k10", "c5"));
    CHECK(swapped.at(sq("k10")) == (tl::Piece{Kind::Rook, Color::White}));
}

TEST(tamerlane_citadels) {
    // Black's citadel is next to a8, a9 and a10. Walking in draws the game.
    tl::Game game(at("10k/11/K10/11/11/11/11/11/11/11 w - -- m 0 1"));
    CHECK_EQ(movesFrom(game.position(), "a8"), "a7 a9 b7 b8 b9 z9"s);
    CHECK_EQ(movesFrom(at("10k/11/11/K10/11/11/11/11/11/11 w - -- m 0 1"), "a7"), "a6 a8 b6 b7 b8"s);
    CHECK(game.play(mv("a8", "z9")));
    CHECK(game.status() == (GameStatus{GameResult::Draw, GameEndReason::Citadel}));
    CHECK(game.legalMoves().empty());
    // His own is closed to the king, and so are both to every other piece.
    CHECK_EQ(movesFrom(at("k10/11/11/11/11/11/11/11/10K/11 w - -- m 0 1"), "k2"), "j1 j2 j3 k1 k3"s);
    CHECK_EQ(movesFrom(at("10k/11/V10/11/11/11/11/11/11/10K w - -- m 0 1"), "a8"), "a7 a9 b8"s);
    // Only the highest in rank may go in for the draw: here the king, not the prince beside the citadel.
    CHECK_EQ(movesFrom(at("10k/11/S10/11/11/11/11/11/11/10K w - -- m 0 1"), "a8"), "a7 a9 b7 b8 b9"s);
    CHECK_EQ(movesFrom(at("10k/11/S10/11/11/11/11/11/11/11 w - -- m 0 1"), "a8"), "a7 a9 b7 b8 b9 z9"s);
}

TEST(tamerlane_adventitious_king_guards_his_citadel) {
    const tl::Position p = at("10k/11/11/11/11/11/11/11/10A/K10 w - -- m 0 1");
    CHECK_EQ(movesFrom(p, "k2"), "j1 j2 j3 k1 k3 l2"s);
    const tl::Position inside = p.after(mv("k2", "l2"));
    CHECK_EQ(movesFrom(inside.after(mv("k10", "k9")), "l2"), "k1 k2 k3"s);
    // Nothing can take him there, and the enemy king can't get in.
    const tl::Position guarded = at("11/11/11/11/11/11/11/10k/10r/K10 b - A- m 0 1");
    CHECK(!guarded.isAttacked(tl::WHITE_CITADEL, Color::Black));
    CHECK(movesFrom(guarded, "k3").find("l2") == std::string::npos);
    CHECK(movesFrom(at("11/11/11/11/11/11/11/10k/10r/K10 b - -- m 0 1"), "k3").find("l2") != std::string::npos);
    // He still guards the squares beside it.
    CHECK(guarded.isAttacked(sq("k1"), Color::White));
}

TEST(tamerlane_king_can_send_another_royal_piece_into_the_citadel) {
    const tl::Position p = at("10k/11/K10/11/11/5S5/11/11/11/11 w C -- m 0 1");
    CHECK_EQ(movesFrom(p, "a8"), "a7 a9 b7 b8 b9 f5 z9"s);
    const tl::Position sent = p.after(mv("a8", "f5"));
    CHECK(!sent.citadelReached());
    CHECK(sent.at(tl::BLACK_CITADEL) == (tl::Piece{Kind::Prince, Color::White}));
    CHECK(sent.at(sq("f5")) == (tl::Piece{Kind::King, Color::White}));
    CHECK(!sent.at(sq("a8")) && !sent.canSwapAtCitadel(Color::White));
    CHECK_EQ(movesFrom(sent.after(mv("k10", "k9")), "z9"), "a10 a8 a9"s); // the prince can walk out again
    CHECK(tl::Position::fromText(sent.toText()) == sent);
}

TEST(tamerlane_pawn_of_pawns_makes_three_trips) {
    // First: it stays on the last rank, can't move by itself and can't be taken.
    tl::Position p = at("k10/4P6/11/11/11/11/11/11/11/10K w - -- m 0 1").after(mv("e9", "e10"));
    CHECK(p.at(sq("e10")) == (tl::Piece{Kind::PawnOfPawns, Color::White}));
    CHECK(p.isWaitingPawn(sq("e10")));
    p = at("k3P2r3/11/11/11/11/11/11/11/11/10K b - -- m 0 1");
    CHECK_EQ(movesFrom(p, "h10"), "f10 g10 h1 h2 h3 h4 h5 h6 h7 h8 h9 i10 j10 k10"s);
    CHECK(p.after(mv("a10", "a9")).sideToMove() == Color::White);
    CHECK_EQ(movesFrom(p.after(mv("a10", "a9")), "e10"), ""s); // no fork, and the rook can always get away

    // Second: reaching the last rank again takes it to where the pawn of kings started.
    p = at("k10/4P+6/11/11/11/11/11/11/11/10K w - -- m 0 1").after(mv("e9", "e10"));
    CHECK(!p.at(sq("e10")));
    CHECK(p.at(sq("f3")) == (tl::Piece{Kind::PawnOfPawnsThird, Color::White}));
    p = at("k10/4P+6/11/11/11/11/11/11/11/10K w - -- f 0 1").after(mv("e9", "e10"));
    CHECK(p.at(sq("f2")) == (tl::Piece{Kind::PawnOfPawnsThird, Color::White})); // the other arrangements have him on f2
    // ... which has to be free.
    CHECK_EQ(movesFrom(at("k10/4P+6/11/11/11/11/11/5n5/11/10K w - -- m 0 1"), "e9"), ""s);

    // Third: an adventitious king.
    p = at("k10/4P*6/11/11/11/11/11/11/11/10K w - -- m 0 1").after(mv("e9", "e10"));
    CHECK(p.at(sq("e10")) == (tl::Piece{Kind::AdventitiousKing, Color::White}));
    CHECK_EQ(p.royalCount(Color::White), 2);
}

TEST(tamerlane_waiting_pawn_comes_down_on_a_fork_or_a_stuck_piece) {
    // Knights on d7 and f7: from e6 it attacks both.
    const tl::Position fork = at("k3P6/11/11/3n1n5/4c6/11/11/11/11/10K w - -- m 0 1");
    CHECK_EQ(movesFrom(fork, "e10"), "e6"s);
    const tl::Position down = fork.after(mv("e10", "e6")); // the camel there is gone
    CHECK(down.at(sq("e6")) == (tl::Piece{Kind::PawnOfPawnsSecond, Color::White}));
    CHECK_EQ(movesFrom(down.after(mv("a10", "a9")), "e6"), "d7 e7 f7"s);
    // Its own piece in the way leaves the board too, but never a king.
    CHECK_EQ(movesFrom(at("k3P6/11/11/3n1n5/4C6/11/11/11/11/10K w - -- m 0 1"), "e10"), "e6"s);
    CHECK_EQ(movesFrom(at("k3P6/11/11/3n1n5/4K6/11/11/11/11/11 w - -- m 0 1"), "e10"), ""s);
    // An elephant whose four squares are all taken by its own side can't get away.
    const tl::Position stuck = at("4P6/11/2g3g4/11/4e6/11/2g3g4/11/11/k9K w - -- m 0 1");
    CHECK_EQ(movesFrom(stuck, "e10"), "d5 f5"s);
    // With one of them free, it can.
    CHECK_EQ(movesFrom(at("4P6/11/6g4/11/4e6/11/2g3g4/11/11/k9K w - -- m 0 1"), "e10"), ""s);
}

TEST(tamerlane_endless_games_are_drawn) {
    tl::Game game(at("k10/11/11/11/11/11/11/11/11/10K w - -- m 199 150"));
    CHECK(!game.status().isOver());
    CHECK(game.play(mv("k1", "k2")));
    CHECK(game.status() == (GameStatus{GameResult::Draw, GameEndReason::FiftyMoveRule}));
}

TEST(tamerlane_random_games_hold_together) {
    std::mt19937_64 random(20261229);
    int swaps = 0;
    int placements = 0;
    int citadels = 0;
    for (int g = 0; g < 60; ++g) {
        // Two in three from the start; the others from a position where the rare moves are close by.
        tl::Game game(g % 3 != 2 ? tl::Position::start(static_cast<tl::Setup>(g / 3 % tl::NUM_SETUPS))
                                 : at("nr2z4rn/1K1P+5C1/3R'2K'4/t1p1e1g1w2/11/4p2n3/1N3T4R/3k'2w'G3/2P*3p2k1/RZ7ZN "
                                      "w KCkc -- m 0 40"));
        for (int i = 0; i < 400 && !game.status().isOver(); ++i) {
            const tl::Position& p = game.position();
            // The fast attack test agrees with looking for a capture, on every square with something to take.
            if (i % 5 == 0) {
                for (tl::Square s = 0; s < tl::NUM_SQUARES; ++s) {
                    const auto piece = p.at(s);
                    if (!piece || p.isWaitingPawn(s)) continue;
                    const Color by = opposite(piece->color);
                    CHECK_EQ(p.isAttacked(s, by), attackedTheLongWay(p, s, by));
                }
                // The text says everything, and building the position from it gives the same hash.
                CHECK(tl::Position::fromText(p.toText()) == p);
            }
            const tl::Move m = game.legalMoves()[static_cast<int>(random() % game.legalMoves().size())];
            const auto target = p.at(m.to);
            if (p.isWaitingPawn(m.from)) ++placements;
            else if (target && target->color == p.sideToMove()) ++swaps;
            CHECK(tl::parseMove(p, tl::toText(m)) == m);
            if (i % 10 == 0) CHECK(tl::parseMove(p, tl::toSan(p, m)) == m);
            CHECK(game.play(m, 1500));
            const tl::Position& next = game.position();
            CHECK(next.royalCount(Color::White) >= 1 && next.royalCount(Color::Black) >= 1);
            CHECK(!next.inCheck(opposite(next.sideToMove())));
        }
        citadels += game.status().reason == GameEndReason::Citadel;
        // Every game can be saved and read back.
        const std::string pgn = tl::toPgn(game, {{"White", "A \"quoted\" name"}});
        CHECK(tl::isTamerlanePgn(pgn));
        const tl::SavedGame back = tl::parsePgn(pgn);
        CHECK(back.game.moves() == game.moves());
        CHECK(back.game.position() == game.position());
        CHECK(back.game.moveTimes() == game.moveTimes());
        CHECK(back.game.status() == game.status());
        CHECK_EQ(*findTag(back.tags, "White"), "A \"quoted\" name"s);
    }
    CHECK(swaps > 0 && placements > 0 && citadels > 0); // so the rare moves really were covered
}

TEST(tamerlane_games_undo_and_end) {
    tl::Game game;
    CHECK(!game.play(mv("a3", "a5")));
    CHECK(game.play(mv("a3", "a4"), 2000));
    CHECK(game.play(mv("a8", "a7")));
    CHECK(game.undo());
    CHECK_EQ(game.moves().size(), std::size_t{1});
    CHECK(game.position() == tl::Position::start().after(mv("a3", "a4")));
    game.resign(Color::Black);
    CHECK(game.status() == (GameStatus{GameResult::WhiteWins, GameEndReason::Resignation}));
    CHECK(!game.play(mv("a8", "a7")));
    const tl::SavedGame back = tl::parsePgn(tl::toPgn(game, {}));
    CHECK(back.game.status() == game.status());
    CHECK(game.undo());
    CHECK(!game.status().isOver());
}

TEST(tamerlane_rejects_bad_text) {
    const std::string good = tl::Position::start().toText();
    CHECK(tl::Position::fromText(good) == tl::Position::start());
    for (const char* bad : {"", "x", "k10/11/11/11/11/11/11/11/11/10K", "k10/11/11/11/11/11/11/11/11/11 w - -- m 0 1",
                            "kk9/11/11/11/11/11/11/11/11/10K w - -- m 0 1", "k11/11/11/11/11/11/11/11/11/10K w - -- m 0 1",
                            "k10/11/11/11/11/11/11/11/10K w - -- m 0 1", "k10/11/11/11/11/11/11/11/11/10K x - -- m 0 1",
                            "k10/11/11/11/11/11/11/11/11/10K w X -- m 0 1", "k10/11/11/11/11/11/11/11/11/10K w - - m 0 1",
                            "k10/11/11/11/11/11/11/11/11/10K w - R- m 0 1", "k10/11/11/11/11/11/11/11/11/10K w - -- q 0 1",
                            "k10/11/11/11/11/11/11/11/11/10K w - -- m -1 1", "k10/11/11/11/11/11/11/11/11/10K w - -- m 0 0",
                            "kR'9/11/11/11/11/11/11/11/11/10K w - -- m 0 1", "kR9/11/11/11/11/11/11/11/11/10K w - -- m 0 1",
                            "k10/11/11/11/11/11/11/11/11/10K w - S- m 0 1"}) {
        CHECK_THROWS(tl::Position::fromText(bad), std::invalid_argument);
    }
    // More pieces than there are in a game, which could have more moves than fit in a list.
    for (const char* bad : {"k10/11/11/11/11/11/11/ZZZZZ6/11/10K w - -- m 0 1",
                            "k10/11/11/11/11/ZZZZ7/Z'10/11/11/10K w - -- m 0 1",
                            "k10/11/11/11/11/11/PPPP7/11/11/10K w - -- m 0 1",
                            "k10/11/11/11/11/11/NNNNRRRRZZZ/CCCCEEEEWWW/GGGGTTTT3/10K w - -- m 0 1"}) {
        CHECK_THROWS(tl::Position::fromText(bad), std::invalid_argument);
    }
    for (const char* bad : {"[Variant \"Tamerlane\"]\n\n1. a5 *", "[Variant \"Tamerlane\"]\n\n1. zz *",
                            "[Variant \"Tamerlane\"\n\n1. a4 *", "[Variant \"Tamerlane\"]\n[Position \"x\"]\n\n*"}) {
        CHECK_THROWS(tl::parsePgn(bad), PgnError);
    }
    CHECK(!tl::isTamerlanePgn("1. e4 e5 *"));
}

TEST(tamerlane_bot_finds_mates_and_free_pieces) {
    tl::Searcher searcher;
    tl::SearchLimits limits;
    limits.maxDepth = 3;
    // Two rooks against a bare king on the edge.
    tl::Game mate(at("k10/3R7/4R6/11/11/11/11/11/11/10K w - -- m 0 1"));
    const tl::SearchResult r = searcher.search(mate, limits);
    CHECK(tl::isMateScore(r.score) && r.score > 0);
    CHECK(mate.play(r.bestMove));
    CHECK(mate.status().result == GameResult::WhiteWins || tl::isMateScore(r.score));
    // A rook left where a camel can take it.
    tl::Game free(at("k10/11/11/11/5r5/11/11/4C6/11/10K w - -- m 0 1"));
    CHECK(searcher.search(free, limits).bestMove == mv("e3", "f6"));
    // Hopelessly behind and next to the citadel: take the draw.
    tl::Game save(at("10k/3r1r5/K10/11/11/11/11/11/11/8zzz w - -- m 0 1"));
    CHECK(searcher.search(save, limits).bestMove == mv("a8", "z9"));
}

TEST(tamerlane_bots_play_legal_games) {
    tl::Searcher searcher;
    std::mt19937_64 random(7);
    for (int level = 1; level <= 4; ++level) {
        tl::Game game(static_cast<tl::Setup>(level % tl::NUM_SETUPS));
        for (int i = 0; i < 24 && !game.status().isOver(); ++i) {
            const tl::SearchResult r = tl::chooseMove(searcher, game, level, random, 3000);
            CHECK(game.play(r.bestMove));
        }
    }
}

TEST(tamerlane_pgn_knows_what_a_file_would_lose) {
    namespace tl = tamerlane;
    tl::Game game(tl::Setup::Masculine);
    CHECK(game.play(game.legalMoves()[0], 1500));
    CHECK(game.play(game.legalMoves()[0]));
    const std::string text = tl::toPgn(game, {{"White", "Me"}}, std::nullopt);
    CHECK(!tl::parsePgn(text).extras);
    CHECK(tl::parsePgn(text + "\n" + text).extras); // a second game
    std::string noted = text;
    noted.insert(noted.rfind('*'), "{ a slow start } ");
    CHECK(tl::parsePgn(noted).extras);
}
