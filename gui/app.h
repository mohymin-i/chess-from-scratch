// The graphical app: a VS Code style workbench around the board.
//
//   +----------------------------------------------------------------------+
//   | File  Game  View  Help                                    (menu bar) |
//   +--+-----------------+-------------------------------------+-----------+
//   |  | NEW GAME        | [ You vs Corvid ]  (tab)            | MOVES     |
//   |A | opponents       |  player strip                       | 1. e4  e5 |
//   |c | colors          |  +-------------------------------+  | 2. Nf3 ...|
//   |t | clocks          |  |            board              |  |           |
//   |i | [Start game]    |  +-------------------------------+  |           |
//   |v |                 |  player strip                       | |< < > >| |
//   |i |   (side bar)    +-------------------------------------+-----------+
//   |t |                 | PROBLEMS  ENGINE  PGN      (bottom panel)       |
//   |y |                 |                                                 |
//   +--+-----------------+-------------------------------------------------+
//   | status bar: whose move, clocks, bot thinking, theme                 |
//   +----------------------------------------------------------------------+
//
// The same workbench plays three games (variant.h). Standard chess and Chess960 share Session::game and everything built
// for it; Tamerlane chess has its own rules engine and board, in Session::tamerlane and app_tamerlane.cpp, and goes
// without the tools that rest on the standard engine: hints, the tutor, the evaluation and reviews. Playing online is in
// app_online.cpp.
//
// The side bar has four views picked from the activity bar: Explorer (saved games), Play, Review and Settings.
// Everything is also reachable from the command palette (Ctrl/Cmd+Shift+P).
#ifndef CHESS_FROM_SCRATCH_APP_H
#define CHESS_FROM_SCRATCH_APP_H

#include <SDL3/SDL.h>

#include <array>
#include <chrono>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "analysis.h"
#include "board_view.h"
#include "bot.h"
#include "exports.h"
#include "game.h"
#include "game_clock.h"
#include "game_file.h"
#include "hints.h"
#include "imgui.h"
#include "motion.h"
#include "net_link.h"
#include "online.h"
#include "pgn.h"
#include "paths.h"
#include "piece_renderer.h"
#include "piece_set.h"
#include "position_editor.h"
#include "practice.h"
#include "settings.h"
#include "sound.h"
#include "tamerlane.h"
#include "tamerlane_view.h"
#include "theme.h"
#include "tutor.h"
#include "variant.h"
#include "workers.h"

class App {
public:
    App(SDL_Window* window, AppSettings settings, float displayScale);
    ~App();

    // Builds and handles the whole interface for one frame.
    void frame();
    // Instead of frame() while the window is minimized and nothing is drawn: clocks run, bots play, and so does an
    // online game.
    void whileMinimized();
    void handleEvent(const SDL_Event& event);
    // Opens a PGN or FEN file, given by its path in UTF-8: one the app was started with.
    void openFile(const std::string& path) { openPath(pathFromUtf8(path)); }
    bool quitRequested() const { return quit_; }
    // Where the middle of a square ("e4", or "k10" in Tamerlane chess) was drawn on the last frame, in window
    // coordinates (for the input dev hook).
    std::optional<ImVec2> squareCenter(const std::string& square) const;
    // Waits for another copy of the app to join, with the game chosen in the Play view. `code` is for the dev hook;
    // otherwise it's a new random one.
    void hostOnline(std::string code = {});
    // Joins the game an invitation is for.
    void joinOnline(const std::string& invitation);
    // Saves settings and the game in progress. Called once before exit.
    void shutdown();
    // Fonts and style depend on the scale; main.cpp calls this before the first frame and after changes.
    bool needsStyleRebuild() const { return styleDirty_; }
    void rebuildStyle();
    // Runs a command-palette command by its exact name; false if there's no such command. For development and
    // scripted screenshots.
    bool runCommand(const std::string& name);
    // How long the main loop may sleep waiting for input before the next frame: 0 while something on screen moves
    // (animation, dragging, a bot thinking, spinners, fading notifications), longer when only a clock ticks or
    // nothing changes at all. Keeps an idle window from redrawing at the display's full rate.
    int idleWaitMs() const;

private:
    using Clock = std::chrono::steady_clock;

    enum class View { Explorer, Play, Review, Settings };
    enum class PanelTab { Problems, Engine, Pgn };

    struct Side {
        int bot = -1; // index into builtInBots(), or -1 for a person
        std::unique_ptr<Bot> engine;
        bool remote = false; // a person at another computer
        bool isBot() const { return bot >= 0; }
        bool human() const { return !isBot() && !remote; } // plays on this computer
    };

    struct Animation {
        Square from = NO_SQUARE;
        Square to = NO_SQUARE;
        Piece piece{PieceType::Pawn, Color::White};
        Square rookFrom = NO_SQUARE; // castling moves the rook too
        Square rookTo = NO_SQUARE;
        Clock::time_point start;
        int ply = -1; // the position it animates into
    };

    struct Arrow {
        Square from;
        Square to; // equal to `from` for a circled square
        bool operator==(const Arrow&) const = default;
    };

    struct TurnClock {
        std::array<int, 2> remaining{}; // s_.remaining, s_.turnStart and s_.clockStarted as they were
        Clock::time_point start;
        bool started = false;
    };

    // The game on the board and everything that belongs to it, in one place, so it can be set aside for another and
    // brought back.
    struct Session {
        Game game;
        std::optional<tamerlane::Game> tamerlane; // the game, if it's Tamerlane chess. `game` is then unused
        std::array<Side, 2> sides;
        std::array<std::string, 2> names; // from a loaded file; otherwise names come from the sides
        PgnTags tags;                     // the game's own details: event, date, and what an opened file said about it
        std::optional<TimeControl> timeControl;
        std::array<int, 2> remaining{}; // clock time left at the start of the current turn, ms
        Clock::time_point turnStart = Clock::now();
        bool clockStarted = false;
        std::vector<Board> positions; // positions[i] is the board after i moves
        std::vector<std::string> san; // san[i] is move i in SAN
        int viewPly = 0;
        bool flipped = false;
        bool gameOverDismissed = false;
        std::filesystem::path openFile; // the file the game came from or was saved to
        int fileGame = -1;              // which of gameFile_'s games it is, or -1
        std::string savedText;          // fileText() when the game was last read from a file or saved to one, or ""
        bool unsaved = false;           // whether it's different now
        std::optional<GameAnalysis> review;
        std::uint64_t reviewKey = 0;
        std::optional<int> botScore; // what the bot thought of its position when it last moved, in centipawns
        int botScorePly = 0;         // the number of moves in the game then
        std::array<Hints, 2> hints; // each player's
        Tutor tutor;
    };

    // The game while the board is used for something else: practicing its mistakes, or setting up a position.
    struct Aside {
        Session game;
        Clock::time_point since;
    };

    struct SetupMode {
        explicit SetupMode(const Board& start) : editor(start), before(start) {}
        PositionEditor editor;
        SetupInput input;
        std::vector<PositionEditor> undo;
        PositionEditor before; // the mouse button was pressed
        int button = 0;        // the one that was
        char fen[128] = {};    // in its text field
        bool typing = false;   // there
    };

    struct Toast {
        std::string text;
        ImVec4 color;
        Clock::time_point shown;
    };

    struct Command {
        std::string name;
        std::string shortcut;
        std::function<void()> run;
    };

    // Which game to start, and from which position.
    struct GameChoice {
        Variant variant = Variant::Standard;
        int chess960Start = -1; // -1 for a random one
        tamerlane::Setup setup = tamerlane::Setup::Masculine;
        std::optional<AnyGame> from = std::nullopt; // a game to start as this one does, whatever the rest says
    };

    // A match with another copy of the app (online.h), over a connection to it (net_link.h).
    struct Online {
        Online(OnlineSession match, std::function<void()> wake) : session(std::move(match)), link(std::move(wake)) {}
        OnlineSession session;
        NetLink link;
        std::string code;
        std::string invitation; // host: what to send the other player, once it's listening
        NetAddress address;     // guest: where the host is
        bool started = false;   // the match's game is the one on the board
        std::optional<Clock::time_point> retryAt; // guest: the connection was lost, and this is the next try
        Clock::time_point retryUntil;
    };

    // ---- Games ----
    void newGame(int opponent, int color, std::optional<TimeControl> timeControl, GameChoice choice);
    void newGameAsChosen(); // in the Play view
    // The same against the same opponent and clock, but from the position on the board, which may be an earlier one.
    void playFromHere();
    bool canPlayFromHere() const { return !aside_ && !gameFromHere().status().isOver(); }
    AnyGame gameFromHere() const; // a new one, which knows nothing of the moves that led there
    GameChoice chosenGame() const;
    std::optional<TimeControl> chosenClock() const { return newGameClock_.timeControl(); } // in the Play view
    GameChoice sameGameAgain() const; // for a rematch
    static AnyGame startOf(const GameChoice& choice);
    void rematch();
    void loadGame(const AnyGame& game, const PgnTags& tags, const std::string& source);
    // The game on the board, whichever of the three it is.
    bool playingTamerlane() const { return s_.tamerlane.has_value(); }
    AnyGame currentGame() const { return s_.tamerlane ? AnyGame(*s_.tamerlane) : AnyGame(s_.game); }
    void setGame(const AnyGame& game);
    GameStatus status() const { return s_.tamerlane ? s_.tamerlane->status() : s_.game.status(); }
    Color sideToMove() const {
        return s_.tamerlane ? s_.tamerlane->position().sideToMove() : s_.game.board().sideToMove();
    }
    int plies() const { return static_cast<int>(s_.tamerlane ? s_.tamerlane->moves().size() : s_.game.moves().size()); }
    // The name of the opening, as far as the position on the board; empty if it has none.
    std::string_view openingShown() const;
    // "12. Nf3", or "12... Nc6" for Black.
    std::string numberedMove(int ply) const;
    // Whether the engine may look at the position: not in Tamerlane chess, which it doesn't know, and not while a game
    // against another person is on, which is between the two of them.
    // Nor while practicing, where it would give the answer away, or setting up a position, which may not be one yet.
    bool analysisAllowed() const { return !s_.tamerlane && !onlineGameOn() && !aside_; }
    bool evalBarShown() const { return settings_.showEvalBar && analysisAllowed(); }
    bool botThinking() const { return botWorker_.busy() || pendingReply_ || tamerlaneWorker_.busy() || tamerlaneReply_; }
    void endGame(const std::function<void(AnyGame&)>& how); // by resigning or the clock
    void playMove(Move move, std::optional<int> thinkMs, bool animate);
    // Charges the mover's clock for a move, starts the other's, and passes the move on in an online game. False if the
    // match won't have the move now, and then it mustn't be played.
    bool finishTurn(Color mover, const std::string& move, std::optional<int> thinkMs, Clock::time_point now);
    int thinkMsAt(Clock::time_point now) const; // what a move made now is recorded as having taken
    // A move the player picked on the board: played now or, with "Confirm moves" on, shown on the board until they
    // say yes (confirmProposed) or no (cancelProposed).
    void playOrPropose(Move move, bool animate);
    void confirmProposed();
    void cancelProposed();
    void startMoveAnimation(const Board& before, Move move, int ply, Clock::time_point now);
    void cancelPendingPlay();
    void afterGameChanged(); // rebuild caches, restart engines, autosave
    void takeback();
    void resign();
    void startBotIfNeeded();
    // The colour that may queue a pre-move now: the human's, while a bot is to move. None in two-player games.
    std::optional<Color> premoveSide() const;
    void cancelPremove() { premove_.reset(); }
    // Plays the queued pre-move once it's the player's turn (and the bot's move has finished sliding in).
    void playPremoveIfReady();
    void pollWorkers();
    void updateClocks();
    int clockRemaining(Color c) const;
    bool clockRunning() const;
    bool humanToMove() const;
    bool live() const { return s_.viewPly == plies(); }
    const Board& viewedBoard() const { return s_.positions[s_.tamerlane ? 0 : s_.viewPly]; }
    void setView(int ply, bool animate);
    const PieceSet& pieceSet() const { return pieceSets_[pieceSetIndex_]; }
    // Finds the bundled and the user's piece sets again, and reloads their files.
    void scanPieceSets();
    // Switches to set `index` if it loads; otherwise says why and keeps the current one.
    void choosePieceSet(int index, bool tellUser);
    void drawPieceSetPicker();
    // Opens `folder` in the system's file browser, creating it first if needed.
    static void showFolder(const std::filesystem::path& folder);

    // The sound for move `ply` (0-based) of the game, played when it's made or stepped onto.
    void playMoveSound(int ply);
    std::string playerName(Color c) const;
    std::string gameTitle() const;
    std::string statusText() const;
    PgnTags currentTags() const;
    static PgnTags newGameTags(const std::string& event); // for a game starting now
    std::string eventName() const;
    void autosave();
    void restoreAutosave();
    // Another game is about to take this one's place: puts it in the games folder, unless it's saved already or has
    // hardly begun.
    void keepGame();
    std::uint64_t gameKey() const;

    // ---- Tamerlane chess (gui/app_tamerlane.cpp) ----
    void playTamerlaneMove(tamerlane::Move move, std::optional<int> thinkMs, bool animate);
    void proposeTamerlaneMove(tamerlane::Move move, bool animate);
    void animateTamerlaneMove(tamerlane::Move move, int ply);
    void drawTamerlaneArea(ImVec2 pos, ImVec2 size);
    void drawTamerlaneBoard(ImDrawList* draw, const TamerlaneGeometry& g);
    void handleTamerlaneInput(const TamerlaneGeometry& g);
    // What `by` has taken, as small pieces. False if that's nothing.
    bool drawTamerlaneCaptures(ImDrawList* draw, ImVec2 at, float icon, float room, Color by, const Theme& icons);
    void drawTamerlanePieceList();
    const tamerlane::Position& viewedTamerlane() const {
        return s_.tamerlane->positions()[static_cast<std::size_t>(s_.viewPly)];
    }

    // ---- Playing online (gui/app_online.cpp) ----
    bool onlineMatch() const { return online_ && online_->started && !aside_; } // the game on the board is one
    bool onlineGameOn() const { return onlineMatch() && !status().isOver(); }
    std::string onlineName() const; // the other player's
    void pollOnline();
    void showOnlineGame(); // takes over the match's game
    void endOnline(const std::string& why, ImVec4 color);
    void leaveOnline(bool resigning = true);
    // For anything that would replace the game on the board. If an online game is on, asks the player first and does
    // `then` once they agree; then this returns true. Otherwise ends any finished match and returns false.
    bool askToLeaveOnline(std::function<void()> then);
    void onlineRematch();
    // To whoever the other player is: at another computer, a bot, or someone at this one.
    void offerDraw();
    void offerDrawOnline();
    void agreeDraw();
    std::function<void()> wakeUp() const;
    void drawOnlineSection();
    // A question from the other player, or news of the connection, over their strip.
    void drawOnlineCard(ImVec2 pos, float width, float height);

    // ---- Files and clipboard ----
    bool writeGame(const std::filesystem::path& path, std::string* error) const;
    // Opens the first game in PGN text that can be read, and lists them all in the Games view if there are more. `path`
    // is empty for text that isn't from a file. Throws PgnError if there are games but none can be read. Returns how
    // many there are.
    int openPgn(const std::string& text, const std::filesystem::path& path);
    void openFromFile(int game); // one of gameFile_'s
    void cameFrom(const std::filesystem::path& path); // the game just loaded, so that's where it's saved
    void drawGameFile();
    // A position as FEN text, of whichever game it belongs to. Throws, saying what's wrong with it.
    static AnyGame positionFromText(const std::string& text);
    std::string gameText(bool times) const;
    std::string fileText() const; // what saving writes: with the clocks as they were when the turn began
    std::string textWithClocks(PgnTags tags, const std::array<int, 2>& clocks) const;
    void openFileDialog();
    // File > Export. Each asks where to put the file, or says why there's nothing to export.
    void exportAnnotatedGame();
    void exportMistakes();
    void exportGameTable();
    void exportDialog(ExportFile file);
    std::vector<std::filesystem::path> savedGameFiles() const; // PGN and FEN files in the games folder, newest first
    void writeExport(const std::filesystem::path& path, const ExportFile& file);
    void saveFileDialog();
    void openPath(const std::filesystem::path& path);
    void savePath(const std::filesystem::path& path);
    void saveToGamesFolder();
    std::filesystem::path newGameFile() const; // a name in the games folder that isn't taken; empty without a folder
    void copyPgn();
    void copyFen();
    void pasteFromClipboard();
    std::filesystem::path gamesFolder() const;

    // ---- Analysis ----
    void startReview();
    void updateAnalysis();
    // What the analysis has found about the position on the board, if anything yet. The position can change partway
    // through a frame, by a key or a move, and the results still there are then about the one before.
    std::optional<AnalysisWorker::Info> currentAnalysis() const;
    void toggleEvalBar();
    void stopUnusedAnalysis(); // unless the evaluation bar or a hint is waiting for it
    // A hint for the player to move: the piece first, then the move. The engine thinks for a moment before a new one.
    void askHint();
    bool canAskHint() const;
    void updateHint();
    void stopHint(); // gives up on the one being worked out, which then costs nothing
    const Hints& hintsToMove() const { return s_.hints[static_cast<int>(s_.game.board().sideToMove())]; }
    Hints::Step hintStep() const { return hintsToMove().step(hintKey()); }
    // Tells apart the positions of one game, and the same position reached again later: the engine judges a repeat
    // differently, since it's a step towards a draw. Taking a move back gives the same key again.
    static std::uint64_t positionKey(const Board& board, int ply) {
        return board.hash() ^ (static_cast<std::uint64_t>(ply + 1) << 48);
    }
    std::uint64_t hintKey() const { return positionKey(s_.game.board(), static_cast<int>(s_.game.moves().size())); }
    void showHintToast();
    // Tutor mode (tutor.h): the player's move is looked at before the bot gets its turn, and a clear mistake brings an
    // offer to take it back. The bot and both clocks wait until that's settled, by takeback() or playOn().
    void startTutor(const Board& before, Move move, const TurnClock& turn);
    void updateTutor();

    // ---- Practicing mistakes (app_practice.cpp) ----
    // Whose mistakes: against a bot, only the player's own; otherwise both players'.
    std::optional<Color> practicePlayer() const;
    bool hasMistakesToPractice() const; // in the review of the game on the board
    void startPractice();
    void showPracticePosition();
    void practiceMoved(Move move);
    void practiceAgain();
    void practiceShow();
    void practiceNext();
    void practiceEnter(); // the obvious next step
    void drawPracticeView();
    // Practicing and setting up a position set the game aside, with its clocks stopped, for one called `event`.
    void setAside(const std::string& event);
    void backToGame();     // if there's one to go back to
    bool busyElsewhere();  // true, and says so, while it's set aside: for what's about that game

    // ---- Setting up a position (app_setup.cpp) ----
    void startSetup();
    void playSetup(); // as a new game, against the opponent and with the clock chosen in the Play view
    void changeSetup(const std::function<void(PositionEditor&)>& how); // so that it can be undone
    void undoSetup();
    void drawSetupArea(ImVec2 pos, ImVec2 size);
    void drawSetupTray(ImVec2 pos, float width, float height, Color color, bool eraser); // the pieces to choose from
    void drawSetupSection(); // in the Play view
    void playOn();
    void toggleTutor();
    // "You used 2 hints and 1 tutor tip", for a game where either player had any help; otherwise empty.
    std::string assistanceText() const;

    // ---- Interface ----
    const Theme& theme() const;
    ImVec4 lightSquareColor() const;
    ImVec4 darkSquareColor() const;
    float px(float logical) const { return logical * scale_; }
    // Interface animations, off with the "Reduce motion" setting. Progress meters show either way.
    bool motionOn() const { return !settings_.reduceMotion; }
    bool animateMoves() const { return settings_.animateMoves && motionOn(); }
    void notify(std::string text, ImVec4 color);
    void saveSettings();

    void drawMenuBar();
    void drawActivityBar(ImVec2 pos, ImVec2 size);
    void drawSideBar(ImVec2 pos, ImVec2 size);
    void drawExplorerView();
    void drawPlayView();
    void drawReviewView();
    void drawEvalGraph(float height); // the review's: who was winning, move by move
    void drawSettingsView();
    void drawEditor(ImVec2 pos, ImVec2 size);
    // The text field for typing moves, ending at `right`, if that leaves it clear of `left`.
    // Returns where what's left of the row ends.
    float drawMoveField(float left, float right, float y, float height);
    void playTypedMove();
    void typeMove(); // puts the keyboard in that field
    void pressedEnter(); // on what's waiting for an answer: a move to confirm, the tutor's offer, or practice
    void drawMovesColumn(ImVec2 pos, ImVec2 size);
    void drawPanel(ImVec2 pos, ImVec2 size);
    void drawStatusBar(ImVec2 pos, ImVec2 size);
    void drawCommandPalette();
    void drawToasts(ImVec2 bottomRight);
    void drawModals();
    void handleShortcuts();
    void buildCommands();

    // Board area (gui/app_board.cpp).
    void drawBoardArea(ImVec2 pos, ImVec2 size);
    void drawBoard(ImDrawList* draw, const BoardGeometry& g);
    void drawSquares(ImDrawList* draw, const BoardGeometry& g);
    void drawCoordinates(ImDrawList* draw, const BoardGeometry& g);
    void drawPlayerStrip(ImDrawList* draw, ImVec2 pos, float width, float height, Color color);
    void drawEvalBar(ImDrawList* draw, ImVec2 pos, ImVec2 size);
    void drawPromotionPicker(ImDrawList* draw, const BoardGeometry& g);
    void drawConfirmButtons(ImDrawList* draw, const ConfirmButtons& b, const std::string& move);
    void drawTutorCard(const BoardGeometry& g);
    void drawGameOverCard(const BoardGeometry& g);
    void handleBoardInput(const BoardGeometry& g);
    // Arrows with different meanings differ in shape, not only in color: the player's are solid, the engine's is
    // dashed, and a hint's or the tutor's starts at a ring around the piece to move.
    enum class ArrowStyle { Solid, Dashed, FromRing };
    void drawArrow(ImDrawList* draw, const BoardGeometry& g, const Arrow& a, ImU32 color,
                   ArrowStyle style = ArrowStyle::Solid);
    // The same between the middles of two squares of size `sq`, on any board.
    static void drawArrow(ImDrawList* draw, ImVec2 from, ImVec2 to, float sq, ImU32 color, ArrowStyle style);
    void drawCheck(ImDrawList* draw, ImVec2 center, float sq); // the glow under a king in check, and its ripple
    // `text` cut to `maxWidth` with an ellipsis, at a character boundary, in the current font.
    static std::string fitText(const std::string& text, float maxWidth);

    // Small widgets.
    bool primaryButton(const char* label, ImVec2 size = ImVec2(0, 0));
    bool sectionHeader(const char* label, bool defaultOpen = true);
    // Where to draw `glide`'s highlight for `option`, whose own rectangle this frame is [min, max]. Measured from
    // `origin`, so that scrolling or moving the whole group doesn't count as the highlight moving.
    std::pair<ImVec2, ImVec2> glideTo(Glide& glide, int option, ImVec2 origin, ImVec2 min, ImVec2 max);
    // A row of chips with one chosen, like a segmented control: the chosen chip's highlight glides to the one
    // pressed. Wraps onto more lines when the chips don't fit. True when the choice changed.
    bool chipRow(const char* id, const char* const* labels, int count, int& selected, Glide& glide);
    // A placeholder for a value still loading: a rounded line `w` wide, laid out like a line of text in the current
    // font (or `lineH` tall). With motion on, a soft sheen at screen x `sheen` passes over it.
    void skeletonLine(float w, float sheen, float lineH = 0);
    void skeletonBox(ImVec2 p0, ImVec2 p1, float sheen); // the same, of any size and anywhere
    // A soft accent ring around the last item while it's being typed in, in place of a hard outline.
    void focusRing();
    // Dear ImGui's checkbox, except that the tick springs in when ticked. True when it was clicked.
    bool checkbox(const char* label, bool& value);
    // A button for what can't be undone: true once it has been held down for a moment, filling up as it's held.
    // Letting go early shows `hint` ("Hold to resign"), which is also its tooltip.
    bool holdButton(const char* label, const char* hint, HoldToConfirm& hold);
    void sideBarTitle(const char* title);

    // ---- State ----
    SDL_Window* window_;
    AppSettings settings_;
    float displayScale_ = 1;
    WindowSize openedSize_; // the window's size at launch
    float scale_ = 1; // displayScale_ * settings_.uiScale
    bool styleDirty_ = true;
    bool quit_ = false;
    ImFont* uiFont_ = nullptr;
    ImFont* monoFont_ = nullptr;

    Session s_;
    std::optional<Aside> aside_;        // while practicing or setting up a position
    std::optional<Practice> practice_;
    std::optional<SetupMode> setup_;
    bool gameOverCardShown_ = false; // last frame, so its pop starts when it appears
    double gameOverShownAt_ = -1e9;  // ImGui time
    int checkRipplePly_ = -1;        // the position in check whose ripple has been started, or -1
    double checkRippleAt_ = -1e9;
    bool resignConfirm_ = false;
    bool drawConfirm_ = false;
    bool openShortcuts_ = false; // popups are opened at the root ID scope, not from inside a menu
    bool openAbout_ = false;
    int promotionFrame_ = -1;    // the frame the promotion picker opened on, whose click it must ignore

    char moveText_[24] = {};    // being typed
    std::string moveProblem_;   // with what was typed last
    bool moveFieldUsed_ = false; // it has the keyboard, or had when it was last on screen, and will again
    bool focusMoveField_ = false;
    int moveFieldFrame_ = -1;    // the last one it was drawn on
    MoveInput input_;
    std::optional<BoardGeometry> lastBoard_; // as drawn on the last frame, or lastTamerlane_
    std::optional<TamerlaneGeometry> lastTamerlane_;
    TamerlaneInput tamerlaneInput_;
    std::optional<tamerlane::Move> tamerlaneProposed_;
    struct TamerlaneAnimation {
        tamerlane::Move move;
        Clock::time_point start;
        int ply = -1;
    };
    std::optional<TamerlaneAnimation> tamerlaneAnimation_;
    std::vector<tamerlane::Move> tamerlaneArrows_; // from a square to another, or itself for a circle
    tamerlane::Square tamerlaneArrowStart_ = tamerlane::NO_SQUARE;
    struct Premove {
        Square from = NO_SQUARE;
        Square to = NO_SQUARE;
    };
    std::optional<Premove> premove_;
    std::optional<Move> proposed_; // picked but not played yet: waiting for the player's yes
    Board proposedBoard_;          // the position it would lead to, shown meanwhile
    double proposedAt_ = -1e9;     // ImGui time its buttons appear
    std::optional<Animation> animation_;
    std::vector<Arrow> arrows_;
    Square arrowStart_ = NO_SQUARE;
    ImVec2 dragOffset_{0, 0};

    SoundPlayer sound_;
    PieceRenderer pieces_{SDL_GetRenderer(window_)};
    std::vector<PieceSet> pieceSets_; // the built-in set first
    int pieceSetIndex_ = 0;
    std::optional<int> pendingPieceSet_; // chosen this frame, switched to at the start of the next
    bool rescanPieceSets_ = false;
    BotWorker botWorker_;
    TamerlaneBotWorker tamerlaneWorker_;
    std::optional<TamerlaneBotWorker::Reply> tamerlaneReply_;
    std::uint64_t ticket_ = 1; // bumped whenever the game changes under a thinking bot
    std::optional<BotWorker::Reply> pendingReply_;
    Clock::time_point botStarted_;

    AnalysisWorker analysisWorker_;
    std::uint64_t analysisKey_ = 0;
    ReviewWorker reviewWorker_;
    double reviewShownAt_ = -1e9; // ImGui time the latest review arrived, as its results fade up
    bool hintThinking_ = false;
    Clock::time_point hintAsked_;
    double hintShownAt_ = -1e9; // ImGui time, for its fade
    TutorWorker tutorWorker_;
    TurnClock turnBefore_;       // the turn the move being looked at was played in, for taking it back
    double tutorShownAt_ = -1e9; // ImGui time the offer appears

    View view_ = View::Play;
    PanelTab panelTab_ = PanelTab::Problems;
    bool focusPanelTab_ = false;
    std::unique_ptr<Online> online_;
    bool onlinePaused_ = false; // the other player is away, so the clocks wait
    char joinText_[160] = {};
    char nameText_[41] = {};
    std::function<void()> leaveThen_; // what the player wanted to do instead of the online game
    bool openLeave_ = false;

    int newGameVariant_ = 0;
    Glide newGameVariantGlide_;
    Glide tamerlaneSetupGlide_;
    int newGameOpponent_ = 2;
    int newGameColor_ = 0;
    ClockChoice newGameClock_;
    Glide newGameColorGlide_;
    Glide onlineColorGlide_;
    Glide newGameClockGlide_;
    Glide setupSideGlide_;
    Glide setupEnPassantGlide_;
    Glide opponentGlide_{Glide::Curve::EaseOut};
    Glide activityGlide_{Glide::Curve::EaseOut};
    Glide panelTabGlide_;
    Glide moveGlide_{Glide::Curve::EaseOut};
    HoldToConfirm resignHold_;
    HoldToConfirm restoreDefaultsHold_;
    std::unordered_map<ImGuiID, CheckMark> checkMarks_; // by the checkbox's ImGui ID
    std::unordered_map<ImGuiID, Follow> leans_;         // by the primary button's ImGui ID
    bool animatedThisFrame_ = false; // a widget drew a step of its motion, so the next frame comes straight away

    bool paletteOpen_ = false;
    bool paletteJustOpened_ = false;
    double paletteOpenedAt_ = -1e9; // ImGui time, for its entrance
    double modalOpenedAt_ = -1e9;
    char paletteQuery_[128] = {};
    int paletteSelection_ = 0;
    std::vector<Command> commands_;

    std::deque<Toast> toasts_;
    std::vector<std::filesystem::path> explorerFiles_;
    std::optional<GameFile> gameFile_; // the last file opened with more than one game
    char gameFileSearch_[80] = {};
    bool scrollToGame_ = false; // to the open one, in the list of them
    Clock::time_point explorerScanned_;

    std::mutex dialogMutex_;
    std::optional<std::filesystem::path> dialogOpen_;
    std::optional<std::filesystem::path> dialogSave_;
    std::optional<std::pair<std::filesystem::path, ExportFile>> dialogExport_; // where to, and what
    std::string windowTitle_;
};

#endif // CHESS_FROM_SCRATCH_APP_H
