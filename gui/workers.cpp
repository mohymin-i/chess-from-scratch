#include "workers.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>

namespace {
std::int64_t millisecondsSince(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
}
} // namespace

// ---------- BotWorker ----------

void BotWorker::start(Bot& bot, const Game& game, std::optional<int> clockMs, int incrementMs, std::uint64_t ticket) {
    cancel();
    stop_ = false;
    done_ = false;
    bot.setStopFlag(&stop_);
    thread_ = std::thread([this, &bot, game, clockMs, incrementMs, ticket] {
        const auto started = std::chrono::steady_clock::now();
        Reply r;
        r.move = bot.chooseMove(game, clockMs, incrementMs);
        r.search = bot.lastSearch();
        r.ticket = ticket;
        r.thinkMs = millisecondsSince(started);
        reply_ = std::move(r);
        done_ = true;
    });
}

std::optional<BotWorker::Reply> BotWorker::poll() {
    if (!thread_.joinable() || !done_) return std::nullopt;
    thread_.join();
    return std::move(reply_);
}

void BotWorker::cancel() {
    if (!thread_.joinable()) return;
    stop_ = true;
    thread_.join();
}

// ---------- TamerlaneBotWorker ----------

void TamerlaneBotWorker::start(const tamerlane::Game& game, int level, std::optional<int> clockMs, int incrementMs,
                               std::uint64_t ticket) {
    cancel();
    stop_ = false;
    done_ = false;
    thread_ = std::thread([this, game, level, clockMs, incrementMs, ticket] {
        if (!searcher_) searcher_ = std::make_unique<tamerlane::Searcher>();
        const tamerlane::SearchResult r =
            tamerlane::chooseMove(*searcher_, game, level, random_, clockMs, incrementMs, &stop_);
        reply_ = {r.bestMove, ticket};
        done_ = true;
    });
}

std::optional<TamerlaneBotWorker::Reply> TamerlaneBotWorker::poll() {
    if (!thread_.joinable() || !done_) return std::nullopt;
    thread_.join();
    return reply_;
}

void TamerlaneBotWorker::cancel() {
    if (!thread_.joinable()) return;
    stop_ = true;
    thread_.join();
}

// ---------- AnalysisWorker ----------

void AnalysisWorker::analyze(const Board& board, const std::vector<std::uint64_t>& history, std::uint64_t key) {
    cancel();
    stop_ = false;
    finished_ = false;
    {
        std::lock_guard lock(mutex_);
        info_.reset();
    }
    thread_ = std::thread([this, board, history, key] {
        const bool whiteToMove = board.sideToMove() == Color::White;
        SearchLimits limits;
        limits.maxDepth = 40;
        limits.moveTimeMs = 20'000; // then leave the processor alone
        limits.stop = &stop_;
        const auto publish = [&](const SearchResult& r, bool finished) {
            Info info;
            info.key = key;
            info.depth = r.depth;
            info.whiteScore = whiteToMove ? r.score : -r.score;
            info.pv = r.pv;
            info.nodes = r.nodes;
            info.timeMs = r.timeMs;
            info.finished = finished;
            std::lock_guard lock(mutex_);
            info_ = std::move(info);
        };
        limits.onDepth = [&](const SearchResult& r) { publish(r, false); };
        const SearchResult result = searcher_.search(board, history, limits);
        if (!stop_) publish(result, true); // also the only report when the game is over
        finished_ = true;
    });
}

std::optional<AnalysisWorker::Info> AnalysisWorker::latest() const {
    std::lock_guard lock(mutex_);
    return info_;
}

void AnalysisWorker::cancel() {
    if (!thread_.joinable()) return;
    stop_ = true;
    thread_.join();
}

// ---------- ReviewWorker ----------

void ReviewWorker::start(const Game& game, int depth, std::uint64_t ticket) {
    cancel();
    stop_ = false;
    finished_ = false;
    done_ = 0;
    total_ = static_cast<int>(game.moves().size());
    ticket_ = ticket;
    thread_ = std::thread([this, game, depth] {
        AnalysisSettings settings;
        settings.depth = depth;
        settings.threads = std::max(1u, std::thread::hardware_concurrency() / 2);
        settings.progress = [this](int done, int total) {
            done_ = done;
            total_ = total;
            return !stop_.load();
        };
        result_ = analyzeGame(game, settings);
        finished_ = true;
    });
}

std::optional<std::pair<GameAnalysis, std::uint64_t>> ReviewWorker::poll() {
    if (!thread_.joinable() || !finished_) return std::nullopt;
    thread_.join();
    if (stop_) return std::nullopt;
    return std::pair(std::move(result_), ticket_);
}

void ReviewWorker::cancel() {
    if (!thread_.joinable()) return;
    stop_ = true;
    thread_.join();
}

// ---------- TutorWorker ----------

void TutorWorker::start(const Game& game) {
    cancel();
    stop_ = false;
    done_ = false;
    thread_ = std::thread([this, game] {
        if (!searcher_) searcher_ = std::make_unique<Searcher>(32);
        SearchLimits limits; // for each of two searches, before and after the move
        limits.maxDepth = REVIEW_DEPTH;
        limits.moveTimeMs = 500;
        limits.stop = &stop_;
        verdict_ = analyzeLastMove(*searcher_, game, limits).value_or(MoveAnalysis{});
        done_ = true;
    });
}

std::optional<MoveAnalysis> TutorWorker::poll() {
    if (!thread_.joinable() || !done_) return std::nullopt;
    thread_.join();
    return std::move(verdict_);
}

void TutorWorker::cancel() {
    if (!thread_.joinable()) return;
    stop_ = true;
    thread_.join();
}
