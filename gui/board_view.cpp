#include "board_view.h"

#include <algorithm>
#include <cstdlib>

#include "attacks.h"

namespace {
// Where castling with `move` takes the king, for the two ways moves say so: its own square there, or the rook's.
Square castlingLanding(Move move) {
    return makeSquare(fileOf(move.to()) > fileOf(move.from()) ? 6 : 2, rankOf(move.from()));
}
// Is it clear that a king put down on `to` means this castling move?
bool castlesTo(Move m, Square from, Square to) {
    return m.isCastle() && m.from() == from && castlingLanding(m) == to && std::abs(fileOf(from) - fileOf(to)) >= 2;
}
} // namespace

float BoardGeometry::squareX(Square sq) const {
    const int col = flipped ? 7 - fileOf(sq) : fileOf(sq);
    return x + col * squareSize();
}

float BoardGeometry::squareY(Square sq) const {
    const int row = flipped ? rankOf(sq) : 7 - rankOf(sq);
    return y + row * squareSize();
}

Square BoardGeometry::squareAt(float px, float py) const {
    if (size <= 0 || px < x || py < y || px >= x + size || py >= y + size) return NO_SQUARE;
    const int col = std::min(7, static_cast<int>((px - x) / squareSize()));
    const int row = std::min(7, static_cast<int>((py - y) / squareSize()));
    const int file = flipped ? 7 - col : col;
    const int rank = flipped ? row : 7 - row;
    return makeSquare(file, rank);
}

Bitboard MoveInput::targets(const MoveList& legal) const {
    Bitboard out = 0;
    if (selected_ == NO_SQUARE) return out;
    for (const Move m : legal) {
        if (m.from() == selected_) out |= squareBit(m.to());
        if (castlesTo(m, selected_, castlingLanding(m))) out |= squareBit(castlingLanding(m));
    }
    return out;
}

MoveInput::Outcome MoveInput::tryMove(const MoveList& legal, Square from, Square to) {
    const Move* found = nullptr;
    for (const Move& m : legal) {
        if ((m.from() == from && m.to() == to) || (!found && castlesTo(m, from, to))) found = &m;
    }
    if (!found) return Outcome::None;
    selected_ = NO_SQUARE;
    dragging_ = false;
    wasSelected_ = false;
    if (found->isPromotion()) {
        promotionFrom_ = from;
        promotionTo_ = to;
        return Outcome::NeedsPromotion;
    }
    move_ = *found;
    return Outcome::Move;
}

Bitboard premoveTargets(const Board& board, Square from) {
    const std::optional<Piece> piece = board.pieceAt(from);
    if (!piece) return 0;
    const Color us = piece->color;
    switch (piece->type) {
        case PieceType::Pawn: {
            const int forward = us == Color::White ? 8 : -8;
            const int rank = rankOf(from);
            Bitboard targets = pawnAttacks(us, from);
            const int one = static_cast<int>(from) + forward;
            if (one >= 0 && one < 64) targets |= squareBit(static_cast<Square>(one));
            if (rank == (us == Color::White ? 1 : 6)) targets |= squareBit(static_cast<Square>(one + forward));
            return targets;
        }
        case PieceType::Knight: return knightAttacks(from);
        case PieceType::Bishop: return bishopAttacks(from, 0);
        case PieceType::Rook: return rookAttacks(from, 0);
        case PieceType::Queen: return bishopAttacks(from, 0) | rookAttacks(from, 0);
        case PieceType::King: {
            Bitboard targets = kingAttacks(from);
            const int homeRank = us == Color::White ? 0 : 7;
            const std::uint8_t rights = board.castlingRights();
            if (board.isChess960()) {
                if (rights & (us == Color::White ? WHITE_KINGSIDE : BLACK_KINGSIDE)) {
                    targets |= squareBit(board.castlingSquares(us, true).rookFrom);
                }
                if (rights & (us == Color::White ? WHITE_QUEENSIDE : BLACK_QUEENSIDE)) {
                    targets |= squareBit(board.castlingSquares(us, false).rookFrom);
                }
                return targets;
            }
            if (from == makeSquare(4, homeRank)) {
                if (rights & (us == Color::White ? WHITE_KINGSIDE : BLACK_KINGSIDE)) {
                    targets |= squareBit(makeSquare(6, homeRank));
                }
                if (rights & (us == Color::White ? WHITE_QUEENSIDE : BLACK_QUEENSIDE)) {
                    targets |= squareBit(makeSquare(2, homeRank));
                }
            }
            return targets;
        }
    }
    return 0;
}

std::optional<Move> resolvePremove(const MoveList& legal, Square from, Square to) {
    for (const Move m : legal) {
        if (m.from() == from && m.to() == to && (!m.isPromotion() || m.promotionType() == PieceType::Queen)) return m;
    }
    return std::nullopt;
}

MoveInput::Outcome MoveInput::pressPremove(const Board& board, Color player, Square sq) {
    if (promotionPending()) return Outcome::None;
    dragging_ = false;
    if (sq == NO_SQUARE) {
        selected_ = NO_SQUARE;
        premoving_ = false;
        return Outcome::None;
    }
    if (premoving_ && selected_ != NO_SQUARE && sq != selected_) {
        const Outcome o = tryPremove(selected_, sq);
        if (o != Outcome::None) return o;
    }
    const std::optional<Piece> piece = board.pieceAt(sq);
    if (piece && piece->color == player) {
        wasSelected_ = premoving_ && sq == selected_;
        selected_ = sq;
        dragging_ = true;
        premoving_ = true;
        premoveTargets_ = premoveTargets(board, sq);
    } else {
        selected_ = NO_SQUARE;
        premoving_ = false;
    }
    return Outcome::None;
}

void MoveInput::carryOnAsMove(const Board& board) {
    const std::optional<Piece> piece = selected_ == NO_SQUARE ? std::nullopt : board.pieceAt(selected_);
    if (!piece || piece->color != board.sideToMove()) {
        reset();
        return;
    }
    premoving_ = false;
    premoveTargets_ = 0;
}

MoveInput::Outcome MoveInput::tryPremove(Square from, Square to) {
    if (!(premoveTargets_ & squareBit(to))) return Outcome::None;
    premoveFrom_ = from;
    premoveTo_ = to;
    selected_ = NO_SQUARE;
    dragging_ = false;
    premoving_ = false;
    return Outcome::Premove;
}

MoveInput::Outcome MoveInput::press(const Board& board, const MoveList& legal, Square sq, bool canMove) {
    if (promotionPending()) return Outcome::None; // the picker is open and takes the clicks
    dragging_ = false;
    premoving_ = false; // a piece picked up for a pre-move carries on as a normal move now
    if (sq == NO_SQUARE || !canMove) {
        selected_ = NO_SQUARE;
        return Outcome::None;
    }
    if (selected_ != NO_SQUARE && sq != selected_) {
        const Outcome o = tryMove(legal, selected_, sq);
        if (o != Outcome::None) return o;
    }
    const std::optional<Piece> piece = board.pieceAt(sq);
    if (piece && piece->color == board.sideToMove()) {
        wasSelected_ = sq == selected_;
        selected_ = sq;
        dragging_ = true;
    } else {
        selected_ = NO_SQUARE;
    }
    return Outcome::None;
}

MoveInput::Outcome MoveInput::release(const MoveList& legal, Square sq) {
    if (!dragging_) return Outcome::None;
    dragging_ = false;
    if (sq == selected_) {
        // A click on the piece: the first selects it, a second one deselects it.
        if (wasSelected_) selected_ = NO_SQUARE;
        wasSelected_ = false;
        return Outcome::None;
    }
    if (sq == NO_SQUARE) return Outcome::None; // dropped off the board: snap back
    return premoving_ ? tryPremove(selected_, sq) : tryMove(legal, selected_, sq);
}

MoveInput::Outcome MoveInput::choosePromotion(const MoveList& legal, PieceType type) {
    if (!promotionPending()) return Outcome::None;
    for (const Move m : legal) {
        if (m.from() == promotionFrom_ && m.to() == promotionTo_ && m.isPromotion() && m.promotionType() == type) {
            move_ = m;
            cancelPromotion();
            return Outcome::Move;
        }
    }
    return Outcome::None;
}

void MoveInput::cancelPromotion() { promotionFrom_ = promotionTo_ = NO_SQUARE; }

void MoveInput::reset() {
    selected_ = NO_SQUARE;
    dragging_ = false;
    premoving_ = false;
    wasSelected_ = false;
    cancelPromotion();
}

ConfirmButtons confirmButtons(const BoardGeometry& g, Square to) {
    return confirmButtons(g.x, g.y, g.size, g.squareSize(), g.squareX(to), g.squareY(to));
}

ConfirmButtons confirmButtons(float boardX, float boardY, float boardWidth, float sq, float squareX, float squareY) {
    ConfirmButtons b;
    b.radius = sq * 0.36f;
    const float apart = sq * 0.42f;  // from the middle of the pair to each center
    const float margin = sq * 0.06f; // to the board's edge and to the destination square
    const float edge = apart + b.radius + margin;
    const float middle = std::clamp(squareX + sq / 2, boardX + edge, boardX + boardWidth - edge);
    b.acceptX = middle - apart;
    b.cancelX = middle + apart;
    const float top = squareY;
    const bool topRow = top < boardY + sq / 2;
    b.y = topRow ? top + sq + margin + b.radius : top - margin - b.radius;
    return b;
}

ConfirmButtons::Hit ConfirmButtons::hit(float px, float py) const {
    const auto inside = [&](float cx) {
        const float dx = px - cx;
        const float dy = py - y;
        return dx * dx + dy * dy <= radius * radius;
    };
    if (inside(acceptX)) return Hit::Accept;
    if (inside(cancelX)) return Hit::Cancel;
    return Hit::None;
}

std::array<int, 5> capturedPieces(std::span<const Board> positions, Color color) {
    std::array<int, 5> captured{};
    for (std::size_t i = 1; i < positions.size(); ++i) {
        if (positions[i - 1].sideToMove() == color) continue; // own moves only change these counts by promoting
        for (std::size_t t = 0; t < captured.size(); ++t) {
            const auto type = static_cast<PieceType>(t);
            captured[t] += popCount(positions[i - 1].pieces(color, type)) - popCount(positions[i].pieces(color, type));
        }
    }
    return captured;
}

int materialBalance(const Board& board) {
    constexpr int VALUE[5] = {1, 3, 3, 5, 9};
    int total = 0;
    for (int t = 0; t < 5; ++t) {
        const auto type = static_cast<PieceType>(t);
        total += VALUE[t] * (popCount(board.pieces(Color::White, type)) - popCount(board.pieces(Color::Black, type)));
    }
    return total;
}
