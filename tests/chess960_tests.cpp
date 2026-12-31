#include "chess960.h"

#include <set>
#include <string>

#include "game.h"
#include "move.h"
#include "movegen.h"
#include "pgn.h"
#include "san.h"
#include "search.h"
#include "test_framework.h"

namespace {
Board board960(const char* fen) { return Board::fromFen(fen, true); }

bool hasCastle(const Board& board, MoveFlag side) {
    MoveList legal;
    generateLegal(board, legal);
    for (const Move m : legal)
        if (m.flag() == side) return true;
    return false;
}
} // namespace

TEST(chess960_numbering_matches_the_usual_table) {
    CHECK_EQ(chess960BackRank(0), std::string("BBQNNRKR"));
    CHECK_EQ(chess960BackRank(518), std::string("RNBQKBNR"));
    CHECK_EQ(chess960BackRank(959), std::string("RKRNNQBB"));
    CHECK_THROWS(chess960BackRank(-1), std::out_of_range);
    CHECK_THROWS(chess960BackRank(960), std::out_of_range);
}

TEST(chess960_has_960_different_valid_starts) {
    std::set<std::string> seen;
    for (int n = 0; n < NUM_CHESS960_POSITIONS; ++n) {
        const std::string rank = chess960BackRank(n);
        seen.insert(rank);
        CHECK((rank.find('B') + rank.rfind('B')) % 2 == 1); // bishops on opposite colors
        CHECK(rank.find('R') < rank.find('K') && rank.find('K') < rank.rfind('R'));
        const Board start = chess960Start(n);
        CHECK(start.isChess960() && start.isConsistent());
        CHECK_EQ(static_cast<int>(start.castlingRights()), static_cast<int>(ALL_CASTLING));
        CHECK_EQ(chess960Number(start).value_or(-1), n);
    }
    CHECK_EQ(seen.size(), std::size_t{960});
    CHECK_EQ(chess960Number(Board()).value_or(-1), 518);
    CHECK(!chess960Number(Board::empty()));
}

TEST(chess960_castling_lands_on_the_usual_squares) {
    // The king on b1 and rooks on a1 and g1.
    Board b = board960("1k6/8/8/8/8/8/8/RK4R1 w AG - 0 1");
    const Board before = b;
    const std::optional<Move> kingside = moveFromUci(b, "b1g1");
    CHECK(kingside && kingside->flag() == MoveFlag::KingCastle);
    CHECK_EQ(b.landingSquare(*kingside), G1);
    UndoInfo undo = b.makeMove(*kingside);
    CHECK_EQ(b.toFen(), std::string("1k6/8/8/8/8/8/8/R4RK1 b - - 1 1"));
    CHECK(b.isConsistent());
    b.unmakeMove(*kingside, undo);
    CHECK(b == before);

    const std::optional<Move> queenside = moveFromUci(b, "b1a1");
    CHECK(queenside && queenside->flag() == MoveFlag::QueenCastle);
    undo = b.makeMove(*queenside);
    CHECK_EQ(b.toFen(), std::string("1k6/8/8/8/8/8/8/2KR2R1 b - - 1 1"));
    b.unmakeMove(*queenside, undo);
    CHECK(b == before);
}

TEST(chess960_castling_when_the_king_or_rook_stays_put) {
    // The king is already on g1: only the rook moves.
    Board b = board960("4k3/8/8/8/8/8/8/6KR w H - 0 1");
    CHECK(hasCastle(b, MoveFlag::KingCastle));
    b.makeMove(*moveFromUci(b, "g1h1"));
    CHECK_EQ(b.toFen(), std::string("4k3/8/8/8/8/8/8/5RK1 b - - 1 1"));
    // King and rook change places.
    b = board960("4k3/8/8/8/8/8/8/5KR1 w G - 0 1");
    b.makeMove(*moveFromUci(b, "f1g1"));
    CHECK_EQ(b.toFen(), std::string("4k3/8/8/8/8/8/8/5RK1 b - - 1 1"));
    CHECK(b.isConsistent());
}

TEST(chess960_castling_needs_a_clear_and_safe_path) {
    CHECK(hasCastle(board960("4k3/8/8/8/8/8/8/1K4R1 w G - 0 1"), MoveFlag::KingCastle));
    // A knight on the way, or on the square the rook goes to.
    CHECK(!hasCastle(board960("4k3/8/8/8/8/8/8/1K1N2R1 w G - 0 1"), MoveFlag::KingCastle));
    CHECK(!hasCastle(board960("4k3/8/8/8/8/8/8/6RK w G - 0 1"), MoveFlag::KingCastle)); // no such right: it's queenside
    CHECK(!hasCastle(board960("4k3/8/8/8/8/8/8/1RK1N3 w B - 0 1"), MoveFlag::KingCastle));
    // Through check, out of check and into check.
    CHECK(!hasCastle(board960("3rk3/8/8/8/8/8/8/1K4R1 w G - 0 1"), MoveFlag::KingCastle));
    CHECK(!hasCastle(board960("1r2k3/8/8/8/8/8/8/1K4R1 w G - 0 1"), MoveFlag::KingCastle));
    CHECK(!hasCastle(board960("4k1r1/8/8/8/8/8/8/1K3R2 w F - 0 1"), MoveFlag::KingCastle));
    // The rook leaves b1 and uncovers the rook on a1 against the king.
    CHECK(!hasCastle(board960("4k3/8/8/8/8/8/8/rRK5 w B - 0 1"), MoveFlag::QueenCastle));
    CHECK(hasCastle(board960("4k3/8/8/8/8/8/8/1RK5 w B - 0 1"), MoveFlag::QueenCastle));
}

TEST(chess960_rights_go_with_the_king_and_the_right_rook) {
    const char* fen = "1r2k1r1/8/8/8/8/8/8/1R2K1R1 w BGbg - 0 1";
    const auto after = [&](const char* uci) {
        Board b = board960(fen);
        b.makeMove(*moveFromUci(b, uci));
        return b.toFen();
    };
    CHECK_EQ(after("b1b2"), std::string("1r2k1r1/8/8/8/8/8/1R6/4K1R1 b Kkq - 1 1"));
    CHECK_EQ(after("g1g8"), std::string("1r2k1R1/8/8/8/8/8/8/1R2K3 b Qq - 0 1")); // each side loses one
    CHECK_EQ(after("e1e2"), std::string("1r2k1r1/8/8/8/8/8/4K3/1R4R1 b kq - 1 1"));
}

TEST(chess960_fen_names_the_rook_when_it_must) {
    // Two rooks on the king's right: K means the outer one, and the inner one goes by its file.
    CHECK_EQ(board960("4k3/8/8/8/8/8/8/K4R1R w K - 0 1").castlingSquares(Color::White, true).rookFrom, H1);
    const Board inner = board960("4k3/8/8/8/8/8/8/K4R1R w F - 0 1");
    CHECK_EQ(inner.castlingSquares(Color::White, true).rookFrom, F1);
    CHECK_EQ(inner.toFen(), std::string("4k3/8/8/8/8/8/8/K4R1R w F - 0 1"));
    CHECK_THROWS(board960("4k3/8/8/8/8/8/8/K4R1R w Q - 0 1"), FenError);
    CHECK_THROWS(board960("4k3/8/8/8/8/8/8/K4R1R w G - 0 1"), FenError);
    CHECK_THROWS(board960("4k3/8/8/8/8/8/K7/5R1R w K - 0 1"), FenError);
    CHECK_THROWS(board960("4k3/8/8/8/8/8/8/K4R1R w KH - 0 1"), FenError);
    // A standard board still insists on the standard squares.
    CHECK_THROWS(Board::fromFen("4k3/8/8/8/8/8/8/K4R1R w K - 0 1"), FenError);
    CHECK_THROWS(Board::fromFen("4k3/8/8/8/8/8/8/4K2R w H - 0 1"), FenError);
}

TEST(chess960_san_and_pgn_round_trip) {
    Game game(chess960Start(356));
    for (int i = 0; i < 40 && !game.status().isOver(); ++i) {
        game.play(game.legalMoves()[(i * 7) % game.legalMoves().size()]);
    }
    const std::string pgn = toPgn(game);
    CHECK(pgn.find("[Variant \"Chess960\"]") != std::string::npos);
    const std::vector<PgnGame> back = parsePgn(pgn);
    CHECK_EQ(back.size(), std::size_t{1});
    CHECK(back[0].game.board() == game.board());
    CHECK(back[0].game.moves() == game.moves());

    Board b = board960("4k3/8/8/8/8/8/8/1K4R1 w G - 0 1");
    const Move castle = *moveFromUci(b, "b1g1");
    CHECK_EQ(toSan(b, castle), std::string("O-O"));
    CHECK(moveFromSan(b, "O-O") == castle);
    CHECK(!moveFromSan(b, "Kg1")); // the king isn't next to it, and castling isn't written like that here
}

TEST(chess960_reads_other_programs_files) {
    CHECK(isChess960Tag("Chess 960") && isChess960Tag("Fischerandom") && isChess960Tag("Fischer Random"));
    CHECK(!isChess960Tag("") && !isChess960Tag("Standard") && !isChess960Tag("Atomic"));
    // As Lichess writes one.
    const std::vector<PgnGame> games = parsePgn("[Variant \"Chess960\"]\n[SetUp \"1\"]\n"
                                                "[FEN \"nrbbqknr/pppppppp/8/8/8/8/PPPPPPPP/NRBBQKNR w KQkq - 0 1\"]\n\n"
                                                "1. e4 e5 2. Nf3 Nf6 3. O-O *\n");
    CHECK_EQ(games.size(), std::size_t{1});
    CHECK(games[0].game.moves().back().isCastle());
    CHECK_EQ(games[0].game.board().toFen(),
             std::string("nrbbqk1r/pppp1ppp/5n2/4p3/4P3/5N2/PPPP1PPP/NRBBQRK1 b kq - 3 3"));
}

TEST(chess960_searches_and_castles) {
    // Random play from many starts, with the engine looking at each position: nothing may break the board.
    Searcher searcher;
    SearchLimits limits;
    limits.maxDepth = 3;
    for (int n = 0; n < NUM_CHESS960_POSITIONS; n += 97) {
        Game game(chess960Start(n));
        int castles = 0;
        for (int i = 0; i < 60 && !game.status().isOver(); ++i) {
            const SearchResult r = searcher.search(game.board(), game.positionHistory(), limits);
            CHECK(game.legalMoves().contains(r.bestMove));
            Move pick = r.bestMove;
            for (const Move m : game.legalMoves()) {
                if (m.isCastle()) pick = m;
            }
            castles += pick.isCastle();
            CHECK(game.play(pick));
            CHECK(game.board().isConsistent());
        }
        CHECK(castles <= 2);
    }
}
