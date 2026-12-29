// The colors that mean something, for every theme: the board and what's drawn on it, and the colors of success,
// warnings and errors. theme.h has the rest of each theme. These are kept apart, free of graphics code, so the unit
// tests can check on every platform that each one can be seen and told from the others.
#ifndef CHESS_FROM_SCRATCH_PALETTE_H
#define CHESS_FROM_SCRATCH_PALETTE_H

#include <string>
#include <string_view>
#include <vector>

#include "contrast.h"
#include "settings.h"

struct Palette {
    const char* theme;
    bool colorBlind; // made to be told apart with red-green color blindness too

    Rgba panel; // the bottom panel's and the moves' background
    Rgba sideBar;
    Rgba textMuted; // secondary text, on either of those and on a selected row
    Rgba selection; // drawn over the side bar or the panel, behind the selected row
    Rgba success;   // this and the next three are written on the panel
    Rgba warning; // mistakes, in a review
    Rgba danger;  // blunders
    Rgba info;    // inaccuracies

    Rgba lightSquare;
    Rgba darkSquare;
    Rgba lastMove; // drawn over both squares of the last move
    Rgba selectedSquare;
    Rgba legalMark; // dots on empty destinations, rings on captures
    Rgba premove;   // its first square and its targets; its second square is tinted a little more
    Rgba check;     // a glow under the king
    Rgba ownArrow;  // arrows the player draws
    Rgba engineArrow;
    Rgba hintArrow;
};

// Board colors that can replace the theme's own.
struct SquareColors {
    const char* name; // "Theme" keeps the theme's colors
    Rgba light;
    Rgba dark;
};

const std::vector<Palette>& palettes();
const std::vector<SquareColors>& squareColors();
// The theme's palette; the first (the default theme's) when there's no such theme.
const Palette& findPalette(std::string_view theme);
// The squares the player sees: the board style's, or the theme's own for "Theme" and for names there's no style for.
SquareColors squaresOf(const Palette& palette, const std::string& boardStyle);

// Everything that's drawn on the board to tell the player something.
enum class Highlight { LastMove, SelectedSquare, LegalMoves, Premove, Check, OwnArrow, EngineArrow, Hint };

struct FaintHighlight {
    Highlight highlight;
    bool onLight; // hard to see on the light squares
    bool onDark;
};
// The highlights that are hard to see on those squares, for someone with that color vision.
std::vector<FaintHighlight> faintHighlights(const Palette& palette, const SquareColors& squares,
                                            Vision vision = Vision::Typical);

// What to tell a player whose theme and board hide a highlight, such as "Legal move dots are hard to see on the dark
// squares." Empty when there's nothing to say. Highlights turned off in the settings don't count. A color-blind-
// friendly theme is judged for every kind of color vision, the others for typical vision only.
std::string contrastWarning(const AppSettings& settings);
std::string contrastWarning(const Palette& palette, const AppSettings& settings);

#endif // CHESS_FROM_SCRATCH_PALETTE_H
