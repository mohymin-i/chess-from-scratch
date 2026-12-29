// The Tamerlane chess board on screen, without the drawing: where its squares are, how clicks and drags turn into moves,
// and what to tell a player about each piece. The counterpart of board_view.h.
#ifndef CHESS_FROM_SCRATCH_TAMERLANE_VIEW_H
#define CHESS_FROM_SCRATCH_TAMERLANE_VIEW_H

#include <optional>
#include <string>

#include "tamerlane.h"

// The board is 11 squares wide and 10 high, with a column on each side that holds nothing but a citadel.
struct TamerlaneGeometry {
    static constexpr int COLUMNS = tamerlane::FILES + 2;
    static constexpr int ROWS = tamerlane::RANKS;

    float x = 0; // the corner of the whole area, with the citadels' columns
    float y = 0;
    float square = 0;
    bool flipped = false;

    float width() const { return square * COLUMNS; }
    float height() const { return square * ROWS; }
    float squareX(tamerlane::Square sq) const;
    float squareY(tamerlane::Square sq) const;
    // The square under a point, or NO_SQUARE outside the board: most of the citadels' columns are outside.
    tamerlane::Square squareAt(float px, float py) const;
};

// Click to move and drag and drop, as in MoveInput. No move needs a choice of promotion here.
class TamerlaneInput {
public:
    std::optional<tamerlane::Move> press(const tamerlane::Position& position, const tamerlane::MoveList& legal,
                                         tamerlane::Square sq, bool canMove);
    std::optional<tamerlane::Move> release(const tamerlane::MoveList& legal, tamerlane::Square sq);
    void reset();

    tamerlane::Square selected() const { return selected_; }
    bool dragging() const { return dragging_; }

private:
    std::optional<tamerlane::Move> tryMove(const tamerlane::MoveList& legal, tamerlane::Square to);

    tamerlane::Square selected_ = tamerlane::NO_SQUARE;
    bool dragging_ = false;
    bool wasSelected_ = false;
};

// "Giraffe: one square diagonally, then at least three straight on", for a tooltip.
std::string describePiece(const tamerlane::Position& position, tamerlane::Square sq);
// How a kind of piece moves, as a sentence without its name.
std::string howItMoves(tamerlane::Kind kind);

#endif // CHESS_FROM_SCRATCH_TAMERLANE_VIEW_H
