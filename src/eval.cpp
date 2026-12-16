#include "eval.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <vector>

#include "attacks.h"
#include "movegen.h"

namespace {

// A middlegame/endgame pair, added up separately and blended at the end.
struct Score {
    int mg = 0;
    int eg = 0;
    Score& operator+=(Score o) {
        mg += o.mg;
        eg += o.eg;
        return *this;
    }
    Score& operator-=(Score o) {
        mg -= o.mg;
        eg -= o.eg;
        return *this;
    }
    friend Score operator*(Score s, int n) { return {s.mg * n, s.eg * n}; }
};

Score scaled(Score s, int percent) { return {s.mg * percent / 100, s.eg * percent / 100}; }

// ---------- Piece-square tables ----------
// Written the way a board is printed, from white's side: the first row is rank 8, the last is rank 1.
// For white, index = (7 - rank) * 8 + file. Black uses the same table flipped vertically.

// clang-format off
constexpr int PAWN_MG[64] = {
      0,   0,   0,   0,   0,   0,   0,   0,
     30,  30,  30,  32,  32,  30,  30,  30,
     10,  12,  18,  24,  24,  18,  12,  10,
      4,   6,  10,  20,  20,  10,   6,   4,
      0,   0,   6,  16,  16,   4,   0,   0,
      2,  -2,  -4,   4,   4,  -6,  -2,   2,
      4,   8,   8, -16, -16,   8,   8,   4,
      0,   0,   0,   0,   0,   0,   0,   0,
};
constexpr int PAWN_EG[64] = {
      0,   0,   0,   0,   0,   0,   0,   0,
     60,  60,  60,  60,  60,  60,  60,  60,
     35,  35,  35,  35,  35,  35,  35,  35,
     18,  18,  18,  18,  18,  18,  18,  18,
      8,   8,   8,   8,   8,   8,   8,   8,
      2,   2,   2,   2,   2,   2,   2,   2,
      0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,
};
constexpr int KNIGHT_MG[64] = {
    -50, -35, -25, -20, -20, -25, -35, -50,
    -35, -15,   0,   5,   5,   0, -15, -35,
    -25,   5,  12,  16,  16,  12,   5, -25,
    -20,   5,  16,  22,  22,  16,   5, -20,
    -20,   0,  14,  20,  20,  14,   0, -20,
    -25,   2,  10,  12,  12,  10,   2, -25,
    -35, -15,   0,   4,   4,   0, -15, -35,
    -50, -30, -25, -20, -20, -25, -30, -50,
};
constexpr int KNIGHT_EG[64] = {
    -40, -28, -20, -15, -15, -20, -28, -40,
    -28, -10,   0,   4,   4,   0, -10, -28,
    -20,   0,   8,  12,  12,   8,   0, -20,
    -15,   4,  12,  16,  16,  12,   4, -15,
    -15,   4,  12,  16,  16,  12,   4, -15,
    -20,   0,   8,  12,  12,   8,   0, -20,
    -28, -10,   0,   4,   4,   0, -10, -28,
    -40, -28, -20, -15, -15, -20, -28, -40,
};
constexpr int BISHOP_MG[64] = {
    -20, -10, -10, -10, -10, -10, -10, -20,
    -10,   0,   0,   0,   0,   0,   0, -10,
    -10,   0,   6,  10,  10,   6,   0, -10,
    -10,   6,   6,  12,  12,   6,   6, -10,
    -10,   0,  12,  12,  12,  12,   0, -10,
    -10,  10,  10,  10,  10,  10,  10, -10,
    -10,   8,   0,   2,   2,   0,   8, -10,
    -20, -10, -12, -10, -10, -12, -10, -20,
};
constexpr int BISHOP_EG[64] = {
    -15, -10,  -8,  -6,  -6,  -8, -10, -15,
    -10,  -4,   0,   2,   2,   0,  -4, -10,
     -8,   0,   4,   6,   6,   4,   0,  -8,
     -6,   2,   6,  10,  10,   6,   2,  -6,
     -6,   2,   6,  10,  10,   6,   2,  -6,
     -8,   0,   4,   6,   6,   4,   0,  -8,
    -10,  -4,   0,   2,   2,   0,  -4, -10,
    -15, -10,  -8,  -6,  -6,  -8, -10, -15,
};
constexpr int ROOK_MG[64] = {
      0,   0,   0,   4,   4,   0,   0,   0,
     12,  16,  16,  16,  16,  16,  16,  12,
     -4,   0,   0,   0,   0,   0,   0,  -4,
     -4,   0,   0,   0,   0,   0,   0,  -4,
     -4,   0,   0,   0,   0,   0,   0,  -4,
     -4,   0,   0,   0,   0,   0,   0,  -4,
     -6,   0,   0,   0,   0,   0,   0,  -6,
     -2,   0,   2,   8,   8,   4,   0,  -2,
};
constexpr int ROOK_EG[64] = {
      6,   6,   6,   6,   6,   6,   6,   6,
     10,  10,  10,  10,  10,  10,  10,  10,
      2,   2,   2,   2,   2,   2,   2,   2,
      0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,
     -2,  -2,  -2,  -2,  -2,  -2,  -2,  -2,
     -4,  -4,  -4,  -4,  -4,  -4,  -4,  -4,
     -4,  -2,   0,   0,   0,   0,  -2,  -4,
};
constexpr int QUEEN_MG[64] = {
    -20, -10, -10,  -5,  -5, -10, -10, -20,
    -10,   0,   0,   0,   0,   0,   0, -10,
    -10,   0,   4,   4,   4,   4,   0, -10,
     -5,   0,   4,   6,   6,   4,   0,  -5,
     -5,   0,   4,   6,   6,   4,   0,  -5,
    -10,   2,   4,   4,   4,   4,   0, -10,
    -10,   0,   2,   0,   0,   0,   0, -10,
    -20, -10, -10,  -2,  -5, -10, -10, -20,
};
constexpr int QUEEN_EG[64] = {
    -20, -12,  -8,  -6,  -6,  -8, -12, -20,
    -12,  -4,   0,   2,   2,   0,  -4, -12,
     -8,   0,   6,   8,   8,   6,   0,  -8,
     -6,   2,   8,  12,  12,   8,   2,  -6,
     -6,   2,   8,  12,  12,   8,   2,  -6,
     -8,   0,   6,   8,   8,   6,   0,  -8,
    -12,  -4,   0,   2,   2,   0,  -4, -12,
    -20, -12,  -8,  -6,  -6,  -8, -12, -20,
};
constexpr int KING_MG[64] = {
    -40, -45, -45, -50, -50, -45, -45, -40,
    -35, -40, -40, -45, -45, -40, -40, -35,
    -30, -35, -35, -40, -40, -35, -35, -30,
    -25, -30, -30, -35, -35, -30, -30, -25,
    -15, -20, -20, -25, -25, -20, -20, -15,
     -5, -10, -12, -15, -15, -12, -10,  -5,
     12,  12,  -4,  -8,  -8,  -4,  14,  14,
     18,  28,  10,  -4,   0,   6,  30,  20,
};
constexpr int KING_EG[64] = {
    -45, -30, -22, -18, -18, -22, -30, -45,
    -25, -10,  -2,   2,   2,  -2, -10, -25,
    -20,   0,  12,  18,  18,  12,   0, -20,
    -18,   4,  18,  26,  26,  18,   4, -18,
    -18,   2,  16,  24,  24,  16,   2, -18,
    -20,  -4,   8,  14,  14,   8,  -4, -20,
    -28, -12,  -4,   0,   0,  -4, -12, -28,
    -45, -32, -25, -20, -20, -25, -32, -45,
};
// clang-format on

constexpr const int* PST_MG[6] = {PAWN_MG, KNIGHT_MG, BISHOP_MG, ROOK_MG, QUEEN_MG, KING_MG};
constexpr const int* PST_EG[6] = {PAWN_EG, KNIGHT_EG, BISHOP_EG, ROOK_EG, QUEEN_EG, KING_EG};

constexpr int pstIndex(Color color, Square sq) {
    return color == Color::White ? (7 - rankOf(sq)) * 8 + fileOf(sq) : rankOf(sq) * 8 + fileOf(sq);
}

// ---------- Other weights ----------

// Mobility: bonus per reachable square beyond a typical count, for knight, bishop, rook, queen.
constexpr Score MOBILITY_PER_SQUARE[4] = {{4, 4}, {5, 5}, {2, 4}, {1, 2}};
constexpr int MOBILITY_TYPICAL[4] = {4, 6, 7, 13};

// Pawn structure.
constexpr Score DOUBLED_PAWN = {-10, -20};
constexpr Score ISOLATED_PAWN = {-12, -14};
// A pawn that has fallen behind its neighbors and can't safely advance to rejoin them.
constexpr Score BACKWARD_PAWN = {-8, -18};
// Pawns that defend each other or stand side by side, by relative rank. Doubled for a phalanx, halved when an enemy
// pawn blocks the file ahead.
constexpr int CONNECTED_PAWN[8] = {0, 4, 5, 8, 18, 32, 55, 0};

// Passed pawns, by relative rank.
constexpr Score PASSED_PAWN[8] = {{0, 0}, {5, 10}, {8, 15}, {15, 30}, {30, 55}, {50, 90}, {80, 140}, {0, 0}};
// Extra endgame bonus per rank past the fourth when nothing of theirs stops the pawn: the whole path is free, or at
// least the next square is.
constexpr int PASSED_FREE_PATH = 22;
constexpr int PASSED_SAFE_STEP = 10;
// A pawn the enemy king can't catch, in a pawn ending. Close to the value of the queen it becomes.
constexpr int UNSTOPPABLE_PASSER = 600;

// Pieces.
constexpr Score BISHOP_PAIR = {30, 50};
constexpr Score ROOK_OPEN_FILE = {25, 10};
constexpr Score ROOK_SEMI_OPEN_FILE = {12, 6};
// A knight or bishop on the 4th-6th rank that no enemy pawn can ever chase away, more if a pawn defends it.
constexpr Score KNIGHT_OUTPOST[2] = {{14, 6}, {30, 16}};
constexpr Score BISHOP_OUTPOST[2] = {{6, 2}, {14, 6}};
// A minor piece directly behind one of our pawns is shielded from frontal attack and doesn't block it.
constexpr Score MINOR_BEHIND_PAWN = {8, 0};
// Per own pawn on the bishop's color: they restrict it.
constexpr Score BISHOP_PAWNS = {-2, -5};
// A rook boxed in by its own uncastled king, like Kf1 with Rh1.
constexpr Score TRAPPED_ROOK = {-45, -8};

// Threats: what our pieces attack among theirs.
constexpr Score THREAT_BY_PAWN = {48, 30};                     // their knight, bishop, rook or queen
constexpr Score THREAT_BY_MINOR[6] = {{0, 12}, {0, 0}, {0, 0}, {40, 45}, {40, 45}, {0, 0}}; // by victim type
constexpr Score THREAT_BY_ROOK[6] = {{0, 10}, {10, 15}, {10, 15}, {0, 0}, {40, 40}, {0, 0}};
constexpr Score HANGING = {30, 18}; // an undefended piece we attack (not a pawn)
constexpr Score THREAT_BY_KING = {10, 30}; // our king attacks an undefended piece or pawn

constexpr int TEMPO = 12;

// King safety. Attacks on the enemy king add up to "danger"; the penalty grows with its square.
constexpr int KING_ATTACK_WEIGHT[6] = {0, 65, 42, 36, 8, 0}; // per attacking piece, by type
constexpr int KING_ADJACENT_HIT = 55;   // per attack on a square next to the king
constexpr int KING_WEAK_SQUARE = 150;   // per king-zone square we attack that only the king or queen defends
constexpr int SAFE_CHECK[6] = {0, 630, 510, 860, 620, 0}; // a piece of this type can check from a safe square
constexpr int NO_QUEEN_DANGER = 700;    // attacking without a queen is much less dangerous
constexpr int KING_DANGER_CAP = 2000;
// Pawn shelter in front of our king, by the relative rank of our nearest pawn on each of the three files (0: none),
// and storming enemy pawns by how far they've come (relative rank from our side).
constexpr int SHELTER[8] = {-34, 0, 0, -10, -22, -28, -30, -30};
constexpr int OPEN_FILE_NEAR_KING = 12;
constexpr int STORM[8] = {0, 0, -30, -22, -10, -4, 0, 0};
constexpr int BLOCKED_STORM[8] = {0, 0, -12, -6, 0, 0, 0, 0};

constexpr Bitboard adjacentFiles(int file) {
    return (file > 0 ? fileMask(file - 1) : 0) | (file < 7 ? fileMask(file + 1) : 0);
}

constexpr Bitboard LIGHT_SQUARES = 0x55AA55AA55AA55AAULL;
constexpr Bitboard DARK_SQUARES = ~LIGHT_SQUARES;

int relativeRank(Color color, Square sq) { return color == Color::White ? rankOf(sq) : 7 - rankOf(sq); }

// Squares in front of a pawn on its own and the two neighboring files, up to the last rank. Precomputed: the
// evaluation asks for it for every pawn of every position.
constexpr std::array<std::array<Bitboard, NUM_SQUARES>, NUM_COLORS> makePassedSpans() {
    std::array<std::array<Bitboard, NUM_SQUARES>, NUM_COLORS> spans{};
    for (int sq = 0; sq < NUM_SQUARES; ++sq) {
        const int file = sq % 8;
        const int rank = sq / 8;
        const Bitboard files = fileMask(file) | adjacentFiles(file);
        Bitboard whiteAhead = 0;
        Bitboard blackAhead = 0;
        for (int r = rank + 1; r < 8; ++r) whiteAhead |= rankMask(r);
        for (int r = rank - 1; r >= 0; --r) blackAhead |= rankMask(r);
        spans[0][sq] = files & whiteAhead;
        spans[1][sq] = files & blackAhead;
    }
    return spans;
}
constexpr auto PASSED_SPANS = makePassedSpans();

Bitboard passedSpan(Color color, Square sq) { return PASSED_SPANS[static_cast<int>(color)][sq]; }
// The squares ahead of a pawn on its own file.
Bitboard frontSpan(Color color, Square sq) { return passedSpan(color, sq) & fileMask(fileOf(sq)); }

Bitboard pawnAttacksAll(Color color, Bitboard pawns) {
    if (color == Color::White) return ((pawns & ~FILE_A) << 7) | ((pawns & ~FILE_H) << 9);
    return ((pawns & ~FILE_A) >> 9) | ((pawns & ~FILE_H) >> 7);
}
// Squares attacked by two of the pawns at once.
Bitboard pawnDoubleAttacks(Color color, Bitboard pawns) {
    if (color == Color::White) return ((pawns & ~FILE_A) << 7) & ((pawns & ~FILE_H) << 9);
    return ((pawns & ~FILE_A) >> 9) & ((pawns & ~FILE_H) >> 7);
}

Bitboard shiftForward(Color color, Bitboard b) { return color == Color::White ? b << 8 : b >> 8; }

// Every square ahead of the given ones, toward the color's promotion rank, not including them.
Bitboard fillForward(Color color, Bitboard b) {
    b = shiftForward(color, b);
    if (color == Color::White) {
        b |= b << 8;
        b |= b << 16;
        b |= b << 32;
    } else {
        b |= b >> 8;
        b |= b >> 16;
        b |= b >> 32;
    }
    return b;
}

int chebyshev(Square a, Square b) {
    return std::max(std::abs(fileOf(a) - fileOf(b)), std::abs(rankOf(a) - rankOf(b)));
}

int centerDistance(Square sq) {
    // 0 for the four center squares, up to 6 for the corners.
    const int f = fileOf(sq) < 4 ? 3 - fileOf(sq) : fileOf(sq) - 4;
    const int r = rankOf(sq) < 4 ? 3 - rankOf(sq) : rankOf(sq) - 4;
    return f + r;
}

// ---------- Pawn structure ----------
// Doubled, isolated, backward and connected pawns, and which pawns are passed. These depend on nothing but where
// the pawns are, which changes far less often than the rest of the position, so results are cached by pawn layout.

struct PawnEntry {
    Bitboard white = 0;
    Bitboard black = 0;
    bool filled = false;
    Score structure[NUM_COLORS];
    Bitboard passed[NUM_COLORS] = {};
};

Score evaluatePawns(Color us, Bitboard ourPawns, Bitboard theirPawns, Bitboard& passed) {
    const Color them = opposite(us);
    const Bitboard theirPawnAttacks = pawnAttacksAll(them, theirPawns);
    Score score;
    // Pawn structure, with whole-board bit operations instead of a loop over files. Folding the ranks together gives
    // one bit per file that has a pawn. Every pawn beyond the first on its file is doubled, so they number pawns minus
    // occupied files; a pawn is isolated when neither neighboring file has one.
    Bitboard fold = ourPawns | (ourPawns >> 32);
    fold |= fold >> 16;
    fold |= fold >> 8;
    const Bitboard pawnFiles = fold & 0xFF;
    score += DOUBLED_PAWN * (popCount(ourPawns) - popCount(pawnFiles));
    const Bitboard isolatedFiles = pawnFiles & ~((pawnFiles << 1) | (pawnFiles >> 1));
    const Bitboard isolated = ourPawns & (isolatedFiles * FILE_A);
    score += ISOLATED_PAWN * popCount(isolated);

    for (Bitboard b = ourPawns; b;) {
        const Square sq = popLsb(b);
        const Bitboard bit = squareBit(sq);
        const int rr = relativeRank(us, sq);
        const Bitboard neighbors = adjacentFiles(fileOf(sq));
        const Bitboard phalanx = ourPawns & neighbors & rankMask(rankOf(sq));
        const bool supported = pawnAttacks(them, sq) & ourPawns;
        const bool opposed = frontSpan(us, sq) & theirPawns;
        // Passed: no enemy pawn ahead on this or a neighboring file. Of two on one file, only the front one counts.
        if (!(passedSpan(us, sq) & theirPawns) && !(frontSpan(us, sq) & ourPawns)) passed |= bit;
        if (phalanx || supported) {
            const int v = CONNECTED_PAWN[rr] * (phalanx ? 2 : 1) / (opposed ? 2 : 1);
            score += Score{v, v * std::max(0, rr - 2) / 4};
        } else if (!(bit & isolated)) {
            // Backward: no pawn beside or behind it on the neighboring files can ever defend it, and stepping
            // forward walks into an enemy pawn's capture.
            const Bitboard behindOrLevel = neighbors & (passedSpan(them, sq) | rankMask(rankOf(sq)));
            if (!(ourPawns & behindOrLevel) && (shiftForward(us, bit) & (theirPawnAttacks | theirPawns))) {
                score += BACKWARD_PAWN;
            }
        }
    }
    return score;
}

// One cache per thread, since game review evaluates on several threads at once. 16384 entries of 56 bytes.
const PawnEntry& probePawns(const Board& board) {
    constexpr int BITS = 14;
    thread_local std::vector<PawnEntry> cache(std::size_t{1} << BITS);
    const Bitboard white = board.pieces(Color::White, PieceType::Pawn);
    const Bitboard black = board.pieces(Color::Black, PieceType::Pawn);
    const std::uint64_t key = (white * 0x9E3779B97F4A7C15ULL) ^ (black * 0xC2B2AE3D27D4EB4FULL);
    PawnEntry& e = cache[(key ^ (key >> 29)) >> (64 - BITS)];
    if (!e.filled || e.white != white || e.black != black) {
        e.white = white;
        e.black = black;
        e.filled = true;
        e.passed[0] = e.passed[1] = 0;
        e.structure[0] = evaluatePawns(Color::White, white, black, e.passed[0]);
        e.structure[1] = evaluatePawns(Color::Black, black, white, e.passed[1]);
    }
    return e;
}

struct Terms {
    Score material;
    Score pieceSquare;
    Score mobility; // also threats: both measure how active the pieces are
    Score kingSafety;
    Score pawnStructure;
    Score passedPawns;
};

// What one side's pieces attack, filled in by evaluatePieces and read by the terms that compare both sides.
struct Attacks {
    Bitboard byType[6] = {};
    Bitboard all = 0;
    Bitboard twice = 0; // attacked by at least two of our pieces
    // Against the enemy king.
    int kingAttackers = 0;
    int kingAttackWeight = 0;
    int kingAdjacentHits = 0;

    void add(int type, Bitboard attacks) {
        byType[type] |= attacks;
        twice |= all & attacks;
        all |= attacks;
    }
};

// The parts that only need this side's own attacks: material, piece-square tables, mobility, piece placement and
// pawn structure. Fills in `a` for the second pass.
void evaluatePieces(const Board& board, Color us, Terms& t, Attacks& a) {
    const Color them = opposite(us);
    const Bitboard occupied = board.occupancy();
    const Bitboard own = board.occupancy(us);
    const Bitboard ourPawns = board.pieces(us, PieceType::Pawn);
    const Bitboard theirPawns = board.pieces(them, PieceType::Pawn);
    const Bitboard ourPawnAttacks = pawnAttacksAll(us, ourPawns);
    const Bitboard theirPawnAttacks = pawnAttacksAll(them, theirPawns);
    const Square ourKing = kingSquare(board, us);
    const Square theirKing = kingSquare(board, them);
    const Bitboard theirKingAdjacent = kingAttacks(theirKing);
    // Their king's surroundings, reaching one rank further out toward us.
    const Bitboard theirKingZone = (theirKingAdjacent | squareBit(theirKing)) |
                                   shiftForward(them, theirKingAdjacent | squareBit(theirKing));
    // Squares their pawns attack now or could after advancing: where our pieces can never be chased off by a pawn.
    const Bitboard theirPawnSpan = pawnAttacksAll(them, theirPawns | fillForward(them, theirPawns));
    const Bitboard outpostRanks = us == Color::White ? (rankMask(3) | rankMask(4) | rankMask(5))
                                                     : (rankMask(2) | rankMask(3) | rankMask(4));

    a.byType[0] = ourPawnAttacks;
    a.byType[5] = kingAttacks(ourKing);
    a.all = ourPawnAttacks | a.byType[5];
    a.twice = pawnDoubleAttacks(us, ourPawns) | (ourPawnAttacks & a.byType[5]);

    for (int t6 = 0; t6 < 6; ++t6) {
        const auto type = static_cast<PieceType>(t6);
        const Bitboard pieces = board.pieces(us, type);
        t.material += Score{eval::PIECE_VALUE_MG[t6], eval::PIECE_VALUE_EG[t6]} * popCount(pieces);
        for (Bitboard b = pieces; b;) {
            const Square sq = popLsb(b);
            t.pieceSquare += Score{PST_MG[t6][pstIndex(us, sq)], PST_EG[t6][pstIndex(us, sq)]};

            if (type == PieceType::Pawn || type == PieceType::King) continue;
            const Bitboard attacks = pieceAttacks(type, sq, occupied);
            a.add(t6, attacks);
            const int reachable = popCount(attacks & ~own & ~theirPawnAttacks);
            t.mobility += MOBILITY_PER_SQUARE[t6 - 1] * (reachable - MOBILITY_TYPICAL[t6 - 1]);
            if (attacks & theirKingZone) {
                ++a.kingAttackers;
                a.kingAttackWeight += KING_ATTACK_WEIGHT[t6];
                a.kingAdjacentHits += popCount(attacks & theirKingAdjacent);
            }

            if (type == PieceType::Knight || type == PieceType::Bishop) {
                const Bitboard bit = squareBit(sq);
                if (bit & outpostRanks & ~theirPawnSpan) {
                    const int supported = (bit & ourPawnAttacks) ? 1 : 0;
                    t.pieceSquare += type == PieceType::Knight ? KNIGHT_OUTPOST[supported] : BISHOP_OUTPOST[supported];
                }
                if (shiftForward(us, bit) & ourPawns) t.pieceSquare += MINOR_BEHIND_PAWN;
                if (type == PieceType::Bishop) {
                    const Bitboard sameColor = (bit & LIGHT_SQUARES) ? LIGHT_SQUARES : DARK_SQUARES;
                    t.pieceSquare += BISHOP_PAWNS * popCount(ourPawns & sameColor);
                }
            } else if (type == PieceType::Rook) {
                const Bitboard file = fileMask(fileOf(sq));
                if (!(file & ourPawns)) {
                    t.pieceSquare += (file & theirPawns) ? ROOK_SEMI_OPEN_FILE : ROOK_OPEN_FILE;
                } else if (reachable <= 3 && relativeRank(us, sq) == 0 && relativeRank(us, ourKing) == 0) {
                    // Hemmed in on the back rank by a king that walked toward it instead of castling.
                    const int kf = fileOf(ourKing);
                    if ((kf < 4) == (fileOf(sq) < kf)) t.pieceSquare += TRAPPED_ROOK;
                }
            }
        }
    }

    if (popCount(board.pieces(us, PieceType::Bishop)) >= 2) t.material += BISHOP_PAIR;

}

// The terms that compare both sides' attacks: threats, king danger and how far passed pawns can run.
void evaluateInteractions(const Board& board, Color us, Terms& t, const Attacks& ours, const Attacks& theirs,
                          Bitboard passed) {
    const Color them = opposite(us);
    const Bitboard occupied = board.occupancy();
    const Bitboard ourPawns = board.pieces(us, PieceType::Pawn);
    const Bitboard theirPawns = board.pieces(them, PieceType::Pawn);
    const Bitboard theirPieces = board.occupancy(them);
    const Square ourKing = kingSquare(board, us);
    const Square theirKing = kingSquare(board, them);

    // ---- Threats ----
    const Bitboard theirNonPawns = theirPieces & ~theirPawns & ~board.pieces(them, PieceType::King);
    t.mobility += THREAT_BY_PAWN * popCount(ours.byType[0] & theirNonPawns);
    // Pieces they defend with a pawn, or twice when we attack once, are not really weak.
    const Bitboard stronglyDefended = theirs.byType[0] | (theirs.twice & ~ours.twice);
    const Bitboard weak = theirPieces & ~stronglyDefended & ours.all;
    const Bitboard minorTargets = (theirNonPawns | weak) & (ours.byType[1] | ours.byType[2]);
    for (Bitboard b = minorTargets; b;) {
        t.mobility += THREAT_BY_MINOR[static_cast<int>(board.pieceAtUnchecked(popLsb(b))->type)];
    }
    for (Bitboard b = weak & ours.byType[3]; b;) {
        t.mobility += THREAT_BY_ROOK[static_cast<int>(board.pieceAtUnchecked(popLsb(b))->type)];
    }
    t.mobility += HANGING * popCount(theirNonPawns & ours.all & ~theirs.all);
    if (weak & ours.byType[5] & ~theirs.all) t.mobility += THREAT_BY_KING;

    // ---- Our attack on their king ----
    if (ours.kingAttackers >= 2 || (ours.kingAttackers == 1 && board.pieces(us, PieceType::Queen))) {
        const Bitboard zone = kingAttacks(theirKing);
        // Zone squares we attack that they defend only with the king or queen, or not at all.
        const Bitboard weakZone = zone & ours.all & ~theirs.twice &
                                  (~theirs.all | theirs.byType[5] | theirs.byType[4]);
        // Checks from squares they don't guard (or only guard weakly while we have a second attacker there).
        const Bitboard safe = ~board.occupancy(us) & (~theirs.all | (weakZone & ours.twice));
        const Bitboard rookChecks = rookAttacks(theirKing, occupied);
        const Bitboard bishopChecks = bishopAttacks(theirKing, occupied);
        int danger = ours.kingAttackers * ours.kingAttackWeight + KING_ADJACENT_HIT * ours.kingAdjacentHits +
                     KING_WEAK_SQUARE * popCount(weakZone);
        if ((rookChecks | bishopChecks) & ours.byType[4] & safe) danger += SAFE_CHECK[4];
        if (rookChecks & ours.byType[3] & safe) danger += SAFE_CHECK[3];
        if (bishopChecks & ours.byType[2] & safe) danger += SAFE_CHECK[2];
        if (knightAttacks(theirKing) & ours.byType[1] & safe) danger += SAFE_CHECK[1];
        if (!board.pieces(us, PieceType::Queen)) danger -= NO_QUEEN_DANGER;
        if (danger > 100) {
            danger = std::min(danger, KING_DANGER_CAP);
            t.kingSafety += Score{danger * danger / 11000, danger / 32};
        }
    }

    // ---- Our own king's pawn shelter, and enemy pawns storming it ----
    {
        const int kf = std::clamp(fileOf(ourKing), 1, 6);
        const Bitboard aheadRanks = fillForward(us, rankMask(rankOf(ourKing))) | rankMask(rankOf(ourKing));
        int shelter = 0;
        for (int f = kf - 1; f <= kf + 1; ++f) {
            const Bitboard file = fileMask(f);
            const Bitboard mine = ourPawns & file & aheadRanks;
            const Bitboard theirsOnFile = theirPawns & file;
            // Our pawn closest to our back rank, and their most advanced pawn, both as relative ranks from our side.
            const int ourRank = mine ? relativeRank(us, us == Color::White ? lsb(mine) : msb(mine)) : 0;
            shelter += SHELTER[ourRank];
            if (!(ourPawns & file) && !theirsOnFile) shelter -= OPEN_FILE_NEAR_KING;
            if (theirsOnFile) {
                const Square front = us == Color::White ? lsb(theirsOnFile) : msb(theirsOnFile);
                const int stormRank = relativeRank(us, front);
                const bool blocked = ourRank && ourRank + 1 == stormRank;
                shelter += blocked ? BLOCKED_STORM[stormRank] : STORM[stormRank];
            }
        }
        t.kingSafety.mg += shelter;
    }

    // ---- Passed pawns ----
    const bool theyHavePieces = theirPieces & ~theirPawns & ~board.pieces(them, PieceType::King);
    int unstoppable = 0;
    for (Bitboard b = passed; b;) {
        const Square sq = popLsb(b);
        const int rr = relativeRank(us, sq);
        t.passedPawns += PASSED_PAWN[rr];
        // In the endgame, kings matter for passed pawns: ours should be close, theirs far from where it promotes.
        const Square promotion = makeSquare(fileOf(sq), us == Color::White ? 7 : 0);
        t.passedPawns.eg += (chebyshev(theirKing, promotion) - chebyshev(ourKing, promotion)) * rr;

        const Bitboard path = frontSpan(us, sq);
        const Bitboard stop = shiftForward(us, squareBit(sq));
        if (rr >= 3) {
            const int w = rr - 2;
            const Bitboard unsafe = path & (theirs.all | theirPieces);
            if (!unsafe) {
                t.passedPawns.eg += PASSED_FREE_PATH * w;
            } else if (!(unsafe & stop)) {
                t.passedPawns.eg += PASSED_SAFE_STEP * w;
            } else if (stop & theirPieces) {
                t.passedPawns -= Score{PASSED_PAWN[rr].mg / 3, PASSED_PAWN[rr].eg / 3}; // blockaded
            }
        }
        // Rule of the square, giving their king the move to be safe about whose turn it is.
        if (!theyHavePieces && !(path & occupied)) {
            const int movesToPromote = rr == 1 ? 5 : 7 - rr;
            if (chebyshev(theirKing, promotion) > movesToPromote + 1) unstoppable = std::max(unstoppable, rr);
        }
    }
    if (unstoppable) t.passedPawns.eg += UNSTOPPABLE_PASSER + 10 * unstoppable;
}

int nonPawnMaterial(const Board& board, Color c) {
    int total = 0;
    for (int t = 1; t < 5; ++t) {
        total += popCount(board.pieces(c, static_cast<PieceType>(t))) * eval::PIECE_VALUE_MG[t];
    }
    return total;
}

} // namespace

int gamePhase(const Board& board) {
    int phase = 0;
    for (int t = 1; t < 5; ++t) {
        const auto type = static_cast<PieceType>(t);
        phase += eval::PHASE_WEIGHT[t] *
                 (popCount(board.pieces(Color::White, type)) + popCount(board.pieces(Color::Black, type)));
    }
    return std::min(phase, eval::MAX_PHASE);
}

int evaluate(const Board& board, const EvalWeights& w) {
    Terms white;
    Terms black;
    Attacks whiteAttacks;
    Attacks blackAttacks;
    evaluatePieces(board, Color::White, white, whiteAttacks);
    evaluatePieces(board, Color::Black, black, blackAttacks);
    const PawnEntry& pawnInfo = probePawns(board);
    white.pawnStructure += pawnInfo.structure[0];
    black.pawnStructure += pawnInfo.structure[1];
    evaluateInteractions(board, Color::White, white, whiteAttacks, blackAttacks, pawnInfo.passed[0]);
    evaluateInteractions(board, Color::Black, black, blackAttacks, whiteAttacks, pawnInfo.passed[1]);

    // Each side's terms are scaled before they're subtracted, so a weight affects both colors identically.
    Score total;
    const auto weigh = [&](Score Terms::*term, int percent) {
        total += scaled(white.*term, percent);
        total -= scaled(black.*term, percent);
    };
    weigh(&Terms::material, w.material);
    weigh(&Terms::pieceSquare, w.pieceSquare);
    weigh(&Terms::mobility, w.mobility);
    weigh(&Terms::kingSafety, w.kingSafety);
    weigh(&Terms::pawnStructure, w.pawnStructure);
    weigh(&Terms::passedPawns, w.passedPawns);

    const int nonPawn[NUM_COLORS] = {nonPawnMaterial(board, Color::White), nonPawnMaterial(board, Color::Black)};
    const int pawns[NUM_COLORS] = {popCount(board.pieces(Color::White, PieceType::Pawn)),
                                   popCount(board.pieces(Color::Black, PieceType::Pawn))};

    // Opposite-colored bishops and nothing else but pawns: the defender's bishop holds the squares the attacker's
    // can't, and an extra pawn or even two often isn't enough to win.
    const Bitboard whiteBishops = board.pieces(Color::White, PieceType::Bishop);
    const Bitboard blackBishops = board.pieces(Color::Black, PieceType::Bishop);
    if (nonPawn[0] == eval::PIECE_VALUE_MG[2] && nonPawn[1] == eval::PIECE_VALUE_MG[2] && whiteBishops &&
        blackBishops && !(whiteBishops & LIGHT_SQUARES) != !(blackBishops & LIGHT_SQUARES)) {
        total.eg /= 2;
    }

    const int phase = gamePhase(board);
    int score = (total.mg * phase + total.eg * (eval::MAX_PHASE - phase)) / eval::MAX_PHASE;

    // Endgame knowledge. "Strong" is decided by material, not by the score, so both colors are treated alike.
    const int whiteTotal = nonPawn[0] + 100 * pawns[0];
    const int blackTotal = nonPawn[1] + 100 * pawns[1];
    if (whiteTotal != blackTotal) {
        const int s = whiteTotal > blackTotal ? 0 : 1;
        const Color strong = static_cast<Color>(s);
        const bool strongIsWhite = strong == Color::White;
        const int strongMaterial = nonPawn[s];
        const int weakMaterial = nonPawn[1 - s];
        const int strongPawns = pawns[s];
        const int weakPawns = pawns[1 - s];
        const Bitboard strongKnights = board.pieces(strong, PieceType::Knight);
        const bool onlyKnights = strongMaterial == popCount(strongKnights) * eval::PIECE_VALUE_MG[1];

        if (strongPawns == 0) {
            // Without pawns, being up less than about a rook rarely wins (K+R v K+B, K+R+B v K+R, ...),
            // and two knights can't force mate at all.
            if (strongMaterial - weakMaterial < 400) {
                score /= 4;
            } else if (onlyKnights && popCount(strongKnights) <= 2) {
                score /= 16;
            }
        }

        // "Mop-up": against a bare king, drive it to the edge and bring our king closer, so the bots actually
        // finish won endgames instead of shuffling until the 50-move rule.
        if (weakMaterial == 0 && weakPawns == 0 && strongMaterial >= eval::PIECE_VALUE_MG[3] && !onlyKnights) {
            const Square strongKing = kingSquare(board, strong);
            const Square weakKing = kingSquare(board, opposite(strong));
            // Without pawns this is the whole plan, so it has to outweigh the positional terms (mobility, piece
            // squares, threats), which pull the pieces to the center instead; at the lower weights a depth-3 bot
            // could still wander into the 50-move rule. With pawns, promoting is the plan and this only helps.
            const bool pawnless = strongPawns == 0;
            const int bonus = (pawnless ? 20 : 10) * centerDistance(weakKing) +
                              (pawnless ? 16 : 4) * (7 - chebyshev(strongKing, weakKing));
            score += strongIsWhite ? bonus : -bonus;
        }
    }

    score += board.sideToMove() == Color::White ? TEMPO : -TEMPO;
    return board.sideToMove() == Color::White ? score : -score;
}

Board mirrored(const Board& board) {
    Board out = Board::empty();
    for (Square sq = A1; sq <= H8; ++sq) {
        if (const std::optional<Piece> p = board.pieceAt(sq)) {
            out.placePiece({p->type, opposite(p->color)}, makeSquare(fileOf(sq), 7 - rankOf(sq)));
        }
    }
    out.setSideToMove(opposite(board.sideToMove()));
    const std::uint8_t r = board.castlingRights();
    out.setCastlingRights(static_cast<std::uint8_t>(((r & 3) << 2) | ((r >> 2) & 3)));
    const Square ep = board.enPassantSquare();
    out.setEnPassantSquare(ep == NO_SQUARE ? NO_SQUARE : makeSquare(fileOf(ep), 7 - rankOf(ep)));
    out.setHalfmoveClock(board.halfmoveClock());
    out.setFullmoveNumber(board.fullmoveNumber());
    return out;
}
