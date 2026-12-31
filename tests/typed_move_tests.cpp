#include "movegen.h"
#include "san.h"
#include "test_framework.h"
#include "typed_move.h"

namespace tl = tamerlane;

namespace {
// The move as SAN, or the problem with it.
std::string typed(const Board& board, const char* text) {
    const TypedMove<Move> read = readTypedMove(board, text);
    CHECK(read.move.has_value() == read.problem.empty());
    return read.move ? toSan(board, *read.move) : read.problem;
}
std::string typed(const char* fen, const char* text) { return typed(Board::fromFen(fen), text); }

const char* const ITALIAN = "r1bqk1nr/pppp1ppp/2n5/2b1p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4";
} // namespace

TEST(typed_move_takes_the_ways_people_write_moves) {
    for (const char* text : {"e4", "E4", "e2e4", "E2E4", "e2-e4", " e4 ", "e4!", "Pe4"}) {
        CHECK_EQ(typed(Board(), text), std::string("e4"));
    }
    for (const char* text : {"Nf3", "nf3", "NF3", "g1f3", "Ng1f3", "n f3"}) {
        CHECK_EQ(typed(Board(), text), std::string("Nf3"));
    }
    for (const char* text : {"O-O", "o-o", "0-0", "oo", "OO", "00", "e1g1", "Kg1", "kg1"}) {
        CHECK_EQ(typed(ITALIAN, text), std::string("O-O"));
    }
    CHECK_EQ(typed(ITALIAN, "bxf7"), std::string("Bxf7+"));
    CHECK_EQ(typed(ITALIAN, "bf7"), std::string("Bxf7+")); // the b-pawn can't get there
}

TEST(typed_move_every_legal_move_by_its_own_name) {
    for (const char* fen : {ITALIAN, "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
                            "n1n5/PPPk4/8/8/8/8/4Kppp/5N1N b - - 0 1", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1"}) {
        const Board board = Board::fromFen(fen);
        MoveList legal;
        generateLegal(board, legal);
        for (const Move m : legal) {
            CHECK(readTypedMove(board, toSan(board, m)).move == m);
            CHECK(readTypedMove(board, toUci(m)).move == m);
        }
    }
}

TEST(typed_move_a_small_b_is_a_pawn_first) {
    // Both the b-pawn and a bishop can take on c4.
    const char* const both = "4k3/8/8/8/2p5/1P1B4/8/4K3 w - - 0 1";
    CHECK_EQ(typed(both, "bc4"), std::string("bxc4"));
    CHECK_EQ(typed(both, "Bc4"), std::string("Bxc4"));
    CHECK_EQ(typed(both, "be4"), std::string("Be4"));
}

TEST(typed_move_says_what_is_wrong) {
    const char* const knights = "4k3/8/8/8/8/5N2/8/1N2K3 w - - 0 1";
    CHECK_EQ(typed(knights, "nd2"), std::string("That could be Nbd2 or Nfd2"));
    CHECK_EQ(typed(knights, "nbd2"), std::string("Nbd2"));
    CHECK_EQ(typed(Board(), "e5"), std::string("e5 isn't possible here"));
    CHECK_EQ(typed(Board(), "nf6"), std::string("Nf6 isn't possible here"));
    CHECK_EQ(typed(Board(), "e2e5"), std::string("e2e5 isn't possible here"));
    CHECK_EQ(typed(Board(), "o-o"), std::string("O-O isn't possible here"));
    CHECK_EQ(typed(Board(), "hello"), std::string("Type a move like e4, Nf3 or O-O"));
    CHECK_EQ(typed(Board(), ""), std::string("Type a move like e4, Nf3 or O-O"));
    const char* const promoting = "8/4P1k1/8/8/8/8/8/4K3 w - - 0 1";
    CHECK_EQ(typed(promoting, "e8"), std::string("Say what it becomes, as in e8=Q"));
    CHECK_EQ(typed(promoting, "e7e8"), std::string("Say what it becomes, as in e8=Q"));
    CHECK_EQ(typed(promoting, "e8q"), std::string("e8=Q"));
    CHECK_EQ(typed(promoting, "e7e8n"), std::string("e8=N+"));
    // In check, with a move that doesn't deal with it.
    CHECK_EQ(typed("4k3/8/8/8/8/8/4r3/N3K3 w - - 0 1", "nb3"), std::string("Nb3 isn't possible here"));
}

TEST(typed_move_in_tamerlane_chess) {
    const tl::Game game;
    tl::MoveList legal;
    game.position().legalMoves(legal);
    for (const tl::Move m : legal) {
        CHECK(readTypedMove(game.position(), tl::toText(m)).move == m);
        CHECK(readTypedMove(game.position(), tl::toSan(game.position(), m)).move == m);
    }
    CHECK_EQ(readTypedMove(game.position(), "a3a9").problem, std::string("a3a9 isn't possible here"));
    CHECK_EQ(readTypedMove(game.position(), " ").problem, std::string("Type a move like f4, or f3f4"));
}
