// The engine's conversation with other chess programs (uci.h).
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "board.h"
#include "movegen.h"
#include "test_framework.h"
#include "uci.h"

namespace {
// A program on the other side: sends lines and collects the answers.
class Client {
public:
    explicit Client(int hashMegabytes = 4)
        : engine_("Test Engine", [this](const std::string& line) {
              std::lock_guard lock(mutex_);
              lines_.push_back(line);
              arrived_.notify_all();
          }) {
        send("setoption name Hash value " + std::to_string(hashMegabytes));
    }

    bool send(const std::string& line) { return engine_.handle(line); }
    // The first line from now on that starts with `start`, or "" after ten seconds. Later calls start after it.
    std::string wait(const std::string& start) {
        std::unique_lock lock(mutex_);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (true) {
            for (; read_ < lines_.size(); ++read_) {
                if (lines_[read_].rfind(start, 0) == 0) return lines_[read_++];
            }
            if (arrived_.wait_until(lock, deadline) == std::cv_status::timeout) return "";
        }
    }
    std::vector<std::string> lines() {
        std::lock_guard lock(mutex_);
        return lines_;
    }
    int count(const std::string& start) {
        const std::vector<std::string> all = lines();
        return static_cast<int>(
            std::count_if(all.begin(), all.end(), [&](const std::string& l) { return l.rfind(start, 0) == 0; }));
    }
    std::string best(const std::string& position, const std::string& go) {
        send(position);
        send(go);
        return wait("bestmove");
    }

private:
    std::mutex mutex_;
    std::condition_variable arrived_;
    std::vector<std::string> lines_;
    std::size_t read_ = 0;
    UciEngine engine_; // last, so it's gone before what its output uses
};

// The word after `name` in a line: field("info depth 7 score cp 13", "cp") is "13".
std::string field(const std::string& line, const std::string& name) {
    std::istringstream in(line);
    for (std::string word; in >> word;) {
        if (word == name) return in >> word ? word : "";
    }
    return "";
}
} // namespace

TEST(uci_introduces_itself) {
    Client client;
    CHECK(client.send("uci"));
    CHECK_EQ(client.wait("id name"), std::string("id name Test Engine"));
    CHECK(!client.wait("id author").empty());
    CHECK(client.wait("option name Hash").find("type spin default 128 min 1") != std::string::npos);
    CHECK_EQ(client.wait("uciok"), std::string("uciok"));
    CHECK(client.send("isready"));
    CHECK_EQ(client.wait("readyok"), std::string("readyok"));
    CHECK_EQ(client.count("info string"), 0);
    CHECK(client.send("")); // nothing to say to an empty line
    CHECK(client.send("  \t\r"));
    CHECK(client.send("tell me a joke"));
    CHECK_EQ(client.wait("info string"), std::string("info string unknown command: tell"));
    CHECK(!client.send("quit"));
}

TEST(uci_plays_the_position_it_is_given) {
    Client client;
    CHECK_EQ(client.best("position fen 6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1", "go depth 4"),
             std::string("bestmove a1a8"));
    CHECK_EQ(client.best("position startpos moves f2f3 e7e5 g2g4", "go depth 3"), std::string("bestmove d8h4"));
    CHECK_EQ(client.best("position fen 8/P6k/8/8/8/8/8/K7 w - - 0 1", "go depth 5"), std::string("bestmove a7a8q"));
    // A line that ends like Windows lines do, and a FEN without its last two fields.
    CHECK_EQ(client.best("position fen 6k1/5ppp/8/8/8/8/5PPP/R5K1 w - -\r", "go depth 4\r"),
             std::string("bestmove a1a8"));
}

TEST(uci_reports_what_it_thinks) {
    Client client;
    client.best("position startpos moves e2e4", "go depth 5");
    int depth = 0;
    for (const std::string& line : client.lines()) {
        if (line.rfind("info depth", 0) != 0) continue;
        CHECK_EQ(field(line, "depth"), std::to_string(++depth));
        CHECK(!field(line, "cp").empty() && !field(line, "nodes").empty() && !field(line, "nps").empty());
        // The expected line is made of legal moves.
        Board board = Board::fromFen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1");
        std::istringstream pv(line.substr(line.find(" pv ") + 4));
        for (std::string text; pv >> text;) {
            const std::optional<Move> move = moveFromUci(board, text);
            MoveList legal;
            generateLegal(board, legal);
            CHECK(move.has_value() && legal.contains(*move));
            board.makeMove(*move);
        }
    }
    CHECK_EQ(depth, 5);

    // Mates are counted in moves, and are negative for the side that gets mated.
    client.best("position fen 7k/8/5K2/8/8/8/8/6R1 w - - 0 1", "go mate 2");
    CHECK_EQ(field(client.lines()[client.lines().size() - 2], "mate"), std::string("2"));
    client.best("position fen 7k/8/6K1/8/8/8/8/R7 b - - 0 1", "go depth 5");
    CHECK_EQ(field(client.lines()[client.lines().size() - 2], "mate"), std::string("-1"));
}

TEST(uci_answers_when_the_game_is_over) {
    Client client;
    CHECK_EQ(client.best("position startpos moves f2f3 e7e5 g2g4 d8h4", "go depth 5"), std::string("bestmove 0000"));
    CHECK_EQ(client.lines()[client.lines().size() - 2], std::string("info depth 0 score mate 0"));
    CHECK_EQ(client.best("position fen 7k/5Q2/6K1/8/8/8/8/8 b - - 0 1", "go movetime 50"),
             std::string("bestmove 0000"));
    CHECK_EQ(client.lines()[client.lines().size() - 2], std::string("info depth 0 score cp 0"));
}

TEST(uci_keeps_to_its_limits) {
    Client client;
    const auto timed = [&](const std::string& go) {
        const auto start = std::chrono::steady_clock::now();
        CHECK(client.best("position startpos", go) != "");
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    };
    // Generous, for busy machines: each of these would take a minute or more if the limit went unnoticed.
    CHECK(timed("go movetime 60") < 3);
    CHECK(timed("go wtime 3000 btime 600000 winc 0 binc 0") < 3);
    CHECK(timed("go wtime 600000 btime 600000 movetime 40") < 3);
    CHECK(timed("go btime 600000 wtime -20") < 3); // a clock that has run out: still a move
    CHECK(timed("go wtime 99999999999999999999 btime 1 depth 3") < 3);
    CHECK(timed("go wtime 9999999999999 winc 9999999999999 btime 1 depth 3") < 3);
    CHECK(timed("go nodes 5000") < 3);
    CHECK(timed("go searchmoves e2e4 depth 3") < 3);
}

TEST(uci_thinks_until_it_is_stopped) {
    Client client;
    for (const std::string go : {"go infinite", "go", "go ponder wtime 100 btime 100"}) {
        CHECK(client.send("position fen 6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1"));
        const int before = client.count("bestmove");
        CHECK(client.send(go));
        // It has found the mate and has nothing left to do, but it may not answer yet. It does still talk.
        CHECK(!client.wait("info depth 1 ").empty());
        CHECK(client.send("isready"));
        CHECK_EQ(client.wait("readyok"), std::string("readyok"));
        CHECK_EQ(client.count("bestmove"), before);
        CHECK(client.send("stop"));
        CHECK_EQ(client.wait("bestmove"), std::string("bestmove a1a8"));
        CHECK(client.send("stop")); // once is enough
        CHECK_EQ(client.count("bestmove"), before + 1);
    }
    // A new command ends the old search, and leaving in the middle of one is fine.
    CHECK(client.send("go infinite"));
    CHECK(client.send("position startpos"));
    CHECK_EQ(client.count("bestmove"), 4);
    CHECK(client.send("go infinite"));
    CHECK(!client.send("quit"));
    CHECK_EQ(client.count("bestmove"), 5);
}

TEST(uci_sets_options) {
    Client client;
    CHECK(client.send("setoption name Threads value 3"));
    CHECK(client.send("setoption name hash value 2")); // names in any case
    CHECK(client.send("setoption name Clear Hash"));
    CHECK(client.send("ucinewgame"));
    CHECK_EQ(client.count("info string"), 0);
    CHECK_EQ(client.best("position fen 6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1", "go depth 5"),
             std::string("bestmove a1a8"));
    for (const std::string bad : {"setoption", "setoption name", "setoption name Hash", "setoption name Hash value big",
                                  "setoption name Skill Level value 3", "setoption name UCI_Chess960 value maybe"}) {
        const int before = client.count("info string");
        CHECK(client.send(bad));
        CHECK_EQ(client.count("info string"), before + 1);
    }
}

TEST(uci_castles_the_chess960_way_when_asked) {
    const std::string fen = "position fen 4k3/8/8/8/8/8/8/R3K2R w KQ - 0 1";
    Client client;
    CHECK(client.send(fen + " moves e1g1"));
    CHECK_EQ(client.count("info string"), 0);
    CHECK(client.send(fen + " moves e1h1"));
    CHECK_EQ(client.count("info string"), 1);
    CHECK(client.send("setoption name UCI_Chess960 value true"));
    CHECK(client.send(fen + " moves e1h1"));
    CHECK(client.send("position startpos moves e2e4 e7e5 g1f3 g8f6 f1c4 f8c5 e1h1"));
    // A start position that only Chess960 has, with the rooks named by their files.
    CHECK(client.send("position fen bqnbrkrn/pppppppp/8/8/8/8/PPPPPPPP/BQNBRKRN w GEge - 0 1 moves e2e4"));
    CHECK_EQ(client.count("info string"), 1);
}

TEST(uci_survives_bad_positions) {
    Client client;
    const std::string mate = "position fen 6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1";
    CHECK(client.send(mate));
    // The position it had stays.
    for (const std::string bad : {"position", "position fen", "position fen rubbish", "position middle of the board",
                                  "position fen 8/8/8/8/8/8/8/8 w - - 0 1"}) {
        const int before = client.count("info string");
        CHECK(client.send(bad));
        CHECK_EQ(client.count("info string"), before + 1);
        CHECK(client.send("go depth 3"));
        CHECK_EQ(client.wait("bestmove"), std::string("bestmove a1a8"));
    }
    // A list of moves counts up to the first bad one.
    for (const std::string bad : {"e2e5", "0000", "hello", "e7e5"}) {
        CHECK_EQ(client.best("position startpos moves f2f3 e7e5 g2g4 " + bad + " d8h4", "go depth 3"),
                 std::string("bestmove d8h4"));
        CHECK_EQ(client.count("info string illegal move: " + bad), 1);
    }
}

// The engine has to know the game, not only the position, to see that a move repeats it.
TEST(uci_remembers_the_game) {
    Client client;
    // Black is a queen down. The knights have been out and back, so ...Ng8 brings the starting position back.
    const std::string start = "position fen rnb1kbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
    client.best(start + " moves g1f3 g8f6 f3g1", "go depth 5");
    CHECK_EQ(field(client.lines()[client.lines().size() - 2], "cp"), std::string("0"));
    CHECK_EQ(client.lines().back(), std::string("bestmove f6g8"));
    // Without the moves that led there, it's just a lost position.
    client.best("position fen rnb1kb1r/pppppppp/5n2/8/8/8/PPPPPPPP/RNBQKBNR b KQkq - 3 2", "go depth 5");
    CHECK(std::stoi(field(client.lines()[client.lines().size() - 2], "cp")) < -500);
}
