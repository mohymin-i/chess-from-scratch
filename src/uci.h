// The engine as other chess programs see it, through the Universal Chess Interface: they send lines of text and it
// answers with lines of text. chess_uci (uci_main.cpp) connects this to standard input and output, for programs like
// Cute Chess and En Croissant.
//
// Supported: uci, isready, ucinewgame, setoption (Hash, Threads, Clear Hash, UCI_Chess960), position (startpos or
// fen, with moves), go (wtime, btime, winc, binc, movestogo, movetime, depth, nodes, mate, infinite), stop and quit.
// Unknown commands are answered with an "info string", which programs show or ignore.
#ifndef CHESS_FROM_SCRATCH_UCI_H
#define CHESS_FROM_SCRATCH_UCI_H

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "board.h"
#include "search.h"

class UciEngine {
public:
    // `name` is what the engine calls itself. `output` gets each line, without the line break. It's called from the
    // thread that calls handle() and from the one that searches, but never from both at once.
    UciEngine(std::string name, std::function<void(const std::string&)> output);
    // Ends a search in progress; it still reports its move.
    ~UciEngine();
    UciEngine(const UciEngine&) = delete;
    UciEngine& operator=(const UciEngine&) = delete;

    // Acts on one line. A search runs in the background, so this returns at once and "stop" and "isready" work while
    // the engine thinks. Returns false for "quit".
    bool handle(std::string_view line);

private:
    void send(const std::string& line);
    void introduce();
    void setOption(const std::vector<std::string>& words);
    void setPosition(const std::vector<std::string>& words);
    void go(const std::vector<std::string>& words);
    void finishSearch();

    std::string name_;
    std::function<void(const std::string&)> output_;
    std::mutex outputMutex_;

    Searcher searcher_;
    bool chess960_ = false;
    Board board_;
    std::vector<std::uint64_t> history_; // hashes of the game's positions, for repetitions

    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::mutex stopMutex_;
    std::condition_variable stopped_;
};

#endif // CHESS_FROM_SCRATCH_UCI_H
