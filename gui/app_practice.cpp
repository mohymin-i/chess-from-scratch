// Practicing the mistakes a review found (practice.h): the game on the board is set aside, the positions take its place
// one at a time, and it comes back exactly as it was.
#include <cmath>

#include "app.h"
#include "san.h"
#include "type_scale.h"
#include "widgets.h"

std::optional<Color> App::practicePlayer() const {
    if (s_.sides[0].human() == s_.sides[1].human()) return std::nullopt;
    return s_.sides[0].human() ? Color::White : Color::Black;
}

bool App::hasMistakesToPractice() const {
    if (!s_.review) return false;
    const std::optional<Color> player = practicePlayer();
    for (std::size_t i = 0; i < s_.review->moves.size(); ++i) {
        if (isClearMistake(s_.review->moves[i]) && (!player || s_.positions[i].sideToMove() == *player)) return true;
    }
    return false;
}

void App::startPractice() {
    if (practice_) return;
    if (!s_.review) {
        notify("Review the game first, to find the mistakes", theme().info);
        return;
    }
    std::vector<PracticePosition> positions = practicePositions(s_.game, *s_.review, practicePlayer());
    if (positions.empty()) {
        notify("There are no mistakes to practice", theme().success);
        return;
    }
    setAside("Practice");
    practice_.emplace(std::move(positions));
    showPracticePosition();
    view_ = View::Review;
    settings_.showSideBar = true;
}

void App::setAside(const std::string& event) {
    cancelPendingPlay();
    reviewWorker_.cancel();
    analysisWorker_.cancel();
    analysisKey_ = 0;
    const std::array<std::string, 2> names = {playerName(Color::White), playerName(Color::Black)};
    aside_ = Aside{std::move(s_), Clock::now()};
    s_ = Session();
    s_.names = names;
    s_.tags = newGameTags(event);
}

void App::backToGame() {
    if (!aside_) return;
    cancelPendingPlay();
    const Clock::time_point since = aside_->since;
    s_ = std::move(aside_->game);
    aside_.reset();
    practice_.reset();
    setup_.reset();
    s_.turnStart += Clock::now() - since; // the game's clock stood still
    animation_.reset();
    afterGameChanged();
}

bool App::busyElsewhere() {
    if (aside_) notify("Go back to the game first", theme().info);
    return aside_.has_value();
}

void App::showPracticePosition() {
    s_.game = practice_->position().game;
    s_.flipped = s_.game.board().sideToMove() == Color::Black;
    animation_.reset();
    s_.viewPly = plies();
    afterGameChanged();
    s_.viewPly = plies();
}

void App::practiceMoved(Move move) {
    if (practice_->attempt(move, s_.game)) tutorWorker_.start(s_.game);
}

void App::practiceAgain() {
    if (practice_->step() != Practice::Step::Missed) return;
    practice_->again();
    showPracticePosition();
}

void App::practiceShow() {
    tutorWorker_.cancel();
    practice_->show();
    if (practice_->step() != Practice::Step::Shown) return;
    showPracticePosition();
    playMove(practice_->position().best, std::nullopt, true);
}

void App::practiceNext() {
    tutorWorker_.cancel();
    practice_->next();
    if (practice_->step() != Practice::Step::Done) showPracticePosition();
}

void App::practiceEnter() {
    switch (practice_->step()) {
        case Practice::Step::Missed: practiceAgain(); break;
        case Practice::Step::Solved:
        case Practice::Step::Shown: practiceNext(); break;
        case Practice::Step::Done: backToGame(); break;
        case Practice::Step::Trying:
        case Practice::Step::Judging: break;
    }
}

void App::drawPracticeView() {
    const Theme& t = theme();
    using Step = Practice::Step;
    const Practice& queue = *practice_;
    const PracticePosition& position = queue.position();
    const Board& before = position.game.board();
    const Color player = before.sideToMove();
    const std::string name = playerName(player);
    const auto text = [](const std::string& line) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(line.c_str());
        ImGui::PopTextWrapPos();
    };
    const auto heading = [&](const std::string& line, const ImVec4& color) {
        ImGui::PushFont(nullptr, type::HEADING);
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(color, "%s", line.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
    };
    const ImVec2 wide(-1, px(38));

    if (queue.step() == Step::Done) {
        heading("That's all of them", t.success);
        text("You found " + std::to_string(queue.solvedAtOnce()) + " of " + std::to_string(queue.size()) +
             " with your first move.");
        ImGui::Spacing();
        if (primaryButton("Back to the game", wide)) backToGame();
        return;
    }

    caption("Position " + std::to_string(queue.index() + 1) + " of " + std::to_string(queue.size()), t);
    const std::string side = player == Color::White ? "White" : "Black";
    const std::string mistake = toSan(before, position.played);
    enum class Pressed { None, Again, Show, Next } pressed = Pressed::None;
    const auto button = [&](const char* label, Pressed what, bool primary) {
        if (primary ? primaryButton(label, wide) : ImGui::Button(label, wide)) pressed = what;
    };
    const bool last = queue.index() + 1 == queue.size();
    switch (queue.step()) {
        case Step::Trying:
        case Step::Judging: {
            heading(side + " to move", t.text);
            const std::string kind = position.quality == MoveQuality::Blunder ? "a blunder" : "a mistake";
            text(name + " played " + mistake + ", " + kind + ". Find a better move on the board.");
            ImGui::Spacing();
            ImGui::BeginDisabled(queue.step() == Step::Judging);
            button(queue.step() == Step::Judging ? "Looking at your move..." : "Show the answer", Pressed::Show, false);
            ImGui::EndDisabled();
            break;
        }
        case Step::Solved: {
            heading(toSan(before, queue.tried()) + (queue.tried() == position.best ? " is best" : " is a good move"),
                    t.success);
            if (queue.tried() != position.best) text("The engine's choice was " + toSan(before, position.best) + ".");
            ImGui::Spacing();
            button(last ? "Finish" : "Next position", Pressed::Next, true);
            break;
        }
        case Step::Missed: {
            const std::string move = toSan(before, queue.tried());
            if (queue.verdict()) {
                heading(move + " isn't good enough", t.warning);
                const auto percent = [](double chance) { return std::to_string(std::lround(chance)) + "%"; };
                text("The winning chances fall from " + percent(queue.verdict()->winChanceBefore) + " to " +
                     percent(queue.verdict()->winChanceAfter) + ".");
            } else {
                heading(move + " is what happened in the game", t.warning);
            }
            ImGui::Spacing();
            button("Try again", Pressed::Again, true);
            button("Show the answer", Pressed::Show, false);
            break;
        }
        case Step::Shown:
            heading(toSan(before, position.best) + " was the move", t.text);
            ImGui::Spacing();
            button(last ? "Finish" : "Next position", Pressed::Next, true);
            break;
        case Step::Done: break;
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    const bool leave = ImGui::Button("Back to the game", wide);
    // Last, because they change what's drawn above.
    if (leave) backToGame();
    else if (pressed == Pressed::Again) practiceAgain();
    else if (pressed == Pressed::Show) practiceShow();
    else if (pressed == Pressed::Next) practiceNext();
}
