#include <cmath>

#include "rating.h"
#include "test_framework.h"

namespace {
bool near(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }

// `games` games between two players that end exactly as the Elo model predicts on average.
void addGames(std::vector<GameRecord>& out, int a, int b, double difference, int games) {
    const double score = rating::expectedScore(difference);
    for (int i = 0; i < games; ++i) out.push_back(i % 2 ? GameRecord{a, b, score} : GameRecord{b, a, 1 - score});
}
} // namespace

TEST(rating_expected_score) {
    CHECK(near(rating::expectedScore(0), 0.5, 1e-12));
    CHECK(near(rating::expectedScore(400), 10.0 / 11.0, 1e-12));
    CHECK(near(rating::expectedScore(-200) + rating::expectedScore(200), 1.0, 1e-12));
    for (const double d : {-700.0, -191.0, 0.0, 35.0, 400.0}) {
        CHECK(near(rating::eloDifference(rating::expectedScore(d)), d, 1e-9));
    }
    CHECK(near(rating::eloDifference(0.75), 190.85, 0.01));
    CHECK_EQ(rating::eloDifference(1.0), 1200.0);
    CHECK_EQ(rating::eloDifference(0.0), -1200.0);
}

TEST(rating_fit_recovers_known_ratings) {
    // Four players 0, 150, 400 and 700 points apart from the first, who only met their neighbors and the player two
    // places away, like the bot ladder.
    const double truth[] = {1000, 1150, 1400, 1700};
    std::vector<GameRecord> games;
    for (int a = 0; a < 4; ++a) {
        for (int b = a + 1; b < 4 && b <= a + 2; ++b) addGames(games, b, a, truth[b] - truth[a], 40);
    }
    RatingFitOptions options;
    options.anchor = 0;
    options.anchorRating = 1000;
    options.priorDraws = 0;
    options.resamples = 0;
    const RatingFit fit = fitRatings(4, games, options);
    for (int i = 0; i < 4; ++i) CHECK(near(fit.ratings[i], truth[i], 0.01));

    // Another anchor shifts everyone by the same amount.
    options.anchor = 2;
    options.anchorRating = 2000;
    const RatingFit shifted = fitRatings(4, games, options);
    CHECK_EQ(shifted.ratings[2], 2000.0);
    for (int i = 0; i < 4; ++i) CHECK(near(shifted.ratings[i] - fit.ratings[i], 600, 0.01));
}

TEST(rating_fit_handles_a_clean_sweep) {
    // Player 1 won every game. Without the virtual draws its rating would be infinite.
    std::vector<GameRecord> games;
    for (int i = 0; i < 20; ++i) games.push_back(i % 2 ? GameRecord{1, 0, 1.0} : GameRecord{0, 1, 0.0});
    RatingFitOptions options;
    options.resamples = 200;
    const RatingFit fit = fitRatings(2, games, options);
    CHECK(std::isfinite(fit.ratings[1]));
    CHECK(fit.ratings[1] > 400);
    CHECK_EQ(fit.ratings[0], 0.0);
    CHECK(fit.low[1] <= fit.ratings[1] && fit.ratings[1] <= fit.high[1]);
}

TEST(rating_intervals_shrink_with_more_games) {
    const auto width = [](int gamesPerSide) {
        std::vector<GameRecord> games;
        games.reserve(5 * static_cast<std::size_t>(gamesPerSide));
        // 60% for player 1: wins, draws and losses mixed the way real games are.
        for (int i = 0; i < gamesPerSide; ++i) {
            games.push_back({1, 0, 1.0});
            games.push_back({0, 1, 0.5});
            games.push_back({1, 0, 0.0});
            games.push_back({0, 1, 0.0});
            games.push_back({1, 0, 0.5});
        }
        const RatingFit fit = fitRatings(2, games);
        CHECK(fit.low[1] <= fit.ratings[1] && fit.ratings[1] <= fit.high[1]);
        CHECK(fit.low[0] == 0 && fit.high[0] == 0); // the anchor doesn't move
        return fit.high[1] - fit.low[1];
    };
    const double few = width(8);
    const double many = width(80);
    CHECK(many < few * 0.6);
    CHECK(many > 0);
}

TEST(rating_edge_cases_and_disconnected_players) {
    CHECK_EQ(rating::eloDifference(0.5), 0.0);
    CHECK(near(rating::eloDifference(0.8) + rating::eloDifference(0.2), 0.0, 1e-9));

    // Zero players returns empty vectors.
    const RatingFit zero = fitRatings(0, {});
    CHECK(zero.ratings.empty());
    CHECK(zero.low.empty());
    CHECK(zero.high.empty());

    // No games leaves every player at anchorRating with zero-width intervals.
    RatingFitOptions opts;
    opts.anchor = 1;
    opts.anchorRating = 1500;
    const RatingFit empty = fitRatings(3, {}, opts);
    CHECK_EQ(static_cast<int>(empty.ratings.size()), 3);
    for (int i = 0; i < 3; ++i) {
        CHECK_EQ(empty.ratings[i], 1500.0);
        CHECK_EQ(empty.low[i], 1500.0);
        CHECK_EQ(empty.high[i], 1500.0);
    }

    // Player 2 never played anyone, so they keep anchorRating while player 1 moves away from player 0.
    std::vector<GameRecord> games = {{1, 0, 1.0}, {0, 1, 0.0}, {1, 0, 1.0}, {0, 1, 0.5}};
    opts.anchor = 0;
    opts.anchorRating = 1200;
    opts.resamples = 50;
    const RatingFit partial = fitRatings(3, games, opts);
    CHECK_EQ(partial.ratings[0], 1200.0);
    CHECK(partial.ratings[1] > 1200.0);
    CHECK_EQ(partial.ratings[2], 1200.0);
    CHECK_EQ(partial.low[0], 1200.0);
    CHECK_EQ(partial.high[0], 1200.0);
}
