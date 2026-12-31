// What File > Export writes, for other chess programs and spreadsheets (gameexport.h has the formats). The app picks
// the file and writes it.
#ifndef CHESS_FROM_SCRATCH_EXPORTS_H
#define CHESS_FROM_SCRATCH_EXPORTS_H

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "analysis.h"
#include "game.h"
#include "pgn.h"

struct ExportFile {
    std::string name; // suggested, with its extension
    std::string text;
};

// The game with its review written in: an evaluation after every move, and the better line where one was missed.
ExportFile annotatedGame(const Game& game, const PgnTags& tags, std::optional<TimeControl> timeControl,
                         const GameAnalysis& review);

// The positions a review found mistakes in, one EPD line each with the move to find: `player`'s, or everyone's.
// nullopt if there are none.
std::optional<ExportFile> mistakePositions(const Game& game, const PgnTags& tags, const GameAnalysis& review,
                                           std::optional<Color> player);

// A table of every game in these PGN files, one row each. Games it can't include (Tamerlane chess, which has other
// pieces and rules, or damaged ones) are counted in `leftOut`.
struct GameTable {
    ExportFile file;
    int games = 0;
    int leftOut = 0;
};
GameTable gameTable(const std::vector<std::filesystem::path>& files);

#endif // CHESS_FROM_SCRATCH_EXPORTS_H
