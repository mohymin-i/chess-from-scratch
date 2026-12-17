#include "settings.h"

#include <algorithm>
#include <charconv>
#include <sstream>

#include "savegame.h"

namespace {

// Written as "version" in the file; bumped when the meaning of a stored value changes.
//   2: the default theme became Sea Green (it was GitHub Dark).
constexpr int SETTINGS_VERSION = 2;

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
    out << "version = " << SETTINGS_VERSION << '\n';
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
    out << "sound = " << b(s.sound) << '\n';
    out << "volume = " << s.volume << '\n';
    out << "eval_bar = " << b(s.showEvalBar) << '\n';
    out << "instant_bots = " << b(s.instantBotMoves) << '\n';
    out << "confirm_resign = " << b(s.confirmResign) << '\n';
    out << "opponent = " << oneLine(s.opponent) << '\n';
    out << "color = " << s.color << '\n';
    out << "time_control = " << oneLine(s.timeControl) << '\n';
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
    int version = 1; // files from before the key was written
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

        if (key == "version") parseInt(value, version, 1, SETTINGS_VERSION);
        else if (key == "theme") s.theme = value;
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
        else if (key == "sound") parseBool(value, s.sound);
        else if (key == "volume") parseInt(value, s.volume, 0, 100);
        else if (key == "eval_bar") parseBool(value, s.showEvalBar);
        else if (key == "instant_bots") parseBool(value, s.instantBotMoves);
        else if (key == "confirm_resign") parseBool(value, s.confirmResign);
        else if (key == "opponent") s.opponent = value;
        else if (key == "color") parseInt(value, s.color, 0, 2);
        else if (key == "time_control") s.timeControl = value;
        else if (key == "side_bar") parseBool(value, s.showSideBar);
        else if (key == "panel") parseBool(value, s.showPanel);
        else if (key == "side_bar_width") parseInt(value, s.sideBarWidth, 180, 600);
        else if (key == "panel_height") parseInt(value, s.panelHeight, 80, 600);
        else if (key == "window_width") parseInt(value, s.windowWidth, 640, 10000);
        else if (key == "window_height") parseInt(value, s.windowHeight, 480, 10000);
    }
    // Every save wrote the theme, so an older file says "GitHub Dark" whether it was chosen or only the default
    // then. Taking it as the default moves everyone to the new one once; a version 2 file keeps GitHub Dark.
    if (version < 2 && s.theme == "GitHub Dark") s.theme = AppSettings{}.theme;
    return s;
}

std::filesystem::path settingsPath() {
    const std::filesystem::path dir = appDataDirectory();
    return dir.empty() ? dir : dir / "settings.ini";
}
