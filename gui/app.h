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
#include "game.h"
#include "hints.h"
#include "imgui.h"
#include "motion.h"
#include "pgn.h"
#include "piece_renderer.h"
#include "piece_set.h"
#include "settings.h"
#include "sound.h"
#include "theme.h"
#include "tutor.h"
#include "workers.h"

class App {
public:
    App(SDL_Window* window, AppSettings settings, float displayScale);
    ~App();

    // Builds and handles the whole interface for one frame.
    void frame();
    void handleEvent(const SDL_Event& event);
    bool quitRequested() const { return quit_; }
    // Where the middle of `sq` was drawn on the last frame, in window coordinates (for the input dev hook).
    std::optional<ImVec2> squareCenter(Square sq) const;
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
        bool human() const { return bot < 0; }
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
        std::array<int, 2> remaining{}; // remaining_, turnStart_ and clockStarted_ as they were
        Clock::time_point start;
        bool started = false;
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

    // ---- Games ----
    void newGame(int opponent, int color, std::optional<TimeControl> timeControl);
    void rematch();
    void loadGame(const Game& game, const PgnTags& tags, const std::string& source);
    void playMove(Move move, std::optional<int> thinkMs, bool animate);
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
    bool live() const { return viewPly_ == static_cast<int>(game_.moves().size()); }
    const Board& viewedBoard() const { return positions_[viewPly_]; }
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
    void autosave();
    void restoreAutosave();
    std::uint64_t gameKey() const;

    // ---- Files and clipboard ----
    void openFileDialog();
    void saveFileDialog();
    void openPath(const std::filesystem::path& path);
    void savePath(const std::filesystem::path& path);
    void saveToGamesFolder();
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
    const Hints& hintsToMove() const { return hints_[static_cast<int>(game_.board().sideToMove())]; }
    Hints::Step hintStep() const { return hintsToMove().step(hintKey()); }
    // Tells apart the positions of one game, and the same position reached again later: the engine judges a repeat
    // differently, since it's a step towards a draw. Taking a move back gives the same key again.
    static std::uint64_t positionKey(const Board& board, int ply) {
        return board.hash() ^ (static_cast<std::uint64_t>(ply + 1) << 48);
    }
    std::uint64_t hintKey() const { return positionKey(game_.board(), static_cast<int>(game_.moves().size())); }
    void showHintToast();
    // Tutor mode (tutor.h): the player's move is looked at before the bot gets its turn, and a clear mistake brings an
    // offer to take it back. The bot and both clocks wait until that's settled, by takeback() or playOn().
    void startTutor(const Board& before, Move move, const TurnClock& turn);
    void updateTutor();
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
    void drawSettingsView();
    void drawEditor(ImVec2 pos, ImVec2 size);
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
    void drawPlayerStrip(ImDrawList* draw, ImVec2 pos, float width, float height, Color color);
    void drawEvalBar(ImDrawList* draw, ImVec2 pos, ImVec2 size);
    void drawPromotionPicker(ImDrawList* draw, const BoardGeometry& g);
    void drawConfirmButtons(ImDrawList* draw, const BoardGeometry& g);
    void drawTutorCard(const BoardGeometry& g);
    void drawGameOverCard(const BoardGeometry& g);
    void handleBoardInput(const BoardGeometry& g);
    // Arrows with different meanings differ in shape, not only in color: the player's are solid, the engine's is
    // dashed, and a hint's or the tutor's starts at a ring around the piece to move.
    enum class ArrowStyle { Solid, Dashed, FromRing };
    void drawArrow(ImDrawList* draw, const BoardGeometry& g, const Arrow& a, ImU32 color,
                   ArrowStyle style = ArrowStyle::Solid);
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

    Game game_;
    std::array<Side, 2> sides_;
    std::array<std::string, 2> names_; // from a loaded file; otherwise names come from the sides
    std::string event_ = "Casual game";
    std::optional<TimeControl> timeControl_;
    std::array<int, 2> remaining_{};  // clock time left at the start of the current turn, ms
    Clock::time_point turnStart_ = Clock::now();
    bool clockStarted_ = false;
    std::vector<Board> positions_;     // positions_[i] is the board after i moves
    std::vector<std::string> san_;     // san_[i] is move i in SAN
    int viewPly_ = 0;
    bool flipped_ = false;
    bool gameOverDismissed_ = false;
    bool gameOverCardShown_ = false; // last frame, so its pop starts when it appears
    double gameOverShownAt_ = -1e9;  // ImGui time
    int checkRipplePly_ = -1;        // the position in check whose ripple has been started, or -1
    double checkRippleAt_ = -1e9;
    bool resignConfirm_ = false;
    bool openShortcuts_ = false; // popups are opened at the root ID scope, not from inside a menu
    bool openAbout_ = false;
    int promotionFrame_ = -1;    // the frame the promotion picker opened on, whose click it must ignore
    std::filesystem::path openFile_; // the file the game came from or was saved to

    MoveInput input_;
    std::optional<BoardGeometry> lastBoard_; // as drawn on the last frame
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
    std::uint64_t ticket_ = 1; // bumped whenever the game changes under a thinking bot
    std::optional<BotWorker::Reply> pendingReply_;
    Clock::time_point botStarted_;
    SearchResult lastBotSearch_;

    AnalysisWorker analysisWorker_;
    std::uint64_t analysisKey_ = 0;
    ReviewWorker reviewWorker_;
    std::optional<GameAnalysis> review_;
    double reviewShownAt_ = -1e9; // ImGui time the latest review arrived, as its results fade up
    std::uint64_t reviewKey_ = 0;
    std::array<Hints, 2> hints_; // each player's
    bool hintThinking_ = false;
    Clock::time_point hintAsked_;
    double hintShownAt_ = -1e9; // ImGui time, for its fade
    Tutor tutor_;
    TutorWorker tutorWorker_;
    TurnClock turnBefore_;       // the turn the move being looked at was played in, for taking it back
    double tutorShownAt_ = -1e9; // ImGui time the offer appears

    View view_ = View::Play;
    PanelTab panelTab_ = PanelTab::Problems;
    bool focusPanelTab_ = false;
    int newGameOpponent_ = 2;
    int newGameColor_ = 0;
    int newGameClock_ = 0;
    Glide newGameColorGlide_;
    Glide newGameClockGlide_;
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
    Clock::time_point explorerScanned_;

    std::mutex dialogMutex_;
    std::optional<std::filesystem::path> dialogOpen_;
    std::optional<std::filesystem::path> dialogSave_;
    std::string windowTitle_;
};

#endif // CHESS_FROM_SCRATCH_APP_H
