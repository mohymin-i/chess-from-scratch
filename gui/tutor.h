// Tutor mode (roadmap #58): in a game against a bot, right after the player makes a clear mistake, an offer to take the
// move back, with what was better. The bot and both clocks wait meanwhile. This is the part that needs no graphics or
// threads: when to look at a move, when to speak up, and the count that marks the game. TutorWorker (workers.h) does
// the looking, and the app draws the offer.
#ifndef CHESS_FROM_SCRATCH_TUTOR_H
#define CHESS_FROM_SCRATCH_TUTOR_H

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "analysis.h"
#include "board_view.h"
#include "game.h"

class Tutor {
public:
    // Whether the move just played is one to look at: the player's own, against a bot, unless it ended the game. A
    // move that drew the game by the rules still counts, since a stalemate can throw away a win; a checkmate doesn't.
    static bool wantsToCheck(const Game& game, bool whiteIsHuman, bool blackIsHuman);

    // The last move of `game` is being looked at. `position` is the key of the position it was played in, made as for
    // Hints.
    void beginCheck(const Game& game, std::uint64_t position);
    // The verdict on it. True if it's a clear mistake (isClearMistake, as in a review): the offer is now open, and
    // counts as one tip. False if there's nothing to say, which ends the check.
    bool judge(const MoveAnalysis& verdict);
    // The offer was answered, or the check given up because the game moved on. Keeps the count.
    void finish() { step_ = Step::Idle; }

    bool checking() const { return step_ == Step::Checking; }
    bool offering() const { return step_ == Step::Offering; }
    // The bot and the clocks wait while this is true.
    bool waiting() const { return step_ != Step::Idle; }
    // The move the offer is about. Only meaningful while offering().
    const MoveAnalysis& mistake() const { return mistake_; }
    // Whether the last offer already dealt with `move` in the position with this key. Following the tutor's advice
    // is never called a mistake, and playing the same move again after taking it back means the player wants it.
    bool settled(std::uint64_t position, Move move) const {
        return !mistake_.best.isNull() && position == position_ && (move == mistake_.best || move == mistake_.played);
    }

    // How many tips this player has had in this game.
    int tips(Color player) const { return tips_[static_cast<int>(player)]; }
    // The count from a saved game's tag. Anything unreadable or negative counts as none.
    void restore(Color player, std::string_view tips);

private:
    enum class Step : std::uint8_t { Idle, Checking, Offering };

    Step step_ = Step::Idle;
    Color player_ = Color::White;
    std::uint64_t checked_ = 0;  // the position the move being looked at was played in
    std::uint64_t position_ = 0; // the one mistake_ was played in
    MoveAnalysis mistake_;
    std::array<int, 2> tips_{};
};

// "2 hints", "1 tutor tip" or "2 hints and 1 tutor tip", for a player who had that much help; empty for none.
std::string helpText(int hints, int tips);

// The top of the offer's card, `height` tall, over the board: along the bottom edge, the top edge or the middle,
// whichever hides least of the mistake and of the better move's arrow.
float tutorCardY(const BoardGeometry& g, float height, float margin, const MoveAnalysis& mistake);

// "Your winning chances fell from 62% to 31%. Nf3 was better.", for a move played in `before`.
std::string tutorAdvice(const Board& before, const MoveAnalysis& mistake);

#endif // CHESS_FROM_SCRATCH_TUTOR_H
