// An opening book: moves that people played often from positions near the start of the game, and how often. The bots
// pick their first moves from it, so their games open the way real ones do and don't all go the same way.
//
// The file is text, one move per line with the number of games it was played in, indented by one space for every move
// before it:
//
//     # comments and empty lines are skipped
//     e2e4 5231
//      e7e5 2100
//       g1f3 1800
//      c7c5 1900
//     d2d4 4090
//
// What follows a position is only written the first time the position comes up. If another order of moves reaches it
// too, the book finds those moves anyway, since it looks positions up by their hash.
//
// chess_book (book_main.cpp) makes one from any collection of games.
#ifndef CHESS_FROM_SCRATCH_BOOK_H
#define CHESS_FROM_SCRATCH_BOOK_H

#include <cstdint>
#include <functional>
#include <istream>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "board.h"
#include "game.h"
#include "move.h"

// Thrown for a book file that can't be used. what() names the line and the problem.
class BookError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class OpeningBook {
public:
    struct Choice {
        Move move;
        int games = 0;
    };

    OpeningBook() = default; // empty
    // Reads the text described above. Throws BookError.
    static OpeningBook read(std::string_view text);

    // The moves known for this position, most played first. None outside the book, and none in Chess960.
    std::vector<Choice> choices(const Board& board) const;
    // One of them, each as likely as it was common. nullopt outside the book.
    std::optional<Move> pick(const Board& board, std::mt19937_64& random) const;
    // Positions with at least one move.
    std::size_t size() const { return positions_.size(); }

private:
    std::unordered_map<std::uint64_t, std::vector<Choice>> positions_;
};

// Counts the first moves of many games and writes them as a book.
class BookBuilder {
public:
    // The first `plies` moves of a game. Ignores games that don't start from the normal position.
    void add(const Game& game, int plies);
    int games() const { return games_; }

    struct Limits {
        int minGames = 1;    // leave out moves played in fewer games than this
        double minShare = 0; // and those played in less than this part (0-1) of the games that reached the position
        // If given, asked about each move that's left; false leaves it out, with everything after it.
        std::function<bool(const Board&, Move)> accept;
    };
    // The book's text, without a comment at the top.
    std::string write(const Limits& limits) const;

private:
    // Counts by position and then by Move::raw().
    std::unordered_map<std::uint64_t, std::unordered_map<std::uint16_t, int>> counts_;
    int games_ = 0;
};

// Takes the text of one game after another off a stream of PGN, with only one of them in memory: a collection can be
// many gigabytes.
class PgnStream {
public:
    explicit PgnStream(std::istream& in) : in_(in) {}
    // nullopt at the end.
    std::optional<std::string> next();

private:
    std::istream& in_;
    std::string firstLine_; // of the next game, which is how the end of the last one was noticed
};

// Which games to learn from, decided from their tags alone.
struct BookFilter {
    int minRating = 0;  // of both players; games without ratings only pass if this is 0
    int minSeconds = 0; // expected length of a player's game: the starting time and 40 increments
    // Always leaves out variants, games against programs, and games that ended before they began.
    bool accepts(std::string_view pgn) const;
};

#endif // CHESS_FROM_SCRATCH_BOOK_H
