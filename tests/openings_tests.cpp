#include <map>
#include <sstream>
#include <string>

#include "game.h"
#include "openings.h"
#include "san.h"
#include "test_framework.h"

namespace {
// The game after these moves in SAN. Checks that every one is legal.
Game played(std::string_view moves) {
    Game game;
    std::istringstream in{std::string(moves)};
    for (std::string san; in >> san;) {
        const std::optional<Move> move = moveFromSan(game.board(), san);
        CHECK(move.has_value());
        if (!move) return game;
        CHECK_EQ(toSan(game.board(), *move), san); // written as it should be, checks included
        CHECK(game.play(*move));
    }
    return game;
}
std::string nameOf(std::string_view moves) { return std::string(openingName(played(moves).positionHistory())); }
} // namespace

TEST(openings_table_is_sound) {
    CHECK(openings().size() > 400);
    std::map<std::uint64_t, std::string> seen;
    for (const Opening& opening : openings()) {
        CHECK(!opening.name.empty() && !opening.moves.empty());
        const Game game = played(opening.moves);
        const auto [it, added] = seen.emplace(game.board().hash(), opening.moves);
        if (!added) CHECK_EQ(it->second, std::string(opening.moves)); // one position, one name
        CHECK_EQ(std::string(openingName(game.positionHistory())), std::string(opening.name));
    }
}

TEST(openings_are_named_along_the_way) {
    CHECK_EQ(nameOf(""), std::string(""));
    CHECK_EQ(nameOf("e4"), std::string("King's Pawn Game"));
    CHECK_EQ(nameOf("e4 e5 Nf3 Nc6 Bb5"), std::string("Ruy Lopez"));
    CHECK_EQ(nameOf("e4 e5 Nf3 Nc6 Bb5 a6 Ba4"), std::string("Ruy Lopez: Morphy Defense")); // the last one passed
    CHECK_EQ(nameOf("e4 c5 Nf3 d6 d4 cxd4 Nxd4 Nf6 Nc3 a6 Bg5 e6 f4 Be7 Qf3"),
             std::string("Sicilian Defense: Najdorf Variation, Main Line"));
}

TEST(openings_are_found_by_another_move_order) {
    CHECK_EQ(nameOf("d4 e6 e4 d5"), std::string("French Defense"));
    CHECK_EQ(nameOf("Nf3 Nf6 c4 e6 Nc3 d5 d4"), std::string("Queen's Gambit Declined: Three Knights Variation"));
    CHECK_EQ(nameOf("c4 Nf6 Nc3 g6 d4 Bg7 e4 d6 f3"), std::string("King's Indian Defense: S\xc3\xa4misch Variation"));
    CHECK_EQ(nameOf("Nc3 e5 e4"), std::string("Vienna Game"));
    CHECK_EQ(nameOf("d4 c5 e4 cxd4 c3"), std::string("Sicilian Defense: Smith-Morra Gambit"));
}

TEST(openings_have_no_name_from_somewhere_else) {
    Game game(Board::fromFen("4k3/pppppppp/8/8/8/8/PPPPPPPP/4K3 w - - 0 1"));
    CHECK(game.playUci("e2e4"));
    CHECK(openingName(game.positionHistory()).empty());
}
