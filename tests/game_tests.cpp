#include <initializer_list>
#include <stdexcept>
#include <string>

#include "game.h"
#include "test_framework.h"

namespace {
Game fromFen(const char* fen) { return Game(Board::fromFen(fen)); }

void playAll(Game& game, std::initializer_list<const char*> moves) {
    for (const char* m : moves) {
        if (!game.playUci(m)) throw std::runtime_error(std::string("could not play ") + m);
    }
}
} // namespace

// ---------- Endings by rule ----------

TEST(game_checkmate) {
    Game game;
    playAll(game, {"f2f3", "e7e5", "g2g4"});
    CHECK(!game.status().isOver());
    CHECK(game.playUci("d8h4"));
    CHECK(game.status() == (GameStatus{GameResult::BlackWins, GameEndReason::Checkmate}));
    CHECK(game.legalMoves().empty());
    CHECK(!game.playUci("a2a3")); // nothing can be played after the game ends
}

TEST(game_stalemate) {
    Game game = fromFen("7k/8/6Q1/8/8/8/8/6K1 w - - 0 1");
    CHECK(game.playUci("g6f7"));
    CHECK(game.status() == (GameStatus{GameResult::Draw, GameEndReason::Stalemate}));
}

TEST(game_threefold_repetition) {
    Game game;
    playAll(game, {"g1f3", "g8f6", "f3g1", "f6g8"}); // start position, second time
    CHECK_EQ(game.repetitionCount(), 2);
    playAll(game, {"g1f3", "g8f6", "f3g1"});
    CHECK(!game.status().isOver());
    CHECK(game.playUci("f6g8")); // third time
    CHECK_EQ(game.repetitionCount(), 3);
    CHECK(game.status() == (GameStatus{GameResult::Draw, GameEndReason::ThreefoldRepetition}));
}

TEST(game_goes_on_when_nobody_claims_the_draw) {
    Game game;
    playAll(game, {"g1f3", "g8f6", "f3g1", "f6g8", "g1f3", "g8f6", "f3g1", "f6g8"});
    CHECK(!game.playUci("e2e4")); // over, unless told otherwise
    game.playOn();
    CHECK(!game.status().isOver());
    CHECK(game.playUci("g1f3"));
    // That was for one position only. This one has been there three times as well.
    CHECK(game.status().reason == GameEndReason::ThreefoldRepetition);
    game.playOn();
    CHECK(game.playUci("e7e5"));
    CHECK(!game.status().isOver());

    // Taking moves back returns to the draw, and they can be played again.
    CHECK(game.undo());
    CHECK(game.undo());
    CHECK(game.status().reason == GameEndReason::ThreefoldRepetition);
    CHECK(game.redo());
    CHECK(game.redo());
    CHECK_EQ(game.moves().size(), std::size_t(10));
    CHECK(!game.status().isOver());

    // The 50-move rule is the same, and the player can still lose.
    Game rook = fromFen("4k3/8/8/8/8/8/8/R3K3 w - - 100 70");
    CHECK(rook.status().reason == GameEndReason::FiftyMoveRule);
    rook.playOn();
    rook.resign(Color::Black);
    CHECK(rook.status() == (GameStatus{GameResult::WhiteWins, GameEndReason::Resignation}));

    // Nothing else can be played on after.
    Game mated = fromFen("rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3");
    mated.playOn();
    CHECK(mated.status().reason == GameEndReason::Checkmate);
    Game bare = fromFen("4k3/8/8/8/8/8/8/4K1N1 w - - 0 1");
    bare.playOn();
    CHECK(bare.status().reason == GameEndReason::InsufficientMaterial);
    Game resigned;
    resigned.resign(Color::White);
    resigned.playOn();
    CHECK(!resigned.playUci("e2e4"));
}

// Same piece placement but different castling rights is a different position.
TEST(game_repetition_respects_castling_rights) {
    Game game;
    playAll(game, {"e2e4", "e7e5", "e1e2", "e8e7", "e2e1", "e7e8"});
    CHECK_EQ(game.repetitionCount(), 1); // the identical-looking position after 2...e5 still had castling rights
    playAll(game, {"e1e2", "e8e7", "e2e1", "e7e8"});
    CHECK_EQ(game.repetitionCount(), 2);
    // After 1. e1e2 in the first lap black could still castle, so this position has only been seen once before.
    playAll(game, {"e1e2"});
    CHECK_EQ(game.repetitionCount(), 2);
    CHECK(!game.status().isOver());
    // King on e2, king on e7, no rights: seen in every lap, so this is the third time.
    playAll(game, {"e8e7"});
    CHECK_EQ(game.repetitionCount(), 3);
    CHECK(game.status().reason == GameEndReason::ThreefoldRepetition);
}

TEST(game_fifty_move_rule) {
    Game game = fromFen("4k3/8/8/8/8/8/8/R3K3 w - - 99 70");
    CHECK(!game.status().isOver());
    CHECK(game.playUci("a1a2"));
    CHECK(game.status() == (GameStatus{GameResult::Draw, GameEndReason::FiftyMoveRule}));
}

TEST(game_mate_on_the_hundredth_half_move_still_wins) {
    Game game = fromFen("7k/8/6K1/8/8/8/8/R7 w - - 99 80");
    CHECK(game.playUci("a1a8"));
    CHECK_EQ(game.board().halfmoveClock(), 100);
    CHECK(game.status() == (GameStatus{GameResult::WhiteWins, GameEndReason::Checkmate}));
}

TEST(game_insufficient_material) {
    const auto dead = [](const char* fen) { return isInsufficientMaterial(Board::fromFen(fen)); };
    CHECK(dead("4k3/8/8/8/8/8/8/4K3 w - - 0 1"));           // K v K
    CHECK(dead("4k3/8/8/8/8/8/8/4KN2 w - - 0 1"));          // K+N v K
    CHECK(dead("4k3/8/8/8/8/8/8/4KB2 w - - 0 1"));          // K+B v K
    CHECK(dead("4kb2/8/8/8/8/8/8/2B1K3 w - - 0 1"));        // c1 and f8 are both dark
    CHECK(dead("4k3/8/8/8/8/8/B7/B3K3 w - - 0 1") == false); // a1 dark, a2 light
    CHECK(!dead("4k3/8/8/8/8/8/8/2B1KB2 w - - 0 1"));       // c1 dark, f1 light
    CHECK(!dead("4kb2/8/8/8/8/8/8/3BK3 w - - 0 1"));        // d1 light, f8 dark
    CHECK(!dead("4k3/8/8/8/8/8/8/3NKN2 w - - 0 1"));        // two knights can mate if the defender helps
    CHECK(!dead("4k3/8/8/8/8/8/8/3NKB2 w - - 0 1"));
    CHECK(!dead("4k3/8/8/8/8/8/4P3/4K3 w - - 0 1"));
    CHECK(!dead("4k3/8/8/8/8/8/8/R3K3 w - - 0 1"));
    CHECK(!dead(std::string(START_FEN).c_str()));
}

TEST(game_insufficient_material_after_capture) {
    Game game = fromFen("4k3/8/8/8/8/8/4r3/4KN2 w - - 0 1");
    CHECK(!game.status().isOver());
    CHECK(game.playUci("e1e2"));
    CHECK(game.status() == (GameStatus{GameResult::Draw, GameEndReason::InsufficientMaterial}));
}

// ---------- Playing, undo, redo ----------

TEST(game_rejects_illegal_moves) {
    Game game;
    CHECK(!game.playUci("e2e5"));
    CHECK(!game.playUci("e7e5")); // black's move, white to play
    CHECK(!game.playUci("junk"));
    CHECK(!game.play(Move()));
    CHECK(game.moves().empty());
    CHECK(game.board() == Board());
}

TEST(game_undo_and_redo) {
    Game game;
    playAll(game, {"e2e4", "e7e5", "g1f3"});
    Board afterOne;
    afterOne.makeMove(*moveFromUci(afterOne, "e2e4"));

    CHECK(game.undo());
    CHECK(game.undo());
    CHECK(game.board() == afterOne);
    CHECK_EQ(static_cast<int>(game.moves().size()), 1);
    CHECK_EQ(static_cast<int>(game.positionHistory().size()), 2);
    CHECK(game.canRedo());

    CHECK(game.redo());
    CHECK(game.redo());
    CHECK(!game.redo());
    CHECK_EQ(toUci(game.moves().back()), std::string("g1f3"));

    CHECK(game.undo());
    CHECK(game.playUci("b1c3")); // a new move drops the redo list
    CHECK(!game.canRedo());

    while (game.undo()) {}
    CHECK(game.board() == Board());
    CHECK(!game.undo());
}

TEST(game_undo_reopens_a_finished_game) {
    Game game;
    playAll(game, {"f2f3", "e7e5", "g2g4", "d8h4"});
    CHECK(game.status().isOver());
    CHECK(game.undo());
    CHECK(!game.status().isOver());
    CHECK_EQ(game.legalMoves().size(), 30); // black's options before the mate (20 start moves + 10 more after e5)
}

TEST(game_resign_and_draw_offer) {
    Game game;
    game.resign(Color::White);
    CHECK(game.status() == (GameStatus{GameResult::BlackWins, GameEndReason::Resignation}));
    CHECK(!game.playUci("e2e4"));
    game.agreeDraw(); // ignored once the game is over
    CHECK(game.status().reason == GameEndReason::Resignation);

    Game other;
    CHECK(other.playUci("e2e4"));
    other.agreeDraw();
    CHECK(other.status() == (GameStatus{GameResult::Draw, GameEndReason::DrawAgreed}));
    CHECK(other.undo());
    CHECK(!other.status().isOver());
}

// A FEN written by a program that always records the en passant square, even when no pawn can capture there.
// The start position must hash like the same position reached later, or the repetition is counted one short.
TEST(game_useless_en_passant_square_does_not_hide_a_repetition) {
    Game game = fromFen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1");
    CHECK_EQ(game.board().enPassantSquare(), NO_SQUARE);
    CHECK(game.startingBoard() == game.board());
    playAll(game, {"g8f6", "g1f3", "f6g8", "f3g1", "g8f6", "g1f3", "f6g8", "f3g1"});
    CHECK_EQ(game.repetitionCount(), 3);
    CHECK(game.status() == (GameStatus{GameResult::Draw, GameEndReason::ThreefoldRepetition}));
    // A square a pawn really can capture on is kept.
    const Game live = fromFen("rnbqkbnr/ppp1pppp/8/8/3pP3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 2");
    CHECK_EQ(live.board().enPassantSquare(), E3);
}

TEST(game_mating_material_for_time_forfeits) {
    const auto mating = [](const char* fen, Color side) { return hasMatingMaterial(Board::fromFen(fen), side); };
    CHECK(!mating("4k3/8/8/8/8/8/4P3/4K3 w - - 0 1", Color::Black));  // bare king
    CHECK(mating("4k3/8/8/8/8/8/4P3/4K3 w - - 0 1", Color::White));   // a pawn
    CHECK(!mating("4k3/8/8/8/8/8/8/2N1K3 w - - 0 1", Color::White));  // knight v bare king
    CHECK(mating("4k2r/8/8/8/8/8/8/2N1K3 w - - 0 1", Color::White));  // knight v rook: the rook can box its king in
    CHECK(mating("4k3/4p3/8/8/8/8/8/2N1K3 w - - 0 1", Color::White)); // knight v pawn
    CHECK(!mating("4k3/8/8/8/8/8/8/1N2K2q w - - 0 1", Color::White)); // knight v queen
    CHECK(mating("4k3/8/8/8/8/8/8/1NN1K3 w - - 0 1", Color::White));  // two knights
    CHECK(!mating("4k2r/8/8/8/8/8/8/2B1K3 w - - 0 1", Color::White)); // bishop v rook
    CHECK(mating("4k3/4p3/8/8/8/8/8/2B1K3 w - - 0 1", Color::White)); // bishop v pawn
    CHECK(mating("4k1b1/8/8/8/8/8/8/2B1K3 w - - 0 1", Color::White)); // bishops on opposite colors (g8, c1)
    CHECK(!mating("4kb2/8/8/8/8/8/8/2B1K3 w - - 0 1", Color::White)); // bishops on the same color (f8, c1)
    CHECK(mating("4k3/8/8/8/8/8/8/2BBK3 w - - 0 1", Color::White));   // a bishop on each color

    // So K+N v K+R: the side with the rook loses on time.
    Game game = fromFen("4k2r/8/8/8/8/8/8/2N1K3 b - - 0 1");
    game.timeout(Color::Black);
    CHECK(game.status() == (GameStatus{GameResult::WhiteWins, GameEndReason::Timeout}));
}

TEST(game_repetition_resets_after_irreversible_move) {
    Game game;
    playAll(game, {"g1f3", "g8f6", "f3g1", "f6g8"}); // start position seen twice
    CHECK_EQ(game.repetitionCount(), 2);
    // Playing a pawn move resets the halfmove clock, so returning to the same knight placement can't count the
    // earlier occurrences.
    playAll(game, {"e2e3", "e7e6", "g1f3", "g8f6", "f3g1", "f6g8"});
    CHECK_EQ(game.repetitionCount(), 2);
    CHECK(!game.status().isOver());
    playAll(game, {"g1f3", "g8f6", "f3g1", "f6g8"});
    CHECK_EQ(game.repetitionCount(), 3);
    CHECK(game.status() == (GameStatus{GameResult::Draw, GameEndReason::ThreefoldRepetition}));

    // Undoing the third occurrence reopens the game and restores the count.
    CHECK(game.undo());
    CHECK(!game.status().isOver());
    CHECK_EQ(game.repetitionCount(), 2);
    CHECK(game.redo());
    CHECK_EQ(game.repetitionCount(), 3);
    CHECK(game.status().reason == GameEndReason::ThreefoldRepetition);
}

TEST(game_starts_already_over_from_fen) {
    const Game mated = fromFen("rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3");
    CHECK(mated.status() == (GameStatus{GameResult::BlackWins, GameEndReason::Checkmate}));
    CHECK(mated.legalMoves().empty());

    const Game stalemated = fromFen("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1");
    CHECK(stalemated.status() == (GameStatus{GameResult::Draw, GameEndReason::Stalemate}));
    CHECK(stalemated.legalMoves().empty());
}

TEST(game_mating_material_additional_cases_and_timeouts) {
    const auto mating = [](const char* fen, Color side) { return hasMatingMaterial(Board::fromFen(fen), side); };
    CHECK(!mating("4k3/8/8/8/8/8/3B4/B3K3 w - - 0 1", Color::White)); // a1 and d2 are both dark squares
    CHECK(mating("4k3/8/8/8/8/8/8/B3KB2 w - - 0 1", Color::White));  // a1 dark, f1 light: can mate
    CHECK(mating("4k3/8/8/8/8/8/8/R3K3 w - - 0 1", Color::White));
    CHECK(mating("4k3/8/8/8/8/8/8/Q3K3 w - - 0 1", Color::White));
    CHECK(mating("4k1n1/8/8/8/8/8/8/2N1K3 w - - 0 1", Color::White)); // K+N v K+N
    CHECK(mating("4k1b1/8/8/8/8/8/8/2N1K3 w - - 0 1", Color::White)); // K+N v K+B
    CHECK(mating("4k1n1/8/8/8/8/8/8/2B1K3 w - - 0 1", Color::White)); // K+B v K+N

    // Resignation / agreed draw at ply 0 cannot be undone because there are no moves.
    Game r;
    r.resign(Color::White);
    CHECK(!r.undo());
    CHECK(r.status() == (GameStatus{GameResult::BlackWins, GameEndReason::Resignation}));
}
