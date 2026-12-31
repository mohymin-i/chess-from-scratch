// Clock rules that need no window: what a move costs, what the clocks show when a saved game is opened again, and how
// long a bot may pretend to think. The app keeps the time itself.
#ifndef CHESS_FROM_SCRATCH_GAME_CLOCK_H
#define CHESS_FROM_SCRATCH_GAME_CLOCK_H

#include <array>
#include <optional>
#include <string_view>
#include <vector>

#include "pgn.h"
#include "piece.h"

// The time each side had left, in saved games, written like [%clk]. The moves' think times don't always add up to it: a
// move that was taken back still cost its time.
inline constexpr std::string_view CLOCK_TAGS[2] = {"WhiteTimeLeft", "BlackTimeLeft"};

// The think time to record for a move made `elapsedMs` into the turn. In a timed game the clocks only start once the
// first move is made, so that one is free however long it took.
int recordedThinkMs(int elapsedMs, bool timed, bool clockStarted);

// Both clocks of a saved game: from its CLOCK_TAGS, or, if it has none, from what its moves took.
std::array<int, 2> savedClocks(const TimeControl& control, const PgnTags& tags,
                               const std::vector<std::optional<int>>& moveTimes, Color firstToMove);

// How long a bot waits before it plays, counted from when it started thinking. Weak bots answer at once, which feels
// robotic, so they take a moment as a person would. With a clock (`clockMs` left) it's only a small part of their time,
// and nothing at all in the last seconds, so the pause alone never loses them a game.
int botPauseMs(int level, std::optional<int> clockMs, int incrementMs);

#endif // CHESS_FROM_SCRATCH_GAME_CLOCK_H
