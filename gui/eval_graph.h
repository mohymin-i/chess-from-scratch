// The evaluation graph in a review: White's winning chances over the whole game, one point for the start and one after
// each move. This is the part that needs no graphics: the numbers, where they go, and which move the mouse is on.
#ifndef CHESS_FROM_SCRATCH_EVAL_GRAPH_H
#define CHESS_FROM_SCRATCH_EVAL_GRAPH_H

#include <span>
#include <string>
#include <vector>

#include "analysis.h"
#include "game.h"

// White's winning chances, 0 to 100: chances[0] at the start and chances[i] after i moves, for as many moves as the
// review has. Empty when it has none. A checkmate on the board counts as won, not as nearly won.
std::vector<float> whiteChances(const Game& game, const GameAnalysis& review);

// "White 63%, Black 37%". The two always add up to 100.
std::string chancesText(float whiteChance);

// Where the graph is on screen, in pixels, y down. White is always at the bottom, so a line going up is good for White
// whichever way up the board is.
struct EvalGraph {
    float x = 0;
    float y = 0;
    float width = 0;
    float height = 0;
    int plies = 0; // moves in the game

    float plyX(int ply) const; // the start at the left edge, the last move at the right one
    float chanceY(float whiteChance) const;
    // The position closest to a point, going by x alone, so the whole height of the graph answers. Past an end, it's
    // that end.
    int plyAt(float px) const;
    // The same, except that a mark within `radius` of the point wins. In a long game the moves are closer together than
    // a mark is wide, and the player means the mark. `marked` are the positions that have one.
    int pick(float px, float py, std::span<const float> chances, std::span<const int> marked, float radius) const;
};

#endif // CHESS_FROM_SCRATCH_EVAL_GRAPH_H
