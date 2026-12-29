// The computer player for Tamerlane chess: an alpha-beta search like the one for standard chess (search.h), on the
// bigger board and with a simpler evaluation.
#ifndef CHESS_FROM_SCRATCH_TAMERLANE_SEARCH_H
#define CHESS_FROM_SCRATCH_TAMERLANE_SEARCH_H

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>
#include <random>
#include <vector>

#include "tamerlane.h"

namespace tamerlane {

inline constexpr int MATE = 30000; // a side with no legal move scores -(MATE - ply)
constexpr bool isMateScore(int score) { return score > MATE - 1000 || score < -(MATE - 1000); }

// What a piece is worth, in hundredths of a pawn.
int pieceValue(Kind kind);
// How good the position looks for the side to move, without searching.
int evaluate(const Position& position);

struct SearchLimits {
    int maxDepth = 64;
    std::uint64_t maxNodes = 0; // 0: no limit, as for the others
    int moveTimeMs = 0;
    const std::atomic<bool>* stop = nullptr; // set from another thread to stop at once
};

struct SearchResult {
    Move bestMove; // null only if there are no legal moves
    int score = 0; // from the side to move's point of view
    int depth = 0; // the last depth searched completely
    std::uint64_t nodes = 0;
    std::int64_t timeMs = 0;
};

class Searcher {
public:
    Searcher();
    SearchResult search(const Game& game, const SearchLimits& limits);

    // Every legal move with its score at `depth`, in no particular order. Empty if stopped early.
    struct ScoredMove {
        Move move;
        int score;
    };
    std::vector<ScoredMove> scoreMoves(const Game& game, int depth, const SearchLimits& limits);

private:
    struct Entry {
        std::uint64_t key = 0;
        Move move;
        std::int16_t score = 0;
        std::int8_t depth = -1;
        std::uint8_t bound = 0;
    };
    struct Frame { // on the heap: a thread's stack can be small
        MoveList moves;
        std::array<int, MoveList::CAPACITY> scores;
        std::array<Move, 2> killers;
    };

    void begin(const Game& game, const SearchLimits& limits);
    int negamax(const Position& position, int depth, int alpha, int beta, int ply, bool allowNull);
    int quiesce(const Position& position, int alpha, int beta, int ply);
    void scoreMoveList(const Position& position, Frame& frame, Move first) const;
    static Move pickNext(Frame& frame, int from);
    bool stopped();

    std::vector<Entry> table_;
    std::vector<Frame> frames_;
    std::vector<std::uint64_t> hashes_; // of the game so far and the line being searched
    std::array<std::array<int, NUM_SQUARES>, NUM_KINDS> history_{};
    SearchLimits limits_;
    std::chrono::steady_clock::time_point start_;
    std::uint64_t nodes_ = 0;
    bool stop_ = false;
};

// The bots' levels, 1 to 6, as in the standard game. The weak ones look less far ahead and misjudge positions at random.
SearchResult chooseMove(Searcher& searcher, const Game& game, int level, std::mt19937_64& random,
                        std::optional<int> clockMs = std::nullopt, int incrementMs = 0,
                        const std::atomic<bool>* stop = nullptr);

} // namespace tamerlane

#endif // CHESS_FROM_SCRATCH_TAMERLANE_SEARCH_H
