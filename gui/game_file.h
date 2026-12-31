// A PGN file with many games, as a list to pick from: what each one is called, and a search. Its games are only read
// when they're opened, so a file with a hundred thousand of them opens straight away.
#ifndef CHESS_FROM_SCRATCH_GAME_FILE_H
#define CHESS_FROM_SCRATCH_GAME_FILE_H

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "pgn.h"

class GameFile {
public:
    // `path` is empty for text that isn't from a file.
    GameFile(std::filesystem::path path, std::string text);

    const std::filesystem::path& path() const { return path_; }
    int size() const { return static_cast<int>(games_.size()); }
    // "Carlsen vs Nepomniachtchi". The event if the players aren't named, or "Game 12" if that isn't either.
    const std::string& title(int game) const { return games_[static_cast<std::size_t>(game)].title; }
    // "1-0 · 2021.12.03 · World Championship, round 6", as far as the file says.
    const std::string& details(int game) const { return games_[static_cast<std::size_t>(game)].details; }

    // Throws PgnError if that game can't be read.
    PgnGame read(int game) const { return readPgnGame(text_, games_[static_cast<std::size_t>(game)].listing); }

    // Shows only the games with every one of these words in their title or details, in any order, capitals or not.
    // All of them for no words.
    void search(std::string_view words);
    const std::vector<int>& shown() const { return shown_; } // in file order

private:
    struct Entry {
        PgnListing listing; // without its tags, which are in the title and details as far as they're needed
        std::string title;
        std::string details;
    };

    std::filesystem::path path_;
    std::string text_;
    std::vector<Entry> games_;
    std::vector<int> shown_;
};

#endif // CHESS_FROM_SCRATCH_GAME_FILE_H
