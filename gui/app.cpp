// The app's state and actions: games, clocks, bots, files, autosave and analysis. The workbench is drawn in
// app_ui.cpp and the board in app_board.cpp.
#include "app.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <random>

#include "chess960.h"
#include "movegen.h"
#include "paths.h"
#include "san.h"
#include "savegame.h"

namespace {

// The clocks offered for new games, as PGN TimeControl tags; "" is no clock.
constexpr const char* TIME_CONTROLS[] = {"", "60+0", "180+2", "300+3", "600+5", "900+10", "1800+0"};
constexpr int NUM_TIME_CONTROLS = static_cast<int>(std::size(TIME_CONTROLS));

// How many hints and tutor tips each player had, in saved games. Not standard PGN tags, which other programs skip or
// show as they are.
constexpr const char* HINT_TAGS[] = {"WhiteHints", "BlackHints"};
constexpr const char* TUTOR_TAGS[] = {"WhiteTutorTips", "BlackTutorTips"};

// In the autosave only: the file the game came from or was saved to, and whether that has all of it.
constexpr const char* AUTOSAVE_FILE_TAG = "AutosaveFile";
constexpr const char* AUTOSAVE_SAVED_TAG = "AutosaveSaved";

std::string todayPgnDate() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y.%m.%d", &local);
    return buf;
}

std::string fileTimestamp() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d %H.%M", &local);
    return buf;
}

// Characters that are trouble in a file name on some system become spaces.
std::string safeFileName(std::string s) {
    for (char& c : s) {
        if (std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos || static_cast<unsigned char>(c) < 32) {
            c = ' ';
        }
    }
    return s;
}

std::string trimmed(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return std::string(s);
}

} // namespace

App::App(SDL_Window* window, AppSettings settings, float displayScale)
    : window_(window), settings_(std::move(settings)), displayScale_(displayScale) {
    scale_ = displayScale_ * settings_.uiScale;
    SDL_GetWindowSize(window_, &openedSize_.width, &openedSize_.height);
    newGameOpponent_ = 0;
    for (int i = 0; i < static_cast<int>(builtInBots().size()); ++i) {
        if (builtInBots()[i].name == settings_.opponent) newGameOpponent_ = i + 1;
    }
    newGameColor_ = settings_.color;
    newGameVariant_ = static_cast<int>(variantFromKey(settings_.variant).value_or(Variant::Standard));
    settings_.playerName.copy(nameText_, sizeof nameText_ - 1);
    for (int i = 0; i < NUM_TIME_CONTROLS; ++i) {
        if (settings_.timeControl == TIME_CONTROLS[i]) newGameClock_ = i;
    }
    scanPieceSets();
    for (int i = 0; i < static_cast<int>(pieceSets_.size()); ++i) {
        if (pieceSets_[i].id == settings_.pieceSet && i != pieceSetIndex_) choosePieceSet(i, false);
    }
    restoreAutosave();
    if (positions_.empty()) {
        newGame(newGameOpponent_, newGameColor_, TimeControl::fromPgnTag(settings_.timeControl), chosenGame());
    }
    buildCommands();
}

App::~App() {
    botWorker_.cancel();
    tamerlaneWorker_.cancel();
    analysisWorker_.cancel();
    reviewWorker_.cancel();
    tutorWorker_.cancel();
}

void App::shutdown() {
    // A guest can come back with the same invitation. The host's side of the match goes with the app, so say goodbye.
    if (online_ && online_->session.isHost()) leaveOnline(false);
    online_.reset();
    botWorker_.cancel();
    tamerlaneWorker_.cancel();
    analysisWorker_.cancel();
    reviewWorker_.cancel();
    tutorWorker_.cancel();
    int w = 0;
    int h = 0;
    SDL_GetWindowSize(window_, &w, &h);
    // Only a size the player chose: a window made smaller to fit this display opens at full size on a bigger one.
    const bool resized = WindowSize{w, h} != openedSize_;
    if (!(SDL_GetWindowFlags(window_) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN)) && resized && w > 0 && h > 0) {
        settings_.windowWidth = static_cast<int>(std::lround(static_cast<float>(w) / displayScale_));
        settings_.windowHeight = static_cast<int>(std::lround(static_cast<float>(h) / displayScale_));
    }
    saveSettings();
    autosave();
}

void App::saveSettings() {
    const std::filesystem::path path = settingsPath();
    if (!path.empty()) writeFileAtomically(path, serializeSettings(settings_));
}

const Theme& App::theme() const { return builtInThemes()[findTheme(settings_.theme)]; }

ImVec4 App::lightSquareColor() const {
    const int style = findBoardStyle(settings_.boardStyle);
    return style == 0 ? theme().lightSquare : boardStyles()[style].light;
}

ImVec4 App::darkSquareColor() const {
    const int style = findBoardStyle(settings_.boardStyle);
    return style == 0 ? theme().darkSquare : boardStyles()[style].dark;
}

void App::notify(std::string text, ImVec4 color) {
    toasts_.push_back({std::move(text), color, Clock::now()});
    while (toasts_.size() > 4) toasts_.pop_front();
}

// ---------- Games ----------

std::string App::playerName(Color c) const {
    const int i = static_cast<int>(c);
    if (!names_[i].empty()) return names_[i];
    const Side& side = sides_[i];
    if (side.isBot()) return builtInBots()[side.bot].name;
    if (side.remote) return onlineName();
    const Side& other = sides_[1 - i];
    if (!other.human()) return "You";
    return c == Color::White ? "White" : "Black";
}

std::string App::gameTitle() const { return playerName(Color::White) + " vs " + playerName(Color::Black); }

std::uint64_t App::gameKey() const {
    return game_.board().hash() ^ (static_cast<std::uint64_t>(game_.moves().size()) * 0x9E3779B97F4A7C15ULL) ^
           game_.startingBoard().hash();
}

void App::cancelPendingPlay() {
    botWorker_.cancel();
    pendingReply_.reset();
    tamerlaneWorker_.cancel();
    tamerlaneReply_.reset();
    ++ticket_;
    tutorWorker_.cancel();
    tutor_.finish();
    premove_.reset();
    cancelProposed();
    input_.reset();
    tamerlaneInput_.reset();
}

void App::playOrPropose(Move move, bool animate) {
    if (!settings_.confirmMoves) {
        playMove(move, std::nullopt, animate);
        return;
    }
    stopHint(); // the player has made up their mind
    proposed_ = move;
    proposedBoard_ = game_.board();
    proposedBoard_.makeMove(move);
    proposedAt_ = ImGui::GetTime();
    animation_.reset();
    if (animate && animateMoves()) {
        startMoveAnimation(game_.board(), move, viewPly_, Clock::now());
        proposedAt_ += motion::FAST; // once the piece has landed
    }
}

void App::confirmProposed() {
    if (tamerlaneProposed_) {
        const tamerlane::Move move = *tamerlaneProposed_;
        cancelProposed();
        playTamerlaneMove(move, std::nullopt, false);
        return;
    }
    if (!proposed_) return;
    const Move move = *proposed_;
    cancelProposed();
    playMove(move, std::nullopt, false); // the piece is already there
}

void App::cancelProposed() {
    if (tamerlaneProposed_) {
        tamerlaneProposed_.reset();
        tamerlaneAnimation_.reset();
    }
    if (!proposed_) return;
    proposed_.reset();
    animation_.reset();
}

void App::startMoveAnimation(const Board& before, Move move, int ply, Clock::time_point now) {
    Animation a;
    a.from = move.from();
    a.to = before.landingSquare(move);
    a.piece = *before.pieceAt(move.from());
    if (move.isPromotion()) a.piece.type = move.promotionType();
    if (move.isCastle()) {
        const CastlingSquares c =
            before.castlingSquares(before.sideToMove(), fileOf(move.to()) > fileOf(move.from()));
        a.rookFrom = c.rookFrom;
        a.rookTo = c.rookTo;
    }
    a.start = now;
    a.ply = ply;
    animation_ = a;
}

void App::setGame(const AnyGame& game) {
    if (game.standard()) {
        game_ = *game.standard();
        tamerlane_.reset();
    } else {
        game_ = Game();
        tamerlane_ = *game.tamerlane();
    }
}

std::string App::numberedMove(int ply) const {
    const Color mover = tamerlane_ ? tamerlane_->positions()[ply].sideToMove() : positions_[ply].sideToMove();
    const int number = tamerlane_ ? tamerlane_->positions()[ply].moveNumber() : positions_[ply].fullmoveNumber();
    return std::to_string(number) + (mover == Color::White ? ". " : "... ") + san_[ply];
}

App::GameChoice App::chosenGame() const {
    return {static_cast<Variant>(newGameVariant_), settings_.chess960Start,
            static_cast<tamerlane::Setup>(settings_.tamerlaneSetup)};
}

App::GameChoice App::sameGameAgain() const {
    GameChoice c = chosenGame();
    c.variant = currentGame().variant();
    if (tamerlane_) c.setup = tamerlane_->positions().front().setup();
    // A random start means a new one each game, rematches too.
    if (c.variant == Variant::Chess960 && c.chess960Start >= 0) {
        c.chess960Start = chess960Number(game_.startingBoard()).value_or(-1);
    }
    return c;
}

AnyGame App::startOf(const GameChoice& choice) {
    switch (choice.variant) {
        case Variant::Tamerlane: return AnyGame(tamerlane::Game(choice.setup));
        case Variant::Chess960: {
            std::random_device random;
            const int number = choice.chess960Start >= 0 ? choice.chess960Start
                                                         : static_cast<int>(random() % NUM_CHESS960_POSITIONS);
            return AnyGame(Game(chess960Start(number)));
        }
        case Variant::Standard: break;
    }
    return AnyGame(Game());
}

std::optional<TimeControl> App::chosenClock() const {
    const std::optional<TimeControl> clock = TimeControl::fromPgnTag(TIME_CONTROLS[newGameClock_]);
    return clock && clock->baseMs > 0 ? clock : std::nullopt;
}

void App::newGameAsChosen() { newGame(newGameOpponent_, newGameColor_, chosenClock(), chosenGame()); }

void App::newGame(int opponent, int color, std::optional<TimeControl> timeControl, GameChoice choice) {
    if (askToLeaveOnline([=, this] { newGame(opponent, color, timeControl, choice); })) return;
    keepGame();
    cancelPendingPlay();
    reviewWorker_.cancel();
    setGame(startOf(choice));
    names_ = {};
    tags_ = newGameTags("Casual game");
    for (Side& s : sides_) s = {};
    flipped_ = false;
    if (opponent > 0 && opponent <= static_cast<int>(builtInBots().size())) {
        Color human = color == 1 ? Color::Black : Color::White;
        if (color == 2) human = std::random_device{}() % 2 ? Color::Black : Color::White;
        Side& bot = sides_[1 - static_cast<int>(human)];
        bot.bot = opponent - 1;
        bot.engine = std::make_unique<Bot>(builtInBots()[bot.bot]);
        flipped_ = human == Color::Black;
    }
    timeControl_ = timeControl;
    if (timeControl_ && timeControl_->baseMs <= 0) timeControl_.reset();
    remaining_.fill(timeControl_ ? timeControl_->baseMs : 0);
    clockStarted_ = false;
    turnStart_ = Clock::now();
    review_.reset();
    hints_ = {};
    tutor_ = {};
    openFile_.clear();
    savedText_ = fileText();
    gameOverDismissed_ = false;
    viewPly_ = 0;
    animation_.reset();
    tamerlaneAnimation_.reset();
    afterGameChanged();

    settings_.variant = variantKey(choice.variant);
    settings_.opponent = opponent > 0 ? builtInBots()[opponent - 1].name : "Human";
    settings_.color = color;
    settings_.timeControl = timeControl_ ? timeControl_->toPgnTag() : "";
    saveSettings();
}

void App::rematch() {
    if (onlineMatch()) {
        onlineRematch();
        return;
    }
    const bool vsBot = sides_[0].human() != sides_[1].human();
    if (!vsBot) {
        newGame(0, 0, timeControl_, sameGameAgain());
        return;
    }
    const Color human = sides_[0].human() ? Color::White : Color::Black;
    const int bot = sides_[static_cast<int>(opposite(human))].bot;
    newGame(bot + 1, human == Color::White ? 1 : 0, timeControl_, sameGameAgain());
}

void App::loadGame(const AnyGame& game, const PgnTags& tags, const std::string& source) {
    if (askToLeaveOnline([=, this] { loadGame(game, tags, source); })) return;
    keepGame();
    cancelPendingPlay();
    reviewWorker_.cancel();
    setGame(game);
    names_ = {};
    // A position on its own, from a FEN, starts a new game.
    tags_ = tags.empty() && game.plies() == 0 ? newGameTags("Casual game") : tagsToKeep(tags);
    for (Side& s : sides_) s = {};
    // A bot is restored only from this app's own saves, which mark it with the standard WhiteType/BlackType tags.
    for (int i = 0; i < 2; ++i) {
        const std::string* name = findTag(tags, i == 0 ? "White" : "Black");
        const std::string* type = findTag(tags, i == 0 ? "WhiteType" : "BlackType");
        if (name && type && *type == "program") {
            if (const auto bot = findBot(*name)) {
                for (int b = 0; b < static_cast<int>(builtInBots().size()); ++b) {
                    if (builtInBots()[b].name == bot->name) sides_[i].bot = b;
                }
                sides_[i].engine = std::make_unique<Bot>(*bot);
                continue;
            }
        }
        if (name && *name != "?" && !(type && *type == "human" && (*name == "You" || *name == "White" || *name == "Black"))) {
            names_[i] = *name;
        }
    }
    flipped_ = sides_[1].human() && !sides_[0].human();

    // Clocks pick up where they were.
    timeControl_.reset();
    if (const std::string* tc = findTag(tags, "TimeControl")) timeControl_ = TimeControl::fromPgnTag(*tc);
    if (timeControl_ && timeControl_->baseMs <= 0) timeControl_.reset();
    remaining_.fill(0);
    if (timeControl_) {
        const Color first = plies() % 2 == 0 ? sideToMove() : opposite(sideToMove());
        remaining_ = savedClocks(*timeControl_, tags, tamerlane_ ? tamerlane_->moveTimes() : game_.moveTimes(), first);
    }
    std::erase_if(tags_, [](const auto& tag) { return tag.first == CLOCK_TAGS[0] || tag.first == CLOCK_TAGS[1]; });
    clockStarted_ = plies() > 0;
    turnStart_ = Clock::now();
    review_.reset();
    openFile_.clear(); // openPath() sets it again: anything else, such as a paste, must not be saved over that file
    tutor_ = {};
    for (int i = 0; i < 2; ++i) {
        const std::string* used = findTag(tags, HINT_TAGS[i]);
        hints_[i].restore(used ? *used : "");
        const std::string* tips = findTag(tags, TUTOR_TAGS[i]);
        tutor_.restore(static_cast<Color>(i), tips ? *tips : "");
    }
    viewPly_ = plies();
    gameOverDismissed_ = status().isOver();
    animation_.reset();
    tamerlaneAnimation_.reset();
    savedText_.clear(); // like openFile_: a pasted game isn't in any file
    afterGameChanged();
    if (!source.empty()) notify("Opened " + source, theme().info);
}

void App::afterGameChanged() {
    const bool wasLive = viewPly_ >= static_cast<int>(san_.size()); // still the game as it was
    positions_.clear();
    san_.clear();
    Board b = game_.startingBoard();
    positions_.push_back(b);
    for (const Move m : game_.moves()) {
        san_.push_back(toSan(b, m));
        b.makeMove(m);
        positions_.push_back(b);
    }
    if (tamerlane_) {
        for (std::size_t i = 0; i < tamerlane_->moves().size(); ++i) {
            san_.push_back(tamerlane::toSan(tamerlane_->positions()[i], tamerlane_->moves()[i]));
        }
    }
    const int last = plies();
    viewPly_ = wasLive ? last : std::clamp(viewPly_, 0, last);
    // A piece picked up for a pre-move stays in hand when the bot's move arrives, and carries on as a normal move.
    if (!input_.premoving() || status().isOver()) input_.reset();
    else if (humanToMove()) input_.carryOnAsMove(game_.board());
    tamerlaneInput_.reset();
    proposed_.reset();
    tamerlaneProposed_.reset();
    arrows_.clear();
    tamerlaneArrows_.clear();
    stopHint();
    for (Hints& h : hints_) h.hide();
    if (review_ && reviewKey_ != gameKey()) review_.reset();
    autosave();
}

int App::thinkMsAt(Clock::time_point now) const {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - turnStart_);
    return recordedThinkMs(static_cast<int>(elapsed.count()), timeControl_.has_value(), clockStarted_);
}

bool App::finishTurn(Color mover, const std::string& move, std::optional<int> thinkMs, Clock::time_point now) {
    const int elapsed = thinkMsAt(now);
    std::array<int, 2> remaining = remaining_;
    if (timeControl_) remaining[static_cast<int>(mover)] += timeControl_->incrementMs - elapsed;
    if (onlineMatch() && !sides_[static_cast<int>(mover)].remote) {
        const std::optional<int> clock = timeControl_ ? std::optional(remaining[static_cast<int>(mover)]) : std::nullopt;
        if (!online_->session.move(move, thinkMs ? thinkMs : std::optional<int>(elapsed), clock)) return false;
    }
    remaining_ = remaining;
    clockStarted_ = clockStarted_ || timeControl_.has_value();
    turnStart_ = now;
    return true;
}

void App::playMove(Move move, std::optional<int> thinkMs, bool animate) {
    if (game_.status().isOver() || !game_.legalMoves().contains(move)) return;
    const auto now = Clock::now();
    const int elapsed = thinkMsAt(now);
    const Board before = game_.board();
    const TurnClock turn{remaining_, turnStart_, clockStarted_};
    const bool follow = live(); // decided before the move lengthens the game
    if (!finishTurn(before.sideToMove(), toUci(move), thinkMs, now)) return;
    game_.play(move, thinkMs ? thinkMs : std::optional<int>(elapsed));
    viewPly_ = follow ? static_cast<int>(game_.moves().size()) : viewPly_;
    animation_.reset();
    if (animate && animateMoves() && follow) {
        startMoveAnimation(before, move, static_cast<int>(game_.moves().size()), now);
    }
    afterGameChanged();
    playMoveSound(static_cast<int>(game_.moves().size()) - 1);
    startTutor(before, move, turn);
}

void App::scanPieceSets() {
    std::vector<std::filesystem::path> bundled;
    if (const char* base = SDL_GetBasePath()) bundled.push_back(pathFromUtf8(base) / "assets" / "pieces");
#ifdef CHESS_SOURCE_ASSETS
    bundled.push_back(pathFromUtf8(CHESS_SOURCE_ASSETS) / "pieces"); // running from the build folder
#endif
    const std::string current = pieceSets_.empty() ? std::string("builtin") : pieceSet().id;
    pieceSets_ = findPieceSets(bundled, {userPieceSetFolder()});
    pieces_.reload();
    pieceSetIndex_ = 0;
    for (int i = 0; i < static_cast<int>(pieceSets_.size()); ++i) {
        if (pieceSets_[i].id == current && pieces_.prepare(pieceSets_[i]).empty()) pieceSetIndex_ = i;
    }
    buildCommands();
}

void App::choosePieceSet(int index, bool tellUser) {
    if (index < 0 || index >= static_cast<int>(pieceSets_.size())) return;
    const PieceSet& set = pieceSets_[index];
    if (const std::vector<std::string>& problems = pieces_.prepare(set); !problems.empty()) {
        notify("Can't use the " + set.name + " pieces: " + problems.front(), theme().danger);
        return;
    }
    pieceSetIndex_ = index;
    if (settings_.pieceSet != set.id) {
        settings_.pieceSet = set.id;
        saveSettings();
    }
    if (const std::vector<std::string>& warnings = pieces_.warnings(set); tellUser && !warnings.empty()) {
        notify(set.name + ": " + warnings.front(), theme().warning);
    }
}

void App::playMoveSound(int ply) {
    if (!settings_.sound || ply < 0 || ply >= plies()) return;
    SoundEffect effect = SoundEffect::Move;
    if (tamerlane_) {
        const tamerlane::Position& before = tamerlane_->positions()[ply];
        const tamerlane::Position& after = tamerlane_->positions()[ply + 1];
        const std::optional<tamerlane::Piece> taken = before.at(tamerlane_->moves()[ply].to);
        if (ply + 1 == plies() && status().isOver()) effect = SoundEffect::GameEnd;
        else if (after.inCheck(after.sideToMove())) effect = SoundEffect::Check;
        else if (taken && taken->color != before.sideToMove()) effect = SoundEffect::Capture;
        sound_.play(effect, settings_.volume);
        return;
    }
    const Move m = game_.moves()[ply];
    const Board& after = positions_[ply + 1];
    if (ply + 1 == static_cast<int>(game_.moves().size()) && game_.status().isOver()) effect = SoundEffect::GameEnd;
    else if (inCheck(after)) effect = SoundEffect::Check;
    else if (m.isCastle()) effect = SoundEffect::Castle;
    else if (m.isCapture()) effect = SoundEffect::Capture;
    sound_.play(effect, settings_.volume);
}

void App::setView(int ply, bool animate) {
    ply = std::clamp(ply, 0, plies());
    animation_.reset();
    tamerlaneAnimation_.reset();
    if (animate && animateMoves() && ply == viewPly_ + 1) {
        if (tamerlane_) animateTamerlaneMove(tamerlane_->moves()[viewPly_], ply);
        else startMoveAnimation(positions_[viewPly_], game_.moves()[viewPly_], ply, Clock::now());
    }
    const bool stepForward = ply == viewPly_ + 1;
    viewPly_ = ply;
    input_.reset();
    tamerlaneInput_.reset();
    proposed_.reset();
    tamerlaneProposed_.reset();
    if (!live()) stopHint();
    arrows_.clear();
    tamerlaneArrows_.clear();
    if (stepForward && animate) playMoveSound(ply - 1);
}

void App::takeback() {
    if (proposed_ || tamerlaneProposed_) {
        cancelProposed(); // the last thing done was picking this move, so that's what goes back
        return;
    }
    if (plies() == 0) return;
    if (onlineMatch()) {
        // The other player has a say in it.
        if (!onlineGameOn()) notify("The game is over", theme().info);
        else if (online_->session.askTakeback()) notify("Asked " + onlineName() + " to take the move back", theme().info);
        return;
    }
    const bool tutorWaiting = tutor_.waiting();
    const auto thought = turnStart_ - turnBefore_.start;
    cancelPendingPlay();
    const bool vsBot = !sides_[0].human() || !sides_[1].human();
    const auto undo = [this] { tamerlane_ ? tamerlane_->undo() : game_.undo(); };
    undo();
    // Against a bot, take back its reply too, so it's the player's turn again.
    if (vsBot && plies() > 0 && !sides_[static_cast<int>(sideToMove())].human()) undo();
    turnStart_ = Clock::now();
    if (tutorWaiting) {
        // The bot hadn't been given its turn yet, so the player's carries on from where the clock stopped: the time
        // they thought stays spent, and the move's increment goes back with the move.
        remaining_ = turnBefore_.remaining;
        clockStarted_ = turnBefore_.started;
        turnStart_ -= thought;
    }
    gameOverDismissed_ = false;
    viewPly_ = plies();
    animation_.reset();
    tamerlaneAnimation_.reset();
    afterGameChanged();
}

void App::resign() {
    if (status().isOver()) return;
    if (onlineMatch()) {
        if (!online_->session.resign()) notify("You can resign once " + onlineName() + " is back", theme().info);
        return; // pollOnline() shows the result
    }
    Color loser = sideToMove();
    if (sides_[0].human() != sides_[1].human()) loser = sides_[0].human() ? Color::White : Color::Black;
    endGame([loser](AnyGame& game) { game.resign(loser); });
}

void App::endGame(const std::function<void(AnyGame&)>& how) {
    cancelPendingPlay();
    AnyGame game = currentGame();
    how(game);
    setGame(game);
    gameOverDismissed_ = false;
    afterGameChanged();
    if (settings_.sound) sound_.play(SoundEffect::GameEnd, settings_.volume);
}

bool App::humanToMove() const {
    return !status().isOver() && sides_[static_cast<int>(sideToMove())].human();
}

bool App::clockRunning() const {
    // While the tutor looks at a move or waits for an answer, neither player is choosing one.
    return timeControl_ && clockStarted_ && !status().isOver() && !tutor_.waiting() && !onlinePaused_;
}

int App::clockRemaining(Color c) const {
    int ms = remaining_[static_cast<int>(c)];
    if (clockRunning() && sideToMove() == c) {
        ms -= static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - turnStart_).count());
    }
    return std::max(0, ms);
}

void App::updateClocks() {
    if (!clockRunning()) return;
    const Color toMove = sideToMove();
    if (clockRemaining(toMove) > 0) return;
    if (onlineMatch()) {
        // Each app keeps its own player's clock, so the other one says when theirs has run out.
        if (!sides_[static_cast<int>(toMove)].remote) online_->session.flag();
        return;
    }
    remaining_[static_cast<int>(toMove)] = 0;
    endGame([toMove](AnyGame& game) { game.timeout(toMove); });
}

void App::startBotIfNeeded() {
    if (status().isOver() || botThinking() || tutor_.waiting()) return;
    const Color toMove = sideToMove();
    Side& side = sides_[static_cast<int>(toMove)];
    if (!side.isBot()) return;
    if (!side.engine) side.engine = std::make_unique<Bot>(builtInBots()[side.bot]);
    // The bot gets the whole machine: analysis pauses while it thinks.
    analysisWorker_.cancel();
    analysisKey_ = 0;
    std::optional<int> clock;
    if (timeControl_) clock = clockRemaining(toMove);
    if (tamerlane_) {
        tamerlaneWorker_.start(*tamerlane_, builtInBots()[side.bot].level, clock,
                               timeControl_ ? timeControl_->incrementMs : 0, ticket_);
        botStarted_ = Clock::now();
        return;
    }
    botWorker_.start(*side.engine, game_, clock, timeControl_ ? timeControl_->incrementMs : 0, ticket_);
    botStarted_ = Clock::now();
}

std::optional<Color> App::premoveSide() const {
    if (!settings_.premoves || tamerlane_ || game_.status().isOver() || tutor_.offering()) return std::nullopt;
    const Color toMove = game_.board().sideToMove();
    const Color other = toMove == Color::White ? Color::Black : Color::White;
    if (sides_[static_cast<int>(toMove)].human() || !sides_[static_cast<int>(other)].human()) return std::nullopt;
    return other;
}

void App::playPremoveIfReady() {
    if (!premove_ || animation_ || input_.promotionPending()) return;
    if (game_.status().isOver()) {
        premove_.reset();
        return;
    }
    if (!humanToMove()) return;
    const Premove p = *premove_;
    premove_.reset();
    input_.reset();
    if (const std::optional<Move> m = resolvePremove(game_.legalMoves(), p.from, p.to)) {
        playMove(*m, std::nullopt, true);
    }
}

void App::pollWorkers() {
    if (std::optional<BotWorker::Reply> r = botWorker_.poll()) {
        if (r->ticket == ticket_ && !r->move.isNull()) pendingReply_ = std::move(r);
    }
    if (std::optional<TamerlaneBotWorker::Reply> r = tamerlaneWorker_.poll()) {
        if (r->ticket == ticket_ && !r->move.isNull()) tamerlaneReply_ = r;
    }
    if (pendingReply_ || tamerlaneReply_) {
        const auto bot = static_cast<std::size_t>(sideToMove());
        const std::optional<int> clock = timeControl_ ? std::optional(remaining_[bot]) : std::nullopt;
        const int minimumMs = settings_.instantBotMoves ? 0
                                                        : botPauseMs(builtInBots()[sides_[bot].bot].level, clock,
                                                                     timeControl_ ? timeControl_->incrementMs : 0);
        const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - botStarted_);
        if (waited.count() >= minimumMs && tamerlaneReply_) {
            const tamerlane::Move move = tamerlaneReply_->move;
            tamerlaneReply_.reset();
            playTamerlaneMove(move, std::nullopt, true);
        } else if (waited.count() >= minimumMs) {
            const BotWorker::Reply reply = std::move(*pendingReply_);
            pendingReply_.reset();
            lastBotSearch_ = reply.search;
            playMove(reply.move, std::nullopt, true);
        }
    }
    playPremoveIfReady();
    if (auto r = reviewWorker_.poll()) {
        if (r->second == gameKey()) {
            review_ = std::move(r->first);
            reviewShownAt_ = ImGui::GetTime();
            reviewKey_ = r->second;
            int problems = 0;
            for (const MoveAnalysis& m : review_->moves) {
                if (m.quality == MoveQuality::Inaccuracy || m.quality == MoveQuality::Mistake ||
                    m.quality == MoveQuality::Blunder) {
                    ++problems;
                }
            }
            notify("Review finished: " + std::to_string(problems) + (problems == 1 ? " problem" : " problems"),
                   theme().success);
            settings_.showPanel = true;
            panelTab_ = PanelTab::Problems;
            focusPanelTab_ = true;
        }
    }
}

// ---------- Saving ----------

PgnTags App::newGameTags(const std::string& event) {
    return {{"Event", event}, {"Site", "Chess from Scratch"}, {"Date", todayPgnDate()}};
}

std::string App::eventName() const {
    const std::string* event = findTag(tags_, "Event");
    return event && !event->empty() && *event != "?" ? *event : "Casual game";
}

PgnTags App::currentTags() const {
    PgnTags tags = tags_;
    setTag(tags, "White", playerName(Color::White));
    setTag(tags, "Black", playerName(Color::Black));
    for (int i = 0; i < 2; ++i) {
        if (names_[i].empty()) {
            setTag(tags, i == 0 ? "WhiteType" : "BlackType", sides_[i].isBot() ? "program" : "human");
        }
    }
    if (timeControl_) setTag(tags, "TimeControl", timeControl_->toPgnTag());
    // A game played with help says so, wherever the file goes.
    for (int i = 0; i < 2; ++i) {
        const int tips = tutor_.tips(static_cast<Color>(i));
        if (hints_[i].used() > 0) setTag(tags, HINT_TAGS[i], std::to_string(hints_[i].used()));
        if (tips > 0) setTag(tags, TUTOR_TAGS[i], std::to_string(tips));
    }
    return tags;
}

std::string App::gameText(bool times) const {
    if (tamerlane_) return tamerlane::toPgn(*tamerlane_, currentTags(), timeControl_);
    PgnWriteOptions options;
    options.tags = currentTags();
    options.timeControl = timeControl_;
    options.clocks = options.clocks && times;
    options.elapsed = options.elapsed && times;
    return toPgn(game_, options);
}

std::string App::textWithClocks(PgnTags tags, const std::array<int, 2>& clocks) const {
    for (std::size_t i = 0; timeControl_ && i < 2; ++i) setTag(tags, CLOCK_TAGS[i], formatClock(clocks[i]));
    return tamerlane_ ? tamerlane::toPgn(*tamerlane_, tags, timeControl_) : savedGameText(game_, tags);
}

std::string App::fileText() const { return textWithClocks(currentTags(), remaining_); }

bool App::writeGame(const std::filesystem::path& path, std::string* error) const {
    return writeFileAtomically(path, fileText(), error);
}

int App::openPgn(const std::string& text, const std::string& source) {
    if (tamerlane::isTamerlanePgn(text)) {
        const tamerlane::SavedGame saved = tamerlane::parsePgn(text);
        loadGame(AnyGame(saved.game), saved.tags, source);
        return 1;
    }
    const PgnFile file = readPgn(text);
    if (file.games.empty() && !file.problems.empty()) throw PgnError(file.problems.front());
    if (!file.games.empty()) loadGame(AnyGame(file.games[0].game), file.games[0].tags, source);
    if (!file.problems.empty()) {
        const std::size_t n = file.problems.size();
        const std::string games = n == 1 ? "a game" : std::to_string(n) + " games";
        notify("Left out " + games + " that can't be read. " + file.problems.front(), theme().warning);
    }
    return static_cast<int>(file.games.size());
}

AnyGame App::positionFromText(const std::string& text) {
    std::string why;
    try {
        return AnyGame(Game(Board::fromFen(text)));
    } catch (const std::exception& e) {
        why = e.what();
    }
    // Castling rights that only make sense in Chess960, or Tamerlane chess. If it's none of them, the trouble with it as
    // a standard position is what to tell the player.
    for (const Variant variant : {Variant::Chess960, Variant::Tamerlane}) {
        if (const std::optional<AnyGame> game = AnyGame::create(variant, text)) return *game;
    }
    throw std::invalid_argument(why);
}

void App::autosave() {
    unsaved_ = fileText() != savedText_;
    const std::filesystem::path path = autosavePath();
    if (path.empty()) return;
    PgnTags tags = currentTags();
    if (!openFile_.empty()) setTag(tags, AUTOSAVE_FILE_TAG, pathToUtf8(openFile_));
    if (!unsaved_) setTag(tags, AUTOSAVE_SAVED_TAG, "1");
    // The clocks as they stand, so closing the app mid-turn doesn't give any time back.
    const std::string text = textWithClocks(tags, {clockRemaining(Color::White), clockRemaining(Color::Black)});
    std::string error;
    static bool warned = false;
    if (!writeFileAtomically(path, text, &error) && !warned) {
        warned = true;
        notify("Couldn't autosave: " + error, theme().warning);
    }
}

void App::keepGame() {
    // One move each at least: anything less is a false start.
    if (!settings_.keepGames || !unsaved_ || plies() < 2) return;
    const std::filesystem::path path = newGameFile();
    if (path.empty()) return;
    std::string error;
    if (writeGame(path, &error)) {
        unsaved_ = false;
        explorerScanned_ = {};
        notify("Kept your last game in Games", theme().info);
    } else {
        notify("Couldn't keep your last game: " + error, theme().danger);
    }
}

void App::restoreAutosave() {
    const std::filesystem::path path = autosavePath();
    if (path.empty() || !std::filesystem::exists(path)) return;
    std::string error;
    // What the autosave says about where the game is saved is for here only, not for the files the app writes.
    std::optional<std::string> file, saved;
    const auto withoutNotes = [&](PgnTags tags) {
        if (const std::string* value = findTag(tags, AUTOSAVE_FILE_TAG)) file = *value;
        if (const std::string* value = findTag(tags, AUTOSAVE_SAVED_TAG)) saved = *value;
        std::erase_if(tags, [](const auto& tag) {
            return tag.first == AUTOSAVE_FILE_TAG || tag.first == AUTOSAVE_SAVED_TAG;
        });
        return tags;
    };
    if (const std::optional<std::string> text = readWholeFile(path); text && tamerlane::isTamerlanePgn(*text)) {
        try {
            const tamerlane::SavedGame game = tamerlane::parsePgn(*text);
            loadGame(AnyGame(game.game), withoutNotes(game.tags), "");
        } catch (const std::exception& e) {
            notify(std::string("The last game couldn't be restored: ") + e.what(), theme().warning);
            return;
        }
    } else if (const std::optional<SavedGame> game = loadSavedGame(path, &error)) {
        loadGame(AnyGame(game->game), withoutNotes(game->tags), "");
    } else {
        notify("The last game couldn't be restored: " + error, theme().warning);
        return;
    }
    std::error_code ec;
    if (file && std::filesystem::exists(pathFromUtf8(*file), ec)) {
        openFile_ = pathFromUtf8(*file);
        if (saved) savedText_ = fileText();
    } else if (!file && saved) {
        savedText_ = fileText(); // a new game, with nothing to save yet
    }
    autosave();
}

std::filesystem::path App::gamesFolder() const {
    const std::filesystem::path dir = appDataDirectory();
    return dir.empty() ? dir : dir / "games";
}

void App::savePath(const std::filesystem::path& path) {
    std::string error;
    if (writeGame(path, &error)) {
        openFile_ = path;
        savedText_ = fileText();
        autosave(); // which says where the game is saved
        notify("Saved " + pathToUtf8(path.filename()), theme().success);
        explorerScanned_ = {};
    } else {
        notify("Couldn't save: " + error, theme().danger);
    }
}

std::filesystem::path App::newGameFile() const {
    const std::filesystem::path dir = gamesFolder();
    if (dir.empty()) return {};
    return unusedPath(dir / pathFromUtf8(safeFileName(fileTimestamp() + " " + gameTitle() + ".pgn")));
}

void App::saveToGamesFolder() {
    if (!openFile_.empty()) {
        std::error_code ec;
        if (!unsaved_ && std::filesystem::exists(openFile_, ec)) {
            notify("Already saved in " + pathToUtf8(openFile_.filename()), theme().info);
            return;
        }
        if (safeToReplace(openFile_)) {
            savePath(openFile_);
            return;
        }
    }
    const std::filesystem::path path = newGameFile();
    if (path.empty()) {
        saveFileDialog();
        return;
    }
    const std::filesystem::path original = openFile_;
    savePath(path);
    if (!original.empty() && openFile_ == path) {
        notify(pathToUtf8(original.filename()) + " has other games or notes in it, so it was left alone", theme().info);
    }
}

void App::openPath(const std::filesystem::path& path) {
    const std::optional<std::string> text = readWholeFile(path);
    if (!text) {
        notify("Couldn't read " + pathToUtf8(path.filename()), theme().danger);
        return;
    }
    // A FEN file holds one position.
    if (path.extension() == ".fen") {
        try {
            loadGame(positionFromText(trimmed(*text)), {}, pathToUtf8(path.filename()));
        } catch (const std::exception& e) {
            notify(std::string("Not a valid position: ") + e.what(), theme().danger);
        }
        return;
    }
    try {
        const int games = openPgn(*text, pathToUtf8(path.filename()));
        if (games == 0) {
            notify(pathToUtf8(path.filename()) + " has no games in it", theme().warning);
            return;
        }
        if (openLeave_) return; // the player is asked about their online game first
        openFile_ = path;
        savedText_ = fileText();
        autosave(); // which says where the game is saved
        if (games > 1) notify("The file has " + std::to_string(games) + " games; showing the first", theme().info);
    } catch (const PgnError& e) {
        notify(std::string("Couldn't read the game: ") + e.what(), theme().danger);
    }
}

namespace {
void SDLCALL onOpenDialog(void* userdata, const char* const* files, int) {
    auto* slot = static_cast<std::pair<std::mutex*, std::optional<std::filesystem::path>*>*>(userdata);
    if (files && files[0]) {
        std::lock_guard lock(*slot->first);
        *slot->second = pathFromUtf8(files[0]);
    }
    delete slot;
}
} // namespace

void App::openFileDialog() {
    static const SDL_DialogFileFilter filters[] = {{"Chess games and positions", "pgn;fen"}, {"All files", "*"}};
    auto* slot = new std::pair<std::mutex*, std::optional<std::filesystem::path>*>(&dialogMutex_, &dialogOpen_);
    const std::string where = pathToUtf8(gamesFolder());
    SDL_ShowOpenFileDialog(onOpenDialog, slot, window_, filters, 2, where.empty() ? nullptr : where.c_str(), false);
}

void App::saveFileDialog() {
    static const SDL_DialogFileFilter filters[] = {{"PGN game", "pgn"}};
    auto* slot = new std::pair<std::mutex*, std::optional<std::filesystem::path>*>(&dialogMutex_, &dialogSave_);
    const std::filesystem::path dir = gamesFolder();
    std::error_code ec;
    if (!dir.empty()) std::filesystem::create_directories(dir, ec);
    const std::string where = dir.empty() ? "" : pathToUtf8(dir / pathFromUtf8(safeFileName(gameTitle() + ".pgn")));
    SDL_ShowSaveFileDialog(onOpenDialog, slot, window_, filters, 1, where.empty() ? nullptr : where.c_str());
}

void App::copyPgn() {
    SDL_SetClipboardText(gameText(true).c_str());
    notify("Game copied (PGN)", theme().info);
}

void App::copyFen() {
    SDL_SetClipboardText((tamerlane_ ? viewedTamerlane().toText() : viewedBoard().toFen()).c_str());
    notify(tamerlane_ ? "Position copied" : "Position copied (FEN)", theme().info);
}

void App::pasteFromClipboard() {
    char* raw = SDL_GetClipboardText();
    const std::string text = raw ? trimmed(raw) : "";
    SDL_free(raw);
    if (text.empty()) {
        notify("The clipboard is empty", theme().warning);
        return;
    }
    try {
        loadGame(positionFromText(text), {}, "");
        if (!openLeave_) notify("Set up the position from the clipboard", theme().info);
        return;
    } catch (const std::exception&) {
        // Not a FEN; try PGN.
    }
    try {
        const std::vector<PgnGame> games =
            tamerlane::isTamerlanePgn(text) ? std::vector<PgnGame>() : readPgn(text).games;
        if (games.empty() ? tamerlane::isTamerlanePgn(text)
                          : !games[0].game.moves().empty() || !games[0].tags.empty()) {
            openPgn(text, "");
            if (!openLeave_) notify("Opened the game from the clipboard", theme().info);
            return;
        }
    } catch (const PgnError&) {
    }
    notify("The clipboard has no chess game or position (PGN or FEN)", theme().warning);
}

// ---------- Analysis ----------

void App::startReview() {
    if (!analysisAllowed()) {
        notify(tamerlane_ ? "Reviews are for standard chess and Chess960" : "You can review the game once it's over",
               theme().info);
        return;
    }
    if (game_.moves().empty()) {
        notify("There are no moves to review yet", theme().warning);
        return;
    }
    reviewWorker_.start(game_, REVIEW_DEPTH, gameKey());
    view_ = View::Review;
    settings_.showSideBar = true;
}

void App::toggleEvalBar() {
    settings_.showEvalBar = !settings_.showEvalBar;
    stopUnusedAnalysis();
    saveSettings();
}

void App::stopUnusedAnalysis() {
    if (evalBarShown() || hintThinking_) return;
    analysisWorker_.cancel();
    analysisKey_ = 0;
}

void App::updateAnalysis() {
    if (!(evalBarShown() || hintThinking_) || botWorker_.busy() || pendingReply_ || tutor_.checking()) return;
    const std::uint64_t key = positionKey(viewedBoard(), viewPly_);
    if (key == analysisKey_) return;
    analysisKey_ = key;
    const std::vector<std::uint64_t>& all = game_.positionHistory();
    const std::vector<std::uint64_t> history(all.begin(), all.begin() + std::min<std::size_t>(viewPly_ + 1, all.size()));
    analysisWorker_.analyze(viewedBoard(), history, key);
}

std::optional<AnalysisWorker::Info> App::currentAnalysis() const {
    std::optional<AnalysisWorker::Info> info = analysisWorker_.latest();
    if (info && (info->key != analysisKey_ || info->key != positionKey(viewedBoard(), viewPly_))) info.reset();
    return info;
}

bool App::canAskHint() const {
    return analysisAllowed() && humanToMove() && !hintThinking_ && hintStep() != Hints::Step::Move &&
           hintsToMove().canAsk(hintKey());
}

void App::askHint() {
    if (!analysisAllowed()) {
        notify(tamerlane_ ? "Hints are for standard chess and Chess960" : "There are no hints in online games",
               theme().info);
        return;
    }
    if (!humanToMove()) {
        notify(game_.status().isOver() ? "The game is over" : "Hints are for your own turn", theme().info);
        return;
    }
    if (hintThinking_) return;
    if (!hintsToMove().canAsk(hintKey())) {
        notify("No hints left in this game", theme().warning);
        return; // before anything the player was doing is put away
    }
    if (!live()) setView(static_cast<int>(game_.moves().size()), false); // it's about the position being played
    cancelProposed();
    input_.reset();
    Hints& hints = hints_[static_cast<int>(game_.board().sideToMove())];
    if (hints.ask(hintKey())) {
        hintShownAt_ = ImGui::GetTime();
        showHintToast();
    } else {
        hintThinking_ = true;
        hintAsked_ = Clock::now();
    }
}

void App::updateHint() {
    if (!hintThinking_) return;
    const std::optional<AnalysisWorker::Info> info = currentAnalysis();
    if (!info) return;
    if (info->pv.empty()) {
        if (!info->finished) return;
        stopHint(); // it ran out of time before finding anything, which costs nothing
        notify("No hint found for this position", theme().warning);
        return;
    }
    // Deep enough to trust, or as deep as it gets in about a second.
    constexpr int DEPTH = 14;
    constexpr std::chrono::milliseconds PATIENCE{900};
    if (!info->finished && info->depth < DEPTH && Clock::now() - hintAsked_ < PATIENCE) return;
    const Move move = info->pv[0];
    stopHint();
    hints_[static_cast<int>(game_.board().sideToMove())].give(hintKey(), move);
    hintShownAt_ = ImGui::GetTime();
    autosave(); // closing the app doesn't give the hint back
    showHintToast();
}

void App::stopHint() {
    if (!hintThinking_) return;
    hintThinking_ = false;
    stopUnusedAnalysis();
}

void App::showHintToast() {
    static constexpr const char* NAMES[] = {"pawn", "knight", "bishop", "rook", "queen", "king"};
    const Board& board = game_.board();
    const Hints& hints = hintsToMove();
    const Move move = hints.move(hintKey());
    if (hintStep() == Hints::Step::Move) {
        notify("Hint: " + toSan(board, move), theme().info);
        return;
    }
    const char* piece = NAMES[static_cast<int>(board.pieceAt(move.from())->type)];
    notify(std::string("Hint: look at the ") + piece + " on " + squareToString(move.from()) +
               ". Press H again for the move.",
           theme().info);
}

void App::startTutor(const Board& before, Move move, const TurnClock& turn) {
    if (!settings_.tutor || onlineMatch() || !Tutor::wantsToCheck(game_, sides_[0].human(), sides_[1].human())) return;
    const std::uint64_t position = positionKey(before, static_cast<int>(game_.moves().size()) - 1);
    if (tutor_.settled(position, move) || hints_[static_cast<int>(before.sideToMove())].gave(position, move)) return;
    // Like the bot, the tutor gets the machine to itself: analysis pauses while it looks.
    analysisWorker_.cancel();
    analysisKey_ = 0;
    turnBefore_ = turn;
    tutor_.beginCheck(game_, position);
    tutorWorker_.start(game_);
}

void App::updateTutor() {
    const std::optional<MoveAnalysis> verdict = tutorWorker_.poll();
    if (!verdict) return;
    if (!tutor_.judge(*verdict)) {
        turnStart_ = Clock::now(); // the bot's time starts now, not when the look at the move did
        return;
    }
    // A pre-move was meant for a game that carries on.
    cancelPremove();
    if (input_.premoving()) input_.reset();
    if (!live()) setView(static_cast<int>(game_.moves().size()), false);
    tutorShownAt_ = ImGui::GetTime() + (animation_ ? motion::FAST : 0); // once the piece has landed
    autosave(); // the tip counts even if the app is closed now
}

void App::playOn() {
    if (!tutor_.waiting()) return;
    tutorWorker_.cancel();
    tutor_.finish();
    turnStart_ = Clock::now(); // as in updateTutor()
}

void App::toggleTutor() {
    settings_.tutor = !settings_.tutor;
    if (!settings_.tutor) playOn();
    saveSettings();
}

std::string App::assistanceText() const {
    std::string text;
    for (int i = 0; i < 2; ++i) {
        const auto player = static_cast<Color>(i);
        const std::string help = helpText(hints_[i].used(), tutor_.tips(player));
        if (help.empty()) continue;
        if (!text.empty()) text += " \xc2\xb7 ";
        text += playerName(player) + " used " + help;
    }
    return text;
}

std::string App::statusText() const {
    const GameStatus s = status();
    switch (s.reason) {
        case GameEndReason::Checkmate:
            return std::string("Checkmate. ") + (s.result == GameResult::WhiteWins ? "White" : "Black") + " wins";
        case GameEndReason::Stalemate:
            if (s.result == GameResult::Draw) return "Draw by stalemate";
            return std::string(s.result == GameResult::WhiteWins ? "Black" : "White") + " has no moves left and loses";
        case GameEndReason::FiftyMoveRule:
            return tamerlane_ ? "Draw: 100 moves without a capture or a pawn move" : "Draw by the 50-move rule";
        case GameEndReason::ThreefoldRepetition: return "Draw by threefold repetition";
        case GameEndReason::InsufficientMaterial: return "Draw: neither side can mate";
        case GameEndReason::Resignation:
            return std::string(s.result == GameResult::WhiteWins ? "Black" : "White") + " resigned";
        case GameEndReason::DrawAgreed: return "Draw agreed";
        case GameEndReason::Citadel: return "Draw: the king reached the citadel";
        case GameEndReason::Timeout:
            if (s.result == GameResult::Draw) return "Draw: time ran out, but no mating material";
            return std::string(s.result == GameResult::WhiteWins ? "Black" : "White") + " ran out of time";
        case GameEndReason::None: break;
    }
    return sideToMove() == Color::White ? "White to move" : "Black to move";
}

int App::idleWaitMs() const {
    const bool moving = animation_ || tamerlaneAnimation_ || animatedThisFrame_ || input_.dragging() ||
                        tamerlaneInput_.dragging() || botThinking() ||
                        premove_ || reviewWorker_.busy() || hintThinking_ || tutor_.checking() || !toasts_.empty() ||
                        ImGui::IsAnyItemActive();
    if (moving) return 0;
    // The analysis updates its numbers as it deepens, and a running clock shows tenths in its last 20 seconds.
    // An online match keeps its connection alive; anything that arrives wakes the window up by itself.
    if (evalBarShown() || clockRunning() || online_) return 100;
    return 500; // still wake now and then: the Explorer view rescans its folder
}

void App::handleEvent(const SDL_Event& event) {
    if (event.type == SDL_EVENT_DROP_FILE && event.drop.data) openPath(pathFromUtf8(event.drop.data));
}
