#include <algorithm>
#include <filesystem>
#include <random>
#include <string>

#include "exports.h"
#include "savegame.h"
#include "tamerlane.h"
#include "test_framework.h"

namespace fs = std::filesystem;

namespace {
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// 1. e4 e5 2. Qh5 Nc6 3. Bc4 Nf6 4. Qxf7#: Black walks into a mate.
Game scholarsMate() {
    Game game;
    for (const char* move : {"e2e4", "e7e5", "d1h5", "b8c6", "f1c4", "g8f6", "h5f7"}) CHECK(game.playUci(move, 1000));
    return game;
}

GameAnalysis reviewOf(const Game& game) {
    AnalysisSettings settings;
    settings.depth = 6;
    settings.hashMegabytes = 8;
    return analyzeGame(game, settings);
}
} // namespace

TEST(exports_reviewed_game_reads_back) {
    const Game game = scholarsMate();
    const PgnTags tags = {{"White", "Me"}, {"Black", "Pebble"}, {"Result", "*"}, {"Date", "2026.12.30"}};
    const ExportFile file = annotatedGame(game, tags, TimeControl{300'000, 0}, reviewOf(game));
    CHECK_EQ(file.name, std::string("Me vs Pebble (reviewed).pgn"));
    CHECK(has(file.text, "[%eval "));
    CHECK(has(file.text, "Blunder. "));
    CHECK(has(file.text, "[%clk "));
    const std::vector<PgnGame> back = parsePgn(file.text);
    CHECK_EQ(back.size(), std::size_t(1));
    CHECK(back[0].game.moves() == game.moves());
    CHECK_EQ(back[0].tag("Result"), std::string("1-0")); // from the game, not the stale tag
    CHECK_EQ(back[0].tag("Date"), std::string("2026.12.30"));
    CHECK(back[0].extras); // so the app never saves a plain game over it
}

TEST(exports_mistakes_are_the_players_own) {
    const Game game = scholarsMate();
    const GameAnalysis review = reviewOf(game);
    const PgnTags tags = {{"White", "Pebble"}, {"Black", "Me"}};
    const std::optional<ExportFile> mine = mistakePositions(game, tags, review, Color::Black);
    CHECK(mine.has_value());
    CHECK_EQ(mine->name, std::string("Pebble vs Me (mistakes).epd"));
    CHECK(has(mine->text, " b KQkq - "));
    CHECK(has(mine->text, "am Nf6;"));
    CHECK(!has(mine->text, " w KQkq - "));
    // A game without any.
    Game quiet;
    CHECK(quiet.playUci("e2e4"));
    CHECK(!mistakePositions(quiet, tags, reviewOf(quiet), std::nullopt).has_value());
}

TEST(exports_table_has_every_game_it_can) {
    std::random_device rd;
    const fs::path dir = fs::temp_directory_path() / ("chess-export-test-" + std::to_string(rd()) + std::to_string(rd()));
    fs::create_directories(dir);
    const PgnTags tags = {{"White", "Me"}, {"Black", "Pebble"}, {"TimeControl", "300+3"}};
    CHECK(saveGame(scholarsMate(), tags, dir / "one.pgn"));
    CHECK(writeFileAtomically(dir / "many.pgn", "[White \"A, B\"]\n\n1. e4 e5 1-0\n\n[White \"C\"]\n\n1. e4 e4 *\n\n"
                                                "[White \"D\"]\n\n1. d4 *\n"));
    CHECK(writeFileAtomically(dir / "tamerlane.pgn",
                              tamerlane::toPgn(tamerlane::Game(tamerlane::Setup::Masculine), {}, std::nullopt)));
    const GameTable table =
        gameTable({dir / "one.pgn", dir / "many.pgn", dir / "tamerlane.pgn", dir / "deleted.pgn"});
    std::error_code ec;
    fs::remove_all(dir, ec);
    CHECK_EQ(table.games, 3);
    CHECK_EQ(table.leftOut, 3); // the damaged one, Tamerlane chess, and the one that's gone
    CHECK_EQ(std::count(table.file.text.begin(), table.file.text.end(), '\n'), std::ptrdiff_t(4)); // and the header
    CHECK(has(table.file.text, "Me,Pebble,1-0,checkmate,300+3,4,"));
    CHECK(has(table.file.text, "\"A, B\""));
    CHECK_EQ(gameTable({}).games, 0);
}
