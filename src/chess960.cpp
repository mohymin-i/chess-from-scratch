#include "chess960.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>

bool isChess960Tag(std::string_view variant) {
    // Letters and digits only, in lower case: "Chess 960", "Fischerandom" and "Fischer Random Chess" are all in use.
    std::string s;
    for (const char c : variant) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            s += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    return s == "chess960" || s == "960" || s == "frc" || s == "fischerandom" || s == "fischerandomchess" ||
           s == "fischerrandom" || s == "fischerrandomchess";
}

std::string chess960BackRank(int number) {
    if (number < 0 || number >= NUM_CHESS960_POSITIONS) {
        throw std::out_of_range("Chess960 positions are numbered 0 to 959, got " + std::to_string(number));
    }
    // The usual numbering (Reinhard Scharnagl's): the number says where the bishops, then the queen, then the knights
    // go, each among the squares still free. The rooks and the king fill the last three, the king in the middle.
    std::string rank(8, ' ');
    const auto place = [&rank](char piece, int nthFree) {
        for (char& square : rank) {
            if (square == ' ' && nthFree-- == 0) {
                square = piece;
                return;
            }
        }
    };
    int n = number;
    rank[static_cast<std::size_t>(2 * (n % 4) + 1)] = 'B'; // on a light square: b, d, f or h
    n /= 4;
    rank[static_cast<std::size_t>(2 * (n % 4))] = 'B'; // on a dark square: a, c, e or g
    n /= 4;
    place('Q', n % 6);
    n /= 6;
    // The ten ways to put two knights on the five squares left. The second is counted among the four left after the first.
    constexpr int KNIGHTS[10][2] = {{0, 0}, {0, 1}, {0, 2}, {0, 3}, {1, 1}, {1, 2}, {1, 3}, {2, 2}, {2, 3}, {3, 3}};
    place('N', KNIGHTS[n][0]);
    place('N', KNIGHTS[n][1]);
    place('R', 0);
    place('K', 0);
    place('R', 0);
    return rank;
}

Board chess960Start(int number) {
    const std::string white = chess960BackRank(number);
    std::string black = white;
    for (char& c : black) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return Board::fromFen(black + "/pppppppp/8/8/8/8/PPPPPPPP/" + white + " w KQkq - 0 1", true);
}

std::optional<int> chess960Number(const Board& board) {
    std::string rank;
    for (int file = 0; file < 8; ++file) {
        const std::optional<Piece> piece = board.pieceAt(makeSquare(file, 0));
        if (!piece) return std::nullopt;
        rank += pieceToChar(*piece);
    }
    for (int n = 0; n < NUM_CHESS960_POSITIONS; ++n) {
        if (chess960BackRank(n) != rank) continue;
        Board start = chess960Start(n);
        Board given = board;
        given.setChess960();
        if (start == given) return n;
        return std::nullopt;
    }
    return std::nullopt;
}
