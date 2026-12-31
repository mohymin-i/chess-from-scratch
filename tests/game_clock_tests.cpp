#include <optional>
#include <string>
#include <vector>

#include "game_clock.h"
#include "test_framework.h"
#include "wording.h"

namespace {
constexpr int MINUTE = 60'000;
using Times = std::vector<std::optional<int>>;
} // namespace

TEST(game_clock_first_move_of_a_timed_game_is_free) {
    CHECK_EQ(recordedThinkMs(9000, true, false), 0);
    CHECK_EQ(recordedThinkMs(9000, true, true), 9000);
    CHECK_EQ(recordedThinkMs(9000, false, false), 9000); // without a clock it's only a record
}

TEST(game_clock_saved_clocks_come_back) {
    const TimeControl control{5 * MINUTE, 3000};
    // Taking a move back costs time that no move left in the game accounts for, so the tags win.
    const PgnTags tags = {{"WhiteTimeLeft", formatClock(201'500)}, {"BlackTimeLeft", formatClock(42)}};
    const auto left = savedClocks(control, tags, Times{0, 4000}, Color::White);
    CHECK_EQ(left[0], 201'500);
    CHECK_EQ(left[1], 42);
}

TEST(game_clock_without_tags_the_moves_say) {
    const TimeControl control{5 * MINUTE, 3000};
    const auto left = savedClocks(control, {}, Times{0, 4000, 10'000, std::nullopt}, Color::White);
    CHECK_EQ(left[0], 5 * MINUTE + 3000 + 3000 - 10'000);
    CHECK_EQ(left[1], 5 * MINUTE + 3000 - 4000 + 3000);
    // A game set up with black to move.
    const auto black = savedClocks(control, {}, Times{0, 4000}, Color::Black);
    CHECK_EQ(black[0], 5 * MINUTE + 3000 - 4000);
    CHECK_EQ(black[1], 5 * MINUTE + 3000);
    // One readable tag isn't enough.
    const PgnTags broken = {{"WhiteTimeLeft", "0:01:00"}, {"BlackTimeLeft", "soon"}};
    CHECK(savedClocks(control, broken, Times{0, 4000}, Color::White) ==
          savedClocks(control, {}, Times{0, 4000}, Color::White));
}

// The app was left open for ten minutes before the first move of a five-minute game, then closed and opened again.
TEST(game_clock_a_long_wait_before_the_first_move_costs_nothing) {
    const auto left = savedClocks({5 * MINUTE, 0}, {}, Times{10 * MINUTE, 2000}, Color::White);
    CHECK_EQ(left[0], 5 * MINUTE);
    CHECK_EQ(left[1], 5 * MINUTE - 2000);
}

TEST(game_clock_exported_clocks_match_the_real_ones) {
    const TimeControl control{MINUTE, 1000};
    Game game;
    CHECK(game.playUci("e2e4", recordedThinkMs(45'000, true, false)));
    CHECK(game.playUci("e7e5", recordedThinkMs(2000, true, true)));
    PgnWriteOptions options;
    options.timeControl = control;
    const std::vector<PgnGame> games = parsePgn(toPgn(game, options));
    CHECK_EQ(games.size(), std::size_t(1));
    const auto left = savedClocks(control, {}, game.moveTimes(), Color::White);
    CHECK_EQ(*games[0].clocks[0], left[0]);
    CHECK_EQ(*games[0].clocks[1], left[1]);
    CHECK_EQ(left[0], MINUTE + 1000);
}

TEST(game_clock_bots_never_pause_themselves_out_of_time) {
    CHECK_EQ(botPauseMs(1, std::nullopt, 0), 650);
    CHECK_EQ(botPauseMs(6, std::nullopt, 0), 300);
    CHECK_EQ(botPauseMs(1, 5 * MINUTE, 0), 650);
    CHECK_EQ(botPauseMs(1, 0, 0), 0);
    CHECK_EQ(botPauseMs(1, 200, 10'000), 0); // an increment only comes after the move
    for (int level = 1; level <= 6; ++level) {
        for (const int increment : {0, 1000}) {
            // The shortest clock on offer, a long game, and a frame's delay on every move.
            int clock = MINUTE;
            for (int move = 0; move < 200; ++move) {
                clock -= botPauseMs(level, clock, increment) + 17;
                CHECK(clock > 0);
                clock += increment;
            }
        }
    }
}

TEST(clock_choice_presets_are_what_they_say) {
    ClockChoice choice;
    CHECK(!choice.timeControl());
    for (int i = 1; i < ClockChoice::CUSTOM; ++i) {
        choice.choose(i);
        const std::optional<TimeControl> clock = choice.timeControl();
        CHECK(clock.has_value() && !choice.isCustom());
        const std::string label = ClockChoice::LABELS[static_cast<std::size_t>(i)];
        CHECK_EQ(clockName(clock->baseMs, clock->incrementMs), label);
    }
}

TEST(clock_choice_is_remembered) {
    // Every choice comes back from the way the settings write it, 30+0 included, whose tag is only "1800".
    for (int i = 0; i <= ClockChoice::CUSTOM; ++i) {
        ClockChoice before("", "2700+45");
        before.choose(i);
        const std::optional<TimeControl> clock = before.timeControl();
        const ClockChoice after(clock ? clock->toPgnTag() : "", before.custom().toPgnTag());
        CHECK_EQ(after.index(), i);
        CHECK(after.timeControl() == clock);
        CHECK_EQ(after.minutes(), 45); // the player's own is kept, whichever is chosen
        CHECK_EQ(after.increment(), 45);
    }
}

TEST(clock_choice_custom_clocks_stay_in_range) {
    ClockChoice choice("420+3", "1200+10"); // none of the presets
    CHECK(choice.isCustom() && choice.minutes() == 7 && choice.increment() == 3);
    choice.setCustom(0, -5);
    CHECK(choice.timeControl() == (TimeControl{MINUTE, 0}));
    choice.setCustom(100'000, 100'000);
    CHECK_EQ(choice.minutes(), ClockChoice::MAX_MINUTES);
    CHECK_EQ(choice.increment(), ClockChoice::MAX_INCREMENT);
    CHECK(TimeControl::fromPgnTag(choice.custom().toPgnTag()) == choice.custom());
    for (const char* bad : {"", "nonsense", "-", "0+5", "99999999"}) {
        const ClockChoice none(bad, bad);
        CHECK(!none.timeControl() && none.minutes() >= 1);
    }
}
