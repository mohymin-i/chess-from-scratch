#include "rating.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <utility>

namespace {

// Strengths ("gammas" in the Bradley-Terry model, 10^(rating / 400)) that best explain the games, with the
// anchor's strength at 1.
std::vector<double> fitStrengths(int players, const std::vector<GameRecord>& games, const RatingFitOptions& options) {
    const auto n = static_cast<std::size_t>(players);
    std::vector<std::vector<double>> met(n, std::vector<double>(n, 0.0)); // games between each two players
    std::vector<double> points(n, 0.0);
    for (const GameRecord& g : games) {
        met[g.white][g.black] += 1;
        met[g.black][g.white] += 1;
        points[g.white] += g.whiteScore;
        points[g.black] += 1 - g.whiteScore;
    }
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 1; j < n; ++j) {
            if (met[i][j] == 0) continue;
            met[i][j] += options.priorDraws;
            met[j][i] += options.priorDraws;
            points[i] += options.priorDraws / 2;
            points[j] += options.priorDraws / 2;
        }
    }

    std::vector<bool> active(n, false);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < n; ++j) {
            if (met[i][j] > 0) {
                active[i] = true;
                break;
            }
        }
    }

    // Minorization-maximization: each step provably increases the likelihood, and it converges to the maximum.
    std::vector<double> gamma(n, 1.0);
    std::vector<double> next(n);
    for (int iteration = 0; iteration < 100'000; ++iteration) {
        for (std::size_t i = 0; i < n; ++i) {
            double denominator = 0;
            for (std::size_t j = 0; j < n; ++j) {
                if (met[i][j] > 0) denominator += met[i][j] / (gamma[i] + gamma[j]);
            }
            next[i] = denominator > 0 && points[i] > 0 ? points[i] / denominator : gamma[i];
        }
        const double scale = next[static_cast<std::size_t>(options.anchor)];
        double change = 0;
        for (std::size_t i = 0; i < n; ++i) {
            next[i] = active[i] ? next[i] / scale : 1.0;
            change = std::max(change, std::abs(std::log(next[i] / gamma[i])));
        }
        gamma.swap(next);
        if (change < 1e-12) break;
    }
    return gamma;
}

double toRating(double gamma, double anchorRating) { return anchorRating + 400.0 * std::log10(gamma); }

} // namespace

double rating::expectedScore(double difference) { return 1.0 / (1.0 + std::pow(10.0, -difference / 400.0)); }

double rating::eloDifference(double score) {
    constexpr double LIMIT = 1200;
    if (score <= 0) return -LIMIT;
    if (score >= 1) return LIMIT;
    return std::clamp(-400.0 * std::log10(1.0 / score - 1.0), -LIMIT, LIMIT);
}

RatingFit fitRatings(int players, const std::vector<GameRecord>& games, const RatingFitOptions& options) {
    RatingFit fit;
    if (players <= 0) return fit;
    const auto n = static_cast<std::size_t>(players);
    for (const double gamma : fitStrengths(players, games, options)) {
        fit.ratings.push_back(toRating(gamma, options.anchorRating));
    }
    fit.low = fit.ratings;
    fit.high = fit.ratings;
    if (options.resamples <= 0 || games.empty()) return fit;

    // Resample within each pairing, so every bootstrap round keeps the same schedule of who played whom.
    std::map<std::pair<int, int>, std::vector<GameRecord>> byPairing;
    for (const GameRecord& g : games) byPairing[std::minmax(g.white, g.black)].push_back(g);

    std::mt19937_64 rng(options.seed);
    std::vector<std::vector<double>> samples(n);
    for (std::vector<double>& s : samples) s.reserve(static_cast<std::size_t>(options.resamples));
    std::vector<GameRecord> resampled;
    resampled.reserve(games.size());
    for (int round = 0; round < options.resamples; ++round) {
        resampled.clear();
        for (const auto& [pairing, list] : byPairing) {
            std::uniform_int_distribution<std::size_t> pick(0, list.size() - 1);
            for (std::size_t k = 0; k < list.size(); ++k) resampled.push_back(list[pick(rng)]);
        }
        const std::vector<double> gamma = fitStrengths(players, resampled, options);
        for (std::size_t i = 0; i < n; ++i) samples[i].push_back(toRating(gamma[i], options.anchorRating));
    }
    for (std::size_t i = 0; i < n; ++i) {
        std::vector<double>& s = samples[i];
        std::sort(s.begin(), s.end());
        const auto at = [&s](double q) { return s[static_cast<std::size_t>(q * static_cast<double>(s.size() - 1))]; };
        fit.low[i] = at(0.025);
        fit.high[i] = at(0.975);
    }
    return fit;
}
