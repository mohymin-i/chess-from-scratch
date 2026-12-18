#include "tutor.h"

#include <algorithm>
#include <charconv>
#include <cmath>

#include "san.h"

bool Tutor::wantsToCheck(const Game& game, bool whiteIsHuman, bool blackIsHuman) {
    if (game.moves().empty() || whiteIsHuman == blackIsHuman) return false;
    const GameStatus status = game.status();
    if (status.isOver() && (!isRuleEnding(status.reason) || status.reason == GameEndReason::Checkmate)) return false;
    const Color mover = opposite(game.board().sideToMove());
    return mover == Color::White ? whiteIsHuman : blackIsHuman;
}

void Tutor::beginCheck(const Game& game, std::uint64_t position) {
    step_ = Step::Checking;
    player_ = opposite(game.board().sideToMove());
    checked_ = position;
}

bool Tutor::judge(const MoveAnalysis& verdict) {
    if (!checking() || !isClearMistake(verdict)) {
        finish();
        return false;
    }
    step_ = Step::Offering;
    mistake_ = verdict;
    position_ = checked_;
    ++tips_[static_cast<int>(player_)];
    return true;
}

void Tutor::restore(Color player, std::string_view tips) {
    int n = 0;
    const auto [end, ec] = std::from_chars(tips.data(), tips.data() + tips.size(), n);
    const bool readable = ec == std::errc() && end == tips.data() + tips.size() && n > 0;
    tips_[static_cast<int>(player)] = readable ? n : 0;
}

std::string helpText(int hints, int tips) {
    const auto count = [](int n, const char* what) { return std::to_string(n) + " " + what + (n == 1 ? "" : "s"); };
    if (tips <= 0) return hints > 0 ? count(hints, "hint") : "";
    return (hints > 0 ? count(hints, "hint") + " and " : "") + count(tips, "tutor tip");
}

float tutorCardY(const BoardGeometry& g, float height, float margin, const MoveAnalysis& mistake) {
    const auto hidden = [&](float y) {
        float total = 0;
        for (const Move m : {mistake.played, mistake.best}) {
            const float top = std::min(g.squareY(m.from()), g.squareY(m.to()));
            const float bottom = std::max(g.squareY(m.from()), g.squareY(m.to())) + g.squareSize();
            total += std::max(0.0f, std::min(y + height, bottom) - std::max(y, top));
        }
        return total;
    };
    const float places[] = {g.y + g.size - height - margin, g.y + margin, g.y + (g.size - height) / 2};
    return *std::min_element(std::begin(places), std::end(places),
                             [&](float a, float b) { return hidden(a) < hidden(b); });
}

std::string tutorAdvice(const Board& before, const MoveAnalysis& mistake) {
    const auto percent = [](double chance) { return std::to_string(std::lround(chance)) + "%"; };
    return "Your winning chances fell from " + percent(mistake.winChanceBefore) + " to " +
           percent(mistake.winChanceAfter) + ". " + toSan(before, mistake.best) + " was better.";
}
