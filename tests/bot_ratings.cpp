// Rates the built-in bots by playing them against each other and against reference players (roadmap #48 and #60).
//
//   ./chess_ratings play FILE [--players LIST] [--pairs near|all|A:B,...] [--games N] [--threads N] [--pgn FILE]
//                             [--add NAME[=BASE]]... [--set NAME.FIELD=VALUE]...
//   ./chess_ratings fit FILE [--anchor NAME=RATING]
//
// play   Plays each pairing N times (default 88): every opening below once with each color, then again with fresh
//        seeds. --players lists who plays, by name or level ("1-3,Zenith"; default: the six bots). --pairs near (the
//        default) pairs each player with the next two in that list, which measures a ladder well without spending
//        hours on foregone results like Zenith against Pebble; all is a round robin; or name the pairings
//        ("Pebble:D2,Juniper:D3"). Each finished game is appended to FILE as one line and games already in FILE are
//        skipped, so a long run can be stopped and picked up again. --threads games run at once (default: as many as
//        keep half the hardware threads busy, since a bot that thinks for a fixed time gets weaker on a busy machine;
//        Zenith uses half of them by itself, so its games are played one at a time).
//        Besides the six bots there are reference players: the full engine with no randomness and the default
//        evaluation, searching D1 to D8 plies, or N150k, N600k and N2400k positions a move. --add NAME makes another
//        one (give it a limit, as in "--add N40k --set N40k.maxNodes=40000"), and --add NAME=BASE copies a player.
//        --set changes one setting of any player for this run ("--set Juniper.maxDepth=3"), to try out a change
//        before making it in bot.cpp. Use a new FILE when the settings change: it doesn't record them.
// fit    Prints each pairing's score and the Elo ratings that best explain every game in FILE, with 95% intervals.
//        Ratings are relative, so one player is pinned (default: Pebble at its current rating).
//
// A game is adjudicated as a win once the side to move has reported a score of at least 10 pawns (or a mate) for the
// same side 8 plies in a row, and as a draw after 400 plies. Bots play without a clock.
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "bot.h"
#include "gameexport.h"
#include "pgn.h"
#include "rating.h"

namespace {

// Main lines of common openings, 6 to 10 plies, so that games cover open, semi-open, closed and flank positions.
const char* const OPENINGS[] = {
    "e2e4 e7e5 g1f3 b8c6 f1b5 a7a6",                 // Ruy Lopez
    "e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 c2c3 g8f6 d2d3",  // Italian
    "e2e4 e7e5 g1f3 b8c6 f1c4 g8f6",                 // Two Knights
    "e2e4 e7e5 g1f3 b8c6 d2d4 e5d4 f3d4",            // Scotch
    "e2e4 e7e5 g1f3 g8f6 f3e5 d7d6 e5f3 f6e4",       // Petrov
    "e2e4 e7e5 g1f3 b8c6 b1c3 g8f6",                 // Four Knights
    "e2e4 e7e5 g1f3 d7d6 d2d4 g8f6",                 // Philidor
    "e2e4 e7e5 b1c3 g8f6 f1c4",                      // Vienna
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3 a7a6", // Sicilian Najdorf
    "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6 b1c3 g7g6", // Sicilian Dragon
    "e2e4 c7c5 g1f3 b8c6 d2d4 c5d4 f3d4 g8f6",       // Open Sicilian with ...Nc6
    "e2e4 c7c5 g1f3 e7e6 d2d4 c5d4 f3d4 b8c6",       // Sicilian Taimanov
    "e2e4 c7c5 c2c3 g8f6 e4e5 f6d5",                 // Alapin
    "e2e4 c7c5 b1c3 b8c6 g2g3 g7g6",                 // Closed Sicilian
    "e2e4 e7e6 d2d4 d7d5 b1c3 f8b4",                 // French Winawer
    "e2e4 e7e6 d2d4 d7d5 e4e5 c7c5",                 // French Advance
    "e2e4 e7e6 d2d4 d7d5 b1d2 g8f6",                 // French Tarrasch
    "e2e4 c7c6 d2d4 d7d5 b1c3 d5e4 c3e4 c8f5",       // Caro-Kann Classical
    "e2e4 c7c6 d2d4 d7d5 e4e5 c8f5",                 // Caro-Kann Advance
    "e2e4 c7c6 d2d4 d7d5 e4d5 c6d5 c2c4 g8f6",       // Caro-Kann Panov
    "e2e4 d7d5 e4d5 d8d5 b1c3 d5a5",                 // Scandinavian
    "e2e4 d7d6 d2d4 g8f6 b1c3 g7g6",                 // Pirc
    "e2e4 g8f6 e4e5 f6d5 d2d4 d7d6",                 // Alekhine
    "e2e4 g7g6 d2d4 f8g7 b1c3 d7d6",                 // Modern
    "d2d4 d7d5 c2c4 e7e6 b1c3 g8f6 c1g5 f8e7",       // Queen's Gambit Declined
    "d2d4 d7d5 c2c4 e7e6 b1c3 g8f6 c4d5 e6d5",       // QGD Exchange
    "d2d4 d7d5 c2c4 d5c4 g1f3 g8f6 e2e3 e7e6",       // Queen's Gambit Accepted
    "d2d4 d7d5 c2c4 c7c6 g1f3 g8f6 b1c3 d5c4",       // Slav
    "d2d4 d7d5 c2c4 c7c6 b1c3 g8f6 e2e3 e7e6",       // Semi-Slav
    "d2d4 d7d5 c1f4 g8f6 e2e3 e7e6 g1f3 c7c5",       // London
    "d2d4 d7d5 g1f3 g8f6 e2e3 e7e6 f1d3 c7c5",       // Colle
    "d2d4 g8f6 c2c4 g7g6 b1c3 f8g7 e2e4 d7d6",       // King's Indian
    "d2d4 g8f6 c2c4 g7g6 b1c3 d7d5",                 // Grunfeld
    "d2d4 g8f6 c2c4 e7e6 b1c3 f8b4",                 // Nimzo-Indian
    "d2d4 g8f6 c2c4 e7e6 g1f3 b7b6",                 // Queen's Indian
    "d2d4 g8f6 c2c4 e7e6 g2g3 d7d5 f1g2",            // Catalan
    "d2d4 g8f6 c2c4 c7c5 d4d5 e7e6",                 // Benoni
    "d2d4 g8f6 c1g5 e7e6 e2e4 h7h6",                 // Trompowsky
    "d2d4 f7f5 g2g3 g8f6 f1g2 g7g6",                 // Dutch
    "c2c4 c7c5 b1c3 b8c6 g2g3 g7g6",                 // Symmetrical English
    "c2c4 e7e5 b1c3 g8f6 g1f3 b8c6",                 // English Four Knights
    "g1f3 d7d5 c2c4 e7e6 g2g3 g8f6",                 // Reti
    "g1f3 g8f6 g2g3 g7g6 f1g2 f8g7 e1g1 e8g8",       // King's Indian Attack
    "f2f4 d7d5 g1f3 g8f6 e2e3 g7g6",                 // Bird
};
constexpr int NUM_OPENINGS = static_cast<int>(std::size(OPENINGS));

constexpr int MAX_PLIES = 400;
constexpr int ADJUDICATE_SCORE = 1000;
constexpr int ADJUDICATE_PLIES = 8;

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// ---------- Players ----------

// The full engine with no randomness and the default evaluation, limited by depth or by positions searched.
BotSettings reference(const std::string& name, int depth, std::uint64_t nodes) {
    BotSettings r;
    r.name = name;
    r.maxDepth = depth;
    r.maxNodes = nodes;
    return r;
}

// The built-in bots in level order, the reference players that measure them, then any added with --add.
std::vector<BotSettings>& players() {
    static std::vector<BotSettings> list = [] {
        std::vector<BotSettings> all = builtInBots();
        for (int depth = 1; depth <= 8; ++depth) all.push_back(reference("D" + std::to_string(depth), depth, 0));
        all.push_back(reference("N150k", 64, 150'000));
        all.push_back(reference("N600k", 64, 600'000));
        all.push_back(reference("N2400k", 64, 2'400'000));
        return all;
    }();
    return list;
}

// By name (any case) or built-in level.
BotSettings* findPlayer(const std::string& nameOrLevel) {
    for (BotSettings& p : players()) {
        if (lower(p.name) == lower(nameOrLevel) || (p.level > 0 && std::to_string(p.level) == nameOrLevel)) return &p;
    }
    return nullptr;
}

const BotSettings& player(const std::string& name) { return *findPlayer(name); }

bool addPlayer(const std::string& text) {
    const std::size_t eq = text.find('=');
    const std::string name = text.substr(0, eq);
    if (name.empty() || findPlayer(name) || name.find_first_of(",:. ") != std::string::npos) return false;
    BotSettings added = reference(name, 64, 0);
    if (eq != std::string::npos) {
        const BotSettings* base = findPlayer(text.substr(eq + 1));
        if (!base) return false;
        added = *base;
    }
    added.name = name;
    added.level = 0;
    added.approxRating = 0;
    players().push_back(added);
    return true;
}

// Applies "NAME.FIELD=VALUE". Returns false unless it names a player and a known field.
bool applySetting(const std::string& text) {
    const std::size_t dot = text.find('.');
    const std::size_t eq = text.find('=');
    if (dot == std::string::npos || eq == std::string::npos || eq < dot) return false;
    BotSettings* p = findPlayer(text.substr(0, dot));
    if (!p) return false;
    const std::string field = text.substr(dot + 1, eq - dot - 1);
    const double value = std::atof(text.substr(eq + 1).c_str());
    EvalWeights& w = p->search.weights;
    const std::pair<const char*, int*> ints[] = {
        {"maxDepth", &p->maxDepth},
        {"moveTimeMs", &p->moveTimeMs},
        {"randomMargin", &p->randomMargin},
        {"temperature", &p->temperature},
        {"mistakeMargin", &p->mistakeMargin},
        {"candidateDepth", &p->candidateDepth},
        {"openingVarietyPlies", &p->openingVarietyPlies},
        {"openingVarietyMargin", &p->openingVarietyMargin},
        {"hashMegabytes", &p->hashMegabytes},
        {"threads", &p->threads},
        {"search.contempt", &p->search.contempt},
        {"search.weights.material", &w.material},
        {"search.weights.pieceSquare", &w.pieceSquare},
        {"search.weights.mobility", &w.mobility},
        {"search.weights.kingSafety", &w.kingSafety},
        {"search.weights.pawnStructure", &w.pawnStructure},
        {"search.weights.passedPawns", &w.passedPawns},
    };
    for (const auto& [name, target] : ints) {
        if (field == name) {
            *target = static_cast<int>(value);
            return true;
        }
    }
    if (field == "maxNodes") {
        p->maxNodes = static_cast<std::uint64_t>(value);
    } else if (field == "mistakeChance") {
        p->mistakeChance = value;
    } else if (field == "humanLikeChoice") {
        p->humanLikeChoice = value != 0;
    } else {
        return false;
    }
    return true;
}

// "1-3,Zenith,N150k": names, levels and ranges of levels.
std::optional<std::vector<std::string>> parsePlayers(const std::string& text) {
    std::vector<std::string> out;
    std::stringstream s(text);
    for (std::string part; std::getline(s, part, ',');) {
        const std::size_t dash = part.find('-');
        if (dash != std::string::npos && dash > 0 && std::isdigit(static_cast<unsigned char>(part[0]))) {
            for (int level = std::atoi(part.c_str()); level <= std::atoi(part.c_str() + dash + 1); ++level) {
                const BotSettings* p = findPlayer(std::to_string(level));
                if (!p) return std::nullopt;
                out.push_back(p->name);
            }
        } else {
            const BotSettings* p = findPlayer(part);
            if (!p) return std::nullopt;
            out.push_back(p->name);
        }
    }
    return out;
}

// ---------- Playing ----------

struct Job {
    std::string white;
    std::string black;
    int opening = 0;
    int round = 0;
    auto key() const { return std::tuple(white, black, opening, round); }
};

struct Finished {
    Job job;
    std::string result; // PGN result token
    std::string ending;
    int plies = 0;
    long long thinkMs[2] = {0, 0}; // white, black
    int moves[2] = {0, 0};
    std::string pgn;
};

std::uint64_t mix(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

std::uint64_t hashName(const std::string& name) {
    std::uint64_t h = 0;
    for (const char c : name) h = mix(h ^ static_cast<unsigned char>(c));
    return h;
}

Game openingGame(int index) {
    Game game;
    std::istringstream moves(OPENINGS[index]);
    for (std::string uci; moves >> uci;) {
        if (!game.playUci(uci)) {
            std::fprintf(stderr, "opening %d: illegal move %s\n", index, uci.c_str());
            std::exit(2);
        }
    }
    return game;
}

Finished play(const Job& job) {
    Finished out;
    out.job = job;
    Game game = openingGame(job.opening);
    const std::uint64_t seed = mix(mix(mix(hashName(job.white) ^ hashName(job.black)) ^ job.opening) ^ job.round);
    Bot bots[2] = {Bot(player(job.white), seed), Bot(player(job.black), mix(seed))};

    int streak = 0; // plies in a row with a decisive score for the same side
    int leader = 0; // +1 white, -1 black
    while (!game.status().isOver()) {
        if (static_cast<int>(game.moves().size()) >= MAX_PLIES) {
            game.agreeDraw();
            out.ending = "move cap";
            break;
        }
        const int side = game.board().sideToMove() == Color::White ? 0 : 1;
        const auto start = std::chrono::steady_clock::now();
        const Move move = bots[side].chooseMove(game);
        out.thinkMs[side] +=
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        ++out.moves[side];
        if (!game.play(move)) {
            std::fprintf(stderr, "%s played an illegal move %s\n", (side == 0 ? job.white : job.black).c_str(),
                         toUci(move).c_str());
            std::exit(2);
        }
        const int score = side == 0 ? bots[side].lastSearch().score : -bots[side].lastSearch().score;
        const int sign = score >= ADJUDICATE_SCORE ? 1 : score <= -ADJUDICATE_SCORE ? -1 : 0;
        streak = sign == 0 ? 0 : sign == leader ? streak + 1 : 1;
        leader = sign;
        if (streak >= ADJUDICATE_PLIES && !game.status().isOver()) {
            game.resign(sign > 0 ? Color::Black : Color::White);
            out.ending = "adjudicated";
        }
    }
    const GameStatus status = game.status();
    out.result = resultToken(status);
    if (out.ending.empty()) out.ending = terminationText(status);
    out.plies = static_cast<int>(game.moves().size());

    PgnTags tags = {{"Event", "Bot rating match"},
                    {"Round", std::to_string(job.round + 1) + "." + std::to_string(job.opening + 1)},
                    {"White", job.white},
                    {"Black", job.black}};
    if (out.ending == "adjudicated" || out.ending == "move cap") tags.emplace_back("Termination", out.ending);
    out.pgn = toPgn(game, tags);
    return out;
}

// ---------- The results file ----------

const char* const HEADER = "white,black,result,plies,ending,opening,round,white_ms,black_ms,white_moves,black_moves";

std::string toLine(const Finished& f) {
    std::ostringstream s;
    s << f.job.white << ',' << f.job.black << ',' << f.result << ',' << f.plies << ',' << f.ending << ','
      << f.job.opening << ',' << f.job.round << ',' << f.thinkMs[0] << ',' << f.thinkMs[1] << ',' << f.moves[0] << ','
      << f.moves[1];
    return s.str();
}

std::vector<Finished> readResults(const std::string& path) {
    std::vector<Finished> out;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        if (line.empty() || line.rfind("white,", 0) == 0) continue;
        std::vector<std::string> cells;
        std::stringstream s(line);
        for (std::string cell; std::getline(s, cell, ',');) cells.push_back(cell);
        if (cells.size() != 11) continue; // a line cut short when a run was stopped
        const bool decided = cells[2] == "1-0" || cells[2] == "0-1" || cells[2] == "1/2-1/2";
        if (!decided || cells[0] == cells[1]) continue;
        // Files from before players had names give built-in levels.
        for (std::string* name : {&cells[0], &cells[1]}) {
            if (name->find_first_not_of("0123456789") == std::string::npos) {
                if (const std::optional<BotSettings> b = findBot(*name)) *name = b->name;
            }
        }
        Finished f;
        f.job = {cells[0], cells[1], std::atoi(cells[5].c_str()), std::atoi(cells[6].c_str())};
        f.result = cells[2];
        f.plies = std::atoi(cells[3].c_str());
        f.ending = cells[4];
        f.thinkMs[0] = std::atoll(cells[7].c_str());
        f.thinkMs[1] = std::atoll(cells[8].c_str());
        f.moves[0] = std::atoi(cells[9].c_str());
        f.moves[1] = std::atoi(cells[10].c_str());
        out.push_back(f);
    }
    return out;
}

double whiteScore(const Finished& f) { return f.result == "1-0" ? 1.0 : f.result == "0-1" ? 0.0 : 0.5; }

// ---------- Commands ----------

int playCommand(const std::string& path, const std::vector<std::string>& who, bool roundRobin,
                const std::vector<std::pair<std::string, std::string>>& pairings, int games, int threads,
                const std::string& pgnPath) {
    for (int i = 0; i < NUM_OPENINGS; ++i) openingGame(i); // fails fast on a typo in the list

    std::set<std::tuple<std::string, std::string, int, int>> done;
    for (const Finished& f : readResults(path)) done.insert(f.job.key());

    std::vector<std::pair<std::string, std::string>> schedule = pairings;
    if (schedule.empty()) {
        for (std::size_t i = 0; i < who.size(); ++i) {
            for (std::size_t j = i + 1; j < who.size() && (roundRobin || j <= i + 2); ++j) {
                schedule.emplace_back(who[i], who[j]);
            }
        }
    }
    std::set<std::string> playing;
    for (const auto& [a, b] : schedule) playing.insert({a, b});
    if (threads <= 0) {
        int each = 1; // threads one game keeps busy: the players take turns, so the larger of the two
        for (const std::string& name : playing) each = std::max(each, player(name).validated().threads);
        threads = std::max(1, static_cast<int>(std::thread::hardware_concurrency()) / 2 / each);
    }
    for (const std::string& name : playing) {
        const BotSettings s = player(name).validated();
        const EvalWeights& w = s.search.weights;
        std::printf("%-10s depth %d, nodes %llu, %d ms, margin %d (temperature %d, %.0f%% lapses to %d), "
                    "candidate depth %d, contempt %d, weights %d/%d/%d/%d/%d/%d, %d thread%s\n",
                    name.c_str(), s.maxDepth, static_cast<unsigned long long>(s.maxNodes), s.moveTimeMs,
                    s.randomMargin, s.temperature, 100 * s.mistakeChance, s.mistakeMargin, s.candidateDepth,
                    s.search.contempt, w.material, w.pieceSquare, w.mobility, w.kingSafety, w.pawnStructure,
                    w.passedPawns, s.threads, s.threads == 1 ? "" : "s");
    }
    std::vector<Job> jobs;
    for (const auto& [a, b] : schedule) {
        for (int k = 0; k < games; ++k) {
            const bool aIsWhite = k % 2 == 0;
            Job job{aIsWhite ? a : b, aIsWhite ? b : a, k / 2 % NUM_OPENINGS, k / 2 / NUM_OPENINGS};
            if (!done.count(job.key())) jobs.push_back(job);
        }
    }
    std::printf("%zu games to play (%zu already in %s), %d at a time\n", jobs.size(), done.size(), path.c_str(),
                threads);
    std::fflush(stdout);
    if (jobs.empty()) return 0;

    std::ofstream results(path, std::ios::app);
    if (done.empty()) results << HEADER << '\n';
    std::ofstream pgn;
    if (!pgnPath.empty()) pgn.open(pgnPath, std::ios::app);

    std::atomic<std::size_t> next{0};
    std::mutex mutex;
    int finished = 0;
    const auto started = std::chrono::steady_clock::now();
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t) {
        pool.emplace_back([&] {
            for (std::size_t i = next++; i < jobs.size(); i = next++) {
                const Finished f = play(jobs[i]);
                const std::lock_guard<std::mutex> lock(mutex);
                results << toLine(f) << '\n' << std::flush;
                if (pgn.is_open()) pgn << f.pgn << '\n' << std::flush;
                ++finished;
                const double minutes =
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count() / 60.0;
                std::printf("[%d/%zu, %.0f min] %s - %s %s (%s, %d plies)\n", finished, jobs.size(), minutes,
                            f.job.white.c_str(), f.job.black.c_str(), f.result.c_str(), f.ending.c_str(), f.plies);
                std::fflush(stdout);
            }
        });
    }
    for (std::thread& t : pool) t.join();
    return 0;
}

int fitCommand(const std::string& path, const std::string& anchorText) {
    const std::vector<Finished> all = readResults(path);
    if (all.empty()) {
        std::printf("No finished games in %s\n", path.c_str());
        return 1;
    }
    std::vector<std::string> names;
    std::map<std::string, int> index;
    for (const Finished& f : all) {
        for (const std::string& n : {f.job.white, f.job.black}) {
            if (index.emplace(n, static_cast<int>(names.size())).second) names.push_back(n);
        }
    }

    std::string anchorName = "Pebble";
    double anchorRating = findBot("Pebble")->approxRating;
    if (!anchorText.empty()) {
        const std::size_t eq = anchorText.find('=');
        anchorName = anchorText.substr(0, eq);
        anchorRating = eq == std::string::npos ? 0 : std::atof(anchorText.c_str() + eq + 1);
    } else if (!index.count(anchorName)) {
        anchorName = names.front();
        anchorRating = 0;
    }
    if (!index.count(anchorName)) {
        std::printf("%s didn't play any of these games\n", anchorName.c_str());
        return 1;
    }

    std::vector<GameRecord> records;
    records.reserve(all.size());
    for (const Finished& f : all) records.push_back({index[f.job.white], index[f.job.black], whiteScore(f)});
    RatingFitOptions options;
    options.anchor = index[anchorName];
    options.anchorRating = anchorRating;
    const RatingFit fit = fitRatings(static_cast<int>(names.size()), records, options);
    std::vector<int> order(names.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int>(i);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return fit.ratings[a] < fit.ratings[b]; });
    std::vector<int> rank(names.size());
    for (std::size_t r = 0; r < order.size(); ++r) rank[order[r]] = static_cast<int>(r);

    // Pairings, from the stronger player's side.
    struct Tally {
        int wins = 0, draws = 0, losses = 0;
        double sum = 0, sumSquares = 0;
    };
    std::map<std::pair<int, int>, Tally> pairings; // (stronger rank, weaker rank)
    std::map<std::string, int> endings;
    std::vector<long long> thinkMs(names.size(), 0);
    std::vector<long long> moves(names.size(), 0);
    for (const GameRecord& g : records) {
        const bool whiteStronger = rank[g.white] > rank[g.black];
        const double s = whiteStronger ? g.whiteScore : 1 - g.whiteScore;
        Tally& t = pairings[std::minmax(rank[g.white], rank[g.black], std::greater<>())];
        (s == 1 ? t.wins : s == 0 ? t.losses : t.draws)++;
        t.sum += s;
        t.sumSquares += s * s;
    }
    for (const Finished& f : all) {
        ++endings[f.ending];
        thinkMs[index[f.job.white]] += f.thinkMs[0];
        thinkMs[index[f.job.black]] += f.thinkMs[1];
        moves[index[f.job.white]] += f.moves[0];
        moves[index[f.job.black]] += f.moves[1];
    }

    std::printf("%zu games\n\n%-24s %6s %16s %7s %16s\n", all.size(), "pairing", "games", "+win =draw -loss", "score",
                "Elo difference");
    for (auto it = pairings.rbegin(); it != pairings.rend(); ++it) {
        const auto& [ranks, t] = *it;
        const int n = t.wins + t.draws + t.losses;
        const double mean = t.sum / n;
        // 95% margin from the spread of the game scores, carried through the slope of the Elo curve. Meaningless
        // near 0% and 100%, where a few games more or less change the difference a lot.
        const double variance = std::max(0.0, t.sumSquares / n - mean * mean);
        const double clamped = std::clamp(mean, 0.02, 0.98);
        const double margin = 1.96 * std::sqrt(variance / n) * 400.0 / (std::log(10.0) * clamped * (1 - clamped));
        const std::string name = names[order[ranks.first]] + " v " + names[order[ranks.second]];
        std::printf("%-24s %6d %6d %4d %4d %6.1f%% %+7.0f +/- %3.0f\n", name.c_str(), n, t.wins, t.draws, t.losses,
                    100 * mean, rating::eloDifference(mean), margin);
    }

    std::printf("\nRatings (%s pinned at %.0f)\n%-12s %6s %16s %12s %12s\n", anchorName.c_str(), anchorRating, "player",
                "Elo", "95% interval", "ms per move", "labeled");
    for (const int i : order) {
        const std::optional<BotSettings> builtIn = findBot(names[i]);
        const bool labeled = builtIn && builtIn->name == names[i];
        const std::string label = labeled ? std::to_string(builtIn->approxRating) : "";
        std::printf("%-12s %6.0f %7.0f to %5.0f %12.0f %12s\n", names[i].c_str(), fit.ratings[i], fit.low[i],
                    fit.high[i], moves[i] ? static_cast<double>(thinkMs[i]) / static_cast<double>(moves[i]) : 0.0,
                    label.c_str());
    }
    std::printf("\nEndings:");
    for (const auto& [ending, count] : endings) std::printf("  %s %d", ending.c_str(), count);
    std::printf("\n");
    return 0;
}

int usage() {
    std::printf("usage: chess_ratings play FILE [--players LIST] [--pairs near|all|A:B,...] [--games N] [--threads N]\n"
                "                           [--pgn FILE] [--add NAME[=BASE]]... [--set NAME.FIELD=VALUE]...\n"
                "       chess_ratings fit FILE [--anchor NAME=RATING]\n");
    return 1;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 3 || argc % 2 == 0) return usage(); // every option takes a value
    const std::string command = argv[1];
    const std::string path = argv[2];
    std::string playersText = "1-" + std::to_string(builtInBots().size());
    std::string pairsText = "near";
    int games = 2 * NUM_OPENINGS;
    int threads = 0; // decided by who plays
    std::string pgnPath;
    std::string anchor;
    for (int i = 3; i + 1 < argc; i += 2) {
        const std::string option = argv[i];
        const std::string value = argv[i + 1];
        bool ok = true;
        if (option == "--players") {
            playersText = value;
        } else if (option == "--pairs") {
            pairsText = value;
        } else if (option == "--games") {
            games = std::max(1, std::atoi(value.c_str()));
        } else if (option == "--threads") {
            threads = std::max(1, std::atoi(value.c_str()));
        } else if (option == "--pgn") {
            pgnPath = value;
        } else if (option == "--anchor") {
            anchor = value;
        } else if (option == "--add") {
            ok = addPlayer(value);
        } else if (option == "--set") {
            ok = applySetting(value);
        } else {
            return usage();
        }
        if (!ok) {
            std::printf("can't use %s %s\n", option.c_str(), value.c_str());
            return 1;
        }
    }
    if (command == "fit") return fitCommand(path, anchor);
    if (command != "play") return usage();

    const std::optional<std::vector<std::string>> who = parsePlayers(playersText);
    if (!who) {
        std::printf("unknown player in --players %s\n", playersText.c_str());
        return 1;
    }
    std::vector<std::pair<std::string, std::string>> pairings;
    if (pairsText != "near" && pairsText != "all") {
        std::stringstream s(pairsText);
        for (std::string part; std::getline(s, part, ',');) {
            const std::size_t colon = part.find(':');
            const BotSettings* a = findPlayer(part.substr(0, colon));
            const BotSettings* b = colon == std::string::npos ? nullptr : findPlayer(part.substr(colon + 1));
            if (!a || !b || a == b) {
                std::printf("bad pairing %s\n", part.c_str());
                return 1;
            }
            pairings.emplace_back(a->name, b->name);
        }
    }
    return playCommand(path, *who, pairsText == "all", pairings, games, threads, pgnPath);
}
