#include "analysis.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <cmath>

namespace {
constexpr double INACCURACY = 5.0; // win-chance points lost
constexpr double MISTAKE = 10.0;
constexpr double BLUNDER = 18.0;

void summarize(const std::vector<MoveAnalysis>& moves, Color color, Color firstMover, PlayerSummary& out) {
    std::vector<double> accuracies;
    long long totalLoss = 0;
    int matches = 0;
    for (std::size_t i = 0; i < moves.size(); ++i) {
        const Color mover = (i % 2 == 0) ? firstMover : opposite(firstMover);
        if (mover != color) continue;
        const MoveAnalysis& m = moves[i];
        if (m.quality == MoveQuality::Forced) continue;
        accuracies.push_back(m.accuracy);
        totalLoss += std::min(m.centipawnLoss, 1000); // one lost mate shouldn't swamp the average
        if (m.played == m.best) ++matches;
        if (m.quality == MoveQuality::Inaccuracy) ++out.inaccuracies;
        if (m.quality == MoveQuality::Mistake) ++out.mistakes;
        if (m.quality == MoveQuality::Blunder) ++out.blunders;
    }
    out.movesAnalyzed = static_cast<int>(accuracies.size());
    if (accuracies.empty()) return;
    // The average of the arithmetic and harmonic means: the harmonic mean makes a single blunder count for more
    // than a plain average would, which matches how a game "feels".
    double sum = 0;
    double inverseSum = 0;
    for (const double a : accuracies) {
        sum += a;
        inverseSum += 1.0 / std::max(a, 1.0);
    }
    const double n = static_cast<double>(accuracies.size());
    out.accuracy = std::clamp((sum / n + n / inverseSum) / 2.0, 0.0, 100.0);
    out.averageCentipawnLoss = static_cast<int>(totalLoss / static_cast<long long>(accuracies.size()));
    out.engineMatchRate = matches / n;
}

struct PositionScore {
    int score = 0; // search units, from the side to move's point of view
    Move best;
    std::vector<Move> line;
};

PositionScore scorePosition(Searcher& searcher, const Game& game, const SearchLimits& limits, int forcedDepth = 0) {
    const GameStatus status = game.status();
    if (status.isOver() && isRuleEnding(status.reason)) {
        // Ended by the rules: the score is known exactly.
        return {status.reason == GameEndReason::Checkmate ? -search::MATE : 0, Move(), {}};
    }
    // With only one legal move the search doesn't search at all, it just returns the static evaluation, which
    // misses whatever that move leads to (a mate, a lost piece, a dead draw). Score the position after it instead.
    // Long chains of forced moves (a perpetual check) stop after a few, so this always ends.
    if (game.legalMoves().size() == 1 && forcedDepth < 8) {
        const Move only = game.legalMoves()[0];
        Game next = game;
        next.play(only);
        const PositionScore after = scorePosition(searcher, next, limits, forcedDepth + 1);
        int score = -after.score;
        // A mate is one ply further away from here.
        if (score >= search::MATE_BOUND) --score;
        if (score <= -search::MATE_BOUND) ++score;
        PositionScore here{score, only, {only}};
        here.line.insert(here.line.end(), after.line.begin(), after.line.end());
        return here;
    }
    const SearchResult r = searcher.search(game.board(), game.positionHistory(), limits);
    return {r.score, r.bestMove, r.pv};
}

// The verdict on `played`, from the position before it and the score after it (from the opponent's point of view).
MoveAnalysis judgeMove(Move played, const PositionScore& before, int scoreAfter, bool forced,
                       std::optional<int> thinkTimeMs) {
    MoveAnalysis m;
    m.played = played;
    m.best = before.best;
    m.bestLine = before.line;
    m.thinkTimeMs = thinkTimeMs;
    m.evalBefore = analysis::mateToCentipawns(before.score);
    m.evalAfter = -analysis::mateToCentipawns(scoreAfter);
    const bool playedBest = m.played == m.best;
    m.centipawnLoss = playedBest ? 0 : std::max(0, m.evalBefore - m.evalAfter);
    m.winChanceBefore = analysis::winChance(m.evalBefore);
    m.winChanceAfter = analysis::winChance(m.evalAfter);
    const double lost = playedBest ? 0.0 : std::max(0.0, m.winChanceBefore - m.winChanceAfter);
    if (forced) {
        m.quality = MoveQuality::Forced;
        m.accuracy = 100;
        m.centipawnLoss = 0;
    } else {
        m.quality = analysis::classify(lost, playedBest);
        m.accuracy = analysis::moveAccuracy(m.winChanceBefore, m.winChanceBefore - lost);
    }
    return m;
}
} // namespace

const char* toString(MoveQuality quality) {
    switch (quality) {
        case MoveQuality::Forced: return "forced";
        case MoveQuality::Best: return "best";
        case MoveQuality::Excellent: return "excellent";
        case MoveQuality::Good: return "good";
        case MoveQuality::Inaccuracy: return "inaccuracy";
        case MoveQuality::Mistake: return "mistake";
        case MoveQuality::Blunder: return "blunder";
    }
    return "?";
}

double analysis::winChance(int centipawns) {
    const int cp = std::clamp(centipawns, -1000, 1000);
    return 50.0 + 50.0 * (2.0 / (1.0 + std::exp(-0.00368208 * cp)) - 1.0);
}

double analysis::moveAccuracy(double before, double after) {
    const double lost = before - after;
    if (lost <= 0) return 100.0;
    return std::clamp(103.1668 * std::exp(-0.04354 * lost) - 3.1669, 0.0, 100.0);
}

int analysis::mateToCentipawns(int score) {
    if (score >= search::MATE_BOUND) return 10000 - (search::MATE - score);
    if (score <= -search::MATE_BOUND) return -10000 + (search::MATE + score);
    return score;
}

MoveQuality analysis::classify(double winChanceLost, bool playedBest) {
    if (playedBest) return MoveQuality::Best;
    if (winChanceLost < 2.0) return MoveQuality::Excellent;
    if (winChanceLost < INACCURACY) return MoveQuality::Good;
    if (winChanceLost < MISTAKE) return MoveQuality::Inaccuracy;
    if (winChanceLost < BLUNDER) return MoveQuality::Mistake;
    return MoveQuality::Blunder;
}

GameAnalysis analyzeGame(const Game& game, const AnalysisSettings& settings) {
    GameAnalysis result;
    const std::vector<Move>& moves = game.moves();
    const int total = static_cast<int>(moves.size());
    if (total == 0) return result;

    SearchLimits limits;
    limits.maxDepth = std::max(1, settings.depth);
    limits.maxNodes = settings.nodesPerPosition;

    // Score every position from the start to after the last move (from its side to move's point of view).
    // Position i's score is "eval before move i"; minus position i+1's score is "eval after move i".
    const int positions = total + 1;
    std::vector<PositionScore> scores(positions);
    std::vector<char> forced(total, 0); // not vector<bool>: threads write neighboring entries

    // Plays move i in `replay`. The players really did, so if there was a draw to claim before it, nobody did.
    const auto advance = [&](int i, Game& replay) {
        replay.playOn();
        return replay.play(moves[i]);
    };
    // Records position i, which `replay` is at.
    const auto record = [&](int i, Searcher& searcher, Game& replay) {
        if (i < total) replay.playOn();
        // Only the game itself knows how it ended.
        scores[i] = scorePosition(searcher, i < total ? replay : game, limits);
        if (i < total && !scores[i].best.isNull()) forced[i] = replay.legalMoves().size() == 1;
    };

    int analyzed = 0; // moves with both a "before" and an "after" score
    const int workers = std::clamp(settings.threads, 1, positions);
    if (workers == 1) {
        Searcher searcher(settings.hashMegabytes);
        Game replay(game.startingBoard());
        bool cancelled = false;
        for (int i = 0; i <= total; ++i) {
            record(i, searcher, replay);
            analyzed = i;
            if (i == total || cancelled) break;
            // Resignations, agreed draws and timeouts only happen after the last move, so the replay never refuses
            // a move.
            if (!advance(i, replay)) break;
            if (settings.progress && !settings.progress(i + 1, total)) cancelled = true; // finish this move first
        }
    } else {
        // Stretch k covers positions [k * positions / workers, (k + 1) * positions / workers). A fixed split keeps
        // the results the same from run to run.
        std::vector<char> done(positions, 0);
        std::atomic<bool> stop{false};
        std::mutex mutex;
        std::condition_variable changed;
        int finished = 0; // positions done, guarded by mutex
        int running = workers;
        const int hashEach = std::max(1, settings.hashMegabytes / workers);
        std::vector<std::thread> pool;
        for (int k = 0; k < workers; ++k) {
            const int lo = k * positions / workers;
            const int hi = (k + 1) * positions / workers;
            pool.emplace_back([&, lo, hi] {
                Searcher searcher(hashEach);
                Game replay(game.startingBoard());
                for (int i = 0; i < lo; ++i) advance(i, replay);
                for (int i = lo; i < hi && !stop.load(std::memory_order_relaxed); ++i) {
                    record(i, searcher, replay);
                    {
                        const std::lock_guard<std::mutex> lock(mutex);
                        done[i] = 1;
                        ++finished;
                    }
                    changed.notify_one();
                    if (i < total) advance(i, replay);
                }
                {
                    const std::lock_guard<std::mutex> lock(mutex);
                    --running;
                }
                changed.notify_one();
            });
        }
        // Progress is reported here, on the calling thread, as positions finish.
        int reported = 0;
        std::unique_lock<std::mutex> lock(mutex);
        while (running > 0) {
            changed.wait(lock, [&] { return finished != reported || running == 0; });
            const int now = finished;
            if (now != reported && now < positions && settings.progress && !stop) {
                reported = now;
                lock.unlock();
                if (!settings.progress(now, total)) stop = true;
                lock.lock();
            } else {
                reported = now;
            }
        }
        lock.unlock();
        for (std::thread& t : pool) t.join();
        int prefix = 0; // positions done from the start without a gap
        while (prefix < positions && done[prefix]) ++prefix;
        analyzed = std::max(0, prefix - 1);
    }

    const Color firstMover = game.startingBoard().sideToMove();
    for (int i = 0; i < analyzed; ++i) {
        result.moves.push_back(judgeMove(moves[i], scores[i], scores[i + 1].score, forced[i], game.moveTimes()[i]));
    }
    summarize(result.moves, Color::White, firstMover, result.white);
    summarize(result.moves, Color::Black, firstMover, result.black);
    return result;
}

std::optional<MoveAnalysis> analyzeLastMove(Searcher& searcher, const Game& game, const SearchLimits& limits) {
    if (game.moves().empty()) return std::nullopt;
    const Move played = game.moves().back();
    Game before = game;
    before.undo();
    before.playOn(); // the move was played, so nobody claimed a draw before it
    const auto stopped = [&] { return limits.stop && limits.stop->load(); };
    const PositionScore from = scorePosition(searcher, before, limits);
    if (stopped()) return std::nullopt;
    const bool forced = before.legalMoves().size() == 1;
    int after = -from.score;
    if (!forced && from.best != played) {
        after = scorePosition(searcher, game, limits).score;
        if (stopped()) return std::nullopt;
    }
    return judgeMove(played, from, after, forced, game.moveTimes().back());
}

bool isClearMistake(const MoveAnalysis& move) {
    const bool bad = move.quality == MoveQuality::Mistake || move.quality == MoveQuality::Blunder;
    return bad && !move.best.isNull() && move.best != move.played;
}

std::vector<TrainingPosition> mistakesToPractice(const Game& game, const GameAnalysis& review, Color player) {
    std::vector<TrainingPosition> out;
    Board board = game.startingBoard();
    for (std::size_t i = 0; i < review.moves.size(); ++i) {
        const MoveAnalysis& m = review.moves[i];
        if (isClearMistake(m) && board.sideToMove() == player) {
            out.push_back({board.toFen(), m.played, m.best, m.quality, m.centipawnLoss, static_cast<int>(i)});
        }
        board.makeMove(game.moves()[i]);
    }
    return out;
}
