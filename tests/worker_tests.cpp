// Background worker threads for bot thinking, live analysis and game review.
#include <chrono>
#include <optional>
#include <thread>

#include "test_framework.h"
#include "workers.h"

namespace {
template <typename Predicate>
bool waitUntil(Predicate&& pred, int timeoutMs = 5000) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (!pred()) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}
} // namespace

TEST(worker_bot_chooses_move_and_respects_ticket) {
    BotSettings settings = *findBot("Pebble");
    settings.maxDepth = 2;
    settings.maxNodes = 5'000;
    Bot bot(settings, 42);
    Game game;

    BotWorker worker;
    CHECK(!worker.busy());
    CHECK(!worker.poll().has_value());

    worker.start(bot, game, std::nullopt, 0, 17);
    std::optional<BotWorker::Reply> reply;
    CHECK(waitUntil([&] {
        reply = worker.poll();
        return reply.has_value();
    }));
    CHECK(!worker.busy());
    CHECK_EQ(reply->ticket, std::uint64_t{17});
    CHECK(game.legalMoves().contains(reply->move));
    CHECK(reply->thinkMs >= 0);
    CHECK(!reply->search.bestMove.isNull());
    CHECK(!worker.poll().has_value());
}

TEST(worker_bot_cancel_and_restart) {
    BotSettings slow = *findBot("Zenith");
    slow.moveTimeMs = 10'000;
    Bot bot(slow, 1);
    Game game;

    BotWorker worker;
    worker.start(bot, game, std::nullopt, 0, 1);
    CHECK(worker.busy());
    // Starting a new job cancels the first and replaces its ticket.
    BotSettings fast = *findBot("Pebble");
    fast.maxDepth = 2;
    fast.maxNodes = 2'000;
    Bot fastBot(fast, 2);
    worker.start(fastBot, game, 1'000, 100, 99);
    std::optional<BotWorker::Reply> reply;
    CHECK(waitUntil([&] {
        reply = worker.poll();
        return reply.has_value();
    }));
    CHECK_EQ(reply->ticket, std::uint64_t{99});
    CHECK(game.legalMoves().contains(reply->move));

    // Cancelling an active long search completes promptly.
    worker.start(bot, game, std::nullopt, 0, 100);
    const auto start = std::chrono::steady_clock::now();
    worker.cancel();
    const auto elapsedMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    CHECK(!worker.busy());
    CHECK(elapsedMs < 3'000);
}

TEST(worker_analysis_reports_white_perspective_and_stops_on_mate) {
    AnalysisWorker worker;
    CHECK(!worker.busy());
    CHECK(!worker.latest().has_value());

    // Black to move with an immediate back-rank mate (Ra1#): whiteScore must be negative (from White's view).
    const Board blackMates = Board::fromFen("r5k1/5ppp/8/8/8/8/5PPP/6K1 b - - 0 1");
    worker.analyze(blackMates, {}, 123);
    CHECK(waitUntil([&] {
        const auto info = worker.latest();
        return info.has_value() && info->finished;
    }));
    const std::optional<AnalysisWorker::Info> done = worker.latest();
    CHECK(done.has_value());
    CHECK_EQ(done->key, std::uint64_t{123});
    CHECK(done->depth >= 1);
    CHECK(!done->pv.empty());
    CHECK(search::isMateScore(done->whiteScore));
    CHECK(done->whiteScore < 0); // Black is mating, so White's score is negative

    // White to move with mate in one (Ra8#): whiteScore must be positive.
    const Board whiteMates = Board::fromFen("6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1");
    worker.analyze(whiteMates, {}, 456);
    CHECK(waitUntil([&] {
        const auto info = worker.latest();
        return info.has_value() && info->key == 456 && info->finished;
    }));
    const std::optional<AnalysisWorker::Info> whiteDone = worker.latest();
    CHECK(whiteDone.has_value());
    CHECK(search::isMateScore(whiteDone->whiteScore));
    CHECK(whiteDone->whiteScore > 0);

    // With the game over there's nothing to search, but there's still a score to show.
    worker.analyze(Board::fromFen("R5k1/5ppp/8/8/8/8/5PPP/6K1 b - - 0 1"), {}, 567);
    CHECK(waitUntil([&] {
        const auto info = worker.latest();
        return info.has_value() && info->key == 567 && info->finished;
    }));
    CHECK_EQ(worker.latest()->whiteScore, search::MATE);
    CHECK(worker.latest()->pv.empty());

    worker.analyze(Board(), {}, 789);
    CHECK(waitUntil([&] {
        const auto info = worker.latest();
        return info.has_value() && info->key == 789 && info->depth >= 1;
    }));
    worker.cancel();
}

TEST(worker_review_progress_and_cancel) {
    Game game;
    for (const char* m : {"e2e4", "e7e5", "d1h5", "b8c6", "f1c4", "g8f6", "h5f7"}) CHECK(game.playUci(m));

    ReviewWorker worker;
    CHECK(!worker.busy());
    CHECK(!worker.poll().has_value());

    worker.start(game, 4, 55);
    CHECK_EQ(worker.total(), 7);
    std::optional<std::pair<GameAnalysis, std::uint64_t>> result;
    CHECK(waitUntil([&] {
        result = worker.poll();
        return result.has_value();
    }));
    CHECK(!worker.busy());
    CHECK_EQ(result->second, std::uint64_t{55});
    CHECK_EQ(static_cast<int>(result->first.moves.size()), 7);
    CHECK(result->first.moves[5].quality == MoveQuality::Blunder);
    CHECK(!worker.poll().has_value());

    // Starting a deeper review and cancelling mid-run discards the cancelled result.
    worker.start(game, 10, 88);
    worker.cancel();
    CHECK(!worker.busy());
    CHECK(!worker.poll().has_value());
}

TEST(worker_tutor_gives_the_reviews_verdict) {
    // 1. e4 e5 2. Qh5 Nc6 3. Bc4 Nf6?? lets white mate.
    Game game;
    for (const char* m : {"e2e4", "e7e5", "d1h5", "b8c6", "f1c4", "g8f6"}) CHECK(game.playUci(m));
    TutorWorker worker;
    CHECK(!worker.busy());
    CHECK(!worker.poll().has_value());
    std::optional<MoveAnalysis> verdict;
    worker.start(game);
    CHECK(waitUntil([&] { return (verdict = worker.poll()).has_value(); }));
    CHECK(!worker.busy());
    CHECK(!worker.poll().has_value()); // only once
    CHECK(verdict->played == game.moves().back());
    CHECK(isClearMistake(*verdict));

    // The mate itself is fine, and the worker can be used again.
    CHECK(game.playUci("h5f7"));
    worker.start(game);
    CHECK(waitUntil([&] { return (verdict = worker.poll()).has_value(); }));
    CHECK(verdict->quality == MoveQuality::Best);
    CHECK(!isClearMistake(*verdict));
}

TEST(worker_tutor_can_be_dropped) {
    Game game(Board::fromFen("r2q1rk1/1b2bppp/p1n1pn2/1pp5/3P4/1BN1PN2/PP2QPPP/R1BR2K1 w - - 0 12"));
    CHECK(game.playUci("d4d5"));
    TutorWorker worker;
    worker.start(game);
    CHECK(worker.busy());
    worker.cancel();
    CHECK(!worker.busy());
    CHECK(!worker.poll().has_value());
    worker.cancel(); // nothing to do
}
