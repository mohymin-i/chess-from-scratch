// Tamerlane chess, the "great chess" (shatranj al-kabir) of Timur's court in the late 1300s: 28 pieces a side on a board
// of 11 files and 10 ranks, plus two citadels, single squares sticking out of the sides. docs/VARIANTS.md has the rules
// as played here, and where the old sources leave a choice.
//
// The board doesn't fit in a 64-bit bitboard, so this is a separate rules engine from board.h: an array of squares,
// small enough to copy for every move.
#ifndef CHESS_FROM_SCRATCH_TAMERLANE_H
#define CHESS_FROM_SCRATCH_TAMERLANE_H

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "game.h"
#include "pgn.h"
#include "piece.h"

namespace tamerlane {

// ---- Squares ----

inline constexpr int FILES = 11; // a-k
inline constexpr int RANKS = 10;
// a1 = 0, b1 = 1, ..., k10 = 109, then the citadels: White's to the right of k2, Black's to the left of a9.
using Square = int;
inline constexpr Square WHITE_CITADEL = 110; // written "l2"
inline constexpr Square BLACK_CITADEL = 111; // written "z9"
inline constexpr int NUM_SQUARES = 112;
inline constexpr Square NO_SQUARE = -1;

constexpr bool isValidSquare(int sq) { return sq >= 0 && sq < NUM_SQUARES; }
constexpr bool isCitadel(Square sq) { return sq >= WHITE_CITADEL; }
constexpr Square citadelOf(Color c) { return c == Color::White ? WHITE_CITADEL : BLACK_CITADEL; }
constexpr Square makeSquare(int file, int rank) { return rank * FILES + file; } // file 0-10, rank 0-9
// The citadels count as files 11 and -1, next to the square they stick out from.
constexpr int fileOf(Square sq) { return sq == WHITE_CITADEL ? FILES : sq == BLACK_CITADEL ? -1 : sq % FILES; }
constexpr int rankOf(Square sq) { return sq == WHITE_CITADEL ? 1 : sq == BLACK_CITADEL ? 8 : sq / FILES; }
constexpr int lastRank(Color c) { return c == Color::White ? RANKS - 1 : 0; }

std::string squareToString(Square sq);              // "a1", "k10", "l2", "z9"
Square squareFromString(std::string_view text);     // NO_SQUARE if it isn't one

// ---- Pieces ----

enum class Kind : std::uint8_t {
    // The royal pieces, highest first. A side can have up to three, and loses when the last one is mated.
    King,
    Prince,           // from the pawn of kings
    AdventitiousKing, // from the pawn of pawns, on its third trip
    General,          // one square diagonally (ferz)
    Vizier,           // one square straight (wazir)
    Giraffe,          // one square diagonally, then at least three straight on
    Picket,           // like a bishop, but at least two squares
    Knight,
    Rook,
    Elephant,  // jumps two squares diagonally
    Camel,     // jumps three squares straight and one to the side
    WarEngine, // jumps two squares straight (dabbaba)
    // Pawns move like modern ones, without the double step. Each becomes the piece it belongs to.
    PawnOfKings,
    PawnOfGenerals,
    PawnOfViziers,
    PawnOfGiraffes,
    PawnOfPickets,
    PawnOfKnights,
    PawnOfRooks,
    PawnOfElephants,
    PawnOfCamels,
    PawnOfWarEngines,
    PawnOfPawns,       // on its first trip, or waiting on the last rank after it
    PawnOfPawnsSecond, // on its second trip
    PawnOfPawnsThird,  // on its third
};
inline constexpr int NUM_KINDS = 25;

constexpr bool isRoyal(Kind k) { return k <= Kind::AdventitiousKing; }
constexpr bool isPawn(Kind k) { return k >= Kind::PawnOfKings; }
// What a pawn becomes on the last rank. The pawn of pawns' first two trips don't end in a new piece: it stays itself.
constexpr Kind promotesTo(Kind pawn) {
    switch (pawn) {
        case Kind::PawnOfKings: return Kind::Prince;
        case Kind::PawnOfPawnsThird: return Kind::AdventitiousKing;
        case Kind::PawnOfPawns:
        case Kind::PawnOfPawnsSecond: return pawn;
        default: break;
    }
    if (!isPawn(pawn)) return pawn;
    return static_cast<Kind>(static_cast<int>(pawn) - static_cast<int>(Kind::PawnOfGenerals) +
                             static_cast<int>(Kind::General));
}

struct Piece {
    Kind kind = Kind::King;
    Color color = Color::White;
    bool operator==(const Piece&) const = default;
};

std::string kindName(Kind kind); // "giraffe", "pawn of giraffes"
// One letter for a piece ("Z" for the giraffe, zurafa); a pawn is the letter of its piece and an apostrophe.
std::string kindCode(Kind kind);

// ---- Moves ----

// Where a piece moves from and to, which is all it takes to tell the legal moves in a position apart. Two of them land
// on the player's own pieces: the king changing places with one, and the waiting pawn of pawns coming down on one.
struct Move {
    std::uint8_t from = 0;
    std::uint8_t to = 0;
    constexpr bool isNull() const { return from == to; }
    bool operator==(const Move&) const = default;
};

std::string toText(Move move); // "f3f4", "a10c5"

class MoveList {
public:
    static constexpr int CAPACITY = 512;
    void push(Move m) {
        assert(size_ < CAPACITY);
        moves_[static_cast<std::size_t>(size_++)] = m;
    }
    int size() const { return size_; }
    bool empty() const { return size_ == 0; }
    void clear() { size_ = 0; }
    Move& operator[](int i) { return moves_[static_cast<std::size_t>(i)]; }
    Move operator[](int i) const { return moves_[static_cast<std::size_t>(i)]; }
    const Move* begin() const { return moves_.data(); }
    const Move* end() const { return moves_.data() + size_; }
    bool contains(Move move) const {
        for (const Move m : *this)
            if (m == move) return true;
        return false;
    }

private:
    std::array<Move, CAPACITY> moves_;
    int size_ = 0;
};

// ---- Positions ----

// The three arrangements in the old manuscripts, by their usual names.
enum class Setup : std::uint8_t { Masculine, Feminine, Third };
inline constexpr int NUM_SETUPS = 3;
std::string_view setupName(Setup setup);
std::optional<Setup> setupFromName(std::string_view name);

// The app calls a game drawn after this many half-moves without a capture or a pawn move. The old game had no such rule,
// but a computer would play on forever.
inline constexpr int QUIET_PLY_LIMIT = 200;

class Position {
public:
    static Position start(Setup setup = Setup::Masculine);

    std::optional<Piece> at(Square sq) const {
        const std::uint8_t cell = cells_[static_cast<std::size_t>(sq)];
        if (!cell) return std::nullopt;
        return Piece{kindOf(cell), colorOf(cell)};
    }
    Color sideToMove() const { return side_; }
    Setup setup() const { return setup_; }
    int quietPlies() const { return quiet_; }
    int moveNumber() const { return moveNumber_; }
    std::uint64_t hash() const { return hash_; }
    // Whether the side's king may still change places with one of its pieces, once a game.
    bool canSwapKing(Color c) const { return kingSwap_[static_cast<std::size_t>(c)]; }
    // Whether a king at the enemy citadel may still send another royal piece in instead of taking the draw.
    bool canSwapAtCitadel(Color c) const { return citadelSwap_[static_cast<std::size_t>(c)]; }
    // A king has just walked into the enemy citadel, which ends the game in a draw.
    bool citadelReached() const { return citadelReached_; }

    int royalCount(Color c) const;
    Square royalSquare(Color c, Kind royal) const { return royals_[static_cast<std::size_t>(c)][static_cast<int>(royal)]; }
    // Its last royal piece is attacked. With two or more, none of them has to be saved.
    bool inCheck(Color c) const;
    // The square inCheck() is about: the side's only royal piece, or NO_SQUARE if it has more.
    Square loneRoyal(Color c) const;
    // Could a piece of color `by` capture on sq, if an enemy stood there? Never true for a citadel.
    bool isAttacked(Square sq, Color by) const;
    // The pawn of pawns after its first trip: it can't move or be taken until it's put down somewhere.
    bool isWaitingPawn(Square sq) const;

    // The position after `move`, which must be legal but for possibly leaving the player's own king in check.
    Position after(Move move) const;
    Position afterNull() const; // passes the turn, for the search

    // Moves that may leave the player's last royal piece in check. Changing places with the king isn't among them: that
    // depends on being in check or stuck (see swapMoves).
    void pseudoMoves(MoveList& list, bool capturesOnly = false) const;
    void swapMoves(MoveList& list) const;
    // Exactly the legal moves.
    void legalMoves(MoveList& list) const;

    // One line of text: the ranks from 10 to 1, side to move, swaps still allowed, citadels (White's then Black's),
    // arrangement, half-moves without a capture or pawn move, move number. For saving games and sending them to another
    // app.
    std::string toText() const;
    // Throws std::invalid_argument, saying what's wrong, for bad text or a position that can't come up.
    static Position fromText(std::string_view text);

    bool operator==(const Position&) const = default;

private:
    using Cell = std::uint8_t; // 0 for an empty square, otherwise 1 + kind, plus 32 for Black
    static constexpr Cell makeCell(Kind k, Color c) {
        return static_cast<Cell>(1 + static_cast<int>(k) + (c == Color::Black ? 32 : 0));
    }
    static constexpr Kind kindOf(Cell cell) { return static_cast<Kind>((cell & 31) - 1); }
    static constexpr Color colorOf(Cell cell) { return cell & 32 ? Color::Black : Color::White; }

    Cell cell(Square sq) const { return cells_[static_cast<std::size_t>(sq)]; }
    void set(Square sq, Cell cell);
    void arrive(Square sq, Kind kind, Color c); // puts a pawn down, turning it into what the last rank makes of it
    void setRights(std::array<bool, 2>& rights, Color c, bool value);
    void passTurn();
    Square kingPawnHome(Color c) const; // where the pawn of kings starts
    // Whether a pawn of `kind` may step or take onto `rank`. The pawn of pawns' second trip ends on the pawn of kings'
    // square, so while something stands there it can't finish it.
    bool canStepOnto(Kind kind, Color c, int rank) const {
        return kind != Kind::PawnOfPawnsSecond || rank != lastRank(c) || !cell(kingPawnHome(c));
    }
    bool canBeTaken(Square sq, Color by) const;
    Kind highestRoyal(Color c) const;
    void pieceMoves(Square from, MoveList& list, bool capturesOnly) const;
    void placements(Square from, MoveList& list) const;
    bool canBePutDown(Square from, Square to) const;

    std::array<Cell, NUM_SQUARES> cells_{};
    std::array<std::array<Square, 3>, 2> royals_{{{NO_SQUARE, NO_SQUARE, NO_SQUARE}, {NO_SQUARE, NO_SQUARE, NO_SQUARE}}};
    std::array<bool, 2> kingSwap_{false, false};
    std::array<bool, 2> citadelSwap_{false, false};
    Color side_ = Color::White;
    Setup setup_ = Setup::Masculine;
    bool citadelReached_ = false;
    int quiet_ = 0;
    int moveNumber_ = 1;
    std::uint64_t hash_ = 0;
};

// ---- Notation ----

// "Zb6", "dxe5", "P@f4" for putting the waiting pawn down, "K~c2" for changing places, "c10=C" for a promotion, with
// + for check and # for the move that ends the game.
std::string toSan(const Position& position, Move move);
// The legal move that `text` names, in either notation.
std::optional<Move> parseMove(const Position& position, std::string_view text);

// ---- Games ----

// The same interface as ::Game, for the app.
class Game {
public:
    explicit Game(Setup setup = Setup::Masculine) : Game(Position::start(setup)) {}
    explicit Game(const Position& start);

    const Position& position() const { return positions_.back(); }
    // positions()[i] is the position after i moves.
    const std::vector<Position>& positions() const { return positions_; }
    const std::vector<Move>& moves() const { return moves_; }
    const std::vector<std::optional<int>>& moveTimes() const { return times_; }
    const MoveList& legalMoves() const { return legal_; }

    bool play(Move move, std::optional<int> thinkTimeMs = std::nullopt);
    void setMoveTime(std::size_t index, std::optional<int> thinkTimeMs);
    bool undo();
    void resign(Color loser);
    void agreeDraw();
    void timeout(Color loser);
    GameStatus status() const;

private:
    void refresh();

    std::vector<Position> positions_;
    std::vector<Move> moves_;
    std::vector<std::optional<int>> times_;
    MoveList legal_;
    std::optional<GameStatus> manualEnd_;
};

// ---- Files ----

// A PGN file with [Variant "Tamerlane"]. Other chess programs don't know this game, but the format is the usual one.
inline constexpr std::string_view VARIANT_TAG = "Tamerlane";
std::string toPgn(const Game& game, const PgnTags& tags, std::optional<TimeControl> timeControl = std::nullopt);
// Whether the text's first game is one of these.
bool isTamerlanePgn(std::string_view text);
struct SavedGame {
    Game game;
    PgnTags tags;
    // Whether the text has more than this game as toPgn would write it: another game after it, or comments.
    bool extras = false;
};
SavedGame parsePgn(std::string_view text); // throws PgnError

} // namespace tamerlane

#endif // CHESS_FROM_SCRATCH_TAMERLANE_H
