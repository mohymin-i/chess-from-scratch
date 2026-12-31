#include "practice.h"

#include <utility>

std::vector<PracticePosition> practicePositions(const Game& game, const GameAnalysis& review,
                                                std::optional<Color> player) {
    std::vector<PracticePosition> out;
    Game soFar(game.startingBoard());
    for (std::size_t i = 0; i < review.moves.size() && i < game.moves().size(); ++i) {
        const MoveAnalysis& m = review.moves[i];
        soFar.playOn(); // the game did, even if there was a draw to claim
        if (isClearMistake(m) && (!player || soFar.board().sideToMove() == *player)) {
            out.push_back({soFar, m.played, m.best, m.quality});
        }
        soFar.play(game.moves()[i]);
    }
    return out;
}

Practice::Practice(std::vector<PracticePosition> positions) : positions_(std::move(positions)) {
    if (positions_.empty()) step_ = Step::Done;
}

bool Practice::attempt(Move move, const Game& after) {
    if (step_ != Step::Trying) return false;
    tried_ = move;
    verdict_.reset();
    if (move == position().best || after.status().reason == GameEndReason::Checkmate) {
        solved();
        return false;
    }
    if (move == position().played) {
        step_ = Step::Missed;
        firstTry_ = false;
        return false;
    }
    step_ = Step::Judging;
    return true;
}

void Practice::judge(const MoveAnalysis& verdict) {
    if (step_ != Step::Judging) return;
    verdict_ = verdict;
    if (verdict.quality <= MoveQuality::Good) {
        solved();
    } else {
        step_ = Step::Missed;
        firstTry_ = false;
    }
}

void Practice::solved() {
    step_ = Step::Solved;
    if (firstTry_) ++solvedAtOnce_;
}

void Practice::again() {
    if (step_ == Step::Missed) step_ = Step::Trying;
}

void Practice::show() {
    if (step_ == Step::Done || step_ == Step::Solved) return;
    step_ = Step::Shown;
    firstTry_ = false;
}

void Practice::next() {
    if (step_ == Step::Done) return;
    if (index_ + 1 == size()) {
        step_ = Step::Done;
        return;
    }
    ++index_;
    step_ = Step::Trying;
    tried_ = Move();
    verdict_.reset();
    firstTry_ = true;
}
