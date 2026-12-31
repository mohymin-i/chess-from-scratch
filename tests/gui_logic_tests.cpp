// The graphical app's window-free logic: board geometry, turning clicks and drags into moves, and the timing of the
// widgets that move.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

#include "board_view.h"
#include "hints.h"
#include "motion.h"
#include "settings.h"
#include "sound_synth.h"
#include "search.h"
#include "test_framework.h"
#include "wording.h"

namespace {
Board fen(const char* text) { return Board::fromFen(text); }

MoveList legalMoves(const Board& board) {
    MoveList moves;
    generateLegal(board, moves);
    return moves;
}
} // namespace

TEST(gui_geometry_maps_squares_both_ways_up) {
    BoardGeometry g{100, 50, 800, false};
    CHECK_EQ(g.squareSize(), 100.0f);
    CHECK_EQ(g.squareX(A1), 100.0f);
    CHECK_EQ(g.squareY(A1), 750.0f); // white at the bottom
    CHECK_EQ(g.squareAt(150, 790), A1);
    CHECK_EQ(g.squareAt(850, 60), H8);
    CHECK_EQ(g.squareAt(99, 60), NO_SQUARE);
    CHECK_EQ(g.squareAt(900, 60), NO_SQUARE); // the right edge belongs to no square
    g.flipped = true;
    CHECK_EQ(g.squareX(A1), 800.0f);
    CHECK_EQ(g.squareY(A1), 50.0f);
    CHECK_EQ(g.squareAt(150, 790), H8);
    for (Square sq = A1; sq <= H8; ++sq) {
        for (const bool flipped : {false, true}) {
            g.flipped = flipped;
            CHECK_EQ(g.squareAt(g.squareX(sq) + 1, g.squareY(sq) + 1), sq);
        }
    }
}

TEST(gui_click_to_move) {
    const Board board;
    const MoveList legal = legalMoves(board);
    MoveInput input;
    CHECK(input.press(board, legal, E2, true) == MoveInput::Outcome::None);
    CHECK(input.release(legal, E2) == MoveInput::Outcome::None);
    CHECK_EQ(input.selected(), E2);
    CHECK_EQ(input.targets(legal), squareBit(E3) | squareBit(E4));
    CHECK(input.press(board, legal, E4, true) == MoveInput::Outcome::Move);
    CHECK_EQ(toUci(input.move()), std::string("e2e4"));
    CHECK_EQ(input.selected(), NO_SQUARE);
}

TEST(gui_drag_and_drop) {
    const Board board;
    const MoveList legal = legalMoves(board);
    MoveInput input;
    input.press(board, legal, G1, true);
    CHECK(input.dragging());
    CHECK(input.release(legal, F3) == MoveInput::Outcome::Move);
    CHECK_EQ(toUci(input.move()), std::string("g1f3"));
    // Dropping on an illegal square snaps back and keeps the piece selected.
    input.press(board, legal, G1, true);
    CHECK(input.release(legal, G4) == MoveInput::Outcome::None);
    CHECK_EQ(input.selected(), G1);
    CHECK(!input.dragging());
    // So does dropping off the board.
    input.press(board, legal, G1, true);
    CHECK(input.release(legal, NO_SQUARE) == MoveInput::Outcome::None);
    CHECK_EQ(input.selected(), G1);
}

TEST(gui_selection_rules) {
    const Board board;
    const MoveList legal = legalMoves(board);
    MoveInput input;
    // Clicking the selected piece again deselects it.
    input.press(board, legal, E2, true);
    input.release(legal, E2);
    input.press(board, legal, E2, true);
    input.release(legal, E2);
    CHECK_EQ(input.selected(), NO_SQUARE);
    // Clicking another own piece switches the selection.
    input.press(board, legal, E2, true);
    input.release(legal, E2);
    input.press(board, legal, D2, true);
    input.release(legal, D2);
    CHECK_EQ(input.selected(), D2);
    // Clicking an empty square that isn't a destination, or an enemy piece, deselects.
    input.press(board, legal, A5, true);
    CHECK_EQ(input.selected(), NO_SQUARE);
    input.press(board, legal, E7, true);
    CHECK_EQ(input.selected(), NO_SQUARE);
    // While it isn't the player's turn nothing can be selected.
    input.press(board, legal, E2, false);
    CHECK_EQ(input.selected(), NO_SQUARE);
}

TEST(gui_promotion_asks_first) {
    const Board board = fen("8/4P1k1/8/8/8/8/8/4K3 w - - 0 1");
    const MoveList legal = legalMoves(board);
    MoveInput input;
    input.press(board, legal, E7, true);
    CHECK(input.release(legal, E8) == MoveInput::Outcome::NeedsPromotion);
    CHECK(input.promotionPending());
    CHECK_EQ(input.promotionTo(), E8);
    // The picker takes clicks; the board ignores them meanwhile.
    CHECK(input.press(board, legal, E1, true) == MoveInput::Outcome::None);
    CHECK(input.choosePromotion(legal, PieceType::Knight) == MoveInput::Outcome::Move);
    CHECK_EQ(toUci(input.move()), std::string("e7e8n"));
    CHECK(!input.promotionPending());
    // Cancelling leaves nothing selected or pending.
    input.press(board, legal, E7, true);
    input.release(legal, E8);
    input.cancelPromotion();
    CHECK(!input.promotionPending());
    CHECK(input.choosePromotion(legal, PieceType::Queen) == MoveInput::Outcome::None);
}

TEST(gui_material_balance) {
    CHECK_EQ(materialBalance(Board()), 0);
    CHECK_EQ(materialBalance(fen("rnb1kbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1")), 9);
    CHECK_EQ(materialBalance(fen("4k3/8/8/8/8/8/8/R3K3 b - - 0 1")), 5);
    CHECK_EQ(materialBalance(fen("4k3/pp6/8/8/8/8/8/4K3 w - - 0 1")), -2);
}

TEST(gui_confirm_buttons_sit_by_the_destination) {
    for (const bool flipped : {false, true}) {
        const BoardGeometry g{100, 50, 800, flipped};
        const float sq = g.squareSize();
        for (int s = 0; s < 64; ++s) {
            const auto to = static_cast<Square>(s);
            const ConfirmButtons b = confirmButtons(g, to);
            // Whole circles inside the board, apart from each other, yes on the left.
            CHECK(b.acceptX - b.radius >= g.x);
            CHECK(b.cancelX + b.radius <= g.x + g.size);
            CHECK(b.y - b.radius >= g.y);
            CHECK(b.y + b.radius <= g.y + g.size);
            CHECK(b.cancelX - b.acceptX > 2 * b.radius);
            // Never over the destination, where the piece now stands.
            CHECK(b.y + b.radius <= g.squareY(to) || b.y - b.radius >= g.squareY(to) + sq);
            CHECK(b.hit(g.squareX(to) + sq / 2, g.squareY(to) + sq / 2) == ConfirmButtons::Hit::None);
            CHECK(b.hit(b.acceptX, b.y) == ConfirmButtons::Hit::Accept);
            CHECK(b.hit(b.cancelX, b.y) == ConfirmButtons::Hit::Cancel);
            CHECK(b.hit((b.acceptX + b.cancelX) / 2, b.y) == ConfirmButtons::Hit::None); // the gap between them
        }
    }
    // Above the destination, except on the top row as shown.
    const BoardGeometry white{0, 0, 800, false};
    CHECK(confirmButtons(white, E4).y < white.squareY(E4));
    CHECK(confirmButtons(white, E8).y > white.squareY(E8) + white.squareSize());
    const BoardGeometry black{0, 0, 800, true};
    CHECK(confirmButtons(black, E1).y > black.squareY(E1) + black.squareSize());
    CHECK(confirmButtons(black, E8).y < black.squareY(E8));
}

TEST(gui_settings_round_trip) {
    AppSettings s;
    s.theme = "VS Code Dark+";
    s.boardStyle = "Green";
    s.pieceSet = "chessnut";
    s.uiScale = 1.25f;
    s.reduceMotion = true;
    s.showCoordinates = false;
    s.showEvalBar = true;
    s.sound = false;
    s.volume = 35;
    s.premoves = false;
    s.confirmMoves = true;
    s.tutor = true;
    s.keepGames = false;
    s.opponent = "Human";
    s.color = 2;
    s.timeControl = "300+3";
    s.customClock = "420+7";
    s.sideBarWidth = 333;
    s.windowWidth = 1920;
    CHECK(parseSettings(serializeSettings(s)) == s);
    CHECK(parseSettings(serializeSettings(AppSettings{})) == AppSettings{});
}

TEST(gui_settings_for_variants_and_online_play) {
    AppSettings s;
    s.variant = "tamerlane";
    s.chess960Start = 518;
    s.tamerlaneSetup = 2;
    s.playerName = "Björn 対局";
    s.onlinePort = 5000;
    CHECK(parseSettings(serializeSettings(s)) == s);
    s.playerName = "two\nlines = 1";
    CHECK_EQ(parseSettings(serializeSettings(s)).playerName, std::string("two lines = 1"));
    const AppSettings out = parseSettings("chess960_start = 960\ntamerlane_setup = 3\nonline_port = 70000\n");
    CHECK_EQ(out.chess960Start, 959);
    CHECK_EQ(out.tamerlaneSetup, 2);
    CHECK_EQ(out.onlinePort, 65535);
    CHECK_EQ(parseSettings("chess960_start = -5\nonline_port = 0\n").onlinePort, 1);
    CHECK_EQ(parseSettings("chess960_start = often\n").chess960Start, -1);
}

TEST(gui_settings_survive_bad_files) {
    // Empty, junk, unknown keys and out-of-range values all leave usable settings.
    CHECK(parseSettings("") == AppSettings{});
    CHECK(parseSettings("\x01\x02 garbage\n=\n==\n# comment\nno equals sign\n") == AppSettings{});
    const AppSettings s = parseSettings("future_key = 7\ncolor = 9\nside_bar_width = -50\nui_scale = 1000\n"
                                        "coordinates = maybe\npanel_height = 12abc\n  theme =  GitHub Light \r\n");
    CHECK_EQ(s.color, 2);
    CHECK_EQ(s.sideBarWidth, 180);
    CHECK_EQ(parseSettings("volume = 250\n").volume, 100);
    CHECK_EQ(s.uiScale, 2.0f);
    CHECK(s.showCoordinates); // unreadable: the default stays
    CHECK_EQ(s.panelHeight, AppSettings{}.panelHeight);
    CHECK_EQ(s.theme, std::string("GitHub Light"));
    // A value can't smuggle in another key.
    AppSettings sneaky;
    sneaky.opponent = "Pebble\ntheme = Hacked";
    CHECK_EQ(parseSettings(serializeSettings(sneaky)).theme, AppSettings{}.theme);
}

TEST(gui_sounds_are_clean) {
    // Every effect has sound in it, stays in range (no clipping), and starts and ends in silence (no clicks).
    for (const int rate : {22050, 44100, 48000}) {
        for (int e = 0; e < NUM_SOUND_EFFECTS; ++e) {
            const std::vector<float> clip = synthesize(static_cast<SoundEffect>(e), rate);
            CHECK(clip.size() > static_cast<std::size_t>(rate / 20)); // at least 50 ms
            CHECK(clip.size() < static_cast<std::size_t>(rate * 3));  // and short
            float peak = 0;
            for (const float s : clip) peak = std::max(peak, std::abs(s));
            CHECK(peak > 0.2f);
            CHECK(peak <= 0.9f + 1e-6f);
            CHECK_EQ(clip.front(), 0.0f);
            CHECK(std::abs(clip.back()) < 1e-3f);
        }
    }
    // The same effect always sounds the same.
    CHECK(synthesize(SoundEffect::Capture, 48000) == synthesize(SoundEffect::Capture, 48000));
}

TEST(gui_premove_targets) {
    // White to move; Black pre-moves. A rook's rays ignore the pieces in the way, which may move.
    const Board b = fen("r3k2r/pppq1ppp/2n5/4p3/4P3/2N5/PPPQ1PPP/R3K2R w KQkq - 0 1");
    const Bitboard rook = premoveTargets(b, A8);
    CHECK(rook & squareBit(A1)); // through its own pawn and White's
    CHECK(rook & squareBit(H8)); // onto its own rook's square: a possible recapture
    CHECK(!(rook & squareBit(B7)));
    // Pawns: one or two forward from the start, and both captures whether or not anything is there.
    const Bitboard pawn = premoveTargets(b, B7);
    CHECK_EQ(pawn, squareBit(B6) | squareBit(B5) | squareBit(A6) | squareBit(C6));
    CHECK_EQ(premoveTargets(b, E5), squareBit(E4) | squareBit(D4) | squareBit(F4));
    // Castling while the rights remain, even with a piece in the way now.
    CHECK(premoveTargets(b, E8) & squareBit(G8));
    CHECK(premoveTargets(b, E8) & squareBit(C8));
    const Board noRights = fen("r3k2r/pppq1ppp/2n5/4p3/4P3/2N5/PPPQ1PPP/R3K2R w KQ - 0 1");
    CHECK(!(premoveTargets(noRights, E8) & (squareBit(G8) | squareBit(C8))));
    CHECK_EQ(premoveTargets(b, D4), Bitboard{0}); // empty square
}

TEST(gui_premove_resolves_against_the_new_position) {
    // Black queued ...exd4 hoping White plays d4; White did.
    Board b = fen("rnbqkbnr/pppp1ppp/8/4p3/3P4/8/PPP1PPPP/RNBQKBNR b KQkq d3 0 2");
    const std::optional<Move> take = resolvePremove(legalMoves(b), E5, D4);
    CHECK(take.has_value());
    CHECK(take->isCapture());
    // A pre-move that isn't legal now resolves to nothing.
    CHECK(!resolvePremove(legalMoves(b), E5, F4).has_value());
    // A promotion becomes a queen.
    b = fen("8/1P6/8/8/8/8/k7/4K3 w - - 0 1");
    const std::optional<Move> promote = resolvePremove(legalMoves(b), B7, B8);
    CHECK(promote.has_value());
    CHECK(promote->promotionType() == PieceType::Queen);
    // Castling, written as the king's two-square step.
    b = fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
    CHECK(resolvePremove(legalMoves(b), E1, G1).has_value());
    CHECK(resolvePremove(legalMoves(b), E1, G1)->isCastle());
}

TEST(gui_premove_input) {
    // White is thinking; Black (the player) picks up a knight and drops it.
    const Board b = fen("rnbqkbnr/pppp1ppp/8/4p3/4P3/8/PPPP1PPP/RNBQKBNR w KQkq e6 0 2");
    const MoveList legal = legalMoves(b);
    MoveInput in;
    CHECK(in.pressPremove(b, Color::Black, G1) == MoveInput::Outcome::None); // not the player's piece
    CHECK_EQ(in.selected(), NO_SQUARE);
    CHECK(in.pressPremove(b, Color::Black, G8) == MoveInput::Outcome::None);
    CHECK(in.premoving());
    CHECK(in.dragging());
    CHECK(in.release(legal, F6) == MoveInput::Outcome::Premove);
    CHECK_EQ(in.premoveFrom(), G8);
    CHECK_EQ(in.premoveTo(), F6);
    CHECK_EQ(in.selected(), NO_SQUARE);
    // Click, then click a square the piece can't reach: no pre-move, and the selection goes.
    CHECK(in.pressPremove(b, Color::Black, G8) == MoveInput::Outcome::None);
    CHECK(in.release(legal, G8) == MoveInput::Outcome::None); // a click: stays selected
    CHECK_EQ(in.selected(), G8);
    CHECK(in.pressPremove(b, Color::Black, G4) == MoveInput::Outcome::None);
    CHECK_EQ(in.selected(), NO_SQUARE);
    // Picked up for a pre-move, but White moved first: the next press carries on as a normal move.
    CHECK(in.pressPremove(b, Color::Black, G8) == MoveInput::Outcome::None);
    CHECK(in.release(legal, G8) == MoveInput::Outcome::None);
    const Board after = fen("rnbqkbnr/pppp1ppp/8/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R b KQkq - 1 2");
    CHECK(in.press(after, legalMoves(after), F6, true) == MoveInput::Outcome::Move);
    CHECK(!in.premoving());
    CHECK_EQ(in.move().from(), G8);
}

TEST(gui_piece_held_for_a_premove_carries_on_when_the_opponent_moves) {
    // White is thinking; Black holds a knight. White plays Nf3, and the drop after it is a normal move.
    const Board b = fen("rnbqkbnr/pppp1ppp/8/4p3/4P3/8/PPPP1PPP/RNBQKBNR w KQkq - 0 2");
    const Board after = fen("rnbqkbnr/pppp1ppp/8/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R b KQkq - 1 2");
    MoveInput in;
    in.pressPremove(b, Color::Black, G8);
    in.carryOnAsMove(after);
    CHECK(!in.premoving());
    CHECK(in.dragging());
    CHECK_EQ(in.selected(), G8);
    CHECK(in.release(legalMoves(after), F6) == MoveInput::Outcome::Move);
    CHECK_EQ(in.move().from(), G8);
    // Dropped where only a pre-move could go, it snaps back.
    in.reset();
    in.pressPremove(b, Color::Black, D8);
    in.carryOnAsMove(after);
    CHECK(in.release(legalMoves(after), D1) == MoveInput::Outcome::None);
    // If White's move captured the held piece, there's nothing left to hold.
    const Board captured = fen("rnbqkbQr/pppp1ppp/8/4p3/4P3/8/PPPP1PPP/RNB1KBNR b KQkq - 0 2");
    in.reset();
    in.pressPremove(b, Color::Black, G8);
    in.carryOnAsMove(captured);
    CHECK(!in.dragging());
    CHECK(!in.premoving());
    CHECK_EQ(in.selected(), NO_SQUARE);
    in.carryOnAsMove(after); // nor when nothing was held
    CHECK_EQ(in.selected(), NO_SQUARE);
}

TEST(gui_geometry_and_input_edge_cases) {
    // Zero and negative board sizes never return a square.
    const BoardGeometry empty{10, 20, 0, false};
    CHECK_EQ(empty.squareAt(10, 20), NO_SQUARE);
    const BoardGeometry neg{0, 0, -80, true};
    CHECK_EQ(neg.squareAt(0, 0), NO_SQUARE);

    // Click-to-move promotion, and pressPremove ignored while promotion is pending.
    const Board promoBoard = fen("8/4P1k1/8/8/8/8/8/4K3 w - - 0 1");
    const MoveList promoLegal = legalMoves(promoBoard);
    MoveInput in;
    CHECK(in.press(promoBoard, promoLegal, E7, true) == MoveInput::Outcome::None);
    CHECK(in.release(promoLegal, E7) == MoveInput::Outcome::None);
    CHECK(in.press(promoBoard, promoLegal, E8, true) == MoveInput::Outcome::NeedsPromotion);
    CHECK_EQ(in.promotionFrom(), E7);
    CHECK(in.pressPremove(promoBoard, Color::Black, G7) == MoveInput::Outcome::None);
    CHECK(in.promotionPending());
    in.reset();
    CHECK(!in.promotionPending());
    CHECK_EQ(in.selected(), NO_SQUARE);

    // Pre-move targets for knight, bishop, queen, and king without rights.
    const Board b = fen("4k3/8/8/3q4/2B5/5N2/8/4K3 w - - 0 1");
    CHECK_EQ(popCount(premoveTargets(b, F3)), 8);
    CHECK_EQ(popCount(premoveTargets(b, C4)), 11);
    CHECK_EQ(popCount(premoveTargets(b, D5)), 27);
    CHECK_EQ(popCount(premoveTargets(b, E1)), 5);

    // En passant and queenside castling pre-move resolution.
    const Board epBoard = fen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1");
    const std::optional<Move> ep = resolvePremove(legalMoves(epBoard), E5, D6);
    CHECK(ep.has_value() && ep->isEnPassant());
    const Board castleBoard = fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
    const std::optional<Move> qCastle = resolvePremove(legalMoves(castleBoard), E1, C1);
    CHECK(qCastle.has_value() && qCastle->flag() == MoveFlag::QueenCastle);

    // Premove input: clicking same piece twice deselects, dropping off-board keeps selection, switching piece works.
    const Board switchBoard = fen("r3k2r/3p4/8/8/8/8/8/R3K2R w KQkq - 0 1");
    CHECK(in.pressPremove(switchBoard, Color::Black, A8) == MoveInput::Outcome::None);
    CHECK(in.release(legalMoves(switchBoard), NO_SQUARE) == MoveInput::Outcome::None);
    CHECK_EQ(in.selected(), A8);
    CHECK(in.pressPremove(switchBoard, Color::Black, D7) == MoveInput::Outcome::None); // not in A8's premoveTargets
    CHECK(in.release(legalMoves(switchBoard), D7) == MoveInput::Outcome::None);
    CHECK_EQ(in.selected(), D7);
    CHECK(in.pressPremove(switchBoard, Color::Black, D7) == MoveInput::Outcome::None);
    CHECK(in.release(legalMoves(switchBoard), D7) == MoveInput::Outcome::None);
    CHECK_EQ(in.selected(), NO_SQUARE);
}

TEST(gui_settings_bool_variants_and_bounds) {
    const AppSettings on = parseSettings("coordinates = yes\nlegal_moves = 1\nlast_move = on\n"
                                         "animate = true\npieces = \nui_scale = 10\n"
                                         "window_width = 50\nwindow_height = 50000\npanel_height = 10\n");
    CHECK(on.showCoordinates);
    CHECK(on.showLegalMoves);
    CHECK(on.highlightLastMove);
    CHECK(on.animateMoves);
    CHECK_EQ(on.pieceSet, std::string("builtin")); // empty pieces value ignored
    CHECK_EQ(on.uiScale, 0.75f);                   // clamped from 10% to 75%
    CHECK_EQ(on.windowWidth, 640);
    CHECK_EQ(on.windowHeight, 10000);
    CHECK_EQ(on.panelHeight, 80);

    const AppSettings off = parseSettings("coordinates = no\nlegal_moves = 0\nlast_move = off\nanimate = false\n");
    CHECK(!off.showCoordinates);
    CHECK(!off.showLegalMoves);
    CHECK(!off.highlightLastMove);
    CHECK(!off.animateMoves);
    CHECK(!settingsPath().empty() || std::getenv("HOME") == nullptr);
}

// ---- Hints ----

TEST(gui_hints_show_the_piece_then_the_move) {
    const Move e4(E2, E4, MoveFlag::DoublePawnPush);
    Hints h;
    CHECK_EQ(h.left(), Hints::PER_GAME);
    CHECK(h.canAsk(1));
    // Asking in a new position needs the engine first, and shows and costs nothing yet.
    CHECK(!h.ask(1));
    CHECK_EQ(h.used(), 0);
    CHECK(h.step(1) == Hints::Step::None);
    CHECK(h.move(1).isNull());
    h.give(1, e4);
    CHECK_EQ(h.used(), 1);
    CHECK(h.step(1) == Hints::Step::Piece);
    CHECK(h.move(1) == e4);
    // Asking again shows the move, at no extra cost, and then there's nothing more to show.
    CHECK(h.ask(1));
    CHECK(h.step(1) == Hints::Step::Move);
    CHECK(h.ask(1));
    CHECK(h.step(1) == Hints::Step::Move);
    CHECK_EQ(h.used(), 1);
    // It belongs to its position only.
    CHECK(h.step(2) == Hints::Step::None);
    CHECK(h.move(2).isNull());
}

TEST(gui_hints_stay_paid_for_after_a_takeback) {
    const Move e4(E2, E4, MoveFlag::DoublePawnPush);
    const Move nf3(G1, F3);
    Hints h;
    h.give(1, e4);
    h.hide();
    CHECK(h.step(1) == Hints::Step::None);
    h.give(2, nf3);
    CHECK_EQ(h.used(), 2);
    // Back to the first position: its hint is free, and starts from the piece again.
    CHECK(h.ask(1));
    CHECK(h.step(1) == Hints::Step::Piece);
    CHECK(h.move(1) == e4);
    CHECK(h.step(2) == Hints::Step::None);
    h.give(1, e4); // the same position twice costs once
    CHECK_EQ(h.used(), 2);
}

TEST(gui_hints_run_out) {
    const Move e4(E2, E4, MoveFlag::DoublePawnPush);
    Hints h;
    for (int i = 1; i <= Hints::PER_GAME; ++i) h.give(static_cast<std::uint64_t>(i), e4);
    CHECK_EQ(h.left(), 0);
    CHECK(!h.canAsk(99));
    h.give(99, e4);
    CHECK_EQ(h.used(), Hints::PER_GAME);
    CHECK(h.move(99).isNull());
    CHECK(h.canAsk(1)); // already paid for
}

TEST(gui_hints_restore_the_count_from_a_save) {
    Hints h;
    h.restore("2");
    CHECK_EQ(h.used(), 2);
    CHECK_EQ(h.left(), Hints::PER_GAME - 2);
    h.restore("0");
    CHECK_EQ(h.used(), 0);
    for (const char* bad : {"", "two", "2x", " 2", "-1"}) {
        h.restore(bad);
        CHECK_EQ(h.used(), 0);
    }
    h.restore("250");
    CHECK_EQ(h.left(), 0);
    h.restore("99999999999999999999"); // doesn't fit an int: unreadable
    CHECK_EQ(h.used(), 0);
}

// ---- Motion: easings, the gliding highlight and hold to confirm ----

TEST(gui_easings_start_and_end_in_place) {
    CHECK_EQ(motion::easeOut(0), 0.0f);
    CHECK_EQ(motion::easeOut(1), 1.0f);
    CHECK_EQ(motion::spring(0), 0.0f);
    CHECK(std::abs(motion::spring(1) - 1.0f) < 1e-6f);
    CHECK(motion::easeOut(0.5f) > 0.5f); // quick start
    // The spring overshoots a little on the way, then settles.
    float peak = 0;
    for (int i = 0; i <= 100; ++i) peak = std::max(peak, motion::spring(i / 100.0f));
    CHECK(peak > 1.05f && peak < 1.15f);
    CHECK_EQ(motion::spring(2), motion::spring(1)); // clamped
}

TEST(gui_entrance_fades_in_and_settles_into_place) {
    const motion::Entrance start = motion::entrance(0.0);
    CHECK_EQ(start.alpha, 0.0f);
    CHECK_EQ(start.offset, 1.0f);
    const motion::Entrance mid = motion::entrance(motion::FAST);
    CHECK_EQ(mid.alpha, 1.0f); // seen in full before it has stopped moving
    CHECK(mid.offset > 0 && mid.offset < 1);
    CHECK(!mid.done());
    CHECK(motion::entrance(motion::NORMAL + 0.001).done());
    CHECK(motion::entrance(1e9).done()); // long since shown
    // Motion off: it still fades, but appears in place.
    const motion::Entrance still = motion::entrance(0.0, false);
    CHECK_EQ(still.offset, 0.0f);
    CHECK(still.alpha < 1);
    CHECK(motion::entrance(motion::FAST + 0.001, false).done());
}

TEST(gui_shimmer_sweeps_across_and_starts_again) {
    CHECK_EQ(motion::shimmer(0.0), 0.0f);
    CHECK(std::abs(motion::shimmer(motion::SHIMMER / 2) - 0.5f) < 1e-5f);
    CHECK(motion::shimmer(motion::SHIMMER * 0.99) > 0.98f);
    CHECK(motion::shimmer(motion::SHIMMER * 1.01) < 0.02f); // round again
    CHECK(motion::shimmer(12345.678) >= 0 && motion::shimmer(12345.678) < 1);
}

TEST(gui_pop_grows_past_full_size_and_settles) {
    const motion::Pop start = motion::pop(0.0);
    CHECK_EQ(start.alpha, 0.0f);
    CHECK(std::abs(start.scale - 0.9f) < 1e-6f);
    float peak = 0;
    for (int i = 0; i <= 50; ++i) peak = std::max(peak, motion::pop(motion::SLOW * i / 50).scale);
    CHECK(peak > 1.0f && peak < 1.02f); // just past full size, not a bounce
    CHECK(!motion::pop(motion::NORMAL).done());
    CHECK(motion::pop(motion::SLOW + 0.001).done());
    const motion::Pop still = motion::pop(0.0, false); // motion off: fades in at full size
    CHECK_EQ(still.scale, 1.0f);
    CHECK(motion::pop(motion::FAST + 0.001, false).done());
}

TEST(gui_glide_appears_in_place_then_springs_to_a_new_choice) {
    Glide glide;
    const GlideRect white{0, 0, 50, 20};
    const GlideRect black{60, 0, 50, 20};
    CHECK(glide.update(0, white, 10.0) == white); // no flying in from a corner
    CHECK(!glide.moving(10.0));

    CHECK(glide.update(1, black, 11.0) == white); // the glide starts where it was
    CHECK(glide.moving(11.0));
    const GlideRect mid = glide.update(1, black, 11.0 + motion::SLOW / 4);
    CHECK(mid.x > white.x && mid.x < black.x);
    // It passes the target a little before settling on it.
    float furthest = 0;
    for (int i = 1; i < 40; ++i) furthest = std::max(furthest, glide.update(1, black, 11.0 + motion::SLOW * i / 40).x);
    CHECK(furthest > black.x);
    const double done = 11.0 + motion::SLOW + 0.001;
    CHECK(glide.update(1, black, done) == black);
    CHECK(!glide.moving(done));
}

TEST(gui_glide_follows_layout_at_once_and_turns_mid_glide) {
    Glide glide;
    glide.update(0, {0, 0, 50, 20}, 0.0);
    // The same option moved (say the side bar got narrower and the chips wrapped): no glide.
    const GlideRect wrapped{0, 30, 50, 20};
    CHECK(glide.update(0, wrapped, 1.0) == wrapped);
    CHECK(!glide.moving(1.0));

    // A new choice part-way through a glide starts from where the highlight is, not where it was going.
    glide.update(1, {100, 30, 50, 20}, 2.0);
    const GlideRect shown = glide.update(1, {100, 30, 50, 20}, 2.0 + motion::SLOW / 3);
    const GlideRect turned = glide.update(2, {200, 30, 50, 20}, 2.0 + motion::SLOW / 3);
    CHECK(turned == shown);
    CHECK(glide.update(2, {200, 30, 50, 20}, 3.0) == (GlideRect{200, 30, 50, 20}));
}

TEST(gui_glide_ease_out_never_overshoots_and_reset_appears_in_place) {
    Glide glide(Glide::Curve::EaseOut);
    glide.update(0, {0, 0, 50, 20}, 0.0);
    glide.update(5, {0, 400, 50, 20}, 1.0); // far down a list
    float last = 0;
    for (int i = 1; i < 40; ++i) {
        const float y = glide.update(5, {0, 400, 50, 20}, 1.0 + motion::NORMAL * i / 40).y;
        CHECK(y >= last && y <= 400); // always closer, never past
        last = y;
    }
    CHECK(!glide.moving(1.0 + motion::NORMAL + 0.001));
    // Hidden for a while (say the side bar was closed), then shown on another option: no flight from the old place.
    glide.reset();
    CHECK(glide.update(1, {0, 50, 50, 20}, 5.0) == (GlideRect{0, 50, 50, 20}));
    CHECK(!glide.moving(5.0));
}

TEST(gui_glide_jumps_with_motion_off) {
    Glide glide;
    glide.update(0, {0, 0, 50, 20}, 0.0);
    // A new choice part-way through a glide, with motion turned off: straight there.
    glide.update(1, {100, 0, 50, 20}, 1.0);
    CHECK(glide.update(2, {200, 0, 50, 20}, 1.05, false) == (GlideRect{200, 0, 50, 20}));
    CHECK(!glide.moving(1.05));
    CHECK(!parseSettings("").reduceMotion);
    CHECK(parseSettings("reduce_motion = yes\n").reduceMotion);
}

TEST(gui_follow_trails_its_target_and_settles) {
    Follow lean;
    CHECK(lean.settled());
    float peak = 0;
    for (int i = 0; i < 120; ++i) { // a second at 120 frames a second, pulled 5 across and 3 down
        lean.update(5, 3, 1.0f / 120);
        if (i == 0) CHECK(lean.x() > 0 && lean.x() < 1); // trails behind at first
        peak = std::max(peak, lean.x());
    }
    CHECK(peak > 5 && peak < 5.5f); // a slight wobble past it
    CHECK(lean.settled());
    CHECK_EQ(lean.x(), 5.0f);
    CHECK_EQ(lean.y(), 3.0f);
    // Let go after a long sleep: the frame is cut short, so it starts back rather than jumping or flying off.
    lean.update(0, 0, 5.0f);
    CHECK(lean.x() > 0 && lean.x() < 5);
    CHECK(!lean.settled());
    for (int i = 0; i < 60; ++i) lean.update(0, 0, 1.0f / 60);
    CHECK(lean.settled());
    CHECK_EQ(lean.x(), 0.0f);
}

TEST(gui_check_mark_springs_in_and_shrinks_away) {
    CheckMark mark;
    mark.update(true, 0.0); // first sight: drawn as it is
    CHECK_EQ(mark.scale(0.0), 1.0f);
    CHECK_EQ(mark.fill(0.0), 1.0f);
    CHECK(!mark.animating(0.0));

    mark.update(false, 1.0); // unticked
    CHECK(mark.scale(1.0) > 0.99f);
    CHECK(mark.scale(1.0 + motion::FAST / 2) < 1.0f);
    CHECK_EQ(mark.scale(1.0 + motion::FAST + 0.001), 0.0f);
    CHECK_EQ(mark.fill(1.0 + motion::FAST + 0.001), 0.0f);

    mark.update(true, 2.0); // ticked again
    CHECK_EQ(mark.scale(2.0), 0.0f);
    float peak = 0;
    for (int i = 0; i <= 50; ++i) peak = std::max(peak, mark.scale(2.0 + motion::NORMAL * i / 50));
    CHECK(peak > 1.05f); // springs past full size
    CHECK(std::abs(mark.scale(2.0 + motion::NORMAL + 0.001) - 1.0f) < 1e-6f);
    CHECK(mark.animating(2.1));
    CHECK(!mark.animating(2.0 + motion::NORMAL + 0.001));
    mark.update(true, 2.1); // the same value again changes nothing
    CHECK(mark.scale(2.1) > 0.5f);

    mark.update(false, 3.0, false); // motion off: straight to the end
    CHECK_EQ(mark.scale(3.0), 0.0f);
    CHECK(!mark.animating(3.0));
}

TEST(gui_hold_to_confirm_acts_once_after_the_full_hold) {
    HoldToConfirm hold;
    const double hold_s = HoldToConfirm::HOLD_SECONDS;
    CHECK(!hold.update(false, 0.0));
    CHECK_EQ(hold.fill(0.0), 0.0f);
    double t = 1.0;
    CHECK(!hold.update(true, t));
    bool acted = false;
    int times = 0;
    for (; t < 1.0 + hold_s + 0.5; t += 0.016) {
        if (hold.update(true, t)) {
            acted = true;
            ++times;
            CHECK(t >= 1.0 + hold_s);
        }
        CHECK(hold.fill(t) <= 1.0f);
    }
    CHECK(acted);
    CHECK_EQ(times, 1); // holding on doesn't act again
    CHECK_EQ(hold.fill(t), 1.0f);
    CHECK(!hold.update(false, t));
    CHECK_EQ(hold.fill(t), 0.0f);  // after acting the fill just clears
    CHECK(!hold.hintVisible(t));   // and there's nothing to explain
    CHECK(!hold.animating(t));
}

TEST(gui_hold_to_confirm_early_release_explains_and_empties) {
    HoldToConfirm hold;
    double t = 5.0;
    hold.update(true, t);
    for (int i = 0; i < 10; ++i) CHECK(!hold.update(true, t += 0.016));
    const float before = hold.fill(t);
    CHECK(before > 0 && before < 1);
    CHECK(!hold.update(false, t + 0.016)); // let go early: nothing happens
    CHECK(hold.hintVisible(t + 0.016));
    CHECK(hold.animating(t + 0.02));
    CHECK(hold.fill(t + 0.02) < before); // emptying
    const double emptied = t + 0.016 + motion::FAST + 0.001;
    CHECK_EQ(hold.fill(emptied), 0.0f);
    CHECK(!hold.animating(emptied));
    CHECK(hold.hintVisible(t + 1.5));
    CHECK(!hold.hintVisible(t + 0.016 + HoldToConfirm::HINT_SECONDS + 0.001));
    // Pressing again starts a fresh hold and hides the hint.
    hold.update(false, t + 1.0);
    CHECK(!hold.update(true, t + 1.1));
    CHECK(!hold.hintVisible(t + 1.1));
    CHECK_EQ(hold.fill(t + 1.1), 0.0f);
}

TEST(gui_hold_to_confirm_forgets_a_press_while_off_screen) {
    HoldToConfirm hold;
    hold.update(true, 0.0);
    hold.update(true, 0.3);
    // No frames for the button for a while (it was hidden), then it's back and not held: no hint, no fill.
    CHECK(!hold.update(false, 10.0));
    CHECK(!hold.hintVisible(10.0));
    CHECK_EQ(hold.fill(10.0), 0.0f);
    // A frame gap mid-press doesn't count towards the hold either.
    hold.update(true, 20.0);
    CHECK(!hold.update(true, 21.0));
    CHECK(hold.fill(21.0) < 0.1f);
}

TEST(gui_window_fits_the_display) {
    // At 100% on a big screen: as saved.
    CHECK(fitWindow(1440, 900, 1.0f, {1920, 1032}) == (WindowSize{1440, 900}));
    // Scaled with the display, so there's as much room for the board as at 100%.
    CHECK(fitWindow(1440, 900, 2.0f, {3840, 2064}) == (WindowSize{2880, 1800}));
    CHECK(fitWindow(1440, 900, 1.25f, {2560, 1380}) == (WindowSize{1800, 1125}));
    // Never bigger than fits, with the title bar (32 at 100%) still on the screen.
    CHECK(fitWindow(1440, 900, 1.0f, {1366, 728}) == (WindowSize{1366, 696}));
    CHECK(fitWindow(1440, 900, 2.0f, {1920, 984}) == (WindowSize{1920, 920}));
    // A display that doesn't say how big it is doesn't limit anything.
    CHECK(fitWindow(760, 560, 1.5f, {0, 0}) == (WindowSize{1140, 840}));
}

TEST(gui_wording_says_who_is_better) {
    CHECK_EQ(verdictText(0), std::string("Even"));
    CHECK_EQ(verdictText(-29), std::string("Even"));
    CHECK_EQ(verdictText(30), std::string("White is slightly better"));
    CHECK_EQ(verdictText(-150), std::string("Black is better"));
    CHECK_EQ(verdictText(300), std::string("White is winning"));
    CHECK_EQ(verdictText(search::MATE - 5), std::string("White mates in 3"));
    CHECK_EQ(verdictText(-(search::MATE - 2)), std::string("Black mates in 1"));
}

TEST(gui_wording_explains_clocks) {
    CHECK_EQ(clockName(300'000, 3'000), std::string("5+3"));
    CHECK_EQ(clockName(90'000, 0), std::string("1:30+0"));
    CHECK_EQ(clockDescription(60'000, 0), std::string("1 minute each"));
    CHECK_EQ(clockDescription(180'000, 2'000), std::string("3 minutes each, plus 2 seconds a move"));
    CHECK_EQ(clockDescription(90'000, 1'000), std::string("1 minute 30 seconds each, plus 1 second a move"));
    CHECK_EQ(clockDescription(30'000, 0), std::string("30 seconds each"));
}

TEST(gui_captured_pieces_are_counted_from_the_game) {
    const auto after = [](Board board, const std::vector<std::string>& moves, Color color) {
        std::vector<Board> positions = {board};
        for (const std::string& text : moves) {
            const std::optional<Move> move = moveFromUci(board, text);
            CHECK(move.has_value());
            board.makeMove(*move);
            positions.push_back(board);
        }
        return capturedPieces(positions, color);
    };
    using Counts = std::array<int, 5>;
    const std::vector<std::string> trade = {"e2e4", "d7d5", "e4d5", "d8d5", "b1c3", "a7a6", "c3d5"};
    CHECK(after(Board(), trade, Color::Black) == (Counts{1, 0, 0, 0, 1}));
    CHECK(after(Board(), trade, Color::White) == (Counts{1, 0, 0, 0, 0}));
    // Taken in passing.
    CHECK(after(Board(), {"e2e4", "a7a6", "e4e5", "d7d5", "e5d6"}, Color::Black) == (Counts{1, 0, 0, 0, 0}));
    // An endgame starts with nothing captured, and a pawn that promotes with a capture isn't lost.
    const Board endgame = Board::fromFen("1n2k3/P7/8/8/8/8/8/4K3 w - - 0 1");
    CHECK(after(endgame, {}, Color::Black) == Counts{});
    CHECK(after(endgame, {"a7b8q"}, Color::Black) == (Counts{0, 1, 0, 0, 0}));
    CHECK(after(endgame, {"a7b8q"}, Color::White) == Counts{});
}
