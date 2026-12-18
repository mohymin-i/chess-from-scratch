// Tutor mode: which moves it looks at, when it speaks up and what it says.
#include <stdexcept>
#include <string>

#include "hints.h"
#include "test_framework.h"
#include "tutor.h"

namespace {
Game play(std::initializer_list<const char*> moves, const char* start = nullptr) {
    Game game = start ? Game(Board::fromFen(start)) : Game();
    for (const char* m : moves) {
        if (!game.playUci(m)) throw std::runtime_error(std::string("bad test move ") + m);
    }
    return game;
}

MoveAnalysis verdict(Move played, Move best, MoveQuality quality) {
    MoveAnalysis m;
    m.played = played;
    m.best = best;
    m.quality = quality;
    m.winChanceBefore = 61.6;
    m.winChanceAfter = 30.5;
    return m;
}

const Move PLAYED(G2, G4, MoveFlag::DoublePawnPush);
const Move BETTER(E2, E4, MoveFlag::DoublePawnPush);
} // namespace

TEST(tutor_looks_only_at_the_players_moves_against_a_bot) {
    CHECK(!Tutor::wantsToCheck(Game(), true, false)); // no move yet
    const Game white = play({"g2g4"});
    CHECK(Tutor::wantsToCheck(white, true, false));
    CHECK(!Tutor::wantsToCheck(white, false, true)); // the bot's move
    CHECK(!Tutor::wantsToCheck(white, true, true));  // two players
    CHECK(!Tutor::wantsToCheck(white, false, false));
    const Game black = play({"e2e4", "f7f6"});
    CHECK(Tutor::wantsToCheck(black, false, true));
    CHECK(!Tutor::wantsToCheck(black, true, false));
}

TEST(tutor_looks_at_a_stalemate_but_not_at_other_endings) {
    CHECK(Tutor::wantsToCheck(play({"d6b6"}, "k7/8/3Q4/8/8/8/8/K7 w - - 0 1"), true, false));
    CHECK(!Tutor::wantsToCheck(play({"a1a8"}, "6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1"), true, false)); // checkmate
    Game resigned = play({"g2g4"});
    resigned.resign(Color::White);
    CHECK(!Tutor::wantsToCheck(resigned, true, false));
    Game timeout = play({"g2g4"});
    timeout.timeout(Color::Black);
    CHECK(!Tutor::wantsToCheck(timeout, true, false));
}

TEST(tutor_offers_after_a_clear_mistake_only) {
    const Game game = play({"g2g4"});
    Tutor t;
    CHECK(!t.waiting());
    for (const MoveQuality fine : {MoveQuality::Forced, MoveQuality::Best, MoveQuality::Excellent, MoveQuality::Good,
                                   MoveQuality::Inaccuracy}) {
        t.beginCheck(game, 1);
        CHECK(t.checking());
        CHECK(t.waiting());
        CHECK(!t.judge(verdict(PLAYED, BETTER, fine)));
        CHECK(!t.waiting()); // the bot can go ahead
    }
    CHECK_EQ(t.tips(Color::White), 0);
    for (const MoveQuality bad : {MoveQuality::Mistake, MoveQuality::Blunder}) {
        t.beginCheck(game, 1);
        CHECK(t.judge(verdict(PLAYED, BETTER, bad)));
        CHECK(t.offering());
        CHECK(!t.checking());
        CHECK(t.waiting());
        CHECK(t.mistake().best == BETTER);
        t.finish();
        CHECK(!t.waiting());
    }
    CHECK_EQ(t.tips(Color::White), 2); // the count stays once the offer is answered
    CHECK_EQ(t.tips(Color::Black), 0);
}

TEST(tutor_ignores_a_verdict_it_no_longer_wants) {
    Tutor t;
    t.beginCheck(play({"g2g4"}), 1);
    t.finish(); // a new game, say, before the verdict came
    CHECK(!t.judge(verdict(PLAYED, BETTER, MoveQuality::Blunder)));
    CHECK(!t.waiting());
    CHECK_EQ(t.tips(Color::White), 0);
}

TEST(tutor_looks_at_nothing_twice) {
    const Game game = play({"g2g4"});
    const std::uint64_t start = 1; // the keys of two positions
    const std::uint64_t later = 2;
    Tutor t;
    CHECK(!t.settled(start, Move()));
    t.beginCheck(game, start);
    t.judge(verdict(PLAYED, BETTER, MoveQuality::Blunder));
    t.finish();
    // Following the advice, or playing the same move again all the same, is the player's decision.
    CHECK(t.settled(start, BETTER));
    CHECK(t.settled(start, PLAYED));
    CHECK(!t.settled(start, Move(G1, F3)));
    CHECK(!t.settled(later, BETTER));
    // A later check that finds nothing doesn't change that.
    t.beginCheck(play({"e2e4", "e7e5", "g1f3"}), later);
    t.judge(verdict(Move(G1, F3), Move(G1, F3), MoveQuality::Best));
    CHECK(t.settled(start, BETTER));

    // Nor is a hint that was followed questioned.
    Hints h;
    CHECK(!h.gave(start, BETTER));
    h.give(start, BETTER);
    h.hide();
    CHECK(h.gave(start, BETTER));
    CHECK(!h.gave(start, PLAYED));
}

TEST(tutor_restores_the_count_from_a_save) {
    Tutor t;
    t.restore(Color::Black, "4");
    CHECK_EQ(t.tips(Color::Black), 4);
    CHECK_EQ(t.tips(Color::White), 0);
    for (const char* bad : {"", "-2", "0", "two", "3x", "99999999999999999999"}) {
        t.restore(Color::Black, bad);
        CHECK_EQ(t.tips(Color::Black), 0);
    }
}

TEST(tutor_help_text) {
    CHECK_EQ(helpText(0, 0), std::string());
    CHECK_EQ(helpText(1, 0), std::string("1 hint"));
    CHECK_EQ(helpText(3, 0), std::string("3 hints"));
    CHECK_EQ(helpText(0, 1), std::string("1 tutor tip"));
    CHECK_EQ(helpText(2, 5), std::string("2 hints and 5 tutor tips"));
}

TEST(tutor_card_keeps_off_the_moves_it_is_about) {
    const MoveAnalysis low = verdict(Move(A2, A3), Move(B1, C3), MoveQuality::Mistake);  // ranks 1 to 3
    const MoveAnalysis high = verdict(Move(A7, A8), Move(B8, C6), MoveQuality::Mistake); // ranks 6 to 8
    const MoveAnalysis both = verdict(Move(A2, A3), Move(B8, C7), MoveQuality::Mistake); // both ends
    const MoveAnalysis wide = verdict(Move(A1, A8), Move(H1, H8), MoveQuality::Mistake); // the whole board
    const auto covers = [](const BoardGeometry& g, float y, Square s) {
        return y < g.squareY(s) + g.squareSize() && y + 180 > g.squareY(s);
    };
    for (const bool flipped : {false, true}) {
        const BoardGeometry g{100, 50, 800, flipped};
        for (const MoveAnalysis& m : {low, high, both, wide}) {
            const float y = tutorCardY(g, 180, 10, m);
            CHECK(y >= g.y + 10);
            CHECK(y + 180 <= g.y + g.size - 10);
            if (m.played == wide.played) continue;
            for (const Square s : {m.played.from(), m.played.to(), m.best.from(), m.best.to()}) CHECK(!covers(g, y, s));
        }
    }
    const BoardGeometry white{0, 0, 800, false};
    CHECK(tutorCardY(white, 180, 10, high) > 400); // the bottom edge, when it's free
    CHECK(tutorCardY(white, 180, 10, low) < 100);
}

TEST(tutor_says_what_it_cost_and_what_was_better) {
    CHECK_EQ(tutorAdvice(Board(), verdict(PLAYED, Move(G1, F3), MoveQuality::Blunder)),
             std::string("Your winning chances fell from 62% to 31%. Nf3 was better."));
}
