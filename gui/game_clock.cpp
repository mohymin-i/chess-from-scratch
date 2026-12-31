#include "game_clock.h"

#include <algorithm>
#include <iterator>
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

namespace {
// In the order of ClockChoice::LABELS, without the first and the last.
constexpr TimeControl PRESETS[] = {{60'000, 0},      {180'000, 2'000},  {300'000, 3'000},
                                   {600'000, 5'000}, {900'000, 10'000}, {1'800'000, 0}};
static_assert(std::size(PRESETS) + 2 == ClockChoice::LABELS.size());
} // namespace

ClockChoice::ClockChoice(std::string_view chosen, std::string_view custom) {
    if (const auto own = TimeControl::fromPgnTag(custom)) setCustom(own->baseMs / 60'000, own->incrementMs / 1000);
    const std::optional<TimeControl> last = TimeControl::fromPgnTag(chosen);
    if (!last) return;
    const auto preset = std::find(std::begin(PRESETS), std::end(PRESETS), *last);
    if (preset != std::end(PRESETS)) {
        index_ = static_cast<int>(preset - std::begin(PRESETS)) + 1;
    } else {
        index_ = CUSTOM;
        setCustom(last->baseMs / 60'000, last->incrementMs / 1000);
    }
}

void ClockChoice::setCustom(int minutes, int increment) {
    minutes_ = std::clamp(minutes, 1, MAX_MINUTES);
    increment_ = std::clamp(increment, 0, MAX_INCREMENT);
}

std::optional<TimeControl> ClockChoice::timeControl() const {
    if (index_ <= 0 || index_ > CUSTOM) return std::nullopt;
    return isCustom() ? custom() : PRESETS[index_ - 1];
}
