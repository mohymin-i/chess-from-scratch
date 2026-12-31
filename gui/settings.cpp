#include "settings.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <sstream>

#include "savegame.h"

namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

bool parseBool(std::string_view v, bool& out) {
    if (v == "true" || v == "1" || v == "yes" || v == "on") {
        out = true;
        return true;
    }
    if (v == "false" || v == "0" || v == "no" || v == "off") {
        out = false;
        return true;
    }
    return false;
}

void parseInt(std::string_view v, int& out, int lo, int hi) {
    int value = 0;
    const auto [end, ec] = std::from_chars(v.data(), v.data() + v.size(), value);
    if (ec == std::errc() && end == v.data() + v.size()) out = std::clamp(value, lo, hi);
}

void parseScale(std::string_view v, float& out) {
    // Stored as a percentage so the file never depends on the locale's decimal point.
    int percent = static_cast<int>(out * 100);
    parseInt(v, percent, 75, 200);
    out = static_cast<float>(percent) / 100.0f;
}

// One line of text: no line breaks, so a value can't inject another key.
std::string oneLine(std::string_view v) {
    std::string s(v);
    std::replace(s.begin(), s.end(), '\n', ' ');
    std::replace(s.begin(), s.end(), '\r', ' ');
    return s;
}

} // namespace

std::string serializeSettings(const AppSettings& s) {
    std::ostringstream out;
    const auto b = [](bool v) { return v ? "true" : "false"; };
    out << "# Chess from Scratch settings. Delete this file to restore the defaults.\n";
    out << "theme = " << oneLine(s.theme) << '\n';
    out << "board = " << oneLine(s.boardStyle) << '\n';
    out << "pieces = " << oneLine(s.pieceSet) << '\n';
    out << "ui_scale = " << static_cast<int>(s.uiScale * 100 + 0.5f) << '\n';
    out << "reduce_motion = " << b(s.reduceMotion) << '\n';
    out << "coordinates = " << b(s.showCoordinates) << '\n';
    out << "legal_moves = " << b(s.showLegalMoves) << '\n';
    out << "last_move = " << b(s.highlightLastMove) << '\n';
    out << "animate = " << b(s.animateMoves) << '\n';
    out << "auto_queen = " << b(s.autoQueen) << '\n';
    out << "premoves = " << b(s.premoves) << '\n';
    out << "confirm_moves = " << b(s.confirmMoves) << '\n';
    out << "sound = " << b(s.sound) << '\n';
    out << "volume = " << s.volume << '\n';
    out << "eval_bar = " << b(s.showEvalBar) << '\n';
    out << "instant_bots = " << b(s.instantBotMoves) << '\n';
    out << "confirm_resign = " << b(s.confirmResign) << '\n';
    out << "tutor = " << b(s.tutor) << '\n';
    out << "opponent = " << oneLine(s.opponent) << '\n';
    out << "color = " << s.color << '\n';
    out << "time_control = " << oneLine(s.timeControl) << '\n';
    out << "custom_clock = " << oneLine(s.customClock) << '\n';
    out << "variant = " << oneLine(s.variant) << '\n';
    out << "chess960_start = " << s.chess960Start << '\n';
    out << "tamerlane_setup = " << s.tamerlaneSetup << '\n';
    out << "keep_games = " << b(s.keepGames) << '\n';
    out << "player_name = " << oneLine(s.playerName) << '\n';
    out << "online_port = " << s.onlinePort << '\n';
    out << "side_bar = " << b(s.showSideBar) << '\n';
    out << "panel = " << b(s.showPanel) << '\n';
    out << "side_bar_width = " << s.sideBarWidth << '\n';
    out << "panel_height = " << s.panelHeight << '\n';
    out << "window_width = " << s.windowWidth << '\n';
    out << "window_height = " << s.windowHeight << '\n';
    return out.str();
}

AppSettings parseSettings(std::string_view text) {
    AppSettings s;
    while (!text.empty()) {
        const std::size_t eol = text.find('\n');
        std::string_view line = text.substr(0, eol);
        text = eol == std::string_view::npos ? std::string_view() : text.substr(eol + 1);
        line = trim(line);
        if (line.empty() || line.front() == '#') continue;
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string_view key = trim(line.substr(0, eq));
        const std::string_view value = trim(line.substr(eq + 1));

        if (key == "theme") s.theme = value;
        else if (key == "board") s.boardStyle = value;
        else if (key == "pieces" && !value.empty()) s.pieceSet = value;
        else if (key == "ui_scale") parseScale(value, s.uiScale);
        else if (key == "reduce_motion") parseBool(value, s.reduceMotion);
        else if (key == "coordinates") parseBool(value, s.showCoordinates);
        else if (key == "legal_moves") parseBool(value, s.showLegalMoves);
        else if (key == "last_move") parseBool(value, s.highlightLastMove);
        else if (key == "animate") parseBool(value, s.animateMoves);
        else if (key == "auto_queen") parseBool(value, s.autoQueen);
        else if (key == "premoves") parseBool(value, s.premoves);
        else if (key == "confirm_moves") parseBool(value, s.confirmMoves);
        else if (key == "sound") parseBool(value, s.sound);
        else if (key == "volume") parseInt(value, s.volume, 0, 100);
        else if (key == "eval_bar") parseBool(value, s.showEvalBar);
        else if (key == "instant_bots") parseBool(value, s.instantBotMoves);
        else if (key == "confirm_resign") parseBool(value, s.confirmResign);
        else if (key == "tutor") parseBool(value, s.tutor);
        else if (key == "opponent") s.opponent = value;
        else if (key == "color") parseInt(value, s.color, 0, 2);
        else if (key == "time_control") s.timeControl = value;
        else if (key == "custom_clock") s.customClock = value;
        else if (key == "variant") s.variant = value;
        else if (key == "chess960_start") parseInt(value, s.chess960Start, -1, 959);
        else if (key == "tamerlane_setup") parseInt(value, s.tamerlaneSetup, 0, 2);
        else if (key == "keep_games") parseBool(value, s.keepGames);
        else if (key == "player_name") s.playerName = value;
        else if (key == "online_port") parseInt(value, s.onlinePort, 1, 65535);
        else if (key == "side_bar") parseBool(value, s.showSideBar);
        else if (key == "panel") parseBool(value, s.showPanel);
        else if (key == "side_bar_width") parseInt(value, s.sideBarWidth, 180, 600);
        else if (key == "panel_height") parseInt(value, s.panelHeight, 80, 600);
        else if (key == "window_width") parseInt(value, s.windowWidth, 640, 10000);
        else if (key == "window_height") parseInt(value, s.windowHeight, 480, 10000);
    }
    return s;
}

WindowSize fitWindow(int width, int height, float scale, WindowSize usable) {
    const auto scaled = [scale](int points) {
        return static_cast<int>(std::lround(static_cast<float>(points) * scale));
    };
    WindowSize size{scaled(width), scaled(height)};
    if (usable.width > 0) size.width = std::min(size.width, usable.width);
    if (usable.height > 0) size.height = std::min(size.height, std::max(1, usable.height - scaled(TITLE_BAR_HEIGHT)));
    return size;
}

std::filesystem::path settingsPath() {
    const std::filesystem::path dir = appDataDirectory();
    return dir.empty() ? dir : dir / "settings.ini";
}
