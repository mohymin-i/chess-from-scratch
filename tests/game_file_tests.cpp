#include "game_file.h"
#include "test_framework.h"

namespace {
const char* const TOURNAMENT =
    "[Event \"World Championship\"]\n[Date \"2021.12.03\"]\n[Round \"6\"]\n[White \"Carlsen, Magnus\"]\n"
    "[Black \"Nepomniachtchi, Ian\"]\n[Result \"1-0\"]\n\n1. d4 Nf6 1-0\n\n"
    "[Event \"Club night\"]\n[Date \"2020.??.??\"]\n[Round \"?\"]\n[White \"Ann\"]\n[Black \"?\"]\n[Result \"*\"]\n\n"
    "1. e4 e5 *\n\n"
    "[Event \"Study: rook endings\"]\n[Site \"?\"]\n[White \"?\"]\n[Black \"?\"]\n[Result \"1/2-1/2\"]\n\n"
    "1. e4 e4 1/2-1/2\n\n" // an illegal move
    "1. c4 0-1\n";
}

TEST(game_file_says_what_each_game_is) {
    const GameFile file("games.pgn", TOURNAMENT);
    CHECK_EQ(file.size(), 4);
    CHECK_EQ(file.title(0), std::string("Carlsen, Magnus vs Nepomniachtchi, Ian"));
    CHECK_EQ(file.details(0), std::string("1-0 \xc2\xb7 2021.12.03 \xc2\xb7 World Championship, round 6"));
    CHECK_EQ(file.title(1), std::string("Ann vs Black"));
    CHECK_EQ(file.details(1), std::string("Unfinished \xc2\xb7 2020 \xc2\xb7 Club night"));
    CHECK_EQ(file.title(2), std::string("Study: rook endings"));
    CHECK_EQ(file.details(2), std::string("1/2-1/2")); // the event is the title already
    CHECK_EQ(file.title(3), std::string("Game 4"));
    CHECK_EQ(file.details(3), std::string("0-1"));
    CHECK_EQ(GameFile("", "").size(), 0);
}

TEST(game_file_reads_a_game_when_asked) {
    const GameFile file("games.pgn", TOURNAMENT);
    CHECK_EQ(file.read(0).tag("Round"), std::string("6"));
    CHECK_EQ(toUci(file.read(1).game.moves()[1]), std::string("e7e5"));
    CHECK_THROWS(file.read(2), PgnError);
    CHECK_EQ(toUci(file.read(3).game.moves()[0]), std::string("c2c4"));
}

TEST(game_file_search_finds_every_word_in_any_order) {
    GameFile file("games.pgn", TOURNAMENT);
    CHECK_EQ(file.shown().size(), std::size_t(4));
    const auto found = [&](const char* words) {
        file.search(words);
        return file.shown();
    };
    CHECK(found("carlsen") == std::vector<int>{0});
    CHECK(found("  2021 MAGNUS ") == std::vector<int>{0});
    CHECK((found("20") == std::vector<int>{0, 1}));
    CHECK(found("ann carlsen").empty());
    CHECK((found(" ") == std::vector<int>{0, 1, 2, 3}));
}
