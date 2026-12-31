#include "eval_graph.h"
#include "test_framework.h"

namespace {
bool near(float a, float b) { return a > b - 0.01f && a < b + 0.01f; }

GameAnalysis reviewOf(const Game& game) {
    AnalysisSettings settings;
    settings.depth = 6;
    settings.hashMegabytes = 8;
    return analyzeGame(game, settings);
}

// A review with these win chances after each move, from the mover's point of view, starting level.
GameAnalysis reviewWith(std::initializer_list<double> after) {
    GameAnalysis review;
    double before = 50;
    for (const double chance : after) {
        MoveAnalysis move;
        move.winChanceBefore = before;
        move.winChanceAfter = chance;
        review.moves.push_back(move);
        before = 100 - chance;
    }
    return review;
}

Game played(Game game, std::initializer_list<const char*> moves) {
    for (const char* move : moves) CHECK(game.playUci(move));
    return game;
}
} // namespace

TEST(eval_graph_shows_whites_chances_whoever_moved) {
    const Game game = played(Game(), {"e2e4", "e7e5", "g1f3"});
    const std::vector<float> chances = whiteChances(game, reviewWith({55, 40, 62}));
    CHECK_EQ(chances.size(), std::size_t(4));
    CHECK(near(chances[0], 50));
    CHECK(near(chances[1], 55));
    CHECK(near(chances[2], 60)); // 40 for Black
    CHECK(near(chances[3], 62));
}

TEST(eval_graph_of_a_game_black_begins) {
    const Game game = played(Game(Board::fromFen("4k3/4p3/8/8/8/8/4P3/4K3 b - - 0 1")), {"e7e5", "e2e4"});
    const std::vector<float> chances = whiteChances(game, reviewWith({70, 25}));
    CHECK_EQ(chances.size(), std::size_t(3));
    CHECK(near(chances[1], 30));
    CHECK(near(chances[2], 25));
}

TEST(eval_graph_covers_only_what_was_reviewed) {
    const Game game = played(Game(), {"e2e4", "e7e5", "g1f3"});
    CHECK(whiteChances(game, GameAnalysis{}).empty());
    CHECK(whiteChances(Game(), GameAnalysis{}).empty());
    CHECK_EQ(whiteChances(game, reviewWith({55, 40})).size(), std::size_t(3));
}

TEST(eval_graph_ends_at_the_edge_after_a_checkmate) {
    const Game whiteWins = played(Game(), {"e2e4", "e7e5", "d1h5", "b8c6", "f1c4", "g8f6", "h5f7"});
    const std::vector<float> up = whiteChances(whiteWins, reviewOf(whiteWins));
    CHECK_EQ(up.size(), whiteWins.moves().size() + 1);
    CHECK(near(up.back(), 100));
    CHECK(up[6] > 90);            // after 3... Nf6, which allows it
    CHECK(up[5] < up[6]);         // and it was Black's mistake
    const Game blackWins = played(Game(), {"f2f3", "e7e5", "g2g4", "d8h4"});
    CHECK(near(whiteChances(blackWins, reviewOf(blackWins)).back(), 0));

    // Giving up isn't a checkmate: the position stays what it was.
    Game resigned = played(Game(), {"e2e4", "e7e5"});
    resigned.resign(Color::White);
    const float last = whiteChances(resigned, reviewOf(resigned)).back();
    CHECK(last > 40 && last < 65);
}

TEST(eval_graph_chances_add_up_to_100) {
    CHECK_EQ(chancesText(50), std::string("White 50%, Black 50%"));
    CHECK_EQ(chancesText(62.5f), std::string("White 63%, Black 37%"));
    CHECK_EQ(chancesText(0), std::string("White 0%, Black 100%"));
    CHECK_EQ(chancesText(120), std::string("White 100%, Black 0%"));
}

TEST(eval_graph_places_moves_from_edge_to_edge) {
    const EvalGraph g{10, 20, 200, 80, 4};
    CHECK(near(g.plyX(0), 10));
    CHECK(near(g.plyX(2), 110));
    CHECK(near(g.plyX(4), 210));
    CHECK(near(g.chanceY(100), 20)); // White winning is at the top
    CHECK(near(g.chanceY(50), 60));
    CHECK(near(g.chanceY(0), 100));
    const EvalGraph empty{10, 20, 200, 80, 0};
    CHECK(near(empty.plyX(0), 10));
    CHECK_EQ(empty.plyAt(150), 0);
}

TEST(eval_graph_finds_the_move_under_the_mouse) {
    const EvalGraph g{10, 20, 200, 80, 4};
    for (int ply = 0; ply <= 4; ++ply) CHECK_EQ(g.plyAt(g.plyX(ply)), ply);
    CHECK_EQ(g.plyAt(34), 0);
    CHECK_EQ(g.plyAt(36), 1); // past halfway between two
    CHECK_EQ(g.plyAt(-500), 0);
    CHECK_EQ(g.plyAt(5000), 4);
}

TEST(eval_graph_prefers_a_mark_the_mouse_is_on) {
    const EvalGraph g{0, 0, 200, 100, 200}; // a pixel a move
    std::vector<float> chances(201, 50.0f);
    chances[100] = 20;
    const std::vector<int> marked = {100, 104};
    CHECK_EQ(g.pick(103, 79, chances, marked, 5), 100); // on the first mark, at the bottom
    CHECK_EQ(g.pick(103, 51, chances, marked, 5), 104); // on the second
    CHECK_EQ(g.pick(103, 10, chances, marked, 5), 103); // on neither
    CHECK_EQ(g.pick(103, 79, chances, {}, 5), 103);
    const std::vector<int> stale = {-1, 500};
    CHECK_EQ(g.pick(103, 79, chances, stale, 5), 103);
}
