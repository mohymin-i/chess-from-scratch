// Makes an opening book for the bots (book.h) from a collection of games in PGN.
//
//   zstd -dc games.pgn.zst | ./chess_book OUT [options]      games from another program
//   ./chess_book OUT [options] < games.pgn                   or from a file
//
//   --plies N         moves to take from each game, counting both sides (default 16)
//   --min-rating N    only games where both players have at least this rating
//   --min-seconds N   only games with at least this much time for each player (the starting time and 40 increments)
//   --min-games N     leave out moves played in fewer games than this (default 5)
//   --min-share P     leave out moves played in less than P percent of the games in their position (default 2)
//   --max-loss CP     leave out moves that our own engine thinks are more than CP centipawns worse than the best one
//                     (it only takes a quick look, so below 150 or so it starts to leave out good openings too)
//   --depth N         how deep it looks for that (default 10)
//   --note TEXT       a line for the top of the file: where the games come from
//
// Games against programs, games of other variants and games that were abandoned are always left out. A game that can't
// be read is skipped.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>

#include "bot.h"
#include "book.h"
#include "pgn.h"
#include "search.h"

int main(int argc, char* argv[]) {
    std::string out;
    std::string note;
    BookFilter filter;
    BookBuilder::Limits limits;
    limits.minGames = 5;
    limits.minShare = 0.02;
    int plies = 16;
    int maxLoss = 0;
    int depth = 10;
    for (int i = 1; i < argc; ++i) {
        const std::string option = argv[i];
        if (option.rfind("--", 0) != 0 && out.empty()) {
            out = option;
            continue;
        }
        const std::string value = i + 1 < argc ? argv[++i] : "";
        const int number = std::atoi(value.c_str());
        if (option == "--plies" && number > 0) {
            plies = number;
        } else if (option == "--min-rating" && number > 0) {
            filter.minRating = number;
        } else if (option == "--min-seconds" && number > 0) {
            filter.minSeconds = number;
        } else if (option == "--min-games" && number > 0) {
            limits.minGames = number;
        } else if (option == "--min-share" && !value.empty()) {
            limits.minShare = std::atof(value.c_str()) / 100;
        } else if (option == "--max-loss" && number > 0) {
            maxLoss = number;
        } else if (option == "--depth" && number > 0) {
            depth = number;
        } else if (option == "--note" && value.find('\n') == std::string::npos) {
            note = value;
        } else {
            std::fprintf(stderr, "can't use %s %s (see the top of src/book_main.cpp)\n", option.c_str(),
                         value.c_str());
            return 2;
        }
    }
    if (out.empty()) {
        std::fprintf(stderr, "usage: chess_book OUT [options] < games.pgn (see the top of src/book_main.cpp)\n");
        return 2;
    }

    const auto started = std::chrono::steady_clock::now();
    const auto seconds = [&] {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    };
    std::ios::sync_with_stdio(false);
    BookBuilder builder;
    PgnStream games(std::cin);
    long long seen = 0;
    long long unreadable = 0;
    while (const std::optional<std::string> text = games.next()) {
        if (++seen % 100'000 == 0) {
            std::fprintf(stderr, "%lld games, %d used, %.0f s\n", seen, builder.games(), seconds());
        }
        if (!filter.accepts(*text)) continue;
        const PgnFile file = readPgn(*text);
        unreadable += static_cast<long long>(file.problems.size());
        for (const PgnGame& g : file.games) builder.add(g.game, plies);
    }
    std::fprintf(stderr, "%lld games, %d used, %lld unreadable, %.0f s\n", seen, builder.games(), unreadable,
                 seconds());

    // Compares a position's best move, looked up once for all its moves, with the move people played.
    Searcher searcher(64); // on one thread, so the same games always make the same book
    SearchLimits look;
    look.maxDepth = depth;
    const auto score = [&](const Board& board) { return searcher.search(board, {}, look).score; };
    std::uint64_t bestOf = 0;
    int best = 0;
    int refused = 0;
    if (maxLoss > 0) {
        limits.accept = [&](const Board& board, Move move) {
            if (bestOf != board.hash()) {
                bestOf = board.hash();
                best = score(board);
            }
            Board after = board;
            after.makeMove(move);
            if (best + score(after) <= maxLoss) return true;
            std::fprintf(stderr, "left out %s in %s\n", toUci(move).c_str(), board.toFen().c_str());
            ++refused;
            return false;
        };
    }
    const std::string moves = builder.write(limits);
    const OpeningBook book = OpeningBook::read(moves); // proves the app can read it
    std::ofstream file(out, std::ios::binary);
    file << "# An opening book for the bots of Chess from Scratch, made by chess_book. src/book.h has the format.\n";
    if (!note.empty()) file << "# " << note << "\n";
    file << moves;
    if (!file.flush()) {
        std::fprintf(stderr, "can't write %s\n", out.c_str());
        return 1;
    }
    std::fprintf(stderr, "%zu positions in %s, %d moves left out for the engine's opinion, %.0f s\n", book.size(),
                 out.c_str(), refused, seconds());
    return 0;
}
