#include "book.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <unordered_set>
#include <utility>

#include "movegen.h"
#include "pgn.h"

namespace {
// Unlike isLegal in movegen.h, for any move at all: from a file, or for a position that only shares its hash.
bool canPlay(const Board& board, Move move) {
    MoveList legal;
    generateLegal(board, legal);
    return legal.contains(move);
}

std::optional<int> wholeNumber(std::string_view text) {
    int value = 0;
    const auto [stoppedAt, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || stoppedAt != text.data() + text.size()) return std::nullopt;
    return value;
}

// Most played first. Moves played equally often go in the order of their notation, so that the same games always make
// the same book.
void sortByGames(std::vector<OpeningBook::Choice>& choices) {
    std::sort(choices.begin(), choices.end(), [](const OpeningBook::Choice& a, const OpeningBook::Choice& b) {
        return a.games != b.games ? a.games > b.games : toUci(a.move) < toUci(b.move);
    });
}
} // namespace

// ---------- Reading ----------

OpeningBook OpeningBook::read(std::string_view text) {
    OpeningBook book;
    // The positions along the current line of play: line[n] is where a move indented by n spaces is played.
    std::vector<Board> line{Board()};
    int number = 0;
    const auto fail = [&](const std::string& problem) {
        throw BookError("line " + std::to_string(number) + ": " + problem);
    };
    while (!text.empty()) {
        ++number;
        const std::size_t end = std::min(text.find('\n'), text.size());
        std::string_view row = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        if (!row.empty() && row.back() == '\r') row.remove_suffix(1);

        const std::size_t depth = row.find_first_not_of(' ');
        if (depth == std::string_view::npos || row[depth] == '#') continue;
        if (depth >= line.size()) fail("it's indented more than one space past the move before it");
        line.resize(depth + 1);
        row.remove_prefix(depth);
        const std::size_t space = row.find(' ');
        if (space == std::string_view::npos) fail("expected a move and a number of games");
        const std::optional<Move> move = moveFromUci(line.back(), row.substr(0, space));
        if (!move || !canPlay(line.back(), *move)) fail("illegal move " + std::string(row.substr(0, space)));
        const std::optional<int> games = wholeNumber(row.substr(space + 1));
        if (!games || *games < 1) fail("expected a number of games after the move");

        std::vector<Choice>& known = book.positions_[line.back().hash()];
        if (std::any_of(known.begin(), known.end(), [&](const Choice& c) { return c.move == *move; })) {
            fail("this position already has the move " + std::string(row.substr(0, space)));
        }
        known.push_back({*move, *games});
        Board after = line.back();
        after.makeMove(*move);
        line.push_back(after);
    }
    for (auto& [hash, choices] : book.positions_) sortByGames(choices);
    return book;
}

std::vector<OpeningBook::Choice> OpeningBook::choices(const Board& board) const {
    if (board.isChess960()) return {}; // castling is written differently there
    const auto found = positions_.find(board.hash());
    if (found == positions_.end()) return {};
    std::vector<Choice> out = found->second;
    // Two positions can share a hash, however unlikely that is.
    std::erase_if(out, [&](const Choice& c) { return !canPlay(board, c.move); });
    return out;
}

std::optional<Move> OpeningBook::pick(const Board& board, std::mt19937_64& random) const {
    const std::vector<Choice> known = choices(board);
    if (known.empty()) return std::nullopt;
    std::vector<double> weights;
    for (const Choice& c : known) weights.push_back(c.games);
    std::discrete_distribution<std::size_t> one(weights.begin(), weights.end());
    return known[one(random)].move;
}

// ---------- Building ----------

void BookBuilder::add(const Game& game, int plies) {
    Board board = game.startingBoard();
    if (board.isChess960() || board.hash() != Board().hash()) return;
    ++games_;
    const int count = std::min(plies, static_cast<int>(game.moves().size()));
    for (int i = 0; i < count; ++i) {
        const Move move = game.moves()[i];
        ++counts_[board.hash()][move.raw()];
        board.makeMove(move);
    }
}

std::string BookBuilder::write(const Limits& limits) const {
    std::string out;
    std::unordered_set<std::uint64_t> written;
    const auto writeFrom = [&](const auto& self, const Board& board, int depth) -> void {
        const auto found = counts_.find(board.hash());
        if (found == counts_.end() || !written.insert(board.hash()).second) return;
        std::vector<OpeningBook::Choice> choices;
        int total = 0;
        for (const auto& [raw, games] : found->second) {
            total += games;
            if (games >= limits.minGames) choices.push_back({Move::fromRaw(raw), games});
        }
        std::erase_if(choices, [&](const OpeningBook::Choice& c) {
            return c.games < limits.minShare * total || (limits.accept && !limits.accept(board, c.move));
        });
        sortByGames(choices);
        for (const OpeningBook::Choice& c : choices) {
            out.append(static_cast<std::size_t>(depth), ' ');
            out += toUci(c.move) + ' ' + std::to_string(c.games) + '\n';
            Board after = board;
            after.makeMove(c.move);
            self(self, after, depth + 1);
        }
    };
    writeFrom(writeFrom, Board(), 0);
    return out;
}

// ---------- Choosing games ----------

namespace {
// Tags look like [Name "Value"]. Annotations inside a comment, such as [%clk 0:03:00], don't start with a letter.
bool isTagLine(std::string_view line) {
    return line.size() > 1 && line[0] == '[' && std::isalpha(static_cast<unsigned char>(line[1]));
}

// The value of a tag at the top of a game, or "" if it's missing.
std::string_view tagIn(std::string_view pgn, std::string_view name) {
    while (!pgn.empty()) {
        const std::size_t end = std::min(pgn.find('\n'), pgn.size());
        const std::string_view line = pgn.substr(0, end);
        pgn.remove_prefix(std::min(end + 1, pgn.size()));
        if (line.empty() || line == "\r") continue;
        if (!isTagLine(line)) return {}; // the moves
        if (line.substr(1, name.size()) != name || line.substr(1 + name.size(), 2) != " \"") continue;
        const std::string_view value = line.substr(name.size() + 3);
        return value.substr(0, value.rfind('"'));
    }
    return {};
}
} // namespace

std::optional<std::string> PgnStream::next() {
    std::string game;
    if (!firstLine_.empty()) game = std::exchange(firstLine_, "") + '\n';
    bool moves = false; // past the tags
    for (std::string line; std::getline(in_, line);) {
        if (isTagLine(line)) {
            if (moves) {
                firstLine_ = std::move(line);
                return game;
            }
        } else if (line.find_first_not_of(" \t\r") != std::string::npos) {
            moves = true;
        } else if (game.empty()) {
            continue;
        }
        game += line + '\n';
    }
    if (game.empty()) return std::nullopt;
    return game;
}

bool BookFilter::accepts(std::string_view pgn) const {
    const std::string_view variant = tagIn(pgn, "Variant");
    if (!variant.empty() && variant != "Standard") return false;
    if (!tagIn(pgn, "FEN").empty()) return false;
    if (tagIn(pgn, "WhiteTitle") == "BOT" || tagIn(pgn, "BlackTitle") == "BOT") return false;
    if (tagIn(pgn, "WhiteType") == "program" || tagIn(pgn, "BlackType") == "program") return false;
    if (tagIn(pgn, "Termination") == "Abandoned") return false;
    if (minRating > 0) {
        for (const char* tag : {"WhiteElo", "BlackElo"}) {
            if (wholeNumber(tagIn(pgn, tag)).value_or(0) < minRating) return false;
        }
    }
    if (minSeconds > 0) {
        const std::optional<TimeControl> time = TimeControl::fromPgnTag(tagIn(pgn, "TimeControl"));
        if (!time || time->baseMs / 1000 + 40 * (time->incrementMs / 1000) < minSeconds) return false;
    }
    return true;
}
