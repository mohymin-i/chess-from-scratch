#include "movegen.h"

#include "attacks.h"

namespace {

constexpr PieceType PROMOTION_PIECES[] = {PieceType::Queen, PieceType::Knight, PieceType::Rook, PieceType::Bishop};

void addPromotions(MoveList& list, Square from, Square to, bool capture) {
    for (const PieceType type : PROMOTION_PIECES) list.push(Move(from, to, promotionFlag(type, capture)));
}

void generatePawnMoves(const Board& board, MoveList& list, GenType type) {
    const Color us = board.sideToMove();
    const Color them = opposite(us);
    const Bitboard pawns = board.pieces(us, PieceType::Pawn);
    const Bitboard enemies = board.occupancy(them);
    const Bitboard empty = ~board.occupancy();
    const int up = us == Color::White ? 8 : -8;
    const Bitboard lastRank = us == Color::White ? RANK_8 : RANK_1;
    const Bitboard doublePushRank = us == Color::White ? rankMask(3) : rankMask(4); // where a double push lands
    const bool noisy = type != GenType::Quiet;
    const bool quiet = type != GenType::Noisy;

    const auto shiftUp = [us](Bitboard b) { return us == Color::White ? b << 8 : b >> 8; };

    // Pushes. Promotions count as noisy even without a capture, because they change the material balance.
    const Bitboard single = shiftUp(pawns) & empty;
    for (Bitboard b = single & lastRank; b && noisy;) {
        const Square to = popLsb(b);
        addPromotions(list, static_cast<Square>(to - up), to, false);
    }
    if (quiet) {
        for (Bitboard b = single & ~lastRank; b;) {
            const Square to = popLsb(b);
            list.push(Move(static_cast<Square>(to - up), to));
        }
        for (Bitboard b = shiftUp(single) & empty & doublePushRank; b;) {
            const Square to = popLsb(b);
            list.push(Move(static_cast<Square>(to - 2 * up), to, MoveFlag::DoublePawnPush));
        }
    }

    if (!noisy) return;

    // Captures.
    for (Bitboard b = pawns; b;) {
        const Square from = popLsb(b);
        for (Bitboard targets = pawnAttacks(us, from) & enemies; targets;) {
            const Square to = popLsb(targets);
            if (squareBit(to) & lastRank) {
                addPromotions(list, from, to, true);
            } else {
                list.push(Move(from, to, MoveFlag::Capture));
            }
        }
    }

    // En passant: our pawns that attack the en passant square are exactly those a pawn of theirs on that square
    // would attack.
    const Square ep = board.enPassantSquare();
    if (ep != NO_SQUARE) {
        for (Bitboard b = pawns & pawnAttacks(them, ep); b;) list.push(Move(popLsb(b), ep, MoveFlag::EnPassant));
    }
}

void generatePieceMoves(const Board& board, MoveList& list, GenType type, PieceType pieceType) {
    const Color us = board.sideToMove();
    const Bitboard occupied = board.occupancy();
    Bitboard targetMask = 0;
    if (type != GenType::Quiet) targetMask |= board.occupancy(opposite(us));
    if (type != GenType::Noisy) targetMask |= ~occupied;

    for (Bitboard pieces = board.pieces(us, pieceType); pieces;) {
        const Square from = popLsb(pieces);
        for (Bitboard targets = pieceAttacks(pieceType, from, occupied) & targetMask; targets;) {
            const Square to = popLsb(targets);
            list.push(Move(from, to, (squareBit(to) & occupied) ? MoveFlag::Capture : MoveFlag::Quiet));
        }
    }
}

void generateCastling(const Board& board, MoveList& list) {
    const Color us = board.sideToMove();
    const Color them = opposite(us);
    const std::uint8_t rights = board.castlingRights();
    const bool white = us == Color::White;
    const std::uint8_t sides[] = {white ? WHITE_KINGSIDE : BLACK_KINGSIDE, white ? WHITE_QUEENSIDE : BLACK_QUEENSIDE};
    if (!(rights & (sides[0] | sides[1]))) return;

    const Bitboard occupied = board.occupancy();
    if (isSquareAttacked(board, kingSquare(board, us), them)) return; // can't castle out of check

    for (const bool kingside : {true, false}) {
        if (!(rights & sides[kingside ? 0 : 1])) continue;
        const CastlingSquares c = board.castlingSquares(us, kingside);
        const Bitboard kingPath = between(c.kingFrom, c.kingTo) | squareBit(c.kingTo);
        const Bitboard rookPath = between(c.rookFrom, c.rookTo) | squareBit(c.rookTo);
        // Nothing may stand in the way of either piece, apart from the other one.
        const Bitboard others = occupied & ~(squareBit(c.kingFrom) | squareBit(c.rookFrom));
        if ((kingPath | rookPath) & others) continue;
        // The king can't pass over an attacked square or land on one. The rook may.
        bool safe = true;
        for (Bitboard path = kingPath & ~squareBit(c.kingFrom); path && safe;) {
            safe = !isSquareAttacked(board, popLsb(path), them);
        }
        if (!safe) continue;
        if (board.isChess960()) {
            // The rook may have been shielding the king's new square from a rook or queen behind it.
            if (isSquareAttacked(board, c.kingTo, them, others | squareBit(c.kingTo) | squareBit(c.rookTo))) continue;
        }
        list.push(Move(c.kingFrom, board.isChess960() ? c.rookFrom : c.kingTo,
                       kingside ? MoveFlag::KingCastle : MoveFlag::QueenCastle));
    }
}

} // namespace

void generatePseudoLegal(const Board& board, MoveList& list, GenType type) {
    generatePawnMoves(board, list, type);
    for (const PieceType pieceType :
         {PieceType::Knight, PieceType::Bishop, PieceType::Rook, PieceType::Queen, PieceType::King}) {
        generatePieceMoves(board, list, type, pieceType);
    }
    if (type != GenType::Noisy) generateCastling(board, list);
}

bool isSquareAttacked(const Board& board, Square sq, Color by, Bitboard occupied) {
    // A pawn of `by` attacks sq exactly when a pawn of the other color on sq would attack it.
    if (pawnAttacks(opposite(by), sq) & board.pieces(by, PieceType::Pawn)) return true;
    if (knightAttacks(sq) & board.pieces(by, PieceType::Knight)) return true;
    if (kingAttacks(sq) & board.pieces(by, PieceType::King)) return true;
    const Bitboard queens = board.pieces(by, PieceType::Queen);
    if (bishopAttacks(sq, occupied) & (board.pieces(by, PieceType::Bishop) | queens) & occupied) return true;
    if (rookAttacks(sq, occupied) & (board.pieces(by, PieceType::Rook) | queens) & occupied) return true;
    return false;
}

Bitboard attackersTo(const Board& board, Square sq, Bitboard occupied) {
    Bitboard result = 0;
    for (const Color c : {Color::White, Color::Black}) {
        result |= pawnAttacks(opposite(c), sq) & board.pieces(c, PieceType::Pawn);
        result |= knightAttacks(sq) & board.pieces(c, PieceType::Knight);
        result |= kingAttacks(sq) & board.pieces(c, PieceType::King);
        const Bitboard queens = board.pieces(c, PieceType::Queen);
        result |= bishopAttacks(sq, occupied) & (board.pieces(c, PieceType::Bishop) | queens);
        result |= rookAttacks(sq, occupied) & (board.pieces(c, PieceType::Rook) | queens);
    }
    return result & occupied;
}

LegalityShortcut::LegalityShortcut(const Board& board, bool sideToMoveInCheck)
    : inCheck_(sideToMoveInCheck), king_(kingSquare(board, board.sideToMove())) {
    if (inCheck_) return;
    const Color us = board.sideToMove();
    const Color them = opposite(us);
    const Bitboard queens = board.pieces(them, PieceType::Queen);
    // Enemy sliders that would hit our king on an empty board; each one with exactly one piece in between, and that
    // piece ours, pins it.
    Bitboard snipers = (rookAttacks(king_, 0) & (board.pieces(them, PieceType::Rook) | queens)) |
                       (bishopAttacks(king_, 0) & (board.pieces(them, PieceType::Bishop) | queens));
    const Bitboard occupied = board.occupancy();
    while (snipers) {
        const Square sniper = popLsb(snipers);
        const Bitboard blockers = between(king_, sniper) & occupied;
        if (blockers && !(blockers & (blockers - 1)) && (blockers & board.occupancy(us))) {
            pinned_ |= blockers;
            pinLines_[lsb(blockers)] = line(king_, sniper);
        }
    }
}

bool isLegal(const Board& board, Move move) {
    Board copy = board;
    copy.makeMove(move);
    return !moverLeftInCheck(copy);
}

void generateLegal(const Board& board, MoveList& list) {
    MoveList pseudo;
    generatePseudoLegal(board, pseudo);
    const LegalityShortcut shortcut(board, inCheck(board));
    Board scratch = board;
    for (const Move move : pseudo) {
        if (shortcut.certainlyLegal(move)) {
            list.push(move);
            continue;
        }
        const UndoInfo undo = scratch.makeMove(move);
        if (!moverLeftInCheck(scratch)) list.push(move);
        scratch.unmakeMove(move, undo);
    }
}

std::uint64_t perft(Board& board, int depth) {
    if (depth == 0) return 1;
    MoveList moves;
    generatePseudoLegal(board, moves);
    const LegalityShortcut shortcut(board, inCheck(board));
    std::uint64_t nodes = 0;
    for (const Move move : moves) {
        const bool legal = shortcut.certainlyLegal(move);
        if (legal && depth == 1) {
            ++nodes; // a legal leaf: nothing to play
            continue;
        }
        const UndoInfo undo = board.makeMove(move);
        if (legal || !moverLeftInCheck(board)) nodes += depth == 1 ? 1 : perft(board, depth - 1);
        board.unmakeMove(move, undo);
    }
    return nodes;
}

std::vector<std::pair<Move, std::uint64_t>> perftDivide(Board& board, int depth) {
    std::vector<std::pair<Move, std::uint64_t>> result;
    if (depth < 1) return result;
    MoveList moves;
    generateLegal(board, moves);
    for (const Move move : moves) {
        const UndoInfo undo = board.makeMove(move);
        result.emplace_back(move, perft(board, depth - 1));
        board.unmakeMove(move, undo);
    }
    return result;
}
