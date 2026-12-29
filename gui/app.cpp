// The app's state and actions: games, clocks, bots, files, autosave and analysis. The workbench is drawn in
// app_ui.cpp and the board in app_board.cpp.
#include "app.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <random>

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
    for (int i = 0; i < NUM_TIME_CONTROLS; ++i) {
        if (settings_.timeControl == TIME_CONTROLS[i]) newGameClock_ = i;
    }
    scanPieceSets();
    for (int i = 0; i < static_cast<int>(pieceSets_.size()); ++i) {
        if (pieceSets_[i].id == settings_.pieceSet && i != pieceSetIndex_) choosePieceSet(i, false);
    }
    restoreAutosave();
    if (positions_.empty()) newGame(newGameOpponent_, newGameColor_, TimeControl::fromPgnTag(settings_.timeControl));
    buildCommands();
}

App::~App() {
    botWorker_.cancel();
    analysisWorker_.cancel();
    reviewWorker_.cancel();
    tutorWorker_.cancel();
}

void App::shutdown() {
    botWorker_.cancel();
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
    if (!side.human()) return builtInBots()[side.bot].name;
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
    ++ticket_;
    tutorWorker_.cancel();
    tutor_.finish();
    premove_.reset();
    cancelProposed();
    input_.reset();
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
    if (!proposed_) return;
    const Move move = *proposed_;
    cancelProposed();
    playMove(move, std::nullopt, false); // the piece is already there
}

void App::cancelProposed() {
    if (!proposed_) return;
    proposed_.reset();
    animation_.reset();
}

void App::startMoveAnimation(const Board& before, Move move, int ply, Clock::time_point now) {
    Animation a;
    a.from = move.from();
    a.to = move.to();
    a.piece = *before.pieceAt(move.from());
    if (move.isPromotion()) a.piece.type = move.promotionType();
    if (move.isCastle()) {
        const bool kingSide = fileOf(move.to()) > fileOf(move.from());
        const int rank = rankOf(move.from());
        a.rookFrom = makeSquare(kingSide ? 7 : 0, rank);
        a.rookTo = makeSquare(kingSide ? 5 : 3, rank);
    }
    a.start = now;
    a.ply = ply;
    animation_ = a;
}

void App::newGame(int opponent, int color, std::optional<TimeControl> timeControl) {
    cancelPendingPlay();
    reviewWorker_.cancel();
    game_ = Game();
    names_ = {};
    event_ = "Casual game";
    for (Side& s : sides_) {
        s.bot = -1;
        s.engine.reset();
    }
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
    gameOverDismissed_ = false;
    viewPly_ = 0;
    animation_.reset();
    afterGameChanged();

    settings_.opponent = opponent > 0 ? builtInBots()[opponent - 1].name : "Human";
    settings_.color = color;
    settings_.timeControl = timeControl_ ? timeControl_->toPgnTag() : "";
    saveSettings();
}

void App::rematch() {
    const bool vsBot = sides_[0].human() != sides_[1].human();
    if (!vsBot) {
        newGame(0, 0, timeControl_);
        return;
    }
    const Color human = sides_[0].human() ? Color::White : Color::Black;
    const int bot = sides_[static_cast<int>(opposite(human))].bot;
    newGame(bot + 1, human == Color::White ? 1 : 0, timeControl_);
}

void App::loadGame(const Game& game, const PgnTags& tags, const std::string& source) {
    cancelPendingPlay();
    reviewWorker_.cancel();
    game_ = game;
    names_ = {};
    for (Side& s : sides_) {
        s.bot = -1;
        s.engine.reset();
    }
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
    if (const std::string* ev = findTag(tags, "Event"); ev && *ev != "?") event_ = *ev;
    flipped_ = sides_[1].human() && !sides_[0].human();

    // Clocks pick up where they were: the base time, plus increments, minus the recorded think times.
    timeControl_.reset();
    if (const std::string* tc = findTag(tags, "TimeControl")) timeControl_ = TimeControl::fromPgnTag(*tc);
    if (timeControl_ && timeControl_->baseMs <= 0) timeControl_.reset();
    remaining_.fill(timeControl_ ? timeControl_->baseMs : 0);
    if (timeControl_) {
        Color mover = game_.startingBoard().sideToMove();
        for (std::size_t i = 0; i < game_.moves().size(); ++i) {
            const int c = static_cast<int>(mover);
            remaining_[c] += timeControl_->incrementMs - game_.moveTimes()[i].value_or(0);
            remaining_[c] = std::max(remaining_[c], 1000);
            mover = opposite(mover);
        }
    }
    clockStarted_ = !game_.moves().empty();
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
    viewPly_ = static_cast<int>(game_.moves().size());
    gameOverDismissed_ = game_.status().isOver();
    animation_.reset();
    afterGameChanged();
    if (!source.empty()) notify("Opened " + source, theme().info);
}

void App::afterGameChanged() {
    const bool wasLive = viewPly_ >= static_cast<int>(positions_.size()) - 1;
    positions_.clear();
    san_.clear();
    Board b = game_.startingBoard();
    positions_.push_back(b);
    for (const Move m : game_.moves()) {
        san_.push_back(toSan(b, m));
        b.makeMove(m);
        positions_.push_back(b);
    }
    const int last = static_cast<int>(game_.moves().size());
    viewPly_ = wasLive ? last : std::clamp(viewPly_, 0, last);
    // A piece picked up for a pre-move stays in hand when the bot's move arrives, and carries on as a normal move.
    if (!input_.premoving() || game_.status().isOver()) input_.reset();
    else if (humanToMove()) input_.carryOnAsMove(game_.board());
    proposed_.reset();
    arrows_.clear();
    stopHint();
    for (Hints& h : hints_) h.hide();
    if (review_ && reviewKey_ != gameKey()) review_.reset();
    autosave();
}

void App::playMove(Move move, std::optional<int> thinkMs, bool animate) {
    if (game_.status().isOver()) return;
    const auto now = Clock::now();
    const int elapsed =
        static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now - turnStart_).count());
    const Color mover = game_.board().sideToMove();
    const Board before = game_.board();
    const TurnClock turn{remaining_, turnStart_, clockStarted_};
    const bool follow = live(); // decided before the move lengthens the game
    if (!game_.play(move, thinkMs ? thinkMs : std::optional<int>(elapsed))) return;
    if (timeControl_) {
        if (clockStarted_) remaining_[static_cast<int>(mover)] -= elapsed;
        remaining_[static_cast<int>(mover)] += timeControl_->incrementMs;
        clockStarted_ = true;
    }
    turnStart_ = now;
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
    if (!settings_.sound || ply < 0 || ply >= static_cast<int>(game_.moves().size())) return;
    const Move m = game_.moves()[ply];
    const Board& after = positions_[ply + 1];
    SoundEffect effect = SoundEffect::Move;
    if (ply + 1 == static_cast<int>(game_.moves().size()) && game_.status().isOver()) effect = SoundEffect::GameEnd;
    else if (inCheck(after)) effect = SoundEffect::Check;
    else if (m.isCastle()) effect = SoundEffect::Castle;
    else if (m.isCapture()) effect = SoundEffect::Capture;
    sound_.play(effect, settings_.volume);
}

void App::setView(int ply, bool animate) {
    const int last = static_cast<int>(game_.moves().size());
    ply = std::clamp(ply, 0, last);
    animation_.reset();
    if (animate && animateMoves() && ply == viewPly_ + 1) {
        startMoveAnimation(positions_[viewPly_], game_.moves()[viewPly_], ply, Clock::now());
    }
    const bool stepForward = ply == viewPly_ + 1;
    viewPly_ = ply;
    input_.reset();
    proposed_.reset();
    if (!live()) stopHint();
    arrows_.clear();
    if (stepForward && animate) playMoveSound(ply - 1);
}

void App::takeback() {
    if (proposed_) {
        cancelProposed(); // the last thing done was picking this move, so that's what goes back
        return;
    }
    if (game_.moves().empty()) return;
    const bool tutorWaiting = tutor_.waiting();
    const auto thought = turnStart_ - turnBefore_.start;
    cancelPendingPlay();
    const bool vsBot = !sides_[0].human() || !sides_[1].human();
    game_.undo();
    // Against a bot, take back its reply too, so it's the player's turn again.
    if (vsBot && !game_.moves().empty() && !sides_[static_cast<int>(game_.board().sideToMove())].human()) {
        game_.undo();
    }
    turnStart_ = Clock::now();
    if (tutorWaiting) {
        // The bot hadn't been given its turn yet, so the player's carries on from where the clock stopped: the time
        // they thought stays spent, and the move's increment goes back with the move.
        remaining_ = turnBefore_.remaining;
        clockStarted_ = turnBefore_.started;
        turnStart_ -= thought;
    }
    gameOverDismissed_ = false;
    viewPly_ = static_cast<int>(game_.moves().size());
    animation_.reset();
    afterGameChanged();
}

void App::resign() {
    if (game_.status().isOver()) return;
    cancelPendingPlay();
    Color loser = game_.board().sideToMove();
    if (sides_[0].human() != sides_[1].human()) loser = sides_[0].human() ? Color::White : Color::Black;
    game_.resign(loser);
    gameOverDismissed_ = false;
    afterGameChanged();
    if (settings_.sound) sound_.play(SoundEffect::GameEnd, settings_.volume);
}

bool App::humanToMove() const {
    return !game_.status().isOver() && sides_[static_cast<int>(game_.board().sideToMove())].human();
}

bool App::clockRunning() const {
    // While the tutor looks at a move or waits for an answer, neither player is choosing one.
    return timeControl_ && clockStarted_ && !game_.status().isOver() && !tutor_.waiting();
}

int App::clockRemaining(Color c) const {
    int ms = remaining_[static_cast<int>(c)];
    if (clockRunning() && game_.board().sideToMove() == c) {
        ms -= static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - turnStart_).count());
    }
    return std::max(0, ms);
}

void App::updateClocks() {
    if (!clockRunning()) return;
    const Color toMove = game_.board().sideToMove();
    if (clockRemaining(toMove) > 0) return;
    cancelPendingPlay();
    remaining_[static_cast<int>(toMove)] = 0;
    game_.timeout(toMove);
    gameOverDismissed_ = false;
    afterGameChanged();
    if (settings_.sound) sound_.play(SoundEffect::GameEnd, settings_.volume);
}

void App::startBotIfNeeded() {
    if (game_.status().isOver() || botWorker_.busy() || pendingReply_ || tutor_.waiting()) return;
    const Color toMove = game_.board().sideToMove();
    Side& side = sides_[static_cast<int>(toMove)];
    if (side.human()) return;
    if (!side.engine) side.engine = std::make_unique<Bot>(builtInBots()[side.bot]);
    // The bot gets the whole machine: analysis pauses while it thinks.
    analysisWorker_.cancel();
    analysisKey_ = 0;
    std::optional<int> clock;
    if (timeControl_) clock = clockRemaining(toMove);
    botWorker_.start(*side.engine, game_, clock, timeControl_ ? timeControl_->incrementMs : 0, ticket_);
    botStarted_ = Clock::now();
}

std::optional<Color> App::premoveSide() const {
    if (!settings_.premoves || game_.status().isOver() || tutor_.offering()) return std::nullopt;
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
    if (pendingReply_) {
        // Weak bots answer instantly, which feels robotic: give them a moment, as a person would take.
        const int level = builtInBots()[sides_[static_cast<int>(game_.board().sideToMove())].bot].level;
        const int minimumMs = settings_.instantBotMoves ? 0 : (level <= 3 ? 650 : 300);
        const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - botStarted_);
        if (waited.count() >= minimumMs) {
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

PgnTags App::currentTags() const {
    PgnTags tags = {{"Event", event_}, {"Site", "Chess from Scratch"}, {"Date", todayPgnDate()},
                    {"White", playerName(Color::White)}, {"Black", playerName(Color::Black)}};
    for (int i = 0; i < 2; ++i) {
        if (names_[i].empty()) {
            tags.push_back({i == 0 ? "WhiteType" : "BlackType", sides_[i].human() ? "human" : "program"});
        }
    }
    if (timeControl_) tags.push_back({"TimeControl", timeControl_->toPgnTag()});
    // A game played with help says so, wherever the file goes.
    for (int i = 0; i < 2; ++i) {
        const int tips = tutor_.tips(static_cast<Color>(i));
        if (hints_[i].used() > 0) tags.push_back({HINT_TAGS[i], std::to_string(hints_[i].used())});
        if (tips > 0) tags.push_back({TUTOR_TAGS[i], std::to_string(tips)});
    }
    return tags;
}

void App::autosave() {
    const std::filesystem::path path = autosavePath();
    if (path.empty()) return;
    std::string error;
    static bool warned = false;
    if (!saveGame(game_, currentTags(), path, &error) && !warned) {
        warned = true;
        notify("Couldn't autosave: " + error, theme().warning);
    }
}

void App::restoreAutosave() {
    const std::filesystem::path path = autosavePath();
    if (path.empty() || !std::filesystem::exists(path)) return;
    std::string error;
    if (std::optional<SavedGame> saved = loadSavedGame(path, &error)) {
        loadGame(saved->game, saved->tags, "");
    } else {
        notify("The last game couldn't be restored: " + error, theme().warning);
    }
}

std::filesystem::path App::gamesFolder() const {
    const std::filesystem::path dir = appDataDirectory();
    return dir.empty() ? dir : dir / "games";
}

void App::savePath(const std::filesystem::path& path) {
    std::string error;
    if (saveGame(game_, currentTags(), path, &error)) {
        openFile_ = path;
        notify("Saved " + pathToUtf8(path.filename()), theme().success);
        explorerScanned_ = {};
    } else {
        notify("Couldn't save: " + error, theme().danger);
    }
}

void App::saveToGamesFolder() {
    if (!openFile_.empty()) {
        savePath(openFile_);
        return;
    }
    const std::filesystem::path dir = gamesFolder();
    if (dir.empty()) {
        saveFileDialog();
        return;
    }
    savePath(dir / pathFromUtf8(safeFileName(fileTimestamp() + " " + gameTitle() + ".pgn")));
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
            loadGame(Game(Board::fromFen(trimmed(*text))), {}, pathToUtf8(path.filename()));
        } catch (const std::exception& e) {
            notify(std::string("Not a valid position: ") + e.what(), theme().danger);
        }
        return;
    }
    try {
        const std::vector<PgnGame> games = parsePgn(*text);
        if (games.empty()) {
            notify(pathToUtf8(path.filename()) + " has no games in it", theme().warning);
            return;
        }
        loadGame(games[0].game, games[0].tags, pathToUtf8(path.filename()));
        openFile_ = path;
        if (games.size() > 1) {
            notify("The file has " + std::to_string(games.size()) + " games; showing the first", theme().info);
        }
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
    PgnWriteOptions options;
    options.tags = currentTags();
    options.timeControl = timeControl_;
    SDL_SetClipboardText(toPgn(game_, options).c_str());
    notify("Game copied (PGN)", theme().info);
}

void App::copyFen() {
    SDL_SetClipboardText(viewedBoard().toFen().c_str());
    notify("Position copied (FEN)", theme().info);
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
        const Board board = Board::fromFen(text);
        loadGame(Game(board), {}, "");
        notify("Set up the position from the clipboard", theme().info);
        return;
    } catch (const std::exception&) {
        // Not a FEN; try PGN.
    }
    try {
        const std::vector<PgnGame> games = parsePgn(text);
        if (!games.empty() && (!games[0].game.moves().empty() || !games[0].tags.empty())) {
            loadGame(games[0].game, games[0].tags, "");
            notify("Opened the game from the clipboard", theme().info);
            return;
        }
    } catch (const PgnError&) {
    }
    notify("The clipboard has no chess game or position (PGN or FEN)", theme().warning);
}

// ---------- Analysis ----------

void App::startReview() {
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
    if (settings_.showEvalBar || hintThinking_) return;
    analysisWorker_.cancel();
    analysisKey_ = 0;
}

void App::updateAnalysis() {
    if (!(settings_.showEvalBar || hintThinking_) || botWorker_.busy() || pendingReply_ || tutor_.checking()) return;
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
    return humanToMove() && !hintThinking_ && hintStep() != Hints::Step::Move &&
           hintsToMove().canAsk(hintKey());
}

void App::askHint() {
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
    if (!settings_.tutor || !Tutor::wantsToCheck(game_, sides_[0].human(), sides_[1].human())) return;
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
    const GameStatus s = game_.status();
    switch (s.reason) {
        case GameEndReason::Checkmate:
            return std::string("Checkmate. ") + (s.result == GameResult::WhiteWins ? "White" : "Black") + " wins";
        case GameEndReason::Stalemate: return "Draw by stalemate";
        case GameEndReason::FiftyMoveRule: return "Draw by the 50-move rule";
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
    return game_.board().sideToMove() == Color::White ? "White to move" : "Black to move";
}

int App::idleWaitMs() const {
    const bool moving = animation_ || animatedThisFrame_ || input_.dragging() || botWorker_.busy() || pendingReply_ ||
                        premove_ || reviewWorker_.busy() || hintThinking_ || tutor_.checking() || !toasts_.empty() ||
                        ImGui::IsAnyItemActive();
    if (moving) return 0;
    // The analysis updates its numbers as it deepens, and a running clock shows tenths in its last 20 seconds.
    if (settings_.showEvalBar || clockRunning()) return 100;
    return 500; // still wake now and then: the Explorer view rescans its folder
}

void App::handleEvent(const SDL_Event& event) {
    if (event.type == SDL_EVENT_DROP_FILE && event.drop.data) openPath(pathFromUtf8(event.drop.data));
}
