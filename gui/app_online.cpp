// Playing against another copy of the app: hosting and joining, keeping the board and the match (online.h) in step, and
// the parts of the interface that are about the other player.
#include <algorithm>
#include <cctype>
#include <cstring>
#include <random>
#include <string>

#include "app.h"
#include "type_scale.h"
#include "widgets.h"

namespace {

constexpr std::chrono::seconds RETRY_EVERY{2};
constexpr std::chrono::minutes RETRY_FOR{5};

std::uint64_t randomNumber() {
    std::random_device device;
    return static_cast<std::uint64_t>(device()) << 32 | device();
}

std::string capitalized(std::string s) {
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

} // namespace

std::function<void()> App::wakeUp() const {
    // Called from the connection's thread: the main loop sleeps while nothing happens, and any event wakes it.
    static const Uint32 type = SDL_RegisterEvents(1);
    return [] {
        SDL_Event event{};
        event.type = type;
        SDL_PushEvent(&event);
    };
}

void App::whileMinimized() {
    // The game goes on: a bot still plays its moves, since its clock runs too. Nothing is drawn, so a move that would
    // be shown gliding is simply there, and a pre-move doesn't wait for it.
    animation_.reset();
    tamerlaneAnimation_.reset();
    pollOnline();
    pollWorkers();
    updateClocks();
    updateTutor();
    startBotIfNeeded();
}

std::string App::onlineName() const {
    if (!online_ || online_->session.peerName().empty()) return "the other player";
    return online_->session.peerName();
}

// ---------- Starting and ending a match ----------

void App::hostOnline(std::string code) {
    if (online_) return;
    std::mt19937_64 random(randomNumber());
    if (code.empty()) code = makeJoinCode(random);
    const AnyGame start = startOf(chosenGame());
    OnlineGameSetup setup;
    setup.variant = start.variant();
    setup.start = start.startText();
    setup.timeControl = chosenClock();
    const int color = newGameColor_ == 2 ? static_cast<int>(random() % 2) : newGameColor_;
    setup.hostColor = color == 1 ? Color::Black : Color::White;
    online_ = std::make_unique<Online>(OnlineSession::hosting(settings_.playerName, code, setup, randomNumber()), wakeUp());
    online_->code = code;
    // Remembered like a game started here.
    settings_.variant = variantKey(setup.variant);
    settings_.color = newGameColor_;
    settings_.timeControl = setup.timeControl ? setup.timeControl->toPgnTag() : "";
    saveSettings();
    online_->link.host(static_cast<std::uint16_t>(settings_.onlinePort));
}

void App::joinOnline(const std::string& text) {
    if (online_) return;
    const std::optional<Invitation> invitation = parseInvitation(text);
    if (!invitation) {
        notify("That isn't an invitation. It looks like 192.168.1.20:29960#K7PXQ2", theme().warning);
        return;
    }
    online_ = std::make_unique<Online>(OnlineSession::joining(settings_.playerName, invitation->code), wakeUp());
    online_->address = invitation->address;
    online_->link.join(invitation->address);
}

void App::endOnline(const std::string& why, ImVec4 color) {
    if (!online_) return;
    while (const std::optional<std::string> line = online_->session.nextLine()) online_->link.send(*line);
    online_->link.close();
    if (online_->started) {
        // The game stays on the board under both names, but nobody plays the other side any more and no clock runs.
        for (int i = 0; i < 2; ++i) {
            s_.names[i] = playerName(static_cast<Color>(i));
            s_.sides[i].remote = false;
        }
        s_.clockStarted = false;
        cancelPendingPlay();
    }
    online_.reset();
    onlinePaused_ = false;
    if (!why.empty()) notify(why, color);
}

void App::leaveOnline(bool resigning) {
    if (!online_) return;
    const bool on = onlineGameOn();
    online_->session.leave(resigning);
    if (on && resigning) showOnlineGame();
    endOnline("", {});
}

bool App::askToLeaveOnline(std::function<void()> then) {
    if (!onlineMatch()) return false; // one that's still waiting for the other player can go on waiting
    if (!onlineGameOn()) {
        leaveOnline();
        return false;
    }
    leaveThen_ = std::move(then);
    openLeave_ = true;
    return true;
}

// ---------- Playing ----------

void App::showOnlineGame() {
    const OnlineSession& s = online_->session;
    cancelPendingPlay();
    reviewWorker_.cancel();
    setGame(*s.game());
    const int me = static_cast<int>(s.myColor());
    for (Side& side : s_.sides) side = {};
    s_.sides[1 - me].remote = true;
    s_.names = {};
    s_.names[me] = settings_.playerName;
    s_.names[1 - me] = s.peerName();
    s_.timeControl = s.timeControl();
    animation_.reset();
    tamerlaneAnimation_.reset();
    s_.viewPly = plies();
    s_.gameOverDismissed = false;
    afterGameChanged();
}

void App::onlineRematch() {
    if (!online_->session.askRematch()) return;
    if (!online_->session.rematchAsked(false)) notify("Asked " + onlineName() + " for a rematch", theme().info);
}

void App::offerDraw() {
    if (!onlineGameOn()) {
        notify("Draws are offered in online games", theme().info);
        return;
    }
    const bool answering = online_->session.drawOffered(false);
    if (online_->session.offerDraw() && !answering) notify("Offered " + onlineName() + " a draw", theme().info);
}

void App::pollOnline() {
    if (!online_) return;
    Online& o = *online_;
    const Clock::time_point now = Clock::now();
    std::optional<std::string> ended; // why the match is over, if it is
    ImVec4 endedColor = theme().warning;

    // A guest whose connection drops tries again for a while: the game goes on where it was.
    const auto lost = [&](const std::string& why) {
        if (o.session.isHost()) return;
        if (!o.started) {
            ended = "Couldn't join: " + (why.empty() ? std::string("the other app closed the connection") : why);
        } else if (!o.retryAt && !o.session.shouldDrop()) {
            if (now > o.retryUntil) o.retryUntil = now + RETRY_FOR;
            o.retryAt = now + RETRY_EVERY;
        }
    };

    while (const std::optional<NetLink::Event> e = o.link.poll()) {
        switch (e->kind) {
            case NetLink::Event::Kind::Listening: {
                const std::string here = localAddress();
                const auto port = static_cast<std::uint16_t>(std::stoi(e->text));
                o.invitation = invitationText({here.empty() ? "127.0.0.1" : here, port}, o.code);
                break;
            }
            case NetLink::Event::Kind::Connected:
                o.session.connected();
                break;
            case NetLink::Event::Kind::Line:
                o.session.receive(e->text);
                break;
            case NetLink::Event::Kind::Disconnected:
                o.session.disconnected();
                lost(e->text);
                break;
            case NetLink::Event::Kind::Failed:
                if (o.session.isHost()) {
                    ended = "Couldn't wait for a friend on port " + std::to_string(settings_.onlinePort) + ": " + e->text;
                } else if (o.started && now > o.retryUntil) {
                    ended = "Couldn't reach " + onlineName() + " again: " + e->text;
                } else {
                    lost(e->text);
                }
                break;
        }
    }
    // For a player who's looking at another window meanwhile: the taskbar or the Dock says there's something to see.
    const auto callBack = [&] {
        if (!(SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS)) SDL_FlashWindow(window_, SDL_FLASH_UNTIL_FOCUSED);
    };
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
    if (!o.session.tick(ms)) {
        if (o.session.isHost()) {
            o.link.dropPeer();
        } else {
            o.link.close();
            o.session.disconnected();
            lost("no answer");
        }
    }
    if (o.retryAt && now >= *o.retryAt) {
        o.retryAt.reset();
        o.link.join(o.address);
    }

    while (const std::optional<OnlineEvent> e = o.session.nextEvent()) {
        using Kind = OnlineEvent::Kind;
        if (e->kind != Kind::PeerLeft && e->kind != Kind::PeerBack) callBack();
        const auto gameEndSound = [&] {
            if (settings_.sound) sound_.play(SoundEffect::GameEnd, settings_.volume);
        };
        switch (e->kind) {
            case Kind::GameStarted: {
                const bool first = !o.started;
                endPractice();
                if (first || o.session.game()->plies() == 0) keepGame(); // not when the same game goes on
                o.started = true;
                o.retryUntil = {};
                onlinePaused_ = false;
                if (first || o.session.game()->plies() == 0) s_.tags = newGameTags("Online game");
                s_.hints = {};
                s_.tutor = {};
                s_.review.reset();
                s_.openFile.clear();
                s_.savedText.clear();
                showOnlineGame();
                s_.flipped = o.session.myColor() == Color::Black;
                for (const Color c : {Color::White, Color::Black}) {
                    s_.remaining[static_cast<int>(c)] = o.session.clock(c).value_or(0);
                }
                s_.clockStarted = plies() > 0;
                s_.turnStart = now;
                if (first || plies() == 0) {
                    notify("Playing " + onlineName() + ". You have the " +
                               (o.session.myColor() == Color::White ? "white" : "black") + " pieces.",
                           theme().success);
                }
                break;
            }
            case Kind::PeerMoved: {
                if (plies() >= o.session.game()->plies()) break; // came with the game already
                const int ply = plies();
                const auto mover = static_cast<std::size_t>(sideToMove());
                if (s_.tamerlane) {
                    for (const tamerlane::Move m : tamerlane::MoveList(s_.tamerlane->legalMoves())) {
                        if (tamerlane::toText(m) != e->text) continue;
                        playTamerlaneMove(m, e->thinkMs, true);
                        break;
                    }
                } else {
                    for (const Move m : MoveList(s_.game.legalMoves())) {
                        if (toUci(m) != e->text) continue;
                        playMove(m, e->thinkMs, true);
                        break;
                    }
                }
                if (plies() > ply && e->clockMs) s_.remaining[mover] = *e->clockMs; // their app keeps their clock
                break;
            }
            case Kind::GameEnded:
                for (const Color c : {Color::White, Color::Black}) {
                    s_.remaining[static_cast<int>(c)] = clockRemaining(c);
                    if (o.session.clock(c) == 0) s_.remaining[static_cast<int>(c)] = 0;
                }
                showOnlineGame();
                gameEndSound();
                break;
            case Kind::TakenBack:
                showOnlineGame();
                s_.turnStart = now;
                break;
            case Kind::DrawOffered:
                notify(onlineName() + " offers a draw", theme().info);
                break;
            case Kind::DrawDeclined:
                notify(onlineName() + " plays on", theme().info);
                break;
            case Kind::TakebackAsked:
                notify(onlineName() + " asks to take a move back", theme().info);
                break;
            case Kind::TakebackDeclined:
                notify(onlineName() + " would rather not take the move back", theme().info);
                break;
            case Kind::RematchAsked:
                notify(onlineName() + " wants a rematch", theme().info);
                break;
            case Kind::RematchAgreed: {
                const AnyGame start = startOf(sameGameAgain());
                OnlineGameSetup setup;
                setup.variant = start.variant();
                setup.start = start.startText();
                setup.timeControl = s_.timeControl;
                setup.hostColor = opposite(o.session.myColor());
                o.session.startGame(setup, randomNumber());
                break;
            }
            case Kind::PeerLeft:
                if (e->text == "left") {
                    ended = onlineName() + " left";
                    endedColor = theme().info;
                    break;
                }
                if (status().isOver()) break;
                s_.remaining[static_cast<int>(sideToMove())] = clockRemaining(sideToMove());
                s_.turnStart = now;
                onlinePaused_ = true;
                notify("Lost the connection to " + onlineName() + ". The game goes on once it's back.", theme().warning);
                break;
            case Kind::PeerBack:
                o.retryUntil = {};
                if (onlinePaused_) s_.turnStart = now;
                onlinePaused_ = false;
                notify(onlineName() + " is back", theme().success);
                break;
            case Kind::Refused:
                ended = "Couldn't join: " + e->text;
                break;
            case Kind::Broken:
                ended = "The online game can't go on: " + e->text;
                endedColor = theme().danger;
                break;
        }
    }
    if (ended) {
        endOnline(capitalized(*ended), endedColor);
        return;
    }
    while (const std::optional<std::string> line = o.session.nextLine()) o.link.send(*line);
    if (o.session.isHost() && o.session.shouldDrop()) o.link.dropPeer();
}

// ---------- Interface ----------

void App::drawOnlineSection() {
    const Theme& t = theme();
    if (online_) {
        const bool host = online_->session.isHost();
        if (online_->started) {
            const bool here = online_->session.peerPresent();
            ImGui::TextUnformatted(("Playing " + onlineName()).c_str());
            if (!here) caption("The connection is lost. Waiting for it to come back.", t);
            if (host && !here && !online_->invitation.empty()) {
                if (ImGui::Button("Copy invitation")) SDL_SetClipboardText(online_->invitation.c_str());
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) tip("They can join again with the same one: " + online_->invitation);
                ImGui::SameLine();
            }
            if (ImGui::Button("Leave") && !askToLeaveOnline({})) leaveOnline();
            return;
        }
        if (!host) {
            caption("Connecting to " + online_->address.host + "...", t);
        } else if (online_->invitation.empty()) {
            caption("Getting ready...", t);
        } else {
            caption("Send this invitation to your friend. The game starts when they join.", t);
            ImGui::PushFont(monoFont_, type::BODY);
            ImGui::PushTextWrapPos(0);
            ImGui::TextUnformatted(online_->invitation.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopFont();
            if (primaryButton("Copy invitation")) {
                SDL_SetClipboardText(online_->invitation.c_str());
                notify("Invitation copied", t.info);
            }
            ImGui::SameLine();
        }
        if (ImGui::Button("Cancel")) endOnline("", {});
        return;
    }

    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##name", "Your name", nameText_, sizeof nameText_);
    focusRing();
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        settings_.playerName = nameText_;
        saveSettings();
    }
    const char* colors[] = {"White", "Black", "Random"};
    chipRow("##onlineColor", colors, 3, newGameColor_, onlineColorGlide_);
    if (ImGui::Button("Invite a friend", ImVec2(-1, px(34)))) hostOnline();
    caption("To the game and clock chosen above, with these pieces for you.", t);
    ImGui::Spacing();
    const float joinW = ImGui::CalcTextSize("Join").x + 2 * ImGui::GetStyle().FramePadding.x;
    ImGui::SetNextItemWidth(-joinW - ImGui::GetStyle().ItemSpacing.x);
    bool join = ImGui::InputTextWithHint("##join", "Paste an invitation", joinText_, sizeof joinText_,
                                         ImGuiInputTextFlags_EnterReturnsTrue);
    focusRing();
    ImGui::SameLine();
    ImGui::BeginDisabled(joinText_[0] == 0);
    join = ImGui::Button("Join") || join;
    ImGui::EndDisabled();
    if (join) joinOnline(joinText_);
    caption("Works between computers on the same network, or over a VPN. The connection isn't encrypted.", t);
}

void App::drawOnlineCard(ImVec2 pos, float width, float height) {
    if (!onlineMatch()) return;
    OnlineSession& s = online_->session;
    std::string question;
    std::function<void(bool)> answer;
    if (s.drawOffered(false)) {
        question = onlineName() + " offers a draw";
        answer = [&s](bool yes) { s.answerDraw(yes); };
    } else if (s.takebackAsked(false)) {
        question = onlineName() + " asks to take a move back";
        answer = [&s](bool yes) { s.answerTakeback(yes); };
    }
    if (!answer) return;
    const Theme& t = theme();
    // Over the other player's strip, which leaves the board free: the question needs no answer before playing on.
    const float h = px(44);
    ImGui::SetNextWindowPos(ImVec2(pos.x, pos.y + (height - h) / 2));
    ImGui::SetNextWindowSize(ImVec2(std::max(width, px(300)), h));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyle().Colors[ImGuiCol_PopupBg]);
    ImGui::PushStyleColor(ImGuiCol_Border, t.accent);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, t.rounding + 2);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(12), px(6)));
    ImGui::Begin("##question", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    const float buttonW = px(84);
    const float buttons = 2 * buttonW + 2 * ImGui::GetStyle().ItemSpacing.x;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(fitText(question, ImGui::GetContentRegionAvail().x - buttons).c_str());
    ImGui::SameLine(ImGui::GetWindowWidth() - buttons - px(4));
    const bool yes = primaryButton("Accept", ImVec2(buttonW, 0));
    ImGui::SameLine();
    const bool no = ImGui::Button("Decline", ImVec2(buttonW, 0));
    ImGui::End();
    if (yes || no) answer(yes);
}
