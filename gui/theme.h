// Colors for every part of the app (roadmap #35). The default looks like GitHub's dark mode, laid out the way VS
// Code is: activity bar, side bar, editor tabs, a bottom panel and a status bar.
#ifndef CHESS_FROM_SCRATCH_THEME_H
#define CHESS_FROM_SCRATCH_THEME_H

#include <string>
#include <vector>

#include "imgui.h"

// The colors that mean something (success to info, and the board's) come from palette.h.
struct Theme {
    std::string name;
    bool dark = true;

    // Workbench, named after the VS Code parts they color.
    ImVec4 titleBar;      // menu bar
    ImVec4 activityBar;
    ImVec4 activityIcon;
    ImVec4 activityIconActive;
    ImVec4 sideBar;
    ImVec4 editor;        // the board's background
    ImVec4 tabBar;
    ImVec4 tabActive;
    ImVec4 tabInactive;
    ImVec4 panel;         // the bottom panel and the moves column
    ImVec4 statusBar;
    ImVec4 statusText;
    ImVec4 statusItemHover;
    ImVec4 border;
    ImVec4 text;
    ImVec4 textMuted;
    ImVec4 accent;        // focus lines, links, the active tab's top edge
    ImVec4 selection;     // selected list rows (the current move)
    ImVec4 hover;         // hovered list rows
    ImVec4 input;         // text fields
    ImVec4 button;        // primary buttons (GitHub's green, VS Code's blue)
    ImVec4 buttonHover;
    ImVec4 buttonText;
    ImVec4 secondaryButton;
    ImVec4 secondaryButtonHover;
    ImVec4 success;
    ImVec4 warning;
    ImVec4 danger;
    ImVec4 info;
    float rounding = 6;   // GitHub rounds corners more than VS Code

    // Board.
    ImVec4 lightSquare;
    ImVec4 darkSquare;
    ImVec4 lastMove;      // drawn over both squares of the last move
    ImVec4 selectedSquare;
    ImVec4 legalMark;     // dots on empty destinations, rings on captures
    ImVec4 premove;
    ImVec4 check;
    ImVec4 ownArrow;      // arrows the player draws
    ImVec4 engineArrow;
    ImVec4 hintArrow;
    ImVec4 boardBorder;
    ImVec4 whitePiece;
    ImVec4 whitePieceLine;
    ImVec4 blackPiece;
    ImVec4 blackPieceLine;
    ImVec4 blackPieceDetail; // inner lines on black pieces, light so they show
};

// Board colors that can replace the theme's own.
struct BoardStyle {
    std::string name; // "Theme" keeps the theme's colors
    ImVec4 light;
    ImVec4 dark;
};

const std::vector<Theme>& builtInThemes();
const std::vector<BoardStyle>& boardStyles();
// Index into builtInThemes() by name; 0 (the default) when there's no such theme.
int findTheme(const std::string& name);
int findBoardStyle(const std::string& name);

// Sets Dear ImGui's colors and shapes from the theme. `scale` is the display's content scale.
void applyTheme(const Theme& theme);

ImU32 toU32(const ImVec4& color, float alphaScale = 1.0f);
ImVec4 withAlpha(ImVec4 color, float alpha);

#endif // CHESS_FROM_SCRATCH_THEME_H
