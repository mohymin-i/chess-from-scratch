#include "tamerlane_search.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace tamerlane {

namespace {

constexpr int MAX_PLY = 64;
constexpr int INFINITE_SCORE = 32000;
constexpr std::size_t TABLE_SIZE = std::size_t{1} << 19; // a power of two; 8 MB
enum Bound : std::uint8_t { Exact = 1, Lower = 2, Upper = 3 };

// A royal piece besides the last one: a life to spare, as well as a piece that moves like a king.
constexpr int SPARE_ROYAL = 400;

int pawnValue(Kind kind, int advanced) {
    // Worth more the closer it is to becoming its piece, and the better the piece.
    const int gain = kind == Kind::PawnOfPawns         ? 150
                     : kind == Kind::PawnOfPawnsSecond ? 200
                     : kind == Kind::PawnOfKings || kind == Kind::PawnOfPawnsThird
                         ? SPARE_ROYAL
                         : pieceValue(promotesTo(kind));
    return 70 + gain * advanced * advanced / 120;
}

} // namespace

int pieceValue(Kind kind) {
    switch (kind) {
        case Kind::King:
        case Kind::Prince:
        case Kind::AdventitiousKing: return SPARE_ROYAL;
        case Kind::General: return 170;
        case Kind::Vizier: return 170;
        case Kind::Giraffe: return 380;
        case Kind::Picket: return 360;
        case Kind::Knight: return 320;
        case Kind::Rook: return 560;
        case Kind::Elephant: return 130;
        case Kind::Camel: return 270;
        case Kind::WarEngine: return 150;
        default: return 80;
    }
}

int evaluate(const Position& position) {
    int score[2] = {0, 0};
    int material[2] = {0, 0};
    for (Square sq = 0; sq < WHITE_CITADEL; ++sq) {
        const std::optional<Piece> piece = position.at(sq);
        if (!piece) continue;
        const int c = static_cast<int>(piece->color);
        const int file = fileOf(sq);
        const int rank = piece->color == Color::White ? rankOf(sq) : RANKS - 1 - rankOf(sq); // from its own side
        const int central = 5 - std::abs(file - 5);
        if (isRoyal(piece->kind)) {
            // Safer at home.
            score[c] -= 6 * rank;
        } else if (position.isWaitingPawn(sq)) {
            material[c] += 220;
        } else if (isPawn(piece->kind)) {
            material[c] += pawnValue(piece->kind, std::max(0, rank - 2));
            score[c] += central;
        } else {
            material[c] += pieceValue(piece->kind);
            // Toward the middle, and off the back ranks. Rooks do well anywhere.
            if (piece->kind != Kind::Rook) score[c] += 3 * central + 4 * std::min(rank, 5);
        }
    }
    for (const Color side : {Color::White, Color::Black}) {
        const int c = static_cast<int>(side);
        material[c] += SPARE_ROYAL * (position.royalCount(side) - 1);
        // The adventitious king in its own citadel keeps the enemy king out, but he's away from everything else.
        score[c] += material[c];
    }
    // A side that's losing heads for the enemy citadel, which is worth a draw.
    for (const Color side : {Color::White, Color::Black}) {
        const int c = static_cast<int>(side);
        const Square king = position.royalSquare(side, Kind::King);
        if (king == NO_SQUARE || material[c] > material[1 - c] - 400) continue;
        const Square goal = citadelOf(opposite(side));
        const int distance = std::max(std::abs(fileOf(king) - fileOf(goal)), std::abs(rankOf(king) - rankOf(goal)));
        score[c] += 12 * (FILES - distance);
    }
    const int us = static_cast<int>(position.sideToMove());
    return score[us] - score[1 - us] + 10;
}

Searcher::Searcher() : table_(TABLE_SIZE), frames_(MAX_PLY + 1) {}

bool Searcher::stopped() {
    if (stop_) return true;
    if (limits_.maxNodes && nodes_ >= limits_.maxNodes) return stop_ = true;
    if ((nodes_ & 1023) != 0) return false;
    if (limits_.stop && limits_.stop->load(std::memory_order_relaxed)) return stop_ = true;
    if (limits_.moveTimeMs > 0 &&
        std::chrono::steady_clock::now() - start_ >= std::chrono::milliseconds(limits_.moveTimeMs)) {
        return stop_ = true;
    }
    return false;
}

void Searcher::begin(const Game& game, const SearchLimits& limits) {
    limits_ = limits;
    start_ = std::chrono::steady_clock::now();
    nodes_ = 0;
    stop_ = false;
    for (auto& kind : history_) kind.fill(0);
    for (Frame& f : frames_) f.killers = {};
    hashes_.clear();
    for (const Position& p : game.positions()) hashes_.push_back(p.hash());
}

void Searcher::scoreMoveList(const Position& position, Frame& frame, Move first) const {
    for (int i = 0; i < frame.moves.size(); ++i) {
        const Move m = frame.moves[i];
        const Kind mover = position.at(m.from)->kind;
        const std::optional<Piece> target = position.at(m.to);
        int s = 0;
        if (m == first) s = 1'000'000;
        else if (target && target->color != position.sideToMove()) s = 100'000 + pieceValue(target->kind) * 8 - pieceValue(mover);
        else if (m == frame.killers[0]) s = 90'000;
        else if (m == frame.killers[1]) s = 80'000;
        else s = history_[static_cast<std::size_t>(mover)][m.to];
        frame.scores[static_cast<std::size_t>(i)] = s;
    }
}

Move Searcher::pickNext(Frame& frame, int from) {
    int best = from;
    for (int i = from + 1; i < frame.moves.size(); ++i) {
        if (frame.scores[static_cast<std::size_t>(i)] > frame.scores[static_cast<std::size_t>(best)]) best = i;
    }
    std::swap(frame.moves[from], frame.moves[best]);
    std::swap(frame.scores[static_cast<std::size_t>(from)], frame.scores[static_cast<std::size_t>(best)]);
    return frame.moves[from];
}

int Searcher::quiesce(const Position& position, int alpha, int beta, int ply) {
    ++nodes_;
    if (stopped()) return 0;
    if (position.citadelReached()) return 0;
    const int standing = evaluate(position);
    if (ply >= MAX_PLY) return standing;
    const Color us = position.sideToMove();
    const bool inCheck = position.inCheck(us);
    int best = -INFINITE_SCORE;
    if (!inCheck) {
        best = standing;
        if (best >= beta) return best;
        alpha = std::max(alpha, best);
    }
    Frame& frame = frames_[static_cast<std::size_t>(ply)];
    frame.moves.clear();
    position.pseudoMoves(frame.moves, !inCheck);
    if (inCheck) position.swapMoves(frame.moves);
    scoreMoveList(position, frame, {});
    for (int i = 0; i < frame.moves.size(); ++i) {
        const Move m = pickNext(frame, i);
        if (!inCheck) {
            // Not worth trying if even winning the piece for nothing wouldn't be enough.
            if (standing + pieceValue(position.at(m.to)->kind) + 200 < alpha) continue;
        }
        const Position next = position.after(m);
        if (next.inCheck(us)) continue;
        const int score = -quiesce(next, -beta, -alpha, ply + 1);
        if (stop_) return 0;
        if (score <= best) continue;
        best = score;
        alpha = std::max(alpha, score);
        if (alpha >= beta) break;
    }
    if (inCheck && best == -INFINITE_SCORE) return -(MATE - ply);
    return best;
}

int Searcher::negamax(const Position& position, int depth, int alpha, int beta, int ply, bool allowNull) {
    if (position.citadelReached() || position.quietPlies() >= QUIET_PLY_LIMIT) return 0;
    // Going around in circles leads nowhere, so a position that has been on the board before counts as even.
    const std::uint64_t hash = position.hash();
    for (int back = static_cast<int>(hashes_.size()) - 2, n = 0; back >= 0 && n <= position.quietPlies(); --back, ++n) {
        if (hashes_[static_cast<std::size_t>(back)] == hash) return 0;
    }
    const Color us = position.sideToMove();
    const bool inCheck = position.inCheck(us);
    if (inCheck) ++depth;
    if (depth <= 0 || ply >= MAX_PLY) return quiesce(position, alpha, beta, ply);
    ++nodes_;
    if (stopped()) return 0;

    Entry& entry = table_[hash & (TABLE_SIZE - 1)];
    Move first;
    if (entry.key == hash && entry.depth >= 0) {
        first = entry.move;
        if (entry.depth >= depth && !isMateScore(entry.score)) {
            if (entry.bound == Exact || (entry.bound == Lower && entry.score >= beta) ||
                (entry.bound == Upper && entry.score <= alpha)) {
                return entry.score;
            }
        }
    }

    if (allowNull && !inCheck && depth >= 3 && !isMateScore(beta) && evaluate(position) >= beta) {
        // If passing the turn still leaves us ahead, a real move will too.
        const Position passed = position.afterNull();
        hashes_.push_back(passed.hash());
        const int score = -negamax(passed, depth - 3, -beta, -beta + 1, ply + 1, false);
        hashes_.pop_back();
        if (stop_) return 0;
        if (score >= beta) return beta;
    }

    Frame& frame = frames_[static_cast<std::size_t>(ply)];
    const int alphaBefore = alpha;
    int best = -INFINITE_SCORE;
    Move bestMove;
    int tried = 0;
    // A second round with the king's change of places, when there turns out to be no other legal move.
    for (int round = 0; round < 2 && tried == 0; ++round) {
        frame.moves.clear();
        if (round == 0) position.pseudoMoves(frame.moves);
        if (round == 1 || inCheck) position.swapMoves(frame.moves);
        if (round == 1 && inCheck) break;
        scoreMoveList(position, frame, first);
        for (int i = 0; i < frame.moves.size(); ++i) {
            const Move m = pickNext(frame, i);
            const std::optional<Piece> target = position.at(m.to);
            const bool quiet = !target;
            const Position next = position.after(m);
            if (next.inCheck(us)) continue;
            ++tried;
            hashes_.push_back(next.hash());
            int score = 0;
            if (tried == 1) {
                score = -negamax(next, depth - 1, -beta, -alpha, ply + 1, true);
            } else {
                // Late quiet moves rarely matter: look less deep, and again in full if one surprises.
                const int less = quiet && !inCheck && depth >= 3 && tried > 6 ? (tried > 20 ? 2 : 1) : 0;
                score = -negamax(next, depth - 1 - less, -alpha - 1, -alpha, ply + 1, true);
                if (score > alpha && (less > 0 || score < beta)) {
                    score = -negamax(next, depth - 1, -beta, -alpha, ply + 1, true);
                }
            }
            hashes_.pop_back();
            if (stop_) return 0;
            if (score <= best) continue;
            best = score;
            bestMove = m;
            alpha = std::max(alpha, score);
            if (alpha >= beta) {
                if (quiet) {
                    if (!(frame.killers[0] == m)) frame.killers = {m, frame.killers[0]};
                    int& h = history_[static_cast<std::size_t>(position.at(m.from)->kind)][m.to];
                    h = std::min(h + depth * depth, 70'000);
                }
                break;
            }
        }
    }
    if (tried == 0) return -(MATE - ply); // mated or stuck: both lose
    entry = {hash, bestMove, static_cast<std::int16_t>(best), static_cast<std::int8_t>(std::min(depth, 127)),
             best >= beta ? Lower : best > alphaBefore ? Exact : Upper};
    return best;
}

SearchResult Searcher::search(const Game& game, const SearchLimits& limits) {
    begin(game, limits);
    SearchResult result;
    std::vector<ScoredMove> moves;
    for (const Move m : game.legalMoves()) moves.push_back({m, 0});
    if (moves.empty()) return result;
    result.bestMove = moves.front().move;
    const Position& root = game.position();
    for (int depth = 1; depth <= std::min(limits.maxDepth, MAX_PLY - 1); ++depth) {
        int alpha = -INFINITE_SCORE;
        std::size_t bestIndex = 0;
        bool complete = true;
        for (std::size_t i = 0; i < moves.size(); ++i) {
            const Position next = root.after(moves[i].move);
            hashes_.push_back(next.hash());
            int score = 0;
            if (i == 0) {
                score = -negamax(next, depth - 1, -INFINITE_SCORE, -alpha, 1, true);
            } else {
                score = -negamax(next, depth - 1, -alpha - 1, -alpha, 1, true);
                if (!stop_ && score > alpha) score = -negamax(next, depth - 1, -INFINITE_SCORE, -alpha, 1, true);
            }
            hashes_.pop_back();
            if (stop_) {
                complete = false;
                break;
            }
            if (score > alpha) {
                alpha = score;
                bestIndex = i;
                // Also right when the depth isn't finished: the moves before it were all worse.
                result.bestMove = moves[i].move;
                result.score = score;
            }
        }
        // The best move first next time; the others keep their order.
        std::rotate(moves.begin(), moves.begin() + static_cast<std::ptrdiff_t>(bestIndex),
                    moves.begin() + static_cast<std::ptrdiff_t>(bestIndex) + 1);
        if (!complete) break;
        result.depth = depth;
        if (moves.size() == 1 || isMateScore(result.score)) break;
        // Another depth takes several times as long as all of them so far; don't start one that can't finish.
        const auto elapsed = std::chrono::steady_clock::now() - start_;
        if (limits.moveTimeMs > 0 && elapsed * 2 > std::chrono::milliseconds(limits.moveTimeMs)) break;
    }
    result.nodes = nodes_;
    result.timeMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_).count();
    return result;
}

std::vector<Searcher::ScoredMove> Searcher::scoreMoves(const Game& game, int depth, const SearchLimits& limits) {
    begin(game, limits);
    std::vector<ScoredMove> moves;
    for (const Move m : game.legalMoves()) {
        const Position next = game.position().after(m);
        hashes_.push_back(next.hash());
        const int score = -negamax(next, depth - 1, -INFINITE_SCORE, INFINITE_SCORE, 1, true);
        hashes_.pop_back();
        if (stop_) return {};
        moves.push_back({m, score});
    }
    return moves;
}

SearchResult chooseMove(Searcher& searcher, const Game& game, int level, std::mt19937_64& random,
                        std::optional<int> clockMs, int incrementMs, const std::atomic<bool>* stop) {
    struct Level {
        int depth;
        double misjudges; // how far off its judgment of each move typically is, in hundredths of a pawn; 0 for never
        int timeMs;
    };
    constexpr Level LEVELS[] = {{1, 220, 400}, {1, 90, 500}, {2, 60, 700}, {3, 20, 1000}, {4, 0, 1500}, {64, 0, 2500}};
    const Level& how = LEVELS[std::clamp(level, 1, 6) - 1];
    SearchLimits limits;
    limits.stop = stop;
    limits.maxDepth = how.depth;
    limits.moveTimeMs = how.timeMs;
    if (clockMs) limits.moveTimeMs = std::clamp(*clockMs / 30 + incrementMs * 2 / 3, 20, how.timeMs);

    if (how.misjudges > 0) {
        const auto began = std::chrono::steady_clock::now();
        std::vector<Searcher::ScoredMove> moves = searcher.scoreMoves(game, how.depth, limits);
        if (!moves.empty()) {
            std::normal_distribution<double> error(0, how.misjudges);
            SearchResult result;
            double best = -1e9;
            for (const auto& m : moves) {
                const double seen = m.score + error(random);
                if (seen <= best) continue;
                best = seen;
                result.bestMove = m.move;
                result.score = m.score;
            }
            result.depth = how.depth;
            result.timeMs =
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count();
            return result;
        }
        // Out of time: whatever a plain search finds in what little is left.
        limits.moveTimeMs = 20;
    }
    return searcher.search(game, limits);
}

} // namespace tamerlane
