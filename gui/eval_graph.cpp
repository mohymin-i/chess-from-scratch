#include "eval_graph.h"

#include <algorithm>
#include <cmath>

std::vector<float> whiteChances(const Game& game, const GameAnalysis& review) {
    std::vector<float> chances;
    if (review.moves.empty()) return chances;
    const std::size_t reviewed = std::min(review.moves.size(), game.moves().size());
    chances.reserve(reviewed + 1);
    Color mover = game.startingBoard().sideToMove();
    // The review has them from the mover's point of view.
    const auto add = [&](double movers) {
        chances.push_back(static_cast<float>(mover == Color::White ? movers : 100 - movers));
    };
    add(review.moves.front().winChanceBefore);
    for (std::size_t i = 0; i < reviewed; ++i) {
        add(review.moves[i].winChanceAfter);
        mover = opposite(mover);
    }
    const GameStatus status = game.status();
    if (reviewed == game.moves().size() && status.reason == GameEndReason::Checkmate) {
        chances.back() = status.result == GameResult::WhiteWins ? 100.0f : 0.0f;
    }
    return chances;
}

std::string chancesText(float whiteChance) {
    const int white = static_cast<int>(std::lround(std::clamp(whiteChance, 0.0f, 100.0f)));
    return "White " + std::to_string(white) + "%, Black " + std::to_string(100 - white) + "%";
}

float EvalGraph::plyX(int ply) const {
    return plies > 0 ? x + width * static_cast<float>(ply) / static_cast<float>(plies) : x;
}

float EvalGraph::chanceY(float whiteChance) const {
    return y + height * (1 - std::clamp(whiteChance, 0.0f, 100.0f) / 100);
}

int EvalGraph::plyAt(float px) const {
    if (width <= 0) return 0;
    const float share = std::clamp((px - x) / width, 0.0f, 1.0f);
    return static_cast<int>(std::lround(share * static_cast<float>(plies)));
}

int EvalGraph::pick(float px, float py, std::span<const float> chances, std::span<const int> marked,
                    float radius) const {
    int best = plyAt(px);
    float closest = radius * radius;
    for (const int ply : marked) {
        if (ply < 0 || ply >= static_cast<int>(chances.size())) continue;
        const float dx = plyX(ply) - px;
        const float dy = chanceY(chances[static_cast<std::size_t>(ply)]) - py;
        if (dx * dx + dy * dy > closest) continue;
        closest = dx * dx + dy * dy;
        best = ply;
    }
    return best;
}
