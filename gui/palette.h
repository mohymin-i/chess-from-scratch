// The colors that mean something, for every theme: the board and what's drawn on it, and the colors of success,
// warnings and errors. theme.h has the rest of each theme. These are kept apart, free of graphics code, so the unit
// tests can check on every platform that each one can be seen and told from the others.
#ifndef CHESS_FROM_SCRATCH_PALETTE_H
#define CHESS_FROM_SCRATCH_PALETTE_H

#include <string>
#include <string_view>
#include <vector>

#include "contrast.h"

struct Palette {
    const char* theme;
    bool colorBlind; // made to be told apart with red-green color blindness too

    Rgba panel; // the panels' background, which the next four are written on
    Rgba success;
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

#endif // CHESS_FROM_SCRATCH_PALETTE_H
