#include "exports.h"

#include <deque>

#include "gameexport.h"
#include "savegame.h"
#include "tamerlane.h"

namespace {
std::string title(const PgnTags& tags) {
    const std::string* white = findTag(tags, "White");
    const std::string* black = findTag(tags, "Black");
    return (white ? *white : "White") + " vs " + (black ? *black : "Black");
}
} // namespace

ExportFile annotatedGame(const Game& game, const PgnTags& tags, std::optional<TimeControl> timeControl,
                         const GameAnalysis& review) {
    GameExportOptions options;
    options.tags = tagsToKeep(tags);
    options.timeControl = timeControl;
    options.analysis = &review;
    return {title(tags) + " (reviewed).pgn", exportGamePgn(game, options)};
}

std::optional<ExportFile> mistakePositions(const Game& game, const PgnTags& tags, const GameAnalysis& review,
                                           std::optional<Color> player) {
    EpdExportOptions options;
    options.id = title(tags);
    options.analysis = &review;
    options.onlyMistakes = true;
    options.player = player;
    std::string text = exportPositionsEpd(game, options);
    if (text.empty()) return std::nullopt;
    return ExportFile{title(tags) + " (mistakes).epd", std::move(text)};
}

GameTable gameTable(const std::vector<std::filesystem::path>& files) {
    GameTable table;
    std::deque<PgnGame> games; // the summaries point into it, so it must not move them
    std::vector<GameSummaryInput> rows;
    for (const std::filesystem::path& path : files) {
        const std::optional<std::string> text = readWholeFile(path);
        if (!text || tamerlane::isTamerlanePgn(*text)) {
            ++table.leftOut;
            continue;
        }
        PgnFile file = readPgn(*text);
        table.leftOut += static_cast<int>(file.problems.size());
        for (PgnGame& read : file.games) {
            const PgnGame& game = games.emplace_back(std::move(read));
            rows.push_back({&game.game, game.tags, game.timeControl, nullptr});
        }
    }
    table.games = static_cast<int>(rows.size());
    table.file = {"Games.csv", exportSummaryCsv(rows)};
    return table;
}
