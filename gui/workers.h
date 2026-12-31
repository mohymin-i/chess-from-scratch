// Engine work on background threads, so the window never freezes while a bot thinks, the eval bar analyzes or a
// game is reviewed (roadmap #47). Each worker runs one job at a time; starting a new job or cancelling stops the
// old one first. Searches check their stop flag constantly, so cancelling takes a few milliseconds at most.
#ifndef CHESS_FROM_SCRATCH_WORKERS_H
#define CHESS_FROM_SCRATCH_WORKERS_H

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <thread>
#include <vector>

#include "analysis.h"
#include "bot.h"
#include "game.h"
#include "search.h"
#include "tamerlane_search.h"

// How deep the app's game reviews search. The tutor goes as deep, so the two rarely differ: mostly on moves near the
// line between an inaccuracy and a mistake, where two reviews of the same game can differ as well.
inline constexpr int REVIEW_DEPTH = 12;

// A bot choosing its move.
class BotWorker {
public:
    struct Reply {
        Move move;
        SearchResult search;
        std::uint64_t ticket = 0; // the value passed to start(), to tell a stale reply from a current one
        std::int64_t thinkMs = 0;
    };

    BotWorker() = default;
    BotWorker(const BotWorker&) = delete;
    BotWorker& operator=(const BotWorker&) = delete;
    ~BotWorker() { cancel(); }

    // `bot` must stay alive until the reply is collected or cancel() returns.
    void start(Bot& bot, const Game& game, std::optional<int> clockMs, int incrementMs, std::uint64_t ticket);
    // The reply, once the bot has chosen. Never blocks.
    std::optional<Reply> poll();
    void cancel();
    bool busy() const { return thread_.joinable(); }

private:
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> done_{false};
    Reply reply_;
};

// The same for Tamerlane chess, which has an engine of its own.
class TamerlaneBotWorker {
public:
    struct Reply {
        tamerlane::Move move;
        std::uint64_t ticket = 0;
    };

    TamerlaneBotWorker() = default;
    TamerlaneBotWorker(const TamerlaneBotWorker&) = delete;
    TamerlaneBotWorker& operator=(const TamerlaneBotWorker&) = delete;
    ~TamerlaneBotWorker() { cancel(); }

    // `level` is a bot's level, 1 to 6.
    void start(const tamerlane::Game& game, int level, std::optional<int> clockMs, int incrementMs, std::uint64_t ticket);
    std::optional<Reply> poll();
    void cancel();
    bool busy() const { return thread_.joinable(); }

private:
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> done_{false};
    Reply reply_;
    std::unique_ptr<tamerlane::Searcher> searcher_; // made on first use, for its memory
    std::mt19937_64 random_{std::random_device{}()};
};

// Analysis of one position, deeper and deeper until stopped or out of budget, for the eval bar and the engine
// panel. The latest completed depth can be read at any time.
class AnalysisWorker {
public:
    struct Info {
        std::uint64_t key = 0; // which position (the caller's own key)
        int depth = 0;
        int whiteScore = 0;    // centipawns from white's side; mates as search::MATE scores
        std::vector<Move> pv;
        std::uint64_t nodes = 0;
        std::int64_t timeMs = 0;
        bool finished = false;
    };

    AnalysisWorker() = default;
    AnalysisWorker(const AnalysisWorker&) = delete;
    AnalysisWorker& operator=(const AnalysisWorker&) = delete;
    ~AnalysisWorker() { cancel(); }

    void analyze(const Board& board, const std::vector<std::uint64_t>& history, std::uint64_t key);
    std::optional<Info> latest() const;
    void cancel();
    bool busy() const { return thread_.joinable() && !finished_; }

private:
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> finished_{false};
    mutable std::mutex mutex_;
    std::optional<Info> info_;
    Searcher searcher_{64, search::defaultThreads()};
};

// A whole-game review (analysis.h).
class ReviewWorker {
public:
    ReviewWorker() = default;
    ReviewWorker(const ReviewWorker&) = delete;
    ReviewWorker& operator=(const ReviewWorker&) = delete;
    ~ReviewWorker() { cancel(); }

    void start(const Game& game, int depth, std::uint64_t ticket);
    // The finished review and the ticket it was started with. Never blocks.
    std::optional<std::pair<GameAnalysis, std::uint64_t>> poll();
    void cancel();
    bool busy() const { return thread_.joinable(); }
    // Positions analyzed so far, and in all.
    int done() const { return done_.load(); }
    int total() const { return total_.load(); }

private:
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> finished_{false};
    std::atomic<int> done_{0};
    std::atomic<int> total_{0};
    GameAnalysis result_;
    std::uint64_t ticket_ = 0;
};

// A look at the last move of a game being played, for tutor mode: the verdict a review would give. The bot waits for
// it, so it's kept short: a fraction of a second on a recent computer, and never much over a second.
class TutorWorker {
public:
    TutorWorker() = default;
    TutorWorker(const TutorWorker&) = delete;
    TutorWorker& operator=(const TutorWorker&) = delete;
    ~TutorWorker() { cancel(); }

    // `game` must have at least one move.
    void start(const Game& game);
    // The verdict, once. Never blocks, and gives nothing after cancel().
    std::optional<MoveAnalysis> poll();
    void cancel();
    bool busy() const { return thread_.joinable(); }

private:
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> done_{false};
    MoveAnalysis verdict_;
    std::unique_ptr<Searcher> searcher_; // made on first use: it's a lot of memory for a mode that's usually off
};

#endif // CHESS_FROM_SCRATCH_WORKERS_H
