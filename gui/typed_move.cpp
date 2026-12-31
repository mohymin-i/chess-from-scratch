#include "typed_move.h"

#include <algorithm>
#include <vector>

#include "movegen.h"
#include "san.h"

namespace {
char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
char upper(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; }

std::string lowercase(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), lower);
    return text;
}

// Without any of these characters.
std::string without(std::string_view text, std::string_view unwanted) {
    std::string out;
    for (const char c : text)
        if (unwanted.find(c) == std::string_view::npos) out += c;
    return out;
}

// "Nbd2 or Nfd2", "R1e1, R8e1 or Rce1".
std::string either(const std::vector<std::string>& names) {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i > 0) out += i + 1 == names.size() ? " or " : ", ";
        out += names[i];
    }
    return out;
}

std::string notHere(const std::string& text) { return text + " isn't possible here"; }

const std::string NOT_A_MOVE = "Type a move like e4, Nf3 or O-O";
} // namespace

TypedMove<Move> readTypedMove(const Board& board, std::string_view typed) {
    const std::string text = without(typed, " \t+#!?");
    if (text.empty()) return {std::nullopt, NOT_A_MOVE};
    MoveList legal;
    generateLegal(board, legal);

    // Castling: any way of writing two or three O's, or zeros.
    const std::string bare = without(lowercase(text), "-");
    if (bare == "oo" || bare == "00" || bare == "ooo" || bare == "000") {
        const std::string castling = bare.size() == 2 ? "O-O" : "O-O-O";
        if (const std::optional<Move> move = moveFromSan(board, castling)) return {move, ""};
        return {std::nullopt, notHere(castling)};
    }
    // The two squares.
    if (const std::optional<Move> move = moveFromUci(board, bare); move && legal.contains(*move)) return {move, ""};
    // As it would be in a file, and then with a capital for the piece.
    if (const std::optional<Move> move = moveFromSan(board, text)) return {move, ""};
    std::string capital = lowercase(text);
    std::optional<PieceType> piece;
    if (std::string_view("nbrqk").find(capital[0]) != std::string_view::npos) {
        piece = pieceFromChar(capital[0])->type;
        capital[0] = upper(capital[0]);
    }
    if (const std::optional<Move> move = moveFromSan(board, capital)) return {move, ""};

    // No such move, or more than one. The square it goes to is the last one named.
    std::size_t at = std::string::npos;
    for (std::size_t i = 0; i + 1 < bare.size(); ++i)
        if (squareFromString(std::string_view(bare).substr(i, 2)) != NO_SQUARE) at = i;
    if (at == std::string::npos) return {std::nullopt, NOT_A_MOVE};
    const Square to = squareFromString(std::string_view(bare).substr(at, 2));
    const Square from = at >= 2 ? squareFromString(std::string_view(bare).substr(at - 2, 2)) : NO_SQUARE;
    std::vector<std::string> could;
    bool promotes = false;
    for (const Move m : legal) {
        if (m.to() != to || m.isCastle()) continue;
        if (from != NO_SQUARE ? m.from() != from : board.pieceAt(m.from())->type != piece.value_or(PieceType::Pawn)) {
            continue;
        }
        promotes |= m.isPromotion();
        could.push_back(toSan(board, m));
    }
    if (promotes) return {std::nullopt, "Say what it becomes, as in " + squareToString(to) + "=Q"};
    if (could.size() > 1) return {std::nullopt, "That could be " + either(could)};
    return {std::nullopt, notHere(from == NO_SQUARE ? capital : text)};
}

TypedMove<tamerlane::Move> readTypedMove(const tamerlane::Position& position, std::string_view typed) {
    constexpr std::string_view MARKS = " \t+#!?x=~@-";
    const std::string text = without(typed, MARKS);
    if (text.empty()) return {std::nullopt, "Type a move like f4, or f3f4"};
    tamerlane::MoveList legal;
    position.legalMoves(legal);
    for (const tamerlane::Move m : legal)
        if (tamerlane::toText(m) == lowercase(text)) return {m, ""};
    // By name: capitals and all if that settles it, otherwise without them.
    for (const bool exact : {true, false}) {
        std::vector<std::string> could;
        std::optional<tamerlane::Move> found;
        for (const tamerlane::Move m : legal) {
            const std::string san = tamerlane::toSan(position, m);
            const std::string name = without(san, MARKS);
            if (exact ? name != text : lowercase(name) != lowercase(text)) continue;
            found = m;
            could.push_back(san);
        }
        if (could.size() == 1) return {found, ""};
        if (could.size() > 1) return {std::nullopt, "That could be " + either(could)};
    }
    return {std::nullopt, notHere(text)};
}
