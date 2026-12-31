#include "bot.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace {

BotSettings make(int level, std::string name, std::string tagline, std::string description, int rating) {
    BotSettings s;
    s.level = level;
    s.name = std::move(name);
    s.tagline = std::move(tagline);
    s.description = std::move(description);
    s.approxRating = rating;
    return s;
}

// Levels 1-5 think a fixed amount (a depth, or a number of positions), so they play the same on any computer and
// their ratings hold everywhere. Only Zenith, the full-strength level, thinks for a fixed time. Each level is roughly
// 400 Elo above the one below it in bot-vs-bot games; see docs/BOTS.md for how that was measured.
std::vector<BotSettings> makeBuiltIns() {
    std::vector<BotSettings> bots;

    // Level 1. Three plies plus full capture resolution: it spots forks, pins and hanging pieces, and won't give
    // its own pieces away. It loses on purpose only by settling for decent moves over the best ones.
    BotSettings pebble = make(1, "Pebble",
                              "Punishes loose pieces, misses a lot",
                              "Thinks three moves ahead. Good for new players.",
                              1100);
    pebble.maxDepth = 3;
    pebble.maxNodes = 80'000;
    pebble.randomMargin = 70;
    pebble.temperature = 35;
    pebble.mistakeChance = 0.07;
    pebble.mistakeMargin = 180;
    pebble.search.weights.mobility = 60;
    pebble.search.weights.kingSafety = 60;
    pebble.search.weights.pawnStructure = 60;
    pebble.humanLikeChoice = true;
    pebble.hashMegabytes = 4;
    pebble.bookPlies = 4;
    bots.push_back(pebble);

    BotSettings juniper = make(2, "Juniper",
                               "Sensible, with the odd slip",
                               "Thinks four moves ahead and develops its pieces well.",
                               1550);
    juniper.maxDepth = 4;
    juniper.maxNodes = 200'000;
    juniper.randomMargin = 35;
    juniper.temperature = 20;
    juniper.mistakeChance = 0.04;
    juniper.mistakeMargin = 140;
    juniper.search.weights.mobility = 80;
    juniper.humanLikeChoice = true;
    juniper.hashMegabytes = 8;
    juniper.bookPlies = 6;
    bots.push_back(juniper);

    BotSettings corvid = make(3, "Corvid",
                              "Sharp tactics, rarely slips",
                              "Thinks six moves ahead and loves active pieces.",
                              2000);
    corvid.maxDepth = 6;
    corvid.maxNodes = 600'000;
    corvid.randomMargin = 25;
    corvid.temperature = 14;
    corvid.mistakeChance = 0.015;
    corvid.mistakeMargin = 100;
    corvid.search.weights.mobility = 125;
    corvid.search.contempt = 5;
    corvid.humanLikeChoice = true;
    corvid.bookPlies = 8;
    bots.push_back(corvid);

    BotSettings bastion = make(4, "Bastion",
                               "Patient, solid, hard to trick",
                               "Keeps its king safe and squeezes slowly.",
                               2400);
    bastion.maxDepth = 9;
    bastion.maxNodes = 1'000'000;
    bastion.randomMargin = 10;
    bastion.temperature = 6;
    bastion.search.weights.pawnStructure = 135;
    bastion.search.weights.kingSafety = 120;
    bastion.search.weights.passedPawns = 120;
    bastion.search.contempt = 10;
    bastion.hashMegabytes = 32;
    bastion.bookPlies = 10;
    bots.push_back(bastion);

    BotSettings tempest = make(5, "Tempest",
                               "Attacks your king, always plays its best",
                               "Avoids quiet draws and never slips on purpose.",
                               2800);
    tempest.maxNodes = 300'000; // about 0.1 s a move on a 2020 laptop
    tempest.openingVarietyPlies = 8;
    tempest.openingVarietyMargin = 15;
    tempest.candidateDepth = 8;
    tempest.search.weights.kingSafety = 150;
    tempest.search.weights.mobility = 130;
    tempest.search.contempt = 30;
    tempest.hashMegabytes = 64;
    tempest.bookPlies = 12;
    bots.push_back(tempest);

    BotSettings zenith = make(6, "Zenith",
                              "Full strength",
                              "Searches the deepest and takes the most time.",
                              3250); // provisional: see docs/BOTS.md
    zenith.moveTimeMs = 3000;
    zenith.openingVarietyPlies = 6;
    zenith.openingVarietyMargin = 10;
    zenith.candidateDepth = 9;
    zenith.search.contempt = 15;
    zenith.hashMegabytes = 128;
    zenith.threads = 0;
    zenith.bookPlies = 16;
    bots.push_back(zenith);

    return bots;
}

// Plies played since the start of the game, from the move counters (so a game set up from a FEN counts from there).
int gamePly(const Board& board) {
    return (board.fullmoveNumber() - 1) * 2 + (board.sideToMove() == Color::Black ? 1 : 0);
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

} // namespace

double moveNaturalness(const Game& game, Move move) {
    const Board& board = game.board();
    const std::optional<Piece> piece = board.pieceAt(move.from());
    if (!piece) return 1.0;
    const int ply = gamePly(board);
    const bool opening = ply < 16;
    const int homeRank = piece->color == Color::White ? 0 : 7;
    const std::vector<Move>& history = game.moves();
    double w = 1.0;

    // Taking back after a capture is the most natural reply there is.
    if (!history.empty() && history.back().isCapture() && history.back().to() == move.to()) w *= 2.0;
    if (move.isCastle()) w *= 1.8;
    if (opening && (piece->type == PieceType::Knight || piece->type == PieceType::Bishop) &&
        rankOf(move.from()) == homeRank) {
        w *= 1.6; // developing
    }
    if (opening && piece->type == PieceType::Queen && !move.isCapture()) w *= 0.6;
    if (opening && history.size() >= 2 && history[history.size() - 2].to() == move.from() && !move.isCapture()) {
        w *= 0.6; // the same piece again
    }
    if (piece->type == PieceType::Pawn && !move.isCapture() && ply < 20) {
        const int file = fileOf(move.from());
        if (file == 0 || file == 7) w *= 0.4;
    }
    const bool queensOn = board.pieces(Color::White, PieceType::Queen) | board.pieces(Color::Black, PieceType::Queen);
    if (piece->type == PieceType::King && !move.isCastle() && queensOn && !inCheck(board)) w *= 0.35;

    Board after = board;
    after.makeMove(move);
    if (inCheck(after)) w *= 1.15; // people look at checks first
    return w;
}

BotSettings BotSettings::validated() const {
    BotSettings s = *this;
    s.maxDepth = std::clamp(s.maxDepth, 1, search::MAX_PLY - 8);
    s.moveTimeMs = std::max(0, s.moveTimeMs);
    s.randomMargin = std::clamp(s.randomMargin, 0, 1000);
    s.temperature = std::clamp(s.temperature, 1, 1000);
    s.mistakeChance = std::clamp(s.mistakeChance, 0.0, 1.0);
    s.mistakeMargin = std::clamp(s.mistakeMargin, 0, 2000);
    s.candidateDepth = std::clamp(s.candidateDepth, 0, s.maxDepth);
    s.openingVarietyPlies = std::clamp(s.openingVarietyPlies, 0, 40);
    s.openingVarietyMargin = std::clamp(s.openingVarietyMargin, 0, 200);
    s.bookPlies = std::clamp(s.bookPlies, 0, 100);
    s.hashMegabytes = std::clamp(s.hashMegabytes, 1, 1024);
    s.threads = s.threads <= 0 ? search::defaultThreads() : std::min(s.threads, search::MAX_THREADS);
    s.search.contempt = std::clamp(s.search.contempt, -200, 200);
    EvalWeights& w = s.search.weights;
    for (int* weight : {&w.material, &w.pieceSquare, &w.mobility, &w.kingSafety, &w.pawnStructure, &w.passedPawns}) {
        *weight = std::clamp(*weight, 0, 300);
    }
    // With no limit at all the bot would think forever.
    if (s.maxNodes == 0 && s.moveTimeMs == 0 && s.maxDepth > 12) s.moveTimeMs = 1000;
    return s;
}

const std::vector<BotSettings>& builtInBots() {
    static const std::vector<BotSettings> bots = makeBuiltIns();
    return bots;
}

std::optional<BotSettings> findBot(std::string_view nameOrLevel) {
    const std::string key = lower(nameOrLevel);
    for (const BotSettings& b : builtInBots()) {
        if (lower(b.name) == key || std::to_string(b.level) == key) return b;
    }
    return std::nullopt;
}

bool takesDraw(int score, int moveNumber) {
    constexpr int WORSE = -100; // a pawn down, or as good as
    constexpr int LEVEL = 20;
    if (moveNumber < 10) return false;
    return score <= WORSE || (moveNumber >= 40 && score <= LEVEL);
}

int timeForMove(int remainingMs, int incrementMs, int movesToGo) {
    if (remainingMs <= 0) return 1;
    const int divisor = movesToGo > 0 ? movesToGo + 1 : 30;
    const int share = remainingMs / divisor + incrementMs * 3 / 4;
    return std::max(1, std::min(share, remainingMs / 4));
}

Bot::Bot(const BotSettings& settings, std::optional<std::uint64_t> seed)
    : settings_(settings.validated()), searcher_(settings_.hashMegabytes, settings_.threads),
      rng_(seed ? *seed : std::random_device{}()) {}

SearchLimits Bot::limits(std::optional<int> clockMs, int incrementMs) const {
    SearchLimits l;
    l.maxDepth = settings_.maxDepth;
    l.maxNodes = settings_.maxNodes;
    l.moveTimeMs = settings_.moveTimeMs;
    l.stop = stop_;
    if (clockMs) {
        const int budget = timeForMove(*clockMs, incrementMs);
        l.moveTimeMs = l.moveTimeMs > 0 ? std::min(l.moveTimeMs, budget) : budget;
    }
    return l;
}

Move Bot::chooseMove(const Game& game, std::optional<int> clockMs, int incrementMs) {
    last_ = SearchResult{};
    if (game.status().isOver()) return Move(); // that includes having no legal moves
    const Board& board = game.board();
    if (book_ && gamePly(board) < settings_.bookPlies) {
        if (const std::optional<Move> known = book_->pick(board, rng_)) {
            last_.bestMove = *known;
            last_.pv = {*known};
            return *known;
        }
    }
    const SearchLimits l = limits(clockMs, incrementMs);

    int margin = settings_.randomMargin;
    if (settings_.mistakeChance > 0 && std::uniform_real_distribution<double>(0, 1)(rng_) < settings_.mistakeChance) {
        margin = std::max(margin, settings_.mistakeMargin);
    }
    if (gamePly(board) < settings_.openingVarietyPlies) margin = std::max(margin, settings_.openingVarietyMargin);
    // Against a bare king, finishing the game is the whole task, and the evaluation only nudges toward it (drive the
    // king to the edge, bring ours closer) by a few centipawns a move. Any randomness drowns that out and the bot
    // wanders until the 50-move rule, which no human of any level does with a queen or rook up. Play it straight.
    const Color them = opposite(board.sideToMove());
    if (board.occupancy(them) == board.pieces(them, PieceType::King)) margin = 0;

    if (margin == 0) {
        last_ = searcher_.search(board, game.positionHistory(), l, settings_.search);
        return last_.bestMove;
    }

    const int depth = settings_.candidateDepth > 0 ? settings_.candidateDepth : settings_.maxDepth;
    const std::vector<ScoredMove> candidates =
        searcher_.candidateMoves(board, game.positionHistory(), depth, margin, l, settings_.search, &last_);
    if (candidates.empty()) return last_.bestMove;

    // With a forced mate on the board, just play it.
    const int best = candidates.front().score;
    if (search::isMateScore(best)) return candidates.front().move;

    std::vector<double> weights;
    weights.reserve(candidates.size());
    for (const ScoredMove& c : candidates) {
        double w = std::exp(-static_cast<double>(best - c.score) / settings_.temperature);
        if (settings_.humanLikeChoice) w *= moveNaturalness(game, c.move);
        weights.push_back(w);
    }
    std::discrete_distribution<std::size_t> pick(weights.begin(), weights.end());
    return candidates[pick(rng_)].move;
}
