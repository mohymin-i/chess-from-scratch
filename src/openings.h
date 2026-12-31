// Names for openings, from a table written for this project. It goes by position and not by the moves that led there, so
// a game that gets to an opening by another move order has its name too.
#ifndef CHESS_FROM_SCRATCH_OPENINGS_H
#define CHESS_FROM_SCRATCH_OPENINGS_H

#include <cstdint>
#include <span>
#include <string_view>

struct Opening {
    std::string_view name;  // "Sicilian Defense: Najdorf Variation", in UTF-8
    std::string_view moves; // one way to get there, in SAN: "e4 c5 Nf3"
};

std::span<const Opening> openings(); // the whole table

// The opening a game went into, given the hash of every position in it so far (as from Game::positionHistory): the name
// of the last position that has one. Empty if none has.
std::string_view openingName(std::span<const std::uint64_t> positions);

#endif // CHESS_FROM_SCRATCH_OPENINGS_H
