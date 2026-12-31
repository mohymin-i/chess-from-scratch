// Chess960 (Fischer Random Chess): standard chess, except that the pieces on the back rank start in one of 960 orders.
// The bishops stand on opposite colors and the king between the rooks, and Black mirrors White. After castling, the king
// and rook stand where they would in standard chess. The engine plays it as it plays standard chess; see
// Board::isChess960() for how castling differs.
#ifndef CHESS_FROM_SCRATCH_CHESS960_H
#define CHESS_FROM_SCRATCH_CHESS960_H

#include <optional>
#include <string>
#include <string_view>

#include "board.h"

inline constexpr int NUM_CHESS960_POSITIONS = 960;
inline constexpr int CHESS960_STANDARD_POSITION = 518; // RNBQKBNR, the usual one

// The PGN Variant tag this app writes, and whether a file's tag is one of the names other programs use.
inline constexpr std::string_view CHESS960_TAG = "Chess960";
bool isChess960Tag(std::string_view variant);

// White's back rank in start position `number` (0-959, in the usual numbering), from the a-file: "RNBQKBNR" is 518.
// Throws std::out_of_range for any other number.
std::string chess960BackRank(int number);
// The start position itself, with all castling rights.
Board chess960Start(int number);
// Which start position `board` is, or nullopt if it isn't one.
std::optional<int> chess960Number(const Board& board);

#endif // CHESS_FROM_SCRATCH_CHESS960_H
