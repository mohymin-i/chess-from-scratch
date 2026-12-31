// A position being set up by hand: pieces put anywhere, whose move it is, and what's left of castling and en passant.
// This is the part that needs no graphics. It can hold anything while it's being edited, a board without kings too;
// Board::fromFen has the last word on whether it can be played.
#ifndef CHESS_FROM_SCRATCH_POSITION_EDITOR_H
#define CHESS_FROM_SCRATCH_POSITION_EDITOR_H

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "board.h"

class PositionEditor {
public:
    explicit PositionEditor(const Board& start) { set(start); }

    void set(const Board& board);
    // The position a FEN describes. False, changing nothing, if it isn't one that can be played.
    bool setFen(std::string_view fen);
    void clear(); // an empty board, White to move

    std::optional<Piece> at(Square square) const { return pieces_[square]; }
    // nullopt takes away what's there. A side has one king, so putting one down takes it from where it was.
    void place(Square square, std::optional<Piece> piece);
    void move(Square from, Square to);

    Color sideToMove() const { return sideToMove_; }
    void setSideToMove(Color color);

    // Castling rights go by their order in a FEN: KQkq, so White's kingside is 0 and Black's queenside 3.
    static constexpr int NUM_CASTLINGS = 4;
    // Whether the king and that rook are where they castle from.
    bool canCastle(int right) const;
    // Whether it's allowed. Remembered while the king or the rook is somewhere else, for when it's put back.
    bool castling(int right) const { return castling_[static_cast<std::size_t>(right)] && canCastle(right); }
    void setCastling(int right, bool allowed) { castling_[static_cast<std::size_t>(right)] = allowed; }

    // The squares a pawn may just have skipped over, where the side to move has a pawn to take it with.
    std::vector<Square> enPassantSquares() const;
    Square enPassant() const; // the one chosen, or NO_SQUARE
    void setEnPassant(Square square) { enPassant_ = square; }

    bool chess960() const { return chess960_; }
    std::string fen() const;
    // The position, or nullopt if it can't be played.
    std::optional<Board> board() const;
    // Why it can't be played on: "White has 0 kings instead of 1", or because the game would be over. Empty if it can.
    std::string problem() const;

    bool operator==(const PositionEditor&) const = default;

private:
    std::array<std::optional<Piece>, NUM_SQUARES> pieces_{};
    Color sideToMove_ = Color::White;
    std::array<bool, NUM_CASTLINGS> castling_{};
    Square enPassant_ = NO_SQUARE;
    bool chess960_ = false;
    int halfmoveClock_ = 0;
    int fullmoveNumber_ = 1;
};

// What the mouse does while a position is set up. Pieces are dragged around the board, off it to take them away, and
// onto it from the tray of pieces next to it. A piece clicked in the tray stays in hand: every click on the board puts
// one down, or takes the same one away, and holding the button does that all along the way.
class SetupInput {
public:
    using Tool = std::optional<Piece>; // a piece to put down, or nullopt for taking pieces away

    const std::optional<Tool>& tool() const { return tool_; }
    void dropTool() { tool_.reset(); }

    void pressTray(Tool tool);
    void pressBoard(PositionEditor& editor, Square square, bool takeAway); // `takeAway` for the right button
    void hold(PositionEditor& editor, Square over);                        // on every frame the button is down
    void release(PositionEditor& editor, Square over);                     // NO_SQUARE for anywhere off the board

    bool busy() const { return action_ != Action::None; }
    // The piece in the air, to draw at the mouse, and where on the board it's from: NO_SQUARE if it's from the tray.
    std::optional<Piece> carried() const { return carried_; }
    Square carriedFrom() const { return from_; }

private:
    enum class Action { None, FromTray, FromBoard, Paint };

    std::optional<Tool> tool_;
    std::optional<Tool> toolBefore_;
    Action action_ = Action::None;
    std::optional<Piece> carried_;
    Square from_ = NO_SQUARE;
    Tool paint_;
    Square painted_ = NO_SQUARE;
};

#endif // CHESS_FROM_SCRATCH_POSITION_EDITOR_H
