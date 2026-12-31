// The opening book: reading it, choosing from it, and making one from games (book.h).
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "board.h"
#include "book.h"
#include "bot.h"
#include "chess960.h"
#include "game.h"
#include "paths.h"
#include "pgn.h"
#include "savegame.h"
#include "test_framework.h"

namespace {
const char* const SMALL = "# a comment\n"
                          "e2e4 60\n"
                          " e7e5 40\n"
                          "  g1f3 40\n"
                          " c7c5 20\n"
                          "\n"
                          "d2d4 30\r\n"
                          " g8f6 30\n"
                          "g1f3 10\n";

Game played(const std::vector<std::string>& moves) {
    Game game;
    for (const std::string& m : moves) CHECK(game.playUci(m));
    return game;
}

std::string line(const OpeningBook& book, const Board& board) {
    std::string out;
    for (const OpeningBook::Choice& c : book.choices(board)) {
        out += (out.empty() ? "" : ", ") + toUci(c.move) + " " + std::to_string(c.games);
    }
    return out;
}

std::string problemWith(const std::string& text) {
    try {
        OpeningBook::read(text);
    } catch (const BookError& e) {
        return e.what();
    }
    return "";
}
} // namespace

TEST(book_reads_its_file) {
    const OpeningBook book = OpeningBook::read(SMALL);
    CHECK_EQ(book.size(), std::size_t{4}); // the start, and after 1. e4, 1. e4 e5 and 1. d4
    CHECK_EQ(line(book, Board()), std::string("e2e4 60, d2d4 30, g1f3 10"));
    CHECK_EQ(line(book, played({"e2e4"}).board()), std::string("e7e5 40, c7c5 20"));
    CHECK_EQ(line(book, played({"e2e4", "e7e5"}).board()), std::string("g1f3 40"));
    CHECK_EQ(line(book, played({"e2e4", "c7c5"}).board()), std::string());
    CHECK_EQ(line(book, played({"a2a3"}).board()), std::string());
    CHECK_EQ(OpeningBook::read("").size(), std::size_t{0});
    CHECK(OpeningBook().choices(Board()).empty());
}

TEST(book_knows_other_move_orders) {
    // 1. d4 Nf6 2. c4 e6, with an answer to it; 1. c4 e6 2. d4 Nf6 gets to the same position.
    const OpeningBook book = OpeningBook::read("d2d4 9\n g8f6 9\n  c2c4 9\n   e7e6 9\n    b1c3 9\n");
    CHECK_EQ(line(book, played({"c2c4", "e7e6", "d2d4", "g8f6"}).board()), std::string("b1c3 9"));
}

TEST(book_explains_what_is_wrong) {
    CHECK_EQ(problemWith("e2e4 5\n  e7e5 5\n"),
             std::string("line 2: it's indented more than one space past the move before it"));
    CHECK_EQ(problemWith(" e2e4 5\n"),
             std::string("line 1: it's indented more than one space past the move before it"));
    CHECK_EQ(problemWith("e2e4 5\n e2e4 5\n"), std::string("line 2: illegal move e2e4"));
    CHECK_EQ(problemWith("# top\ne2e5 5"), std::string("line 2: illegal move e2e5"));
    CHECK_EQ(problemWith("0000 5"), std::string("line 1: illegal move 0000"));
    CHECK_EQ(problemWith("e2e4"), std::string("line 1: expected a move and a number of games"));
    for (const char* bad : {"e2e4 ", "e2e4 0", "e2e4 -3", "e2e4 many", "e2e4 5 6", "e2e4 99999999999"}) {
        CHECK_EQ(problemWith(bad), std::string("line 1: expected a number of games after the move"));
    }
    CHECK_EQ(problemWith("e2e4 5\ne2e4 6"), std::string("line 2: this position already has the move e2e4"));
}

TEST(book_picks_common_moves_more_often) {
    const OpeningBook book = OpeningBook::read(SMALL);
    std::mt19937_64 random(7);
    std::map<std::string, int> picked;
    for (int i = 0; i < 2000; ++i) ++picked[toUci(*book.pick(Board(), random))];
    CHECK_EQ(static_cast<int>(picked.size()), 3);
    CHECK(picked["e2e4"] > 1050 && picked["e2e4"] < 1350); // 60 in 100
    CHECK(picked["g1f3"] > 120 && picked["g1f3"] < 290);   // 10 in 100
    CHECK(!book.pick(played({"h2h4"}).board(), random).has_value());
    // Chess960's standard arrangement looks the same, but castling is written another way there.
    CHECK(!book.pick(chess960Start(CHESS960_STANDARD_POSITION), random).has_value());
}

// assets/openings.txt, as the app reads it.
TEST(book_in_the_app_is_a_good_one) {
    const std::optional<std::string> text = readWholeFile(pathFromUtf8(CHESS_SOURCE_ASSETS) / "openings.txt");
    CHECK(text.has_value());
    const OpeningBook book = OpeningBook::read(*text);
    CHECK(book.size() > 3000);
    // The moves everyone knows, in the order of how often they're played.
    std::vector<std::string> first;
    for (const OpeningBook::Choice& c : book.choices(Board())) first.push_back(toUci(c.move));
    CHECK(first == (std::vector<std::string>{"e2e4", "d2d4", "g1f3", "c2c4"}));
    // Famous openings are in it: the Ruy Lopez, the Najdorf, the King's Indian, the King's Gambit.
    for (const std::vector<std::string>& moves : std::vector<std::vector<std::string>>{
             {"e2e4", "e7e5", "g1f3", "b8c6", "f1b5", "a7a6", "b5a4", "g8f6", "e1g1"},
             {"e2e4", "c7c5", "g1f3", "d7d6", "d2d4", "c5d4", "f3d4", "g8f6", "b1c3", "a7a6"},
             {"d2d4", "g8f6", "c2c4", "g7g6", "b1c3", "f8g7", "e2e4", "d7d6"},
             {"e2e4", "e7e5", "f2f4"}}) {
        Game game;
        for (const std::string& m : moves) {
            CHECK(line(book, game.board()).find(m + " ") != std::string::npos);
            CHECK(game.playUci(m));
        }
    }
    // The bots stay in it for a while: most lines go on for at least six moves by both sides together.
    std::mt19937_64 random(3);
    int plies = 0;
    for (int i = 0; i < 200; ++i) {
        Board board;
        for (int ply = 0; ply < 16; ++ply, ++plies) {
            const std::optional<Move> move = book.pick(board, random);
            if (!move) break;
            board.makeMove(*move);
        }
    }
    CHECK(plies > 200 * 6);
}

TEST(book_builder_counts_games) {
    BookBuilder builder;
    builder.add(played({"e2e4", "e7e5", "g1f3", "b8c6"}), 3);
    builder.add(played({"e2e4", "e7e5", "g1f3"}), 3);
    builder.add(played({"e2e4", "c7c5"}), 3);
    builder.add(played({"d2d4"}), 3);
    builder.add(played({}), 3);
    builder.add(Game(Board::fromFen("4k3/8/8/8/8/8/4P3/4K3 w - - 0 1")), 3); // not from the start
    builder.add(Game(chess960Start(0)), 3);
    CHECK_EQ(builder.games(), 5);
    CHECK_EQ(builder.write({}), std::string("e2e4 3\n e7e5 2\n  g1f3 2\n c7c5 1\nd2d4 1\n"));
    BookBuilder::Limits limits;
    limits.minGames = 2;
    CHECK_EQ(builder.write(limits), std::string("e2e4 3\n e7e5 2\n  g1f3 2\n"));
    limits.minGames = 1;
    limits.minShare = 0.3; // 1. d4 was in one game of four, 1...c5 in one of three
    CHECK_EQ(builder.write(limits), std::string("e2e4 3\n e7e5 2\n  g1f3 2\n c7c5 1\n"));
    limits.accept = [](const Board&, Move move) { return toUci(move) != "e7e5"; }; // takes 2. Nf3 with it
    CHECK_EQ(builder.write(limits), std::string("e2e4 3\n c7c5 1\n"));
}

TEST(book_builder_writes_each_position_once) {
    // Two orders of moves that meet, one of them more common, and a game that goes round in circles.
    BookBuilder builder;
    builder.add(played({"d2d4", "g8f6", "c2c4", "e7e6", "b1c3"}), 9);
    builder.add(played({"d2d4", "g8f6", "c2c4", "e7e6", "g1f3"}), 9);
    builder.add(played({"c2c4", "e7e6", "d2d4", "g8f6", "b1c3"}), 9);
    builder.add(played({"g1f3", "g8f6", "f3g1", "f6g8", "g1f3", "g8f6"}), 9);
    const std::string text = builder.write({});
    CHECK_EQ(text, std::string("d2d4 2\n g8f6 2\n  c2c4 2\n   e7e6 2\n    b1c3 2\n    g1f3 1\n"
                               "g1f3 2\n g8f6 2\n  f3g1 1\n   f6g8 1\n"
                               "c2c4 1\n e7e6 1\n  d2d4 1\n   g8f6 1\n"));
    const OpeningBook book = OpeningBook::read(text);
    CHECK_EQ(line(book, played({"c2c4", "e7e6", "d2d4", "g8f6"}).board()), std::string("b1c3 2, g1f3 1"));
}

TEST(book_stream_takes_games_apart) {
    const std::string first = "[Event \"One\"]\n[White \"A\"]\n\n1. e4 { a comment\n[%clk 0:03:00] } e5 1-0\n\n";
    const std::string second = "[Event \"Two\"]\n\n1. d4 *\n";
    std::istringstream in("\n\n" + first + second + "\n[Event \"Three\"]\n\n*");
    PgnStream stream(in);
    CHECK_EQ(stream.next().value_or("none"), first);
    CHECK_EQ(stream.next().value_or("none"), second + "\n");
    CHECK_EQ(stream.next().value_or("none"), std::string("[Event \"Three\"]\n\n*\n"));
    CHECK(!stream.next().has_value());
    CHECK(!stream.next().has_value());
    std::istringstream nothing("\n \n");
    CHECK(!PgnStream(nothing).next().has_value());
    // It takes them where the PGN reader does.
    std::istringstream again(first + second);
    PgnStream both(again);
    CHECK_EQ(parsePgn(*both.next()).at(0).game.moves().size(), std::size_t{2});
    CHECK_EQ(parsePgn(*both.next()).at(0).tag("Event"), std::string("Two"));
}

TEST(book_filter_goes_by_the_tags) {
    const auto game = [](const std::string& tags) { return "[Event \"Rated Blitz game\"]\n" + tags + "\n1. e4 *\n"; };
    const std::string good = "[WhiteElo \"2100\"]\n[BlackElo \"2050\"]\n"
                             "[TimeControl \"180+2\"]\n[Termination \"Normal\"]\n";
    BookFilter filter;
    CHECK(filter.accepts(game("")));
    CHECK(filter.accepts(game(good)));
    for (const char* bad : {"[Variant \"Chess960\"]\n", "[FEN \"4k3/8/8/8/8/8/4P3/4K3 w - - 0 1\"]\n",
                            "[WhiteTitle \"BOT\"]\n", "[BlackTitle \"BOT\"]\n", "[BlackType \"program\"]\n",
                            "[Termination \"Abandoned\"]\n"}) {
        CHECK(!filter.accepts(game(bad)));
    }
    CHECK(filter.accepts(game("[Variant \"Standard\"]\n[WhiteTitle \"GM\"]\n[WhiteType \"human\"]\n")));
    // Only the tags count, not what a comment says.
    CHECK(filter.accepts("[Event \"x\"]\n\n1. e4 {\n[Variant \"Chess960\"] } *\n"));

    filter.minRating = 2050;
    CHECK(filter.accepts(game(good)));
    CHECK(!filter.accepts(game("")));
    CHECK(!filter.accepts(game("[WhiteElo \"?\"]\n[BlackElo \"2400\"]\n")));
    filter.minRating = 2051;
    CHECK(!filter.accepts(game(good)));

    filter.minRating = 0;
    filter.minSeconds = 260; // 180 and 40 times 2
    CHECK(filter.accepts(game(good)));
    filter.minSeconds = 261;
    CHECK(!filter.accepts(game(good)));
    CHECK(!filter.accepts(game("[TimeControl \"-\"]\n")));
}

TEST(book_gives_bots_their_first_moves) {
    const OpeningBook book = OpeningBook::read("b2b4 1\n g7g5 1\n  c1b2 1\n   f8g7 1\n    b2g7 1\n");
    BotSettings settings = *findBot("Pebble");
    settings.bookPlies = 3;
    Bot bot(settings, 1);
    Game game;
    CHECK(!(toUci(bot.chooseMove(game)) == "b2b4")); // no book yet
    bot.setBook(&book);
    for (const char* expected : {"b2b4", "g7g5", "c1b2"}) {
        const Move move = bot.chooseMove(game);
        CHECK_EQ(toUci(move), std::string(expected));
        CHECK(bot.lastSearch().bestMove == move);
        CHECK_EQ(bot.lastSearch().nodes, std::uint64_t{0});
        CHECK(game.play(move));
    }
    // The fourth is its own.
    CHECK(game.play(bot.chooseMove(game)));
    CHECK(bot.lastSearch().nodes > 0);
    // Outside the book it thinks from the first move.
    Game other = played({"a2a3"});
    CHECK(other.play(bot.chooseMove(other)));
    CHECK(bot.lastSearch().nodes > 0);
    bot.setBook(nullptr);
    CHECK(!(toUci(bot.chooseMove(Game())) == "b2b4"));

    // Stronger bots know more.
    int plies = 0;
    for (const BotSettings& b : builtInBots()) {
        CHECK(b.bookPlies >= plies && b.bookPlies > 0);
        plies = b.bookPlies;
    }
}
