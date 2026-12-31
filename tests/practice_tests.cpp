#include "pgn.h"
#include "practice.h"
#include "test_framework.h"

namespace {
using Step = Practice::Step;

// 1. e4 e5 2. Qh5 Nc6 3. Bc4 Nf6?? 4. Qxf7#: Black had to deal with the threat.
Game scholarsMate() {
    Game game;
    for (const char* move : {"e2e4", "e7e5", "d1h5", "b8c6", "f1c4", "g8f6", "h5f7"}) CHECK(game.playUci(move));
    return game;
}

GameAnalysis reviewOf(const Game& game) {
    AnalysisSettings settings;
    settings.depth = 8;
    settings.hashMegabytes = 8;
    return analyzeGame(game, settings);
}

// Tries `text` in the current position, asking the engine if that's needed, as the app does.
Step tryMove(Practice& practice, const char* text) {
    Game game = practice.position().game;
    const std::optional<Move> move = moveFromUci(game.board(), text);
    CHECK(move.has_value() && game.play(*move));
    if (practice.attempt(*move, game)) {
        CHECK(practice.step() == Step::Judging);
        Searcher searcher(8);
        SearchLimits limits;
        limits.maxDepth = 8;
        practice.judge(*analyzeLastMove(searcher, game, limits));
    }
    return practice.step();
}
} // namespace

TEST(practice_picks_the_players_mistakes_with_the_moves_before_them) {
    const Game game = scholarsMate();
    const GameAnalysis review = reviewOf(game);
    const std::vector<PracticePosition> black = practicePositions(game, review, Color::Black);
    CHECK_EQ(black.size(), std::size_t(1));
    CHECK_EQ(toUci(black[0].played), std::string("g8f6"));
    CHECK(black[0].quality == MoveQuality::Blunder);
    CHECK_EQ(black[0].game.moves().size(), std::size_t(5));
    CHECK(black[0].game.board().sideToMove() == Color::Black);
    CHECK(black[0].best != black[0].played);
    CHECK(practicePositions(game, review, std::nullopt).size() >= black.size());
    CHECK(practicePositions(Game(), GameAnalysis{}, std::nullopt).empty());
}

TEST(practice_any_good_move_counts) {
    const Game game = scholarsMate();
    const std::vector<PracticePosition> positions = practicePositions(game, reviewOf(game), Color::Black);
    // Three different ways to stop the mate and keep the pawn.
    for (const char* move : {"d8e7", "g7g6", "d8f6"}) {
        Practice practice(positions);
        CHECK(tryMove(practice, move) == Step::Solved);
        CHECK_EQ(practice.solvedAtOnce(), 1);
    }
    // The mistake again, and another move that allows the mate.
    Practice practice(positions);
    CHECK(tryMove(practice, "g8f6") == Step::Missed);
    CHECK(!practice.verdict().has_value());
    practice.again();
    CHECK(tryMove(practice, "a7a6") == Step::Missed);
    CHECK(practice.verdict().has_value());
    practice.again();
    CHECK(tryMove(practice, "g7g6") == Step::Solved);
    CHECK_EQ(practice.solvedAtOnce(), 0); // not with the first move
}

// The mistake came right after a third repetition nobody claimed: the position isn't over, so there's a move to find.
TEST(practice_after_an_unclaimed_draw) {
    const Game game = parsePgn("1. e4 e5 2. Bc4 Nc6 3. Qh5 Qe7 4. Qd1 Qd8 5. Qh5 Qe7 6. Qd1 Qd8 7. Qh5 Nf6 "
                               "8. Qxf7# 1-0").at(0).game;
    const std::vector<PracticePosition> positions = practicePositions(game, reviewOf(game), Color::Black);
    CHECK(!positions.empty());
    if (positions.empty()) return;
    CHECK_EQ(toUci(positions.back().played), std::string("g8f6"));
    CHECK_EQ(positions.back().game.moves().size(), std::size_t(13));
    CHECK(!positions.back().game.status().isOver());
    Practice practice({positions.back()});
    CHECK(tryMove(practice, "g7g6") == Step::Solved);
}

TEST(practice_goes_through_every_position) {
    const auto quality = MoveQuality::Mistake;
    Game mate;
    for (const char* move : {"f2f3", "e7e5", "g2g4"}) CHECK(mate.playUci(move));
    const Move a = *moveFromUci(Board(), "e2e4");
    const Move b = *moveFromUci(Board(), "a2a3");
    Practice practice({{Game(), b, a, quality}, {mate, Move(), Move(), quality}, {Game(), b, a, quality}});
    CHECK_EQ(practice.size(), 3);
    CHECK(tryMove(practice, "e2e4") == Step::Solved); // the best move needs no judging
    practice.show(); // too late to give up
    CHECK(practice.step() == Step::Solved);
    practice.next();
    CHECK_EQ(practice.index(), 1);
    CHECK(tryMove(practice, "d8h4") == Step::Solved); // checkmate is always right
    practice.next();
    practice.show();
    CHECK(practice.step() == Step::Shown);
    Game after;
    CHECK(after.play(a));
    CHECK(!practice.attempt(a, after)); // the answer played on the board isn't an attempt
    CHECK(practice.step() == Step::Shown);
    practice.next();
    CHECK(practice.step() == Step::Done);
    CHECK_EQ(practice.solvedAtOnce(), 2);
    CHECK_EQ(practice.index(), 2);
    CHECK(Practice({}).step() == Step::Done);
}
