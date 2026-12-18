// Hints during a game (roadmap #51 and #61): a few per player per game. Each comes in two steps, so it helps without
// giving everything away: first which piece to move, then, if asked again, where to. Only the counting lives here,
// free of graphics and engine code, so the unit tests cover it; the app finds the move and draws it.
#ifndef CHESS_FROM_SCRATCH_HINTS_H
#define CHESS_FROM_SCRATCH_HINTS_H

#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include "move.h"

// One player's hints in one game. Positions are told apart by a key the app makes from the position and how far into the
// game it is, so one that comes up again by repetition is new: its old hint could lead into a draw.
class Hints {
public:
    static constexpr int PER_GAME = 3;

    enum class Step : std::uint8_t { None, Piece, Move };

    int used() const { return used_; }
    int left() const { return PER_GAME - used_; }
    // Whether asking in this position can show anything: there's a hint left, or this position's is already paid for.
    bool canAsk(std::uint64_t position) const { return left() > 0 || find(position) != nullptr; }

    // The player asked. If the position's move is already known, shows a step more of it, at no cost, and returns
    // true. Otherwise returns false: find the move, then give() it.
    bool ask(std::uint64_t position);
    // A new hint: spends one and shows its first step. Does nothing if there are none left.
    void give(std::uint64_t position, Move move);
    // Takes the hint off the board, say because the position changed. Asking again there starts from the piece.
    void hide() { step_ = Step::None; }

    // What to show in this position now, and the move it's about (the null move for Step::None).
    Step step(std::uint64_t position) const { return position == shownFor_ ? step_ : Step::None; }
    Move move(std::uint64_t position) const;
    // Whether `move` was this position's hint, shown now or not. The tutor doesn't question a hint that was followed.
    bool gave(std::uint64_t position, Move move) const;

    // The count in a saved game's tags and back. Anything unreadable counts as none used, and more than a game
    // allows as all of them. Only the count is saved, not which positions had a hint.
    void restore(std::string_view used);

private:
    const Move* find(std::uint64_t position) const;

    int used_ = 0;
    std::vector<std::pair<std::uint64_t, Move>> given_; // a taken-back position's hint stays paid for
    std::uint64_t shownFor_ = 0;
    Step step_ = Step::None;
};

#endif // CHESS_FROM_SCRATCH_HINTS_H
