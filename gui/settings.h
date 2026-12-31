// The app's preferences, remembered between launches (roadmap #39) in a small "key = value" file in the per-user
// app folder. Unknown keys are ignored and bad values fall back to the defaults, so a hand-edited or old file can
// never stop the app from starting.
#ifndef CHESS_FROM_SCRATCH_SETTINGS_H
#define CHESS_FROM_SCRATCH_SETTINGS_H

#include <filesystem>
#include <string>
#include <string_view>

struct AppSettings {
    // Look.
    std::string theme = "GitHub Dark";
    std::string boardStyle = "Theme"; // "Theme" uses the theme's own board colors
    std::string pieceSet = "builtin"; // a piece set's id: its folder name
    float uiScale = 1.0f;             // on top of the display's own scale, 0.75 to 2
    bool reduceMotion = false;        // the interface jumps instead of animating; progress still shows

    // Board.
    bool showCoordinates = true;
    bool showLegalMoves = true;
    bool highlightLastMove = true;
    bool animateMoves = true;
    bool autoQueen = false;
    bool premoves = true;         // move while the bot is thinking; played when it's legal
    bool confirmMoves = false;    // a move waits for a yes before it's played

    // Sound.
    bool sound = true;
    int volume = 70; // percent

    // Play.
    bool showEvalBar = false;   // analysis is opt-in, never a spoiler
    bool instantBotMoves = false; // otherwise weak bots wait a moment so their replies feel natural
    bool confirmResign = true;
    bool tutor = false;         // after a clear mistake against a bot, offer to take it back
    std::string opponent = "Corvid"; // "Human" for two players on one computer
    int color = 0;                   // 0 white, 1 black, 2 random
    std::string timeControl;         // PGN style, "300+3"; empty for no clock
    std::string customClock = "1200+10"; // the player's own, whether or not it's the one chosen
    std::string variant = "standard"; // a variantKey()
    int chess960Start = -1;           // the start position's number, or -1 for a random one each game
    int tamerlaneSetup = 0;           // a tamerlane::Setup
    bool keepGames = true;            // a game that another one replaces is saved in the games folder first

    // Playing online.
    std::string playerName;     // what the other player sees; empty until the player gives one
    int onlinePort = 29960;     // where this computer waits for the other player, when it hosts

    // Layout.
    bool showSideBar = true;
    bool showPanel = true;
    int sideBarWidth = 300;
    int panelHeight = 190;
    int windowWidth = 1440; // at 100% display scale; see fitWindow
    int windowHeight = 900;

    bool operator==(const AppSettings&) const = default;
};

std::string serializeSettings(const AppSettings& settings);
AppSettings parseSettings(std::string_view text);

struct WindowSize {
    int width = 0;
    int height = 0;
    bool operator==(const WindowSize&) const = default;
};

// The room to leave above a window for its title bar, at 100% display scale.
constexpr int TITLE_BAR_HEIGHT = 32;

// How big to open a window of width x height (at 100%) on a display with the given scale (2 for 200%): scaled up so
// its contents fit as they would at 100%, but no bigger than fits `usable`, the display without its taskbar or dock,
// under a title bar. A zero in `usable` means that side isn't known, so it isn't limited.
WindowSize fitWindow(int width, int height, float scale, WindowSize usable);

// settings.ini in appDataDirectory(); empty if there's no home folder.
std::filesystem::path settingsPath();

#endif // CHESS_FROM_SCRATCH_SETTINGS_H
