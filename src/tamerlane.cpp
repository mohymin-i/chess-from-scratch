#include "tamerlane.h"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <stdexcept>
#include <utility>

#include "zobrist.h"

namespace tamerlane {

namespace {

constexpr int idx(Color c) { return static_cast<int>(c); }
constexpr bool onGrid(int file, int rank) { return file >= 0 && file < FILES && rank >= 0 && rank < RANKS; }

struct Step {
    int df;
    int dr;
};
constexpr Step STRAIGHT[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
constexpr Step DIAGONAL[] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
constexpr Step AROUND[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
constexpr Step KNIGHT_JUMPS[] = {{1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}};
constexpr Step ELEPHANT_JUMPS[] = {{2, 2}, {2, -2}, {-2, 2}, {-2, -2}};
constexpr Step CAMEL_JUMPS[] = {{1, 3}, {3, 1}, {3, -1}, {1, -3}, {-1, -3}, {-3, -1}, {-3, 1}, {-1, 3}};
constexpr Step ENGINE_JUMPS[] = {{2, 0}, {-2, 0}, {0, 2}, {0, -2}};

// The squares a piece that moves by single steps or jumps reaches from each square, on the 110-square board.
struct Targets {
    std::array<std::uint8_t, 8> squares{};
    int count = 0;
    const std::uint8_t* begin() const { return squares.data(); }
    const std::uint8_t* end() const { return squares.data() + count; }
};
using TargetTable = std::array<Targets, 110>;

template <std::size_t N>
constexpr TargetTable makeTargets(const Step (&steps)[N]) {
    TargetTable table{};
    for (int sq = 0; sq < 110; ++sq) {
        Targets& t = table[static_cast<std::size_t>(sq)];
        for (const Step s : steps) {
            const int file = sq % FILES + s.df;
            const int rank = sq / FILES + s.dr;
            if (onGrid(file, rank)) t.squares[static_cast<std::size_t>(t.count++)] = static_cast<std::uint8_t>(makeSquare(file, rank));
        }
    }
    return table;
}
constexpr TargetTable STRAIGHT_STEPS = makeTargets(STRAIGHT);
constexpr TargetTable DIAGONAL_STEPS = makeTargets(DIAGONAL);
constexpr TargetTable KING_STEPS = makeTargets(AROUND);
constexpr TargetTable KNIGHT_TARGETS = makeTargets(KNIGHT_JUMPS);
constexpr TargetTable ELEPHANT_TARGETS = makeTargets(ELEPHANT_JUMPS);
constexpr TargetTable CAMEL_TARGETS = makeTargets(CAMEL_JUMPS);
constexpr TargetTable ENGINE_TARGETS = makeTargets(ENGINE_JUMPS);

// The table for a piece that steps or jumps, or nullptr for the rook, the picket, the giraffe and the pawns.
const TargetTable* jumpTable(Kind kind) {
    switch (kind) {
        case Kind::King:
        case Kind::Prince:
        case Kind::AdventitiousKing: return &KING_STEPS;
        case Kind::General: return &DIAGONAL_STEPS;
        case Kind::Vizier: return &STRAIGHT_STEPS;
        case Kind::Knight: return &KNIGHT_TARGETS;
        case Kind::Elephant: return &ELEPHANT_TARGETS;
        case Kind::Camel: return &CAMEL_TARGETS;
        case Kind::WarEngine: return &ENGINE_TARGETS;
        default: return nullptr;
    }
}

// Hash keys, from the same seeded generator as the standard board's.
struct Keys {
    std::uint64_t piece[2][NUM_KINDS][NUM_SQUARES];
    std::uint64_t kingSwap[2];
    std::uint64_t citadelSwap[2];
    std::uint64_t blackToMove;
};
const Keys& keys() {
    static const Keys all = [] {
        Keys k{};
        std::uint64_t state = 0x54414D45524C414EULL; // "TAMERLAN"
        for (auto& color : k.piece)
            for (auto& kind : color)
                for (auto& key : kind) key = zobrist::splitMix64(state);
        for (auto& key : k.kingSwap) key = zobrist::splitMix64(state);
        for (auto& key : k.citadelSwap) key = zobrist::splitMix64(state);
        k.blackToMove = zobrist::splitMix64(state);
        return k;
    }();
    return all;
}

constexpr std::string_view CODES[NUM_KINDS] = {"K",  "S",  "A",  "G",  "V",  "Z",  "T",  "N", "R",  "E", "C", "W", "K'",
                                               "G'", "V'", "Z'", "T'", "N'", "R'", "E'", "C'", "W'", "P", "P+", "P*"};
constexpr std::string_view NAMES[NUM_KINDS] = {"king", "prince", "adventitious king", "general", "vizier", "giraffe",
                                               "picket", "knight", "rook", "elephant", "camel", "war engine",
                                               "pawn of kings", "pawn of generals", "pawn of viziers",
                                               "pawn of giraffes", "pawn of pickets", "pawn of knights",
                                               "pawn of rooks", "pawn of elephants", "pawn of camels",
                                               "pawn of war engines", "pawn of pawns", "pawn of pawns (second trip)",
                                               "pawn of pawns (third trip)"};

// White's side of each arrangement, from rank 1 up. Black's is the same turned half a turn. The sources agree on these;
// see docs/VARIANTS.md.
constexpr std::string_view SETUPS[NUM_SETUPS][3] = {
    {"E.C.W.W.C.E", "RNTZGKVZTNR", "P W'C'E'G'K'V'Z'T'N'R'"},
    {"E.C.GKV.C.E", "RNTZWK'WZTNR", "P W'C'E'G'.V'Z'T'N'R'"},
    {"E.C.GKV.C.E", "RNWTZK'ZTWNR", "P G'V'C'E'.Z'T'W'N'R'"},
};
constexpr std::string_view SETUP_NAMES[NUM_SETUPS] = {"Masculine", "Feminine", "Third"};

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
char upper(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; }
bool isLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// Reads a piece code at text[pos], in either case, and moves pos past it.
std::optional<Kind> readCode(std::string_view text, std::size_t& pos) {
    const char letter = upper(text[pos]);
    const char mark = pos + 1 < text.size() ? text[pos + 1] : ' ';
    const bool marked = mark == '\'' || mark == '+' || mark == '*';
    for (int k = 0; k < NUM_KINDS; ++k) {
        const std::string_view code = CODES[k];
        if (code[0] != letter || (code.size() == 2) != marked || (marked && code[1] != mark)) continue;
        pos += code.size();
        return static_cast<Kind>(k);
    }
    return std::nullopt;
}

} // namespace

std::string squareToString(Square sq) {
    if (sq == WHITE_CITADEL) return "l2";
    if (sq == BLACK_CITADEL) return "z9";
    if (!isValidSquare(sq)) return "-";
    return static_cast<char>('a' + sq % FILES) + std::to_string(sq / FILES + 1);
}

Square squareFromString(std::string_view text) {
    if (text == "l2") return WHITE_CITADEL;
    if (text == "z9") return BLACK_CITADEL;
    if (text.size() < 2 || text.size() > 3 || text[0] < 'a' || text[0] > 'k' || text[1] < '1' || text[1] > '9') {
        return NO_SQUARE;
    }
    if (text.size() == 3 && (text[1] != '1' || text[2] != '0')) return NO_SQUARE;
    const int rank = text.size() == 3 ? 10 : text[1] - '0';
    return makeSquare(text[0] - 'a', rank - 1);
}

std::string kindName(Kind kind) { return std::string(NAMES[static_cast<int>(kind)]); }
std::string kindCode(Kind kind) { return std::string(CODES[static_cast<int>(kind)]); }
std::string toText(Move move) { return squareToString(move.from) + squareToString(move.to); }

std::string_view setupName(Setup setup) { return SETUP_NAMES[static_cast<int>(setup)]; }
std::optional<Setup> setupFromName(std::string_view name) {
    for (int i = 0; i < NUM_SETUPS; ++i) {
        const std::string_view known = SETUP_NAMES[i];
        if (std::equal(name.begin(), name.end(), known.begin(), known.end(),
                       [](char a, char b) { return lower(a) == lower(b); })) {
            return static_cast<Setup>(i);
        }
    }
    return std::nullopt;
}

// ---------- Positions ----------

void Position::set(Square sq, Cell value) {
    Cell& cell = cells_[static_cast<std::size_t>(sq)];
    if (cell) {
        const Kind k = kindOf(cell);
        const Color c = colorOf(cell);
        hash_ ^= keys().piece[idx(c)][static_cast<int>(k)][sq];
        // A piece that has already been put down somewhere else keeps that square.
        if (isRoyal(k) && royals_[static_cast<std::size_t>(c)][static_cast<std::size_t>(k)] == sq) {
            royals_[static_cast<std::size_t>(c)][static_cast<std::size_t>(k)] = NO_SQUARE;
        }
    }
    cell = value;
    if (value) {
        const Kind k = kindOf(value);
        const Color c = colorOf(value);
        hash_ ^= keys().piece[idx(c)][static_cast<int>(k)][sq];
        if (isRoyal(k)) royals_[static_cast<std::size_t>(c)][static_cast<std::size_t>(k)] = sq;
    }
}

void Position::setRights(std::array<bool, 2>& rights, Color c, bool value) {
    bool& right = rights[static_cast<std::size_t>(c)];
    if (right == value) return;
    right = value;
    hash_ ^= &rights == &kingSwap_ ? keys().kingSwap[idx(c)] : keys().citadelSwap[idx(c)];
}

Position Position::start(Setup setup) {
    Position p;
    p.setup_ = setup;
    for (int rank = 0; rank < 3; ++rank) {
        const std::string_view row = SETUPS[static_cast<int>(setup)][rank];
        int file = 0;
        for (std::size_t i = 0; i < row.size();) {
            if (row[i] == ' ') { // only there to line up the table
                ++i;
                continue;
            }
            if (row[i] == '.') {
                ++i;
            } else {
                const Kind kind = *readCode(row, i);
                p.set(makeSquare(file, rank), makeCell(kind, Color::White));
                p.set(makeSquare(FILES - 1 - file, RANKS - 1 - rank), makeCell(kind, Color::Black));
            }
            ++file;
        }
        assert(file == FILES);
    }
    for (const Color c : {Color::White, Color::Black}) {
        p.setRights(p.kingSwap_, c, true);
        p.setRights(p.citadelSwap_, c, true);
    }
    return p;
}

int Position::royalCount(Color c) const {
    int count = 0;
    for (const Square sq : royals_[static_cast<std::size_t>(c)]) count += sq != NO_SQUARE;
    return count;
}

Square Position::loneRoyal(Color c) const {
    Square found = NO_SQUARE;
    for (const Square sq : royals_[static_cast<std::size_t>(c)]) {
        if (sq == NO_SQUARE) continue;
        if (found != NO_SQUARE) return NO_SQUARE;
        found = sq;
    }
    return found;
}

Kind Position::highestRoyal(Color c) const {
    for (int k = 0; k < 3; ++k) {
        if (royals_[static_cast<std::size_t>(c)][static_cast<std::size_t>(k)] != NO_SQUARE) return static_cast<Kind>(k);
    }
    return Kind::King;
}

bool Position::inCheck(Color c) const {
    const Square royal = loneRoyal(c);
    return royal != NO_SQUARE && isAttacked(royal, opposite(c));
}

bool Position::isWaitingPawn(Square sq) const {
    const Cell piece = cell(sq);
    return piece && kindOf(piece) == Kind::PawnOfPawns && !isCitadel(sq) && rankOf(sq) == lastRank(colorOf(piece));
}

Square Position::kingPawnHome(Color c) const {
    const int rank = setup_ == Setup::Masculine ? 2 : 1;
    return makeSquare(5, c == Color::White ? rank : RANKS - 1 - rank);
}

bool Position::canBeTaken(Square sq, Color by) const {
    const Cell piece = cell(sq);
    return piece && colorOf(piece) != by && !isCitadel(sq) && !isWaitingPawn(sq);
}

bool Position::isAttacked(Square sq, Color by) const {
    if (isCitadel(sq)) return false;
    const auto s = static_cast<std::size_t>(sq);
    const auto isPiece = [&](Square at, Kind kind) { return cell(at) == makeCell(kind, by); };

    // Pieces that step or jump do it the same both ways, so look from sq for one that could come from there.
    for (const Square from : KING_STEPS[s]) {
        const Cell c = cell(from);
        if (c && colorOf(c) == by && isRoyal(kindOf(c))) return true;
    }
    // A king or prince standing in a citadel can step out and take.
    for (const Square citadel : {WHITE_CITADEL, BLACK_CITADEL}) {
        const Cell c = cell(citadel);
        if (c && colorOf(c) == by && std::abs(fileOf(citadel) - fileOf(sq)) <= 1 &&
            std::abs(rankOf(citadel) - rankOf(sq)) <= 1) {
            return true;
        }
    }
    for (const Square from : DIAGONAL_STEPS[s]) {
        const Cell c = cell(from);
        if (!c || colorOf(c) != by) continue;
        if (kindOf(c) == Kind::General) return true;
        // A pawn takes one step forward, so it attacks sq from the rank before it.
        if (isPawn(kindOf(c)) && rankOf(sq) - rankOf(from) == (by == Color::White ? 1 : -1) &&
            canStepOnto(kindOf(c), by, rankOf(sq))) {
            return true;
        }
    }
    for (const Square from : STRAIGHT_STEPS[s])
        if (isPiece(from, Kind::Vizier)) return true;
    for (const Square from : KNIGHT_TARGETS[s])
        if (isPiece(from, Kind::Knight)) return true;
    for (const Square from : ELEPHANT_TARGETS[s])
        if (isPiece(from, Kind::Elephant)) return true;
    for (const Square from : CAMEL_TARGETS[s])
        if (isPiece(from, Kind::Camel)) return true;
    for (const Square from : ENGINE_TARGETS[s])
        if (isPiece(from, Kind::WarEngine)) return true;

    const int file = fileOf(sq);
    const int rank = rankOf(sq);
    // Pickets: along the diagonals, at least two squares away.
    for (const Step d : DIAGONAL) {
        for (int n = 1; onGrid(file + n * d.df, rank + n * d.dr); ++n) {
            const Square from = makeSquare(file + n * d.df, rank + n * d.dr);
            if (!cell(from)) continue;
            if (n >= 2 && isPiece(from, Kind::Picket)) return true;
            break;
        }
    }
    for (const Step d : STRAIGHT) {
        // Rooks, and giraffes the way they came: straight back over three or more empty squares, the last of which is the
        // one the giraffe steps onto diagonally, then a diagonal step away from sq to either side.
        for (int n = 1; onGrid(file + n * d.df, rank + n * d.dr); ++n) {
            const Square from = makeSquare(file + n * d.df, rank + n * d.dr);
            if (cell(from)) {
                if (isPiece(from, Kind::Rook)) return true;
                break;
            }
            if (n < 3) continue;
            for (const int side : {1, -1}) {
                const int gf = file + (n + 1) * d.df + (d.df == 0 ? side : 0);
                const int gr = rank + (n + 1) * d.dr + (d.dr == 0 ? side : 0);
                if (onGrid(gf, gr) && isPiece(makeSquare(gf, gr), Kind::Giraffe)) return true;
            }
        }
    }
    return false;
}

void Position::arrive(Square sq, Kind kind, Color c) {
    if (isPawn(kind) && rankOf(sq) == lastRank(c)) {
        if (kind == Kind::PawnOfPawnsSecond) {
            // The second trip ends where the pawn of kings started, and the third begins there.
            set(sq, 0);
            sq = kingPawnHome(c);
            kind = Kind::PawnOfPawnsThird;
        } else {
            kind = promotesTo(kind);
        }
    }
    set(sq, makeCell(kind, c));
}

void Position::passTurn() {
    if (side_ == Color::Black) ++moveNumber_;
    side_ = opposite(side_);
    hash_ ^= keys().blackToMove;
}

Position Position::after(Move move) const {
    Position p = *this;
    const Color us = side_;
    const Cell mover = cell(move.from);
    const Cell target = cell(move.to);
    const Kind kind = kindOf(mover);
    ++p.quiet_;
    if (target && colorOf(target) == us && !isWaitingPawn(move.from)) {
        // The king changes places with another piece.
        if (isRoyal(kindOf(target))) {
            // From next to the enemy citadel: the other royal piece goes in, and the king to where that one was.
            p.set(citadelOf(opposite(us)), target);
            p.set(move.to, mover);
            p.set(move.from, 0);
            p.setRights(p.citadelSwap_, us, false);
        } else {
            p.set(move.to, mover);
            p.arrive(move.from, kindOf(target), us);
            p.setRights(p.kingSwap_, us, false);
        }
    } else {
        if (target || isPawn(kind)) p.quiet_ = 0;
        p.set(move.from, 0);
        if (isWaitingPawn(move.from)) {
            p.set(move.to, makeCell(Kind::PawnOfPawnsSecond, us));
        } else if (isPawn(kind)) {
            p.arrive(move.to, kind, us);
        } else {
            p.set(move.to, mover);
            if (move.to == citadelOf(opposite(us))) p.citadelReached_ = true;
        }
    }
    p.passTurn();
    return p;
}

Position Position::afterNull() const {
    Position p = *this;
    ++p.quiet_;
    p.passTurn();
    return p;
}

void Position::pieceMoves(Square from, MoveList& list, bool capturesOnly) const {
    const Cell mover = cell(from);
    const Kind kind = kindOf(mover);
    const Color us = colorOf(mover);
    const auto push = [&](Square to) {
        list.push({static_cast<std::uint8_t>(from), static_cast<std::uint8_t>(to)});
    };
    // Goes to `to` if it's empty or holds something to take. True if the way on is open.
    const auto tryMove = [&](Square to) {
        if (cell(to)) {
            if (canBeTaken(to, us)) push(to);
            return false;
        }
        if (!capturesOnly) push(to);
        return true;
    };

    if (const TargetTable* table = isCitadel(from) ? nullptr : jumpTable(kind)) {
        for (const Square to : (*table)[static_cast<std::size_t>(from)]) tryMove(to);
    }

    const int file = fileOf(from);
    const int rank = rankOf(from);
    switch (kind) {
        case Kind::King:
        case Kind::Prince:
        case Kind::AdventitiousKing: {
            if (isCitadel(from)) { // back onto the board
                const int inside = from == WHITE_CITADEL ? FILES - 1 : 0;
                for (const int dr : {-1, 0, 1}) tryMove(makeSquare(inside, rank + dr));
                break;
            }
            if (capturesOnly) break;
            for (const Square citadel : {WHITE_CITADEL, BLACK_CITADEL}) {
                if (std::abs(fileOf(citadel) - file) > 1 || std::abs(rankOf(citadel) - rank) > 1) continue;
                const bool own = citadel == citadelOf(us);
                // Its own is only for the adventitious king, who guards it; the enemy's only for the highest in rank.
                const bool allowed = own ? kind == Kind::AdventitiousKing : kind == highestRoyal(us);
                if (allowed && !cell(citadel)) push(citadel);
                // Instead of taking the draw, the king may send another royal piece in and go to its place.
                if (!own && kind == Kind::King && !cell(citadel) && canSwapAtCitadel(us)) {
                    for (const Kind other : {Kind::Prince, Kind::AdventitiousKing}) {
                        const Square at = royalSquare(us, other);
                        if (at != NO_SQUARE && !isCitadel(at)) push(at);
                    }
                }
            }
            break;
        }
        case Kind::Rook:
            for (const Step d : STRAIGHT) {
                for (int n = 1; onGrid(file + n * d.df, rank + n * d.dr); ++n) {
                    if (!tryMove(makeSquare(file + n * d.df, rank + n * d.dr))) break;
                }
            }
            break;
        case Kind::Picket:
            for (const Step d : DIAGONAL) {
                if (!onGrid(file + d.df, rank + d.dr) || cell(makeSquare(file + d.df, rank + d.dr))) continue;
                for (int n = 2; onGrid(file + n * d.df, rank + n * d.dr); ++n) {
                    if (!tryMove(makeSquare(file + n * d.df, rank + n * d.dr))) break;
                }
            }
            break;
        case Kind::Giraffe:
            for (const Step d : DIAGONAL) {
                const int f1 = file + d.df;
                const int r1 = rank + d.dr;
                if (!onGrid(f1, r1) || cell(makeSquare(f1, r1))) continue;
                for (const Step s : {Step{d.df, 0}, Step{0, d.dr}}) { // straight on, away from where it started
                    for (int n = 1; onGrid(f1 + n * s.df, r1 + n * s.dr); ++n) {
                        const Square to = makeSquare(f1 + n * s.df, r1 + n * s.dr);
                        if (n < 3) {
                            if (cell(to)) break;
                        } else if (!tryMove(to)) {
                            break;
                        }
                    }
                }
            }
            break;
        default:
            if (!isPawn(kind)) break;
            if (rank == lastRank(us)) { // only the pawn of pawns ever stands here
                if (!capturesOnly) placements(from, list);
                break;
            }
            {
                const int up = us == Color::White ? 1 : -1;
                if (!canStepOnto(kind, us, rank + up)) break;
                if (!capturesOnly && !cell(makeSquare(file, rank + up))) push(makeSquare(file, rank + up));
                for (const int side : {-1, 1}) {
                    if (onGrid(file + side, rank + up) && canBeTaken(makeSquare(file + side, rank + up), us)) {
                        push(makeSquare(file + side, rank + up));
                    }
                }
            }
            break;
    }
}

void Position::placements(Square from, MoveList& list) const {
    for (Square to = 0; to < WHITE_CITADEL; ++to) {
        if (canBePutDown(from, to)) list.push({static_cast<std::uint8_t>(from), static_cast<std::uint8_t>(to)});
    }
}

// The waiting pawn of pawns may be put where it attacks two pieces at once, or one that has no way out. Whatever stood
// there leaves the board, whichever side it belonged to, unless it's royal.
bool Position::canBePutDown(Square from, Square to) const {
    if (to == from || isWaitingPawn(to)) return false;
    if (const Cell there = cell(to); there && isRoyal(kindOf(there))) return false;
    const Color us = colorOf(cell(from));
    const Color them = opposite(us);
    const int up = us == Color::White ? 1 : -1;
    Square attacked[2];
    int count = 0;
    for (const int side : {-1, 1}) {
        const int f = fileOf(to) + side;
        const int r = rankOf(to) + up;
        if (onGrid(f, r) && canBeTaken(makeSquare(f, r), us)) attacked[count++] = makeSquare(f, r);
    }
    if (count == 2) return true;
    if (count == 0 || isRoyal(kindOf(cell(attacked[0])))) return false;
    // One piece: it must be stuck, with no legal move once the pawn is down.
    const Position next = after({static_cast<std::uint8_t>(from), static_cast<std::uint8_t>(to)});
    MoveList escapes;
    next.pieceMoves(attacked[0], escapes, false);
    for (const Move m : escapes) {
        if (!next.after(m).inCheck(them)) return false;
    }
    return true;
}

void Position::pseudoMoves(MoveList& list, bool capturesOnly) const {
    if (citadelReached_) return; // the game is over
    for (Square sq = 0; sq < NUM_SQUARES; ++sq) {
        const Cell c = cell(sq);
        if (c && colorOf(c) == side_) pieceMoves(sq, list, capturesOnly);
    }
}

void Position::swapMoves(MoveList& list) const {
    const Color us = side_;
    const Square king = royalSquare(us, Kind::King);
    if (citadelReached_ || !canSwapKing(us) || king == NO_SQUARE || king != loneRoyal(us) || isCitadel(king)) return;
    for (Square sq = 0; sq < WHITE_CITADEL; ++sq) {
        const Cell c = cell(sq);
        if (!c || colorOf(c) != us || sq == king || isWaitingPawn(sq)) continue;
        // A pawn that lands on the last rank this way promotes as usual, so its square has to be free here too.
        if (!canStepOnto(kindOf(c), us, rankOf(king))) continue;
        list.push({static_cast<std::uint8_t>(king), static_cast<std::uint8_t>(sq)});
    }
}

void Position::legalMoves(MoveList& list) const {
    const Color us = side_;
    const auto keepLegal = [&](const MoveList& candidates) {
        for (const Move m : candidates)
            if (!after(m).inCheck(us)) list.push(m);
    };
    MoveList candidates;
    pseudoMoves(candidates);
    keepLegal(candidates);
    // The king's one change of places, to get out of check or when there's nothing else to do.
    if (list.empty() || inCheck(us)) {
        candidates.clear();
        swapMoves(candidates);
        keepLegal(candidates);
    }
}

// ---------- Text ----------

std::string Position::toText() const {
    std::string out;
    const auto add = [&out](Cell c) {
        std::string code = kindCode(kindOf(c));
        if (colorOf(c) == Color::Black) code[0] = lower(code[0]);
        out += code;
    };
    for (int rank = RANKS - 1; rank >= 0; --rank) {
        int gap = 0;
        for (int file = 0; file < FILES; ++file) {
            const Cell c = cell(makeSquare(file, rank));
            if (!c) {
                ++gap;
                continue;
            }
            if (gap) out += std::to_string(gap);
            gap = 0;
            add(c);
        }
        if (gap) out += std::to_string(gap);
        if (rank) out += '/';
    }
    out += side_ == Color::White ? " w " : " b ";
    // K and C: the king's and the citadel's change of places.
    std::string rights;
    if (canSwapKing(Color::White)) rights += 'K';
    if (canSwapAtCitadel(Color::White)) rights += 'C';
    if (canSwapKing(Color::Black)) rights += 'k';
    if (canSwapAtCitadel(Color::Black)) rights += 'c';
    out += rights.empty() ? "-" : rights;
    out += ' ';
    for (const Square citadel : {WHITE_CITADEL, BLACK_CITADEL}) {
        if (cell(citadel)) add(cell(citadel));
        else out += '-';
    }
    out += ' ';
    out += lower(setupName(setup_)[0]);
    out += ' ' + std::to_string(quiet_) + ' ' + std::to_string(moveNumber_);
    return out;
}

Position Position::fromText(std::string_view text) {
    const auto reject = [](const std::string& why) -> void { throw std::invalid_argument("Tamerlane position: " + why); };
    std::vector<std::string_view> fields;
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t end = std::min(text.find(' ', i), text.size());
        if (end > i) fields.push_back(text.substr(i, end - i));
        i = end + 1;
    }
    if (fields.size() != 7) reject("expected 7 fields, got " + std::to_string(fields.size()));

    Position p;
    const auto readPiece = [&](std::string_view from, std::size_t& i) {
        const Color c = from[i] >= 'a' ? Color::Black : Color::White;
        const std::optional<Kind> kind = isLetter(from[i]) ? readCode(from, i) : std::nullopt;
        if (!kind) reject("unknown piece in \"" + std::string(from) + "\"");
        if (isRoyal(*kind) && p.royalSquare(c, *kind) != NO_SQUARE) reject("two " + kindName(*kind) + "s on one side");
        return makeCell(*kind, c);
    };

    int rank = RANKS - 1;
    int file = 0;
    const std::string_view board = fields[0];
    for (std::size_t i = 0; i < board.size();) {
        if (board[i] == '/') {
            if (file != FILES || rank == 0) reject("the ranks don't add up");
            --rank;
            file = 0;
            ++i;
        } else if (board[i] >= '1' && board[i] <= '9') {
            int gap = 0;
            while (i < board.size() && board[i] >= '0' && board[i] <= '9' && gap < 100) gap = gap * 10 + (board[i++] - '0');
            file += gap;
            if (file > FILES) reject("a rank is too long");
        } else {
            if (file >= FILES) reject("a rank is too long");
            const Cell c = readPiece(board, i);
            const Kind kind = kindOf(c);
            if (isPawn(kind) && rank == lastRank(colorOf(c)) && kind != Kind::PawnOfPawns) {
                reject("a " + kindName(kind) + " on the last rank");
            }
            p.set(makeSquare(file++, rank), c);
        }
    }
    if (rank != 0 || file != FILES) reject("the ranks don't add up");

    if (fields[1] != "w" && fields[1] != "b") reject("side to move must be 'w' or 'b'");
    if (fields[1] == "b") {
        p.side_ = Color::Black;
        p.hash_ ^= keys().blackToMove;
    }
    if (fields[2] != "-") {
        for (const char c : fields[2]) {
            const Color color = c >= 'a' ? Color::Black : Color::White;
            if (upper(c) == 'K') p.setRights(p.kingSwap_, color, true);
            else if (upper(c) == 'C') p.setRights(p.citadelSwap_, color, true);
            else reject("unknown right '" + std::string(1, c) + "'");
        }
    }
    std::size_t at = 0;
    for (const Square citadel : {WHITE_CITADEL, BLACK_CITADEL}) {
        if (at >= fields[3].size()) reject("both citadels are needed");
        if (fields[3][at] == '-') {
            ++at;
            continue;
        }
        const Cell c = readPiece(fields[3], at);
        const Kind kind = kindOf(c);
        // Only the adventitious king guards its own citadel, and a king in the enemy's has ended the game.
        if (!isRoyal(kind) || (citadel == citadelOf(colorOf(c)) && kind != Kind::AdventitiousKing)) {
            reject("a " + kindName(kind) + " can't be in that citadel");
        }
        p.set(citadel, c);
    }
    if (at != fields[3].size()) reject("too much in the citadels");
    bool known = false;
    for (int i = 0; i < NUM_SETUPS; ++i) {
        if (fields[4].size() == 1 && fields[4][0] == lower(SETUP_NAMES[i][0])) {
            p.setup_ = static_cast<Setup>(i);
            known = true;
        }
    }
    if (!known) reject("unknown arrangement \"" + std::string(fields[4]) + "\"");
    const auto readNumber = [&](std::string_view field, int least) {
        int value = 0;
        const auto [end, error] = std::from_chars(field.data(), field.data() + field.size(), value);
        if (error != std::errc() || end != field.data() + field.size() || value < least || value > 1'000'000) {
            reject("bad number \"" + std::string(field) + "\"");
        }
        return value;
    };
    p.quiet_ = readNumber(fields[5], 0);
    p.moveNumber_ = readNumber(fields[6], 1);

    for (const Color c : {Color::White, Color::Black}) {
        if (p.royalCount(c) == 0) reject("each side needs a king");
        // A game never has as many pieces as this, and with many more there would be more moves than a MoveList holds:
        // 28 a side, and of one kind two, plus the pawn that becomes a third.
        std::array<int, NUM_KINDS> count{};
        int total = 0;
        for (Square sq = 0; sq < NUM_SQUARES; ++sq) {
            const Cell cell = p.cell(sq);
            if (!cell || colorOf(cell) != c) continue;
            ++total;
            const Kind kind = kindOf(cell);
            const Kind becomes = kind >= Kind::PawnOfPawns ? Kind::PawnOfPawns : promotesTo(kind);
            const int most = becomes == Kind::PawnOfPawns ? 3 : 4;
            if (++count[static_cast<std::size_t>(becomes)] > most) reject("too many pieces of one kind on one side");
        }
        if (total > 28) reject("more than 28 pieces on one side");
        const Square inside = citadelOf(opposite(c));
        if (p.cell(inside) && colorOf(p.cell(inside)) == c && kindOf(p.cell(inside)) == Kind::King) {
            p.citadelReached_ = true;
        }
    }
    if (p.inCheck(opposite(p.side_))) reject("the side that isn't moving is in check");
    return p;
}

// ---------- Notation ----------

std::string toSan(const Position& position, Move move) {
    const std::optional<Piece> piece = position.at(move.from);
    if (!piece) return "--";
    const std::optional<Piece> target = position.at(move.to);
    const Color us = piece->color;
    const std::string to = squareToString(move.to);
    MoveList legal;
    position.legalMoves(legal);
    std::string out;
    if (position.isWaitingPawn(move.from)) {
        out = "P@" + to;
    } else if (target && target->color == us) {
        out = kindCode(piece->kind) + '~' + to;
    } else if (isPawn(piece->kind)) {
        if (target) out = static_cast<char>('a' + fileOf(move.from)) + std::string("x");
        out += to;
        if (rankOf(move.to) == lastRank(us) && promotesTo(piece->kind) != piece->kind) {
            out += '=' + kindCode(promotesTo(piece->kind));
        }
    } else {
        out = kindCode(piece->kind);
        // Which one, if another of the same kind could go there too: its file, or its rank, or both.
        bool ambiguous = false;
        bool sameFile = false;
        bool sameRank = false;
        for (const Move m : legal) {
            if (m.to != move.to || m.from == move.from || position.at(m.from)->kind != piece->kind) continue;
            ambiguous = true;
            sameFile |= fileOf(m.from) == fileOf(move.from);
            sameRank |= rankOf(m.from) == rankOf(move.from);
        }
        const std::string from = squareToString(move.from);
        if (ambiguous && !sameFile) out += from[0];
        else if (ambiguous && !sameRank) out += from.substr(1);
        else if (ambiguous) out += from;
        if (target) out += 'x';
        out += to;
    }
    const Position next = position.after(move);
    MoveList replies;
    next.legalMoves(replies);
    if (replies.empty() && !next.citadelReached()) out += '#';
    else if (next.inCheck(opposite(us))) out += '+';
    return out;
}

std::optional<Move> parseMove(const Position& position, std::string_view text) {
    while (!text.empty() && (text.back() == '+' || text.back() == '#' || text.back() == '!' || text.back() == '?')) {
        text.remove_suffix(1);
    }
    MoveList legal;
    position.legalMoves(legal);
    for (const Move m : legal)
        if (toText(m) == text) return m;
    for (const Move m : legal) {
        std::string san = toSan(position, m);
        while (san.back() == '+' || san.back() == '#') san.pop_back();
        if (san == text) return m;
    }
    return std::nullopt;
}

// ---------- Games ----------

Game::Game(const Position& start) {
    positions_.push_back(start);
    refresh();
}

void Game::refresh() {
    legal_.clear();
    position().legalMoves(legal_);
}

bool Game::play(Move move, std::optional<int> thinkTimeMs) {
    if (status().isOver() || !legal_.contains(move)) return false;
    positions_.push_back(position().after(move));
    moves_.push_back(move);
    times_.emplace_back();
    setMoveTime(times_.size() - 1, thinkTimeMs);
    refresh();
    return true;
}

void Game::setMoveTime(std::size_t index, std::optional<int> thinkTimeMs) {
    if (index < times_.size()) times_[index] = thinkTimeMs && *thinkTimeMs >= 0 ? thinkTimeMs : std::nullopt;
}

bool Game::undo() {
    if (moves_.empty()) return false;
    manualEnd_.reset();
    positions_.pop_back();
    moves_.pop_back();
    times_.pop_back();
    refresh();
    return true;
}

void Game::resign(Color loser) {
    if (status().isOver()) return;
    manualEnd_ = GameStatus{loser == Color::White ? GameResult::BlackWins : GameResult::WhiteWins,
                            GameEndReason::Resignation};
}

void Game::timeout(Color loser) {
    if (status().isOver()) return;
    manualEnd_ = GameStatus{loser == Color::White ? GameResult::BlackWins : GameResult::WhiteWins, GameEndReason::Timeout};
}

void Game::agreeDraw() {
    if (!status().isOver()) manualEnd_ = GameStatus{GameResult::Draw, GameEndReason::DrawAgreed};
}

GameStatus Game::status() const {
    if (manualEnd_) return *manualEnd_;
    const Position& p = position();
    if (p.citadelReached()) return {GameResult::Draw, GameEndReason::Citadel};
    if (legal_.empty()) {
        // Being stuck loses too, unlike in modern chess.
        return {p.sideToMove() == Color::White ? GameResult::BlackWins : GameResult::WhiteWins,
                p.inCheck(p.sideToMove()) ? GameEndReason::Checkmate : GameEndReason::Stalemate};
    }
    if (p.quietPlies() >= QUIET_PLY_LIMIT) return {GameResult::Draw, GameEndReason::FiftyMoveRule};
    return {};
}

// ---------- Files ----------

namespace {

bool sameText(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) { return lower(x) == lower(y); });
}

// Reads `[Name "value"]` lines from the start of the text, and leaves pos after them.
PgnTags readTags(std::string_view text, std::size_t& pos) {
    PgnTags tags;
    const auto skipSpace = [&] {
        while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\r' || text[pos] == '\n')) ++pos;
    };
    if (text.substr(0, 3) == "\xEF\xBB\xBF") pos = 3;
    for (skipSpace(); pos < text.size() && text[pos] == '['; skipSpace()) {
        ++pos;
        std::string name;
        while (pos < text.size() && text[pos] != ' ' && text[pos] != '"' && text[pos] != ']') name += text[pos++];
        while (pos < text.size() && text[pos] == ' ') ++pos;
        std::string value;
        if (pos < text.size() && text[pos] == '"') {
            for (++pos; pos < text.size() && text[pos] != '"' && text[pos] != '\n'; ++pos) {
                if (text[pos] == '\\' && pos + 1 < text.size()) ++pos;
                value += text[pos];
            }
        }
        while (pos < text.size() && text[pos] != ']' && text[pos] != '\n') ++pos;
        if (pos >= text.size() || text[pos] != ']') throw PgnError("bad tag \"" + name + "\"");
        ++pos;
        tags.emplace_back(std::move(name), std::move(value));
    }
    return tags;
}

} // namespace

bool isTamerlanePgn(std::string_view text) {
    try {
        std::size_t pos = 0;
        const PgnTags tags = readTags(text, pos);
        const std::string* variant = findTag(tags, "Variant");
        return variant && (sameText(*variant, VARIANT_TAG) || sameText(*variant, "Tamerlane chess"));
    } catch (const PgnError&) {
        return false;
    }
}

std::string toPgn(const Game& game, const PgnTags& tags, std::optional<TimeControl> timeControl) {
    const GameStatus status = game.status();
    const std::string result = resultToken(status);
    PgnTags all = {{"Event", "?"}, {"Site", "?"},  {"Date", "????.??.??"}, {"Round", "?"},
                   {"White", "?"}, {"Black", "?"}, {"Result", result},     {"Variant", std::string(VARIANT_TAG)}};
    const Position& start = game.positions().front();
    all.emplace_back("Arrangement", setupName(start.setup()));
    if (!(start == Position::start(start.setup()))) all.emplace_back("Position", start.toText());
    if (timeControl) all.emplace_back("TimeControl", timeControl->toPgnTag());
    if (status.isOver()) all.emplace_back("Termination", status.reason == GameEndReason::Timeout ? "time forfeit" : "normal");
    for (const auto& [name, value] : tags) {
        // What describes the game itself always comes from the game.
        if (name == "Result" || name == "Variant" || name == "Arrangement" || name == "Position" || name == "Termination") {
            continue;
        }
        const auto known = std::find_if(all.begin(), all.end(), [&](const auto& t) { return t.first == name; });
        if (known != all.end()) known->second = value;
        else all.emplace_back(name, value);
    }
    std::string out;
    for (const auto& [name, value] : all) {
        out += '[' + name + " \"";
        for (const char c : value) {
            if (c == '\\' || c == '"') out += '\\';
            out += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
        }
        out += "\"]\n";
    }
    out += '\n';
    std::size_t lineStart = out.size();
    const auto word = [&](const std::string& w) {
        if (out.size() > lineStart) {
            if (out.size() - lineStart + 1 + w.size() > 80) {
                out += '\n';
                lineStart = out.size();
            } else {
                out += ' ';
            }
        }
        out += w;
    };
    for (std::size_t i = 0; i < game.moves().size(); ++i) {
        const Position& before = game.positions()[i];
        if (before.sideToMove() == Color::White) word(std::to_string(before.moveNumber()) + '.');
        else if (i == 0) word(std::to_string(before.moveNumber()) + "...");
        word(toSan(before, game.moves()[i]));
        if (const std::optional<int> ms = game.moveTimes()[i]) word("{[%emt " + formatClock(*ms) + "]}");
    }
    word(result);
    return out + '\n';
}

SavedGame parsePgn(std::string_view text) {
    std::size_t pos = 0;
    SavedGame saved;
    saved.tags = readTags(text, pos);
    const auto tag = [&](std::string_view name) {
        const std::string* value = findTag(saved.tags, name);
        return value ? *value : std::string();
    };
    Position start = Position::start(setupFromName(tag("Arrangement")).value_or(Setup::Masculine));
    if (const std::string given = tag("Position"); !given.empty()) {
        try {
            start = Position::fromText(given);
        } catch (const std::invalid_argument& e) {
            throw PgnError(e.what());
        }
    }
    saved.game = Game(start);

    std::string result = tag("Result");
    while (pos < text.size()) {
        const char c = text[pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++pos;
            continue;
        }
        if (c == '[') break; // the next game
        if (c == '{') {
            const std::size_t end = std::min(text.find('}', pos), text.size());
            const std::string_view comment = text.substr(pos, end - pos);
            if (const std::size_t emt = comment.find("[%emt "); emt != std::string_view::npos && !saved.game.moves().empty()) {
                const std::size_t from = emt + 6;
                const std::size_t to = std::min(comment.find(']', from), comment.size());
                saved.game.setMoveTime(saved.game.moves().size() - 1, parseClock(comment.substr(from, to - from)));
                saved.extras = saved.extras || emt != 1 || to + 1 != comment.size(); // "{[%emt 0:00:05]}" is all toPgn writes
            } else {
                saved.extras = true;
            }
            pos = end + 1;
            continue;
        }
        const std::size_t end = std::min(text.find_first_of(" \t\r\n{", pos), text.size());
        std::string_view token = text.substr(pos, end - pos);
        pos = end;
        if (token == "1-0" || token == "0-1" || token == "1/2-1/2" || token == "*") {
            result = token;
            break;
        }
        // "12." or "12...", on its own or right before the move.
        const std::size_t digits = token.find_first_not_of("0123456789");
        if (digits == std::string_view::npos) continue;
        if (digits > 0 && token[digits] == '.') {
            token.remove_prefix(digits);
            while (!token.empty() && token.front() == '.') token.remove_prefix(1);
            if (token.empty()) continue;
        }
        const Position& now = saved.game.position();
        const std::optional<Move> move = parseMove(now, token);
        if (!move || !saved.game.play(*move)) {
            throw PgnError("\"" + std::string(token) + "\" is not a legal move at move " + std::to_string(now.moveNumber()) +
                           (now.sideToMove() == Color::White ? " for white" : " for black"));
        }
    }
    if (text.find_first_not_of(" \t\r\n", pos) != std::string_view::npos) saved.extras = true;
    if (!saved.game.status().isOver()) {
        const bool onTime = tag("Termination") == "time forfeit";
        if (result == "1/2-1/2") saved.game.agreeDraw();
        for (const auto& [token, loser] : {std::pair{"1-0", Color::Black}, std::pair{"0-1", Color::White}}) {
            if (result != token) continue;
            if (onTime) saved.game.timeout(loser);
            else saved.game.resign(loser);
        }
    }
    return saved;
}

} // namespace tamerlane
