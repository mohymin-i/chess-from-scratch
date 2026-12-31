// Chess960 and Tamerlane chess in the app, without its window: moves with the mouse on their boards, a game of any kind
// behind one interface, and the Tamerlane bots' worker.
#include <chrono>
#include <optional>
#include <string>
#include <thread>

#include "board_view.h"
#include "chess960.h"
#include "tamerlane_view.h"
#include "test_framework.h"
#include "variant.h"
#include "workers.h"

namespace tl = tamerlane;
using Outcome = MoveInput::Outcome;

namespace {

MoveList legalMoves(const Board& board) {
    MoveList moves;
    generateLegal(board, moves);
    return moves;
}
// What comes of dragging the piece on `from` to `to`: the move, if there is one.
std::optional<Move> drag(const Board& board, Square from, Square to) {
    const MoveList legal = legalMoves(board);
    MoveInput input;
    input.press(board, legal, from, true);
    if (input.release(legal, to) != Outcome::Move) return std::nullopt;
    return input.move();
}

tl::Square sq(const char* name) { return tl::squareFromString(name); }
tl::MoveList legalMoves(const tl::Position& position) {
    tl::MoveList moves;
    position.legalMoves(moves);
    return moves;
}

} // namespace

// ---------- Chess960 castling with the mouse ----------

TEST(variants_castling_by_mouse_in_chess960) {
    // King on b1, rooks on a1 and g1.
    const Board board = Board::fromFen("4k3/8/8/8/8/8/8/RK4R1 w GA - 0 1", true);
    const std::optional<Move> kingside = drag(board, B1, G1);
    CHECK(kingside && kingside->isCastle());
    CHECK_EQ(kingside->to(), G1);
    const std::optional<Move> queenside = drag(board, B1, A1); // onto the rook, next to it
    CHECK(queenside && queenside->isCastle());
    CHECK_EQ(queenside->to(), A1);
    // Castling would take the king to c1 as well, but a step to the square beside it is a step.
    const std::optional<Move> step = drag(board, B1, C1);
    CHECK(step && !step->isCastle());
    CHECK(!drag(board, B1, D1));
}

TEST(variants_castling_by_mouse_in_standard_chess) {
    // Two squares, as always.
    const Board board = Board::fromFen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
    CHECK(drag(board, E1, G1)->isCastle());
    CHECK(drag(board, E1, C1)->isCastle());
    CHECK(!drag(board, E1, B1));
    CHECK(!drag(board, E1, H1));
    CHECK(!drag(board, E1, F1)->isCastle());
}

TEST(variants_castling_as_a_premove_in_chess960) {
    const Board board = Board::fromFen("3k4/8/8/8/8/8/8/RK4R1 b GA - 0 1", true); // Black to move
    const Bitboard targets = premoveTargets(board, B1);
    CHECK((targets & squareBit(G1)) != 0);
    CHECK((targets & squareBit(A1)) != 0);
    const Board later = Board::fromFen("4k3/8/8/8/8/8/8/RK4R1 w GA - 1 2", true);
    const std::optional<Move> m = resolvePremove(legalMoves(later), B1, G1);
    CHECK(m && m->isCastle());
}

// ---------- The Tamerlane board ----------

TEST(variants_tamerlane_squares_on_screen) {
    TamerlaneGeometry g{100, 50, 40, false};
    CHECK_EQ(g.width(), 520.0f);
    CHECK_EQ(g.height(), 400.0f);
    CHECK_EQ(g.squareX(sq("a1")), 140.0f); // right of the column with Black's citadel
    CHECK_EQ(g.squareY(sq("a1")), 410.0f);
    CHECK_EQ(g.squareX(sq("z9")), 100.0f);
    CHECK_EQ(g.squareX(sq("l2")), 580.0f);
    CHECK_EQ(g.squareY(sq("l2")), g.squareY(sq("k2")));
    for (const bool flipped : {false, true}) {
        g.flipped = flipped;
        for (tl::Square s = 0; s < tl::NUM_SQUARES; ++s) CHECK_EQ(g.squareAt(g.squareX(s) + 1, g.squareY(s) + 39), s);
        // The rest of the citadels' columns isn't board.
        int outside = 0;
        for (int row = 0; row < 10; ++row) {
            for (const float x : {101.0f, 619.0f}) outside += g.squareAt(x, 51 + static_cast<float>(row) * 40) == tl::NO_SQUARE;
        }
        CHECK_EQ(outside, 18);
        CHECK_EQ(g.squareAt(99, 60), tl::NO_SQUARE);
        CHECK_EQ(g.squareAt(620, 60), tl::NO_SQUARE);
        CHECK_EQ(g.squareAt(200, 450), tl::NO_SQUARE);
    }
    CHECK_EQ(TamerlaneGeometry{}.squareAt(0, 0), tl::NO_SQUARE); // not laid out yet
}

TEST(variants_tamerlane_moves_by_mouse) {
    const tl::Position p = tl::Position::start();
    const tl::MoveList legal = legalMoves(p);
    TamerlaneInput input;
    // Click, click.
    CHECK(!input.press(p, legal, sq("c3"), true));
    CHECK(!input.release(legal, sq("c3")));
    CHECK_EQ(input.selected(), sq("c3"));
    const auto clicked = input.press(p, legal, sq("c4"), true);
    CHECK(clicked && tl::toText(*clicked) == "c3c4");
    CHECK_EQ(input.selected(), tl::NO_SQUARE);
    // Drag. Dropped where it can't go, the piece stays selected.
    input.press(p, legal, sq("c1"), true);
    CHECK(input.dragging());
    CHECK(!input.release(legal, sq("c5")));
    CHECK_EQ(input.selected(), sq("c1"));
    input.press(p, legal, sq("c1"), true);
    const auto dragged = input.release(legal, sq("d4")); // a camel, over the pawns
    CHECK(dragged && tl::toText(*dragged) == "c1d4");
    // Clicking it twice puts it down, and nothing moves out of turn.
    input.press(p, legal, sq("c3"), true);
    input.release(legal, sq("c3"));
    input.press(p, legal, sq("c3"), true);
    input.release(legal, sq("c3"));
    CHECK_EQ(input.selected(), tl::NO_SQUARE);
    input.press(p, legal, sq("c3"), false);
    CHECK(!input.dragging() && input.selected() == tl::NO_SQUARE);
    input.press(p, legal, sq("c8"), true); // Black's
    CHECK_EQ(input.selected(), tl::NO_SQUARE);
    CHECK(!input.press(p, legal, tl::NO_SQUARE, true));
}

TEST(variants_tamerlane_pieces_explain_themselves) {
    const tl::Position p = tl::Position::start();
    CHECK(describePiece(p, sq("e5")).empty());
    for (tl::Square s = 0; s < tl::NUM_SQUARES; ++s) {
        if (!p.at(s)) continue;
        const std::string text = describePiece(p, s);
        CHECK(text.size() > 20 && text.back() == '.');
        CHECK(text[0] >= 'A' && text[0] <= 'Z');
    }
    const auto says = [](tl::Kind kind, const char* words) { return howItMoves(kind).find(words) != std::string::npos; };
    CHECK(says(tl::Kind::PawnOfGiraffes, "becomes a giraffe."));
    CHECK(says(tl::Kind::PawnOfElephants, "becomes an elephant."));
    CHECK(says(tl::Kind::PawnOfKings, "becomes a prince."));
}

// ---------- Any game ----------

TEST(variants_any_game_plays_all_three) {
    for (int i = 0; i < NUM_VARIANTS; ++i) {
        const auto variant = static_cast<Variant>(i);
        CHECK(variantFromKey(variantKey(variant)) == variant);
        CHECK(!variantName(variant).empty());
    }
    CHECK(!variantFromKey("checkers"));

    std::optional<AnyGame> standard = AnyGame::create(Variant::Standard, AnyGame(Game()).startText());
    CHECK(standard && standard->play("e2e4") && !standard->play("e2e4") && !standard->play("nonsense"));
    CHECK_EQ(standard->plies(), 1);
    CHECK(standard->sideToMove() == Color::Black);
    CHECK(standard->undo() && !standard->undo());

    std::optional<AnyGame> shuffled = AnyGame::create(Variant::Chess960, "4k3/8/8/8/8/8/8/RK4R1 w GA - 0 1");
    CHECK(shuffled && shuffled->variant() == Variant::Chess960);
    CHECK(shuffled->play("b1g1"));
    CHECK(shuffled->moves() == std::vector<std::string>{"b1g1"});

    std::optional<AnyGame> tamerlane = AnyGame::create(Variant::Tamerlane, tl::Position::start(tl::Setup::Third).toText());
    CHECK(tamerlane && tamerlane->variant() == Variant::Tamerlane && tamerlane->tamerlane() && !tamerlane->standard());
    CHECK(!tamerlane->play("e2e4") || tamerlane->plies() == 1);
    tamerlane->resign(Color::White);
    CHECK(tamerlane->status().isOver());

    // Not from text that's no position, or another game's.
    CHECK(!AnyGame::create(Variant::Standard, ""));
    CHECK(!AnyGame::create(Variant::Tamerlane, AnyGame(Game()).startText()));
    CHECK(!AnyGame::create(Variant::Standard, tl::Position::start().toText()));
}

// ---------- The Tamerlane bots ----------

TEST(variants_tamerlane_bot_replies_in_the_background) {
    const tl::Game game;
    TamerlaneBotWorker worker;
    CHECK(!worker.poll());
    std::optional<TamerlaneBotWorker::Reply> reply;
    const auto wait = [&](int ms) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        while (!reply && std::chrono::steady_clock::now() < deadline) {
            reply = worker.poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return reply.has_value();
    };
    worker.start(game, 1, 2000, 0, 7); // two seconds on its clock, so it's quick
    CHECK(worker.busy());
    CHECK(wait(20'000));
    CHECK_EQ(reply->ticket, std::uint64_t{7});
    CHECK(game.legalMoves().contains(reply->move));
    // Called off, it gives nothing, and soon.
    reply.reset();
    worker.start(game, 6, std::nullopt, 0, 8);
    const auto before = std::chrono::steady_clock::now();
    worker.cancel();
    CHECK(std::chrono::steady_clock::now() - before < std::chrono::seconds(5));
    CHECK(!worker.busy() && !worker.poll());
}

TEST(variants_any_game_knows_whether_it_began_as_usual) {
    CHECK(AnyGame(Game()).usualStart());
    Game played;
    CHECK(played.playUci("e2e4"));
    CHECK(AnyGame(played).usualStart());                // however far it has gone
    CHECK(!AnyGame(Game(played.board())).usualStart()); // but not one that began from there
    for (const int number : {0, 518, 959}) CHECK(AnyGame(Game(chess960Start(number))).usualStart());
    Game shuffled(chess960Start(0));
    CHECK(shuffled.play(shuffled.legalMoves()[0]));
    CHECK(!AnyGame(Game(shuffled.board())).usualStart());
    for (const tl::Setup setup : {tl::Setup::Masculine, tl::Setup::Feminine, tl::Setup::Third}) {
        tl::Game game(setup);
        CHECK(AnyGame(game).usualStart());
        CHECK(game.play(game.legalMoves()[0]));
        CHECK(!AnyGame(tl::Game(game.position())).usualStart());
    }
}
