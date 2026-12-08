// Elo ratings from game results.
//
// In the Elo model, a player rated D points above an opponent is expected to score 1 / (1 + 10^(-D / 400)) against
// them, counting a draw as half a point. Given the results of many games between several players, fitRatings finds
// the ratings that make those results most likely (the Bradley-Terry model, solved with Hunter's
// minorization-maximization algorithm) and how far they could be off (by refitting resampled games, a bootstrap).
//
// Ratings only measure differences: adding the same number to everyone explains the games equally well. So one
// player, the anchor, is pinned to a chosen rating and everyone else is placed relative to it.
#ifndef CHESS_FROM_SCRATCH_RATING_H
#define CHESS_FROM_SCRATCH_RATING_H

#include <cstdint>
#include <vector>

namespace rating {
// Expected score (0 to 1) against an opponent rated `difference` points lower.
double expectedScore(double difference);
// The rating difference that predicts `score` (0 to 1): 0.5 is 0, 0.75 is about +191. Clamped to +/-1200 at the ends.
double eloDifference(double score);
} // namespace rating

// One game between two players, given as indexes into the list of players.
struct GameRecord {
    int white;
    int black;
    double whiteScore; // 1 win, 0.5 draw, 0 loss
};

struct RatingFit {
    std::vector<double> ratings; // one per player
    std::vector<double> low;     // 95% interval from the bootstrap, relative to the anchor (whose interval is 0)
    std::vector<double> high;
};

struct RatingFitOptions {
    int anchor = 0;            // the player whose rating is fixed
    double anchorRating = 0;
    // Virtual draws added between every two players who met, so a player who won or lost every game still gets a
    // finite rating. One draw barely moves players with dozens of games.
    double priorDraws = 1.0;
    int resamples = 1000; // bootstrap rounds; 0 skips the intervals
    std::uint64_t seed = 1;
};

// Players who never played anyone keep the anchor's rating.
RatingFit fitRatings(int players, const std::vector<GameRecord>& games, const RatingFitOptions& options = {});

#endif // CHESS_FROM_SCRATCH_RATING_H
