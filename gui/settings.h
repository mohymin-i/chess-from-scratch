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

    // Layout.
    bool showSideBar = true;
    bool showPanel = true;
    int sideBarWidth = 300;
    int panelHeight = 190;
    int windowWidth = 1440;
    int windowHeight = 900;

    bool operator==(const AppSettings&) const = default;
};

std::string serializeSettings(const AppSettings& settings);
AppSettings parseSettings(std::string_view text);

// settings.ini in appDataDirectory(); empty if there's no home folder.
std::filesystem::path settingsPath();

#endif // CHESS_FROM_SCRATCH_SETTINGS_H
