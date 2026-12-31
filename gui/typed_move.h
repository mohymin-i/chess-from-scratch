// Moves typed on the keyboard, more forgiving than reading a file: "nf3" is a knight, "oo" castles, "e2e4" names the
// two squares. When it isn't a move, says why, in a few words.
#ifndef CHESS_FROM_SCRATCH_TYPED_MOVE_H
#define CHESS_FROM_SCRATCH_TYPED_MOVE_H

#include <optional>
#include <string>
#include <string_view>

#include "board.h"
#include "move.h"
#include "tamerlane.h"

template <typename MoveType>
struct TypedMove {
    std::optional<MoveType> move; // legal in the position
    std::string problem;          // why there's none
};

// A small "b" is the b-pawn if that can go there, and a bishop otherwise.
TypedMove<Move> readTypedMove(const Board& board, std::string_view text);
// The same in Tamerlane chess, by the names in its list of moves or by the two squares.
TypedMove<tamerlane::Move> readTypedMove(const tamerlane::Position& position, std::string_view text);

#endif // CHESS_FROM_SCRATCH_TYPED_MOVE_H
