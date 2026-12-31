// The built-in piece set, drawn from vector shapes so it's sharp at any size and on any screen, with no image files.
// Each piece is a few filled outlines in a unit square (like a classic flat icon set), plus detail lines.
#ifndef CHESS_FROM_SCRATCH_PIECES_H
#define CHESS_FROM_SCRATCH_PIECES_H

#include "imgui.h"
#include "piece.h"
#include "piece_set.h"
#include "theme.h"

// Draws `piece` filling the square with top-left corner `at` and side `size`.
void drawPiece(ImDrawList* draw, Piece piece, ImVec2 at, float size, const Theme& theme, float alpha = 1.0f);
// The same for a piece only Tamerlane chess has.
void drawExtraPiece(ImDrawList* draw, ExtraPiece piece, Color color, ImVec2 at, float size, const Theme& theme,
                    float alpha = 1.0f);

#endif // CHESS_FROM_SCRATCH_PIECES_H
