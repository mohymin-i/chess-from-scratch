// The parts of the board on screen that don't need a window: where each square is drawn, and how clicks and drags
// turn into moves. Kept free of graphics code so the unit tests cover it on every platform.
#ifndef CHESS_FROM_SCRATCH_BOARD_VIEW_H
#define CHESS_FROM_SCRATCH_BOARD_VIEW_H

#include <array>
#include <optional>
#include <span>

#include "board.h"
#include "move.h"
#include "movegen.h"

// Where the board is on screen and which way up. Coordinates are in pixels, y down.
struct BoardGeometry {
    float x = 0;
    float y = 0;
    float size = 0; // the board is square
    bool flipped = false; // black at the bottom

    float squareSize() const { return size / 8; }
    // The top-left corner of a square.
    float squareX(Square sq) const;
    float squareY(Square sq) const;
    // The square under a point, or NO_SQUARE outside the board.
    Square squareAt(float px, float py) const;
};

// Click-to-move and drag-and-drop, the way chess sites handle them:
//   - Pressing on one of the mover's pieces selects it and starts dragging it.
//   - Releasing over a legal destination plays the move; anywhere else the piece snaps back and stays selected.
//   - With a piece selected, pressing on a legal destination plays the move (click-to-move).
//   - Pressing the selected piece again and releasing without moving deselects it.
//   - Pressing anywhere else deselects.
//   - A pawn reaching the last rank asks which piece to promote to before the move is played.
//   - In Chess960 the king castles by going onto its own rook, or two or more squares to where castling takes it, as in
//     standard chess. To the square next to it, it just steps there.
// Pre-moves: a move picked while the opponent is still thinking, played the moment the opponent has moved, if it's
// legal then.
//
// Where the piece on `from` might go next turn: wherever it could move on an open board (sliding pieces ignore what's
// in the way, since that may move), pawns' diagonal captures whether or not there's anything to take, and castling
// while the right to it remains. Squares holding the player's own pieces count too: one may be captured first, and
// the pre-move recaptures.
Bitboard premoveTargets(const Board& board, Square from);
// The legal move that a pre-move from `from` to `to` is now, if there is one. A promotion becomes a queen.
std::optional<Move> resolvePremove(const MoveList& legal, Square from, Square to);

class MoveInput {
public:
    enum class Outcome {
        None,             // nothing to play yet
        Move,             // move() is ready to play
        NeedsPromotion,   // ask the player, then call choosePromotion
        Premove,          // premoveFrom() to premoveTo() is ready to queue
    };

    // `legal` is the legal moves in `board`; `canMove` is false while it isn't the player's turn, in which case
    // presses only clear the selection.
    Outcome press(const Board& board, const MoveList& legal, Square sq, bool canMove);
    Outcome release(const MoveList& legal, Square sq);
    // Like press(), while it's the opponent's turn: picks up the `player`'s pieces and drops them on their
    // premoveTargets(). A later press() (once it's the player's turn) carries on as a normal move.
    Outcome pressPremove(const Board& board, Color player, Square sq);
    bool premoving() const { return premoving_; }
    // The opponent has moved, giving `board`: a piece picked up for a pre-move stays in hand for a normal move, unless
    // it was just captured.
    void carryOnAsMove(const Board& board);
    Bitboard premoveTargetsOfSelected() const { return premoveTargets_; }
    Square premoveFrom() const { return premoveFrom_; }
    Square premoveTo() const { return premoveTo_; }
    // Plays the pending promotion with the chosen piece. Returns Move if that promotion is legal.
    Outcome choosePromotion(const MoveList& legal, PieceType type);
    void cancelPromotion();
    // Forget everything (after a move from elsewhere, an undo or a new game).
    void reset();

    Square selected() const { return selected_; }
    bool dragging() const { return dragging_; }
    bool promotionPending() const { return promotionTo_ != NO_SQUARE; }
    Square promotionFrom() const { return promotionFrom_; }
    Square promotionTo() const { return promotionTo_; }
    // The move produced by the last Outcome::Move.
    Move move() const { return move_; }

    // Legal destinations of the selected piece.
    Bitboard targets(const MoveList& legal) const;

private:
    Outcome tryMove(const MoveList& legal, Square from, Square to);
    Outcome tryPremove(Square from, Square to);

    Square selected_ = NO_SQUARE;
    bool dragging_ = false;
    bool wasSelected_ = false; // the pressed piece was already selected before this press
    Square promotionFrom_ = NO_SQUARE;
    Square promotionTo_ = NO_SQUARE;
    Move move_;
    bool premoving_ = false;       // the selection is for a pre-move
    Bitboard premoveTargets_ = 0;  // of the selected piece, while premoving_
    Square premoveFrom_ = NO_SQUARE;
    Square premoveTo_ = NO_SQUARE;
};

// The round yes and no buttons shown when a move waits to be confirmed: side by side next to the move's destination,
// which they never cover. They sit just above it, or just below it on the top row, and always inside the board.
struct ConfirmButtons {
    enum class Hit { None, Accept, Cancel };

    float acceptX = 0; // the circles' centers
    float cancelX = 0;
    float y = 0;
    float radius = 0;

    Hit hit(float px, float py) const;
};
ConfirmButtons confirmButtons(const BoardGeometry& g, Square to);
// The same on any board: `sq` is the size of a square, and (squareX, squareY) the corner of the destination.
ConfirmButtons confirmButtons(float boardX, float boardY, float boardWidth, float sq, float squareX, float squareY);

// How many pieces of each type, pawn to queen, `color` has lost to captures in a game that went through these
// positions, one after each move. Counted move by move, so a game that starts with fewer pieces hasn't lost the missing
// ones, and a promoted pawn isn't lost either.
std::array<int, 5> capturedPieces(std::span<const Board> positions, Color color);

// Material difference in pawns (1, 3, 3, 5, 9), positive when white is ahead: the "+2" next to a player's name.
int materialBalance(const Board& board);

#endif // CHESS_FROM_SCRATCH_BOARD_VIEW_H
