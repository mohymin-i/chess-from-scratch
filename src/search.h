// The engine's search: iterative-deepening negamax with alpha-beta pruning.
//
//   - Principal variation search (PVS): the first move gets a full window, the rest a null window, and only
//     moves that beat it are re-searched.
//   - Quiescence search: at the horizon, keep resolving captures so the evaluation never stops in the middle of
//     an exchange. Losing captures (by static exchange evaluation) are skipped there.
//   - Transposition table keyed by the Zobrist hash, with mate scores stored relative to the node.
//   - Move ordering: hash move, winning captures by most valuable victim / least valuable attacker, killer moves,
//     then quiet moves by history score, and losing captures last.
//   - Selectivity: check extension, null-move pruning, reverse futility pruning, futility pruning, late move
//     pruning and late move reductions. Mate scores count the distance, so the engine plays the fastest mate and
//     defends the longest.
//   - Threads: with more than one, the extra threads search the same position on their own and share what they find
//     through the transposition table ("lazy SMP"). The main thread then meets more positions it already knows, so it
//     gets deeper in the same time. With one thread a search always gives the same result; with more it can vary.
#ifndef CHESS_FROM_SCRATCH_SEARCH_H
#define CHESS_FROM_SCRATCH_SEARCH_H

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <vector>

#include "board.h"
#include "eval.h"
#include "move.h"
#include "movegen.h"
#include "transposition.h"

namespace search {
constexpr int INF = 32001;
constexpr int MATE = 32000;
constexpr int MAX_PLY = 128;
constexpr int MATE_BOUND = MATE - MAX_PLY; // any score at least this big is a forced mate

constexpr bool isMateScore(int score) { return score >= MATE_BOUND || score <= -MATE_BOUND; }
// Moves to mate (positive: we mate, negative: we get mated). Only meaningful for mate scores.
constexpr int mateInMoves(int score) { return score > 0 ? (MATE - score + 1) / 2 : -(MATE + score + 1) / 2; }

// Static exchange evaluation: the material result of the capture sequence on the move's target square, assuming
// both sides always recapture with their least valuable piece and may stop when it stops paying. In centipawns,
// from the mover's point of view. Non-captures score the risk of the moved piece being taken.
int staticExchange(const Board& board, Move move);
// staticExchange(board, move) >= threshold, but faster: it stops as soon as the answer is known, which is usually
// after a step or two. For pruning, which only needs a yes or no.
bool staticExchangeAtLeast(const Board& board, Move move, int threshold);

constexpr int MAX_THREADS = 64;
// How many threads the app gives a full-strength search: half of what the computer can run at once, up to 8. That
// leaves room for the window and for whatever else is running.
int defaultThreads();
} // namespace search

struct SearchResult {
    Move bestMove;        // the null move only if there are no legal moves
    int score = 0;        // centipawns, from the side to move's point of view (see search::isMateScore)
    int depth = 0;        // last fully completed iteration
    std::uint64_t nodes = 0; // by every thread
    std::int64_t timeMs = 0;
    std::vector<Move> pv; // the expected line, starting with bestMove
};

// When to stop. Any limit that is reached stops the search; 0 means "no limit" for nodes and time.
struct SearchLimits {
    int maxDepth = 64;
    std::uint64_t maxNodes = 0;
    int moveTimeMs = 0;
    // Set from another thread to stop immediately (the GUI's "move now" button).
    const std::atomic<bool>* stop = nullptr;
    // Called with the result so far after every completed depth, on the thread that called search().
    std::function<void(const SearchResult&)> onDepth;
};

// How the engine judges positions. Part of each bot's settings.
struct SearchSettings {
    EvalWeights weights;
    // A draw counts as this many centipawns worse than equal for the side that started the search, so a bot
    // with contempt plays on in equal positions instead of repeating moves.
    int contempt = 0;
    // Search features. Turning them off makes the engine weaker; tests use this to check that each one helps.
    bool nullMovePruning = true;
    bool lateMoveReductions = true;
    bool futilityPruning = true;
};

struct ScoredMove {
    Move move;
    int score;
};

class Searcher {
public:
    explicit Searcher(int hashMegabytes = 16, int threads = 1);
    ~Searcher();
    Searcher(const Searcher&) = delete;
    Searcher& operator=(const Searcher&) = delete;

    // Resizes and clears the transposition table.
    void setHashSize(int megabytes);
    // From 1 to search::MAX_THREADS, including the one that calls search().
    void setThreads(int threads);
    int threads() const { return static_cast<int>(helpers_.size()) + 1; }
    // Forgets everything learned (transposition table, killers, history). Call it between unrelated games.
    void clear();

    // `history` is the hashes of earlier positions in the game (Game::positionHistory()), so repetitions that
    // reach back before the search started are scored as draws.
    SearchResult search(const Board& board, const std::vector<std::uint64_t>& history, const SearchLimits& limits,
                        const SearchSettings& settings = {});

    // Every legal move that scores within `margin` centipawns of the best, searched to `depth`, best first.
    // Moves that are clearly worse are rejected with a cheap null-window search instead of being scored exactly.
    // The weaker bots use this to choose among good-enough moves instead of always playing the top one.
    // If mainResult is given, it receives the normal search result for the best move. Only that first search uses more
    // than one thread.
    std::vector<ScoredMove> candidateMoves(const Board& board, const std::vector<std::uint64_t>& history, int depth,
                                           int margin, const SearchLimits& limits,
                                           const SearchSettings& settings = {}, SearchResult* mainResult = nullptr);

private:
    // A searcher for an extra thread, on a table that already exists.
    explicit Searcher(std::shared_ptr<TranspositionTable> table);

    class RunningHelpers; // starts the extra threads, and stops and joins them when it goes out of scope
    // What an extra thread does until it's stopped. `number` counts them from 1.
    void help(int number, const Board& board, const std::vector<std::uint64_t>& history,
              const SearchSettings& settings);
    std::uint64_t helperNodes() const;

    // One full search of the position to `depth`. `previous` is the score of the depth before.
    int searchDepth(int depth, int previous);
    int negamax(int depth, int alpha, int beta, int ply, bool pvNode, bool allowNull);
    int quiesce(int alpha, int beta, int ply);
    int drawScore() const;
    bool isRepetition() const;
    bool shouldStop();
    void begin(const Board& board, const std::vector<std::uint64_t>& history, const SearchLimits& limits,
               const SearchSettings& settings);
    int evaluateHere() const { return evaluate(board_, settings_.weights); }
    std::int64_t elapsedMs() const {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_).count();
    }

    void orderMoves(MoveList& moves, int* scores, Move ttMove, int ply) const;

    std::shared_ptr<TranspositionTable> table_; // shared with the helpers
    std::vector<std::unique_ptr<Searcher>> helpers_;
    const Searcher* main_ = nullptr; // for a helper, the searcher it helps
    std::atomic<bool> stopHelpers_{false};
    std::atomic<std::uint64_t> publishedNodes_{0}; // a helper's nodes_, now and then, for the main thread to read

    Board board_;
    std::vector<std::uint64_t> hashes_; // game history followed by the current search path
    SearchLimits limits_;
    SearchSettings settings_;
    Color rootSide_ = Color::White;
    std::chrono::steady_clock::time_point start_;
    std::uint64_t nodes_ = 0;
    bool stopped_ = false;
    bool canStop_ = false; // false during the first iteration, which runs to the end unless it's enormous

    Move killers_[search::MAX_PLY][2] = {};
    int history_[NUM_COLORS][NUM_SQUARES][NUM_SQUARES] = {};
    Move pv_[search::MAX_PLY][search::MAX_PLY] = {};
    int pvLength_[search::MAX_PLY] = {};
};

#endif // CHESS_FROM_SCRATCH_SEARCH_H
