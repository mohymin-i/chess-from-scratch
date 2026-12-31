#include "game_clock.h"

#include <algorithm>
#include <string>

int recordedThinkMs(int elapsedMs, bool timed, bool clockStarted) { return timed && !clockStarted ? 0 : elapsedMs; }

std::array<int, 2> savedClocks(const TimeControl& control, const PgnTags& tags,
                               const std::vector<std::optional<int>>& moveTimes, Color firstToMove) {
    std::array<int, 2> left = {control.baseMs, control.baseMs};
    Color mover = firstToMove;
    for (std::size_t i = 0; i < moveTimes.size(); ++i) {
        int& clock = left[static_cast<int>(mover)];
        // Saves from before the first move was recorded as free have the time it really took.
        clock += control.incrementMs - recordedThinkMs(moveTimes[i].value_or(0), true, i > 0);
        clock = std::max(clock, 1000); // the times don't add up, so leave something to play with
        mover = opposite(mover);
    }
    std::array<std::optional<int>, 2> saved;
    for (int i = 0; i < 2; ++i) {
        if (const std::string* value = findTag(tags, CLOCK_TAGS[i])) saved[i] = parseClock(*value);
    }
    if (saved[0] && saved[1]) return {*saved[0], *saved[1]};
    return left;
}

int botPauseMs(int level, std::optional<int> clockMs, int incrementMs) {
    const int pause = level <= 3 ? 650 : 300;
    if (!clockMs) return pause;
    constexpr int HURRY = 5000; // with this little left, every moment goes to the moves
    if (*clockMs <= HURRY) return 0;
    return std::min(pause, (*clockMs - HURRY) / 40 + incrementMs / 2);
}
