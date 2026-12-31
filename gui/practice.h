// Practicing your own mistakes: after a review, the positions where a player went clearly wrong come back one at a
// time, to find a better move. Any good move counts, not only the engine's first choice. This is the part that needs no
// graphics or threads: which positions, and how each one is going. TutorWorker (workers.h) judges the moves.
#ifndef CHESS_FROM_SCRATCH_PRACTICE_H
#define CHESS_FROM_SCRATCH_PRACTICE_H

#include <cstdint>
#include <optional>
#include <vector>

#include "analysis.h"
#include "game.h"

struct PracticePosition {
    Game game;   // up to the mistake, with the moves that led there
    Move played; // the mistake
    Move best;   // what the review would have played
    MoveQuality quality = MoveQuality::Mistake; // of the move played
};

// The mistakes and blunders a review found, in game order: `player`'s, or both players'.
std::vector<PracticePosition> practicePositions(const Game& game, const GameAnalysis& review,
                                                std::optional<Color> player);

class Practice {
public:
    enum class Step : std::uint8_t {
        Trying,  // the player is looking for a move
        Judging, // it's being looked at
        Solved,
        Missed,  // not good enough: try again, or see the answer
        Shown,   // gave up on this one
        Done,    // that was the last position
    };

    explicit Practice(std::vector<PracticePosition> positions);

    Step step() const { return step_; }
    int size() const { return static_cast<int>(positions_.size()); }
    int index() const { return index_; } // of the current position; the last one when done
    const PracticePosition& position() const { return positions_[static_cast<std::size_t>(index_)]; }
    // The move being judged, or that was.
    Move tried() const { return tried_; }
    // What the engine made of it. nullopt where nothing had to be asked: the best move, a checkmate, or the same
    // mistake again.
    const std::optional<MoveAnalysis>& verdict() const { return verdict_; }
    // How many positions were solved with the first move tried.
    int solvedAtOnce() const { return solvedAtOnce_; }

    // The player tried `move`, which led to `after`. True if it has to be judged: pass the verdict to judge().
    bool attempt(Move move, const Game& after);
    void judge(const MoveAnalysis& verdict);
    void again(); // from Missed, back to Trying
    void show();  // gives up on this position
    void next();  // on to the next position, or Done

private:
    void solved();

    std::vector<PracticePosition> positions_;
    int index_ = 0;
    Step step_ = Step::Trying;
    Move tried_;
    std::optional<MoveAnalysis> verdict_;
    bool firstTry_ = true;
    int solvedAtOnce_ = 0;
};

#endif // CHESS_FROM_SCRATCH_PRACTICE_H
