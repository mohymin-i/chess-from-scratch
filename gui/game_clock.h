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

// The clock for a new game: none, one of six presets, or the player's own.
class ClockChoice {
public:
    static constexpr std::array<const char*, 8> LABELS = {"No clock", "1+0",   "3+2",  "5+3",
                                                          "10+5",     "15+10", "30+0", "Custom"};
    static constexpr int CUSTOM = static_cast<int>(LABELS.size()) - 1;
    static constexpr int MAX_MINUTES = 180;
    static constexpr int MAX_INCREMENT = 180; // seconds added after each move

    // From the settings: what was chosen last, and the player's own clock, both written like a PGN's TimeControl tag.
    ClockChoice() = default;
    ClockChoice(std::string_view chosen, std::string_view custom);

    int index() const { return index_; }
    void choose(int index) { index_ = index; }
    bool isCustom() const { return index_ == CUSTOM; }

    int minutes() const { return minutes_; }
    int increment() const { return increment_; }
    void setCustom(int minutes, int increment); // kept between 1 or 0 and the most there can be
    TimeControl custom() const { return {minutes_ * 60'000, increment_ * 1000}; }

    std::optional<TimeControl> timeControl() const; // nullopt for no clock

private:
    int index_ = 0;
    int minutes_ = 20;
    int increment_ = 10;
};

#endif // CHESS_FROM_SCRATCH_GAME_CLOCK_H
