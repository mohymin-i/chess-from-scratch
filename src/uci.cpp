#include "uci.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <new>
#include <optional>
#include <sstream>
#include <utility>

#include "bot.h"
#include "movegen.h"

namespace {
constexpr int DEFAULT_HASH_MB = 128;
constexpr int MAX_HASH_MB = 4096;
constexpr int MAX_MS = 7 * 24 * 3600 * 1000; // a week, for any time a program names

std::vector<std::string> split(std::string_view line) {
    std::istringstream in{std::string(line)};
    std::vector<std::string> words;
    for (std::string word; in >> word;) words.push_back(word);
    return words;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// words[from] up to words[to], with a space between them.
std::string join(const std::vector<std::string>& words, std::size_t from, std::size_t to) {
    std::string out;
    for (std::size_t i = from; i < std::min(to, words.size()); ++i) {
        if (!out.empty()) out += ' ';
        out += words[i];
    }
    return out;
}

std::optional<std::int64_t> number(const std::string& text) {
    std::int64_t value = 0;
    const char* const end = text.data() + text.size();
    const auto [stoppedAt, error] = std::from_chars(text.data(), end, value);
    if (error != std::errc{} || stoppedAt != end) return std::nullopt;
    return value;
}

int toInt(std::int64_t value, int low, int high) {
    return static_cast<int>(std::clamp<std::int64_t>(value, low, high));
}

std::string scoreText(int score) {
    return search::isMateScore(score) ? "mate " + std::to_string(search::mateInMoves(score))
                                      : "cp " + std::to_string(score);
}

std::string infoText(const SearchResult& r) {
    const std::uint64_t perSecond = r.nodes * 1000 / static_cast<std::uint64_t>(std::max<std::int64_t>(1, r.timeMs));
    std::string line = "info depth " + std::to_string(r.depth) + " score " + scoreText(r.score) + " nodes " +
                       std::to_string(r.nodes) + " nps " + std::to_string(perSecond) + " time " +
                       std::to_string(r.timeMs);
    if (!r.pv.empty()) line += " pv";
    for (const Move m : r.pv) line += ' ' + toUci(m);
    return line;
}
} // namespace

UciEngine::UciEngine(std::string name, std::function<void(const std::string&)> output)
    : name_(std::move(name)), output_(std::move(output)), searcher_(DEFAULT_HASH_MB), history_{board_.hash()} {}

UciEngine::~UciEngine() { finishSearch(); }

void UciEngine::send(const std::string& line) {
    std::lock_guard lock(outputMutex_);
    output_(line);
}

bool UciEngine::handle(std::string_view line) {
    const std::vector<std::string> words = split(line);
    if (words.empty()) return true;
    const std::string& command = words[0];
    if (command == "isready") {
        send("readyok"); // even while thinking: that's how a program checks the engine is still there
        return true;
    }
    if (command == "debug") return true;
    // Everything below needs the engine to itself.
    finishSearch();
    if (command == "quit") return false;
    if (command == "uci") {
        introduce();
    } else if (command == "ucinewgame") {
        searcher_.clear();
    } else if (command == "setoption") {
        setOption(words);
    } else if (command == "position") {
        setPosition(words);
    } else if (command == "go") {
        go(words);
    } else if (command != "stop" && command != "ponderhit") {
        send("info string unknown command: " + command);
    }
    return true;
}

void UciEngine::introduce() {
    send("id name " + name_);
    send("id author Mohymin Islam");
    send("option name Hash type spin default " + std::to_string(DEFAULT_HASH_MB) + " min 1 max " +
         std::to_string(MAX_HASH_MB));
    send("option name Threads type spin default 1 min 1 max " + std::to_string(search::MAX_THREADS));
    send("option name Clear Hash type button");
    send("option name UCI_Chess960 type check default false");
    send("uciok");
}

// setoption name NAME [value VALUE], where NAME can be several words.
void UciEngine::setOption(const std::vector<std::string>& words) {
    const auto valueWord = std::find(words.begin(), words.end(), "value");
    const std::size_t nameEnd = static_cast<std::size_t>(valueWord - words.begin());
    const std::string name = words.size() > 1 && words[1] == "name" ? lower(join(words, 2, nameEnd)) : "";
    const std::string value = lower(join(words, nameEnd + 1, words.size()));
    const std::optional<std::int64_t> amount = number(value);
    if (name == "hash" && amount) {
        try {
            searcher_.setHashSize(toInt(*amount, 1, MAX_HASH_MB));
        } catch (const std::bad_alloc&) {
            send("info string not enough memory for that hash size");
        }
    } else if (name == "threads" && amount) {
        searcher_.setThreads(toInt(*amount, 1, search::MAX_THREADS));
    } else if (name == "clear hash") {
        searcher_.clear();
    } else if (name == "uci_chess960" && (value == "true" || value == "false")) {
        chess960_ = value == "true"; // for the next "position"
    } else {
        send("info string can't set that option: " + join(words, 1, words.size()));
    }
}

// position startpos|fen FEN [moves MOVE...]. After something that can't be read the engine keeps the position it had,
// or the one before the first bad move.
void UciEngine::setPosition(const std::vector<std::string>& words) {
    const auto movesWord = std::find(words.begin(), words.end(), "moves");
    const std::size_t movesAt = static_cast<std::size_t>(movesWord - words.begin());
    Board board;
    if (words.size() > 1 && words[1] == "startpos") {
        if (chess960_) board.setChess960();
    } else if (words.size() > 1 && words[1] == "fen") {
        try {
            board = Board::fromFen(join(words, 2, movesAt), chess960_);
        } catch (const FenError& e) {
            send(std::string("info string can't use that position: ") + e.what());
            return;
        }
    } else {
        send("info string a position is \"startpos\" or \"fen\" and a FEN");
        return;
    }
    board_ = board;
    history_ = {board_.hash()};
    for (std::size_t i = movesAt + 1; i < words.size(); ++i) {
        const std::optional<Move> move = moveFromUci(board_, words[i]);
        MoveList legal;
        generateLegal(board_, legal);
        if (!move || !legal.contains(*move)) {
            send("info string illegal move: " + words[i]);
            return;
        }
        board_.makeMove(*move);
        history_.push_back(board_.hash());
    }
}

void UciEngine::go(const std::vector<std::string>& words) {
    const bool white = board_.sideToMove() == Color::White;
    SearchLimits limits;
    std::optional<int> clock;
    int increment = 0;
    int movesToGo = 0;
    bool limited = false;
    for (std::size_t i = 1; i < words.size(); ++i) {
        const std::optional<std::int64_t> value = i + 1 < words.size() ? number(words[i + 1]) : std::nullopt;
        if (!value) continue; // "infinite" and "ponder", and "searchmoves", which isn't supported
        const std::string& what = words[i];
        const int amount = toInt(*value, 0, MAX_MS);
        if (what == (white ? "wtime" : "btime")) {
            clock = amount;
        } else if (what == (white ? "winc" : "binc")) {
            increment = amount;
        } else if (what == "movestogo") {
            movesToGo = std::min(amount, 1000);
        } else if (what == "movetime") {
            limits.moveTimeMs = std::max(1, amount);
        } else if (what == "depth") {
            limits.maxDepth = std::max(1, amount);
        } else if (what == "mate") {
            limits.maxDepth = std::clamp(amount, 1, search::MAX_PLY) * 2; // a mate in 3 takes up to 6 half-moves
        } else if (what == "nodes") {
            limits.maxNodes = static_cast<std::uint64_t>(std::max<std::int64_t>(1, *value));
        } else {
            continue;
        }
        limited = limited || what == "movetime" || what == "depth" || what == "mate" || what == "nodes";
    }
    if (clock) {
        const int budget = timeForMove(*clock, increment, movesToGo);
        limits.moveTimeMs = limits.moveTimeMs > 0 ? std::min(limits.moveTimeMs, budget) : budget;
        limited = true;
    }
    const auto has = [&](const char* word) { return std::find(words.begin(), words.end(), word) != words.end(); };
    // Such a search may only answer once it's told to stop, even if it has nothing left to do.
    const bool untilStopped = !limited || has("infinite") || has("ponder");
    if (untilStopped) limits.moveTimeMs = 0;

    stop_ = false;
    limits.stop = &stop_;
    limits.onDepth = [this](const SearchResult& r) { send(infoText(r)); };
    thread_ = std::thread([this, limits, untilStopped, board = board_, history = history_] {
        const SearchResult r = searcher_.search(board, history, limits);
        if (r.bestMove.isNull()) send("info depth 0 score " + scoreText(r.score)); // checkmate or stalemate
        if (untilStopped) {
            std::unique_lock lock(stopMutex_);
            stopped_.wait(lock, [this] { return stop_.load(); });
        }
        send("bestmove " + toUci(r.bestMove));
    });
}

void UciEngine::finishSearch() {
    if (!thread_.joinable()) return;
    {
        std::lock_guard lock(stopMutex_);
        stop_ = true;
    }
    stopped_.notify_all();
    thread_.join();
}
