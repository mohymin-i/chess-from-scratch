#include "tamerlane_view.h"

#include <cctype>
#include <cmath>

using namespace tamerlane;

float TamerlaneGeometry::squareX(tamerlane::Square sq) const {
    const int column = tamerlane::fileOf(sq) + 1; // Black's citadel is file -1
    return x + static_cast<float>(flipped ? COLUMNS - 1 - column : column) * square;
}

float TamerlaneGeometry::squareY(tamerlane::Square sq) const {
    const int rank = tamerlane::rankOf(sq);
    return y + static_cast<float>(flipped ? rank : ROWS - 1 - rank) * square;
}

tamerlane::Square TamerlaneGeometry::squareAt(float px, float py) const {
    if (square <= 0 || px < x || py < y) return tamerlane::NO_SQUARE;
    int column = static_cast<int>((px - x) / square);
    int row = static_cast<int>((py - y) / square);
    if (column >= COLUMNS || row >= ROWS) return tamerlane::NO_SQUARE;
    if (flipped) column = COLUMNS - 1 - column;
    const int rank = flipped ? row : ROWS - 1 - row;
    const int file = column - 1;
    for (const tamerlane::Square citadel : {WHITE_CITADEL, BLACK_CITADEL}) {
        if (file == tamerlane::fileOf(citadel)) return rank == tamerlane::rankOf(citadel) ? citadel : tamerlane::NO_SQUARE;
    }
    return tamerlane::makeSquare(file, rank);
}

std::optional<tamerlane::Move> TamerlaneInput::tryMove(const tamerlane::MoveList& legal, tamerlane::Square to) {
    for (const tamerlane::Move m : legal) {
        if (m.from != selected_ || m.to != to) continue;
        reset();
        return m;
    }
    return std::nullopt;
}

std::optional<tamerlane::Move> TamerlaneInput::press(const Position& position, const tamerlane::MoveList& legal,
                                                     tamerlane::Square sq, bool canMove) {
    dragging_ = false;
    if (sq == tamerlane::NO_SQUARE || !canMove) {
        selected_ = tamerlane::NO_SQUARE;
        return std::nullopt;
    }
    if (selected_ != tamerlane::NO_SQUARE && sq != selected_) {
        if (const auto m = tryMove(legal, sq)) return m;
    }
    const std::optional<tamerlane::Piece> piece = position.at(sq);
    if (piece && piece->color == position.sideToMove()) {
        wasSelected_ = sq == selected_;
        selected_ = sq;
        dragging_ = true;
    } else {
        selected_ = tamerlane::NO_SQUARE;
    }
    return std::nullopt;
}

std::optional<tamerlane::Move> TamerlaneInput::release(const tamerlane::MoveList& legal, tamerlane::Square sq) {
    if (!dragging_) return std::nullopt;
    dragging_ = false;
    if (sq == selected_) {
        if (wasSelected_) selected_ = tamerlane::NO_SQUARE;
        wasSelected_ = false;
        return std::nullopt;
    }
    if (sq == tamerlane::NO_SQUARE) return std::nullopt; // dropped off the board: snap back
    return tryMove(legal, sq);
}

void TamerlaneInput::reset() {
    selected_ = tamerlane::NO_SQUARE;
    dragging_ = false;
    wasSelected_ = false;
}

std::string howItMoves(Kind kind) {
    switch (kind) {
        case Kind::King: return "One square in any direction. Once a game, when in check or stuck, it can change places with one of its pieces.";
        case Kind::Prince: return "Moves like the king, and has to be mated too.";
        case Kind::AdventitiousKing: return "Moves like the king, and has to be mated too. It alone may enter its own citadel.";
        case Kind::General: return "One square diagonally.";
        case Kind::Vizier: return "One square straight.";
        case Kind::Giraffe: return "One square diagonally, then three or more straight on. It can't jump.";
        case Kind::Picket: return "Any distance diagonally, but at least two squares. It can't jump.";
        case Kind::Knight: return "Two squares straight and one to the side, jumping over what's between.";
        case Kind::Rook: return "Any distance straight.";
        case Kind::Elephant: return "Jumps exactly two squares diagonally.";
        case Kind::Camel: return "Jumps three squares straight and one to the side.";
        case Kind::WarEngine: return "Jumps exactly two squares straight.";
        case Kind::PawnOfPawns:
            return "One square forward, taking diagonally. On the last rank it waits, and can come down later where it attacks two "
                   "pieces, or one that can't get away.";
        case Kind::PawnOfPawnsSecond:
            return "One square forward, taking diagonally. On the last rank it goes back to where the pawn of kings started.";
        case Kind::PawnOfPawnsThird:
            return "One square forward, taking diagonally. On the last rank it becomes an adventitious king.";
        default: break;
    }
    const std::string becomes = kindName(promotesTo(kind));
    const bool vowel = std::string("aeiou").find(becomes[0]) != std::string::npos;
    return "One square forward, taking diagonally. On the last rank it becomes " + std::string(vowel ? "an " : "a ") + becomes + ".";
}

std::string describePiece(const Position& position, tamerlane::Square sq) {
    const std::optional<tamerlane::Piece> piece = position.at(sq);
    if (!piece) return {};
    std::string name = kindName(piece->kind);
    name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    if (position.isWaitingPawn(sq)) {
        return name + ", waiting: it can't be taken, and comes down where it attacks two pieces, or one that can't get away.";
    }
    return name + ". " + howItMoves(piece->kind);
}
