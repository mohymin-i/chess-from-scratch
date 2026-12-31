#include "position_editor.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "game.h"

namespace {
constexpr char LETTERS[] = {'K', 'Q', 'k', 'q'};
constexpr CastlingRight RIGHTS[] = {WHITE_KINGSIDE, WHITE_QUEENSIDE, BLACK_KINGSIDE, BLACK_QUEENSIDE};
} // namespace

void PositionEditor::set(const Board& board) {
    for (int s = 0; s < NUM_SQUARES; ++s) pieces_[static_cast<std::size_t>(s)] = board.pieceAt(static_cast<Square>(s));
    sideToMove_ = board.sideToMove();
    chess960_ = board.isChess960();
    for (int i = 0; i < NUM_CASTLINGS; ++i) castling_[static_cast<std::size_t>(i)] = board.castlingRights() & RIGHTS[i];
    enPassant_ = board.enPassantSquare();
    halfmoveClock_ = board.halfmoveClock();
    fullmoveNumber_ = board.fullmoveNumber();
}

bool PositionEditor::setFen(std::string_view fen) {
    // Castling rights that only make sense in Chess960 are what tells its FENs apart.
    for (const bool chess960 : {false, true}) {
        try {
            set(Board::fromFen(fen, chess960));
            return true;
        } catch (const FenError&) {
        }
    }
    return false;
}

void PositionEditor::clear() {
    pieces_.fill(std::nullopt);
    sideToMove_ = Color::White;
    castling_.fill(false);
    enPassant_ = NO_SQUARE;
    halfmoveClock_ = 0;
    fullmoveNumber_ = 1;
}

void PositionEditor::place(Square square, std::optional<Piece> piece) {
    if (piece && piece->type == PieceType::King) {
        for (std::optional<Piece>& other : pieces_)
            if (other == piece) other.reset();
    }
    pieces_[square] = piece;
    halfmoveClock_ = 0; // counted towards a draw in the game this came from, which it's no longer part of
}

void PositionEditor::move(Square from, Square to) {
    if (from == to) return;
    const std::optional<Piece> piece = pieces_[from];
    place(from, std::nullopt);
    place(to, piece);
}

void PositionEditor::setSideToMove(Color color) {
    sideToMove_ = color;
    halfmoveClock_ = 0;
}

bool PositionEditor::canCastle(int right) const {
    const Color color = right < 2 ? Color::White : Color::Black;
    const int rank = color == Color::White ? 0 : 7;
    const bool kingside = right % 2 == 0;
    const Piece rook{PieceType::Rook, color};
    int king = -1;
    for (int file = 0; file < 8; ++file)
        if (at(makeSquare(file, rank)) == Piece{PieceType::King, color}) king = file;
    if (!chess960_) return king == 4 && at(makeSquare(kingside ? 7 : 0, rank)) == rook;
    // The king between its rooks, wherever they are.
    for (int file = kingside ? king + 1 : 0; king >= 0 && file < (kingside ? 8 : king); ++file)
        if (at(makeSquare(file, rank)) == rook) return true;
    return false;
}

std::vector<Square> PositionEditor::enPassantSquares() const {
    std::vector<Square> squares;
    const Color mover = opposite(sideToMove_); // of the pawn that was pushed
    const bool white = mover == Color::White;
    for (int file = 0; file < 8; ++file) {
        const Square start = makeSquare(file, white ? 1 : 6);
        const Square skipped = makeSquare(file, white ? 2 : 5);
        const int rank = white ? 3 : 4;
        if (at(start) || at(skipped) || at(makeSquare(file, rank)) != Piece{PieceType::Pawn, mover}) continue;
        const auto taker = [&](int f) {
            return f >= 0 && f < 8 && at(makeSquare(f, rank)) == Piece{PieceType::Pawn, sideToMove_};
        };
        if (taker(file - 1) || taker(file + 1)) squares.push_back(skipped);
    }
    return squares;
}

Square PositionEditor::enPassant() const {
    const std::vector<Square> possible = enPassantSquares();
    return std::find(possible.begin(), possible.end(), enPassant_) != possible.end() ? enPassant_ : NO_SQUARE;
}

std::string PositionEditor::fen() const {
    std::string out;
    for (int rank = 7; rank >= 0; --rank) {
        int empty = 0;
        const auto flush = [&] {
            if (empty > 0) out += std::to_string(empty);
            empty = 0;
        };
        for (int file = 0; file < 8; ++file) {
            if (const std::optional<Piece> piece = at(makeSquare(file, rank))) {
                flush();
                out += pieceToChar(*piece);
            } else {
                ++empty;
            }
        }
        flush();
        if (rank > 0) out += '/';
    }
    out += sideToMove_ == Color::White ? " w " : " b ";
    std::string rights;
    for (int i = 0; i < NUM_CASTLINGS; ++i)
        if (castling(i)) rights += LETTERS[i];
    out += rights.empty() ? "-" : rights;
    const Square skipped = enPassant();
    out += " " + (skipped == NO_SQUARE ? std::string("-") : squareToString(skipped));
    return out + " " + std::to_string(halfmoveClock_) + " " + std::to_string(fullmoveNumber_);
}

std::optional<Board> PositionEditor::board() const {
    try {
        return Board::fromFen(fen(), chess960_);
    } catch (const FenError&) {
        return std::nullopt;
    }
}

std::string PositionEditor::problem() const {
    try {
        const Game game(Board::fromFen(fen(), chess960_));
        const std::string side = sideToMove_ == Color::White ? "White" : "Black";
        switch (game.status().reason) {
            case GameEndReason::None: return "";
            case GameEndReason::Checkmate: return side + " is checkmated already";
            case GameEndReason::Stalemate: return side + " has no move: it's stalemate";
            case GameEndReason::InsufficientMaterial: return "Neither side has enough left to checkmate";
            default: return "The game is over in this position";
        }
    } catch (const FenError& e) {
        std::string why = e.what();
        if (why.starts_with("FEN: ")) why.erase(0, 5);
        if (!why.empty() && why[0] >= 'a' && why[0] <= 'z') why[0] = static_cast<char>(why[0] - 'a' + 'A');
        return why;
    }
}

void SetupInput::pressTray(Tool tool) {
    toolBefore_ = tool_;
    tool_ = tool;
    action_ = Action::FromTray;
    carried_ = tool;
    from_ = NO_SQUARE;
}

void SetupInput::pressBoard(PositionEditor& editor, Square square, bool takeAway) {
    if (takeAway || tool_) {
        paint_.reset();
        if (!takeAway && editor.at(square) != *tool_) paint_ = *tool_;
        editor.place(square, paint_);
        painted_ = square;
        action_ = Action::Paint;
    } else if (editor.at(square)) {
        action_ = Action::FromBoard;
        carried_ = editor.at(square);
        from_ = square;
    }
}

void SetupInput::hold(PositionEditor& editor, Square over) {
    if (action_ != Action::Paint || over == NO_SQUARE || over == painted_) return;
    // A quick hand gets further than the next square between two frames: the ones on the way count too.
    const int files = fileOf(over) - fileOf(painted_);
    const int ranks = rankOf(over) - rankOf(painted_);
    const int steps = std::max(std::abs(files), std::abs(ranks));
    const auto part = [&](int whole, int i) {
        return static_cast<int>(std::lround(static_cast<double>(whole * i) / steps));
    };
    for (int i = 1; i <= steps; ++i) {
        editor.place(makeSquare(fileOf(painted_) + part(files, i), rankOf(painted_) + part(ranks, i)), paint_);
    }
    painted_ = over;
}

void SetupInput::release(PositionEditor& editor, Square over) {
    if (action_ == Action::FromBoard) {
        if (over == NO_SQUARE) editor.place(from_, std::nullopt);
        else editor.move(from_, over);
    } else if (action_ == Action::FromTray) {
        if (over != NO_SQUARE) {
            // Dragged onto the board: just this one, and then it's back to what was in hand.
            editor.place(over, *tool_);
            tool_ = toolBefore_;
        } else if (toolBefore_ == tool_) {
            tool_.reset(); // a second click puts it back
        }
    }
    action_ = Action::None;
    carried_.reset();
    from_ = NO_SQUARE;
}
