#include "chess960.h"
#include "game.h"
#include "position_editor.h"
#include "test_framework.h"

namespace {
constexpr Piece WHITE_KING{PieceType::King, Color::White};
constexpr Piece BLACK_KING{PieceType::King, Color::Black};
constexpr Piece WHITE_PAWN{PieceType::Pawn, Color::White};
constexpr Piece BLACK_PAWN{PieceType::Pawn, Color::Black};
Square sq(const char* name) { return squareFromString(name); }
} // namespace

TEST(position_editor_leaves_a_position_as_it_was) {
    const char* const fens[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R b Kq - 3 17",
        "rnbqkbnr/ppp1p1pp/8/3pPp2/8/8/PPPP1PPP/RNBQKBNR w KQkq f6 0 3", // the d-pawn could have been pushed too
    };
    for (const char* fen : fens) {
        const Board board = Board::fromFen(fen);
        const PositionEditor editor(board);
        CHECK_EQ(editor.fen(), std::string(fen));
        CHECK(editor.board() == board);
        CHECK(editor.problem().empty());
    }
    for (const int number : {0, 400, 959}) {
        const PositionEditor editor(chess960Start(number));
        CHECK(editor.board() == chess960Start(number));
    }
}

TEST(position_editor_builds_a_position_from_nothing) {
    PositionEditor editor{Board()};
    editor.clear();
    CHECK_EQ(editor.fen(), std::string("8/8/8/8/8/8/8/8 w - - 0 1"));
    CHECK_EQ(editor.problem(), std::string("White has 0 kings instead of 1"));
    CHECK(!editor.board());
    editor.place(sq("e1"), WHITE_KING);
    CHECK_EQ(editor.problem(), std::string("Black has 0 kings instead of 1"));
    editor.place(sq("e2"), BLACK_KING);
    CHECK_EQ(editor.problem(), std::string("The kings are on neighboring squares"));
    editor.move(sq("e2"), sq("e8"));
    CHECK(!editor.at(sq("e2")));
    CHECK(editor.board().has_value());
    editor.place(sq("a8"), WHITE_PAWN);
    CHECK(editor.problem().starts_with("Pawn on rank 8"));
    editor.move(sq("a8"), sq("d7")); // gives check
    CHECK(editor.problem().starts_with("Black is in check"));
    editor.setSideToMove(Color::Black);
    CHECK(editor.problem().empty());
    CHECK_EQ(editor.fen(), std::string("4k3/3P4/8/8/8/8/8/4K3 b - - 0 1"));
    editor.place(sq("d7"), std::nullopt);
    CHECK(!editor.at(sq("d7")));
}

TEST(position_editor_castling_needs_the_king_and_the_rook) {
    PositionEditor editor{Board()};
    for (int right = 0; right < PositionEditor::NUM_CASTLINGS; ++right) CHECK(editor.castling(right));
    editor.move(sq("h1"), sq("h3"));
    CHECK(!editor.canCastle(0) && !editor.castling(0) && editor.castling(1));
    CHECK(editor.fen().ends_with(" w Qkq - 0 1"));
    editor.move(sq("h3"), sq("h1")); // put back: as it was
    CHECK(editor.castling(0));
    editor.setCastling(0, false);
    editor.setCastling(3, false);
    CHECK(editor.fen().ends_with(" w Qk - 0 1"));
    editor.move(sq("e8"), sq("e6"));
    CHECK(!editor.canCastle(2) && editor.canCastle(1));
}

TEST(position_editor_castling_in_chess960) {
    PositionEditor editor(chess960Start(0)); // BBQNNRKR
    CHECK(editor.chess960());
    CHECK(editor.castling(0) && editor.castling(1));
    editor.place(sq("f1"), std::nullopt);
    CHECK(editor.canCastle(0) && !editor.canCastle(1));
    CHECK(editor.board().has_value());
    editor.place(sq("g1"), std::nullopt); // no king at all
    CHECK(!editor.canCastle(0) && !editor.canCastle(1));
}

TEST(position_editor_offers_en_passant_only_where_it_could_be) {
    PositionEditor editor{Board()};
    CHECK(editor.enPassantSquares().empty());
    editor.move(sq("e2"), sq("e5"));
    CHECK(editor.enPassantSquares().empty());
    editor.move(sq("d7"), sq("d5"));
    editor.move(sq("f7"), sq("f5"));
    editor.move(sq("a7"), sq("a5")); // no pawn next to it
    CHECK((editor.enPassantSquares() == std::vector<Square>{sq("d6"), sq("f6")}));
    CHECK(editor.enPassant() == NO_SQUARE); // not until it's chosen
    editor.setEnPassant(sq("d6"));
    CHECK(editor.fen().ends_with(" w KQkq d6 0 1"));
    Game game(*editor.board());
    CHECK(game.playUci("e5d6"));
    editor.setSideToMove(Color::Black); // then it was White who moved
    CHECK(editor.enPassantSquares().empty() && editor.enPassant() == NO_SQUARE);
    CHECK(editor.board().has_value());
}

TEST(position_editor_reads_a_fen) {
    PositionEditor editor{Board()};
    CHECK(editor.setFen(" 4k3/8/8/8/8/8/8/R3K2R w KQ - 5 40 "));
    CHECK_EQ(editor.fen(), std::string("4k3/8/8/8/8/8/8/R3K2R w KQ - 5 40"));
    CHECK(!editor.setFen("4k3/8/8/8/8/8/8/8 w - - 0 1")); // and it's still there
    CHECK(!editor.setFen("nonsense"));
    CHECK(editor.at(sq("h1")).has_value());
    editor.place(sq("a4"), BLACK_PAWN);
    CHECK(editor.fen().ends_with(" 0 40")); // no longer counting towards a draw
    CHECK(editor.setFen("bqnbrnkr/pppppppp/8/8/8/8/PPPPPPPP/BQNBRNKR w HEhe - 0 1"));
    CHECK(editor.chess960());
    CHECK(editor.setFen("4k3/8/8/8/8/8/8/R3K2R w KQ - 0 1"));
    CHECK(!editor.chess960());
}

TEST(position_editor_keeps_one_king_a_side) {
    PositionEditor editor{Board()};
    editor.place(sq("e4"), WHITE_KING);
    CHECK(!editor.at(sq("e1")) && editor.at(sq("e4")) == WHITE_KING && editor.at(sq("e8")) == BLACK_KING);
    editor.move(sq("e4"), sq("d3"));
    CHECK(!editor.at(sq("e4")) && editor.at(sq("d3")) == WHITE_KING);
}

TEST(position_editor_says_when_the_game_would_be_over) {
    PositionEditor editor{Board()};
    CHECK(editor.setFen("R5k1/5ppp/8/8/8/8/8/6K1 b - - 0 1"));
    CHECK_EQ(editor.problem(), std::string("Black is checkmated already"));
    CHECK(editor.setFen("k7/2Q5/8/8/8/8/8/6K1 b - - 0 1"));
    CHECK_EQ(editor.problem(), std::string("Black has no move: it's stalemate"));
    CHECK(editor.setFen("k7/8/8/8/8/8/8/6K1 b - - 0 1"));
    CHECK_EQ(editor.problem(), std::string("Neither side has enough left to checkmate"));
    CHECK(editor.board().has_value()); // it's a position all the same
}

TEST(setup_input_drags_pieces_around) {
    PositionEditor editor{Board()};
    SetupInput input;
    input.pressBoard(editor, sq("e2"), false);
    CHECK(input.busy() && input.carried() == WHITE_PAWN && input.carriedFrom() == sq("e2"));
    input.hold(editor, sq("e3"));
    CHECK(editor.at(sq("e2")).has_value() && !editor.at(sq("e3"))); // only once it's let go
    input.release(editor, sq("e4"));
    CHECK(!input.busy() && !input.carried() && !editor.at(sq("e2")) && editor.at(sq("e4")) == WHITE_PAWN);
    input.pressBoard(editor, sq("e4"), false);
    input.release(editor, NO_SQUARE); // off the board
    CHECK(!editor.at(sq("e4")));
    input.pressBoard(editor, sq("e4"), false); // nothing there
    CHECK(!input.busy());
    input.pressBoard(editor, sq("d2"), false);
    input.release(editor, sq("d2"));
    CHECK(editor.at(sq("d2")) == WHITE_PAWN);
}

TEST(setup_input_puts_down_what_is_in_hand) {
    PositionEditor editor{Board()};
    editor.clear();
    SetupInput input;
    const auto click = [&](Square square) {
        input.pressBoard(editor, square, false);
        input.release(editor, square);
    };
    input.pressTray(BLACK_PAWN);
    input.release(editor, NO_SQUARE); // a click: it stays in hand
    CHECK(input.tool() == std::optional<SetupInput::Tool>(BLACK_PAWN));
    click(sq("a5"));
    click(sq("b5"));
    CHECK(editor.at(sq("a5")) == BLACK_PAWN && editor.at(sq("b5")) == BLACK_PAWN);
    click(sq("a5")); // the same again takes it away
    CHECK(!editor.at(sq("a5")));
    // Along a row in one go, and back over it.
    input.pressBoard(editor, sq("a7"), false);
    for (const char* over : {"a7", "b7", "c7", "c7", "d7"}) input.hold(editor, sq(over));
    input.hold(editor, NO_SQUARE);
    input.release(editor, NO_SQUARE);
    for (const char* square : {"a7", "b7", "c7", "d7"}) CHECK(editor.at(sq(square)) == BLACK_PAWN);
    input.pressBoard(editor, sq("b7"), true); // the right button takes away, whatever is in hand
    input.hold(editor, sq("c7"));
    input.release(editor, sq("c7"));
    CHECK(editor.at(sq("a7")).has_value() && !editor.at(sq("b7")) && !editor.at(sq("c7")));
    // Two frames far apart: the squares between them count.
    input.pressBoard(editor, sq("a2"), false);
    input.hold(editor, sq("h2"));
    input.release(editor, sq("h2"));
    for (int file = 0; file < 8; ++file) CHECK(editor.at(makeSquare(file, 1)) == BLACK_PAWN);
    input.pressTray(std::nullopt); // taking away
    input.release(editor, NO_SQUARE);
    click(sq("d7"));
    click(sq("d7"));
    CHECK(!editor.at(sq("d7")));
    input.pressTray(std::nullopt);
    input.release(editor, NO_SQUARE);
    CHECK(!input.tool()); // clicked again: put back
}

TEST(setup_input_drags_from_the_tray) {
    PositionEditor editor{Board()};
    editor.clear();
    SetupInput input;
    input.pressTray(WHITE_KING);
    CHECK(input.carried() == WHITE_KING && input.carriedFrom() == NO_SQUARE);
    input.hold(editor, sq("c3"));
    CHECK(!editor.at(sq("c3")));
    input.release(editor, sq("c1"));
    CHECK(editor.at(sq("c1")) == WHITE_KING && !input.tool()); // just the one
    input.pressTray(BLACK_PAWN);
    input.release(editor, NO_SQUARE);
    input.pressTray(BLACK_KING);
    input.release(editor, sq("c8"));
    CHECK(editor.at(sq("c8")) == BLACK_KING);
    CHECK(input.tool() == std::optional<SetupInput::Tool>(BLACK_PAWN)); // still in hand from before
}
