// A game in progress: the current board plus everything needed for the rules that depend on history
// (threefold repetition) and for undo/redo. The GUI and the bots talk to this, not to Board directly.
#ifndef CHESS_FROM_SCRATCH_GAME_H
#define CHESS_FROM_SCRATCH_GAME_H

#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "board.h"
#include "move.h"
#include "movegen.h"

enum class GameResult : std::uint8_t { Ongoing, WhiteWins, BlackWins, Draw };

enum class GameEndReason : std::uint8_t {
    None,
    Checkmate,
    Stalemate,
    FiftyMoveRule,        // 100 half-moves with no capture or pawn move
    ThreefoldRepetition,  // the same position, with the same side to move and the same rights, three times
    InsufficientMaterial, // neither side can possibly checkmate
    Resignation,
    DrawAgreed,
    Timeout, // a clock ran out
    Citadel, // a king walked into the enemy citadel, in Tamerlane chess
};

// True for endings decided by the position itself (mate, stalemate, the draw rules), as opposed to a player
// resigning, agreeing a draw or running out of time.
constexpr bool isRuleEnding(GameEndReason reason) {
    return reason == GameEndReason::Checkmate || reason == GameEndReason::Stalemate ||
           reason == GameEndReason::FiftyMoveRule || reason == GameEndReason::ThreefoldRepetition ||
           reason == GameEndReason::InsufficientMaterial || reason == GameEndReason::Citadel;
}

struct GameStatus {
    GameResult result = GameResult::Ongoing;
    GameEndReason reason = GameEndReason::None;

    bool isOver() const { return result != GameResult::Ongoing; }
    bool operator==(const GameStatus&) const = default;
};

// True when no sequence of legal moves can end in checkmate: K v K, K + one minor piece v K, or only bishops
// left besides the kings and all of them on squares of the same color.
bool isInsufficientMaterial(const Board& board);

// True if `side` could checkmate the other king by some sequence of legal moves, however unlikely, which is what
// decides whether running out of time loses or draws (FIDE rule 6.9). A bare king never can. A lone knight can
// only with the opponent's own pieces boxing their king in, so it can against a rook, bishop, knight or pawn. A
// lone bishop (or bishops all on one color) can against a knight, a pawn or a bishop on the other color. Anything
// more can always. These are the same judgments Lichess makes.
bool hasMatingMaterial(const Board& board, Color side);

class Game {
public:
    Game() : Game(Board()) {}
    // An en passant square no pawn can actually capture on is dropped from the start position, the way
    // Board::makeMove never records one, so the start hashes like the same position reached later and
    // repetitions are counted correctly. Many programs write the square after every double push.
    explicit Game(const Board& start);

    const Board& board() const { return board_; }
    const Board& startingBoard() const { return start_; }
    const std::vector<Move>& moves() const { return moves_; }

    // Hashes of every position so far, oldest first, including the current one. Search uses this to spot
    // repetitions that reach back into the game.
    const std::vector<std::uint64_t>& positionHistory() const { return hashes_; }

    // Plays a move if it's legal and the game isn't over. Returns false (and changes nothing) otherwise.
    // Playing a move clears the redo list. thinkTimeMs is how long the player took, if known; it's kept with the
    // move (and saved to PGN) for clocks, analysis and later fair-play checks.
    bool play(Move move, std::optional<int> thinkTimeMs = std::nullopt);
    bool playUci(std::string_view uci, std::optional<int> thinkTimeMs = std::nullopt);

    // Nobody claims the draw on the board, so the game goes on. After a threefold repetition or 50 moves without a
    // capture or pawn move, the rules only let a player claim a draw. Here the game ends by itself, but in games played
    // elsewhere people do play on, and win or lose. This lasts until the next move or undo and changes no other ending.
    void playOn() { drawUnclaimed_ = true; }

    // Think time per move, parallel to moves(); nullopt where it wasn't recorded.
    const std::vector<std::optional<int>>& moveTimes() const { return times_; }
    // Records or corrects the think time of an already played move (PGN import uses this). Ignores bad indexes.
    void setMoveTime(std::size_t index, std::optional<int> thinkTimeMs);

    bool canUndo() const { return !moves_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    bool undo(); // also clears a resignation or agreed draw
    bool redo();

    void resign(Color loser);
    void agreeDraw();
    // `loser` ran out of time. That's a loss, unless the opponent has nothing left that could ever checkmate
    // (see hasMatingMaterial), which makes it a draw under the FIDE rules.
    void timeout(Color loser);

    // Computed fresh from the current position each time.
    GameStatus status() const;

    const MoveList& legalMoves() const { return legal_; }

    // How many times the current position has occurred, counting now.
    int repetitionCount() const;

private:
    void refresh(); // recompute legal moves after the board changes

    Board start_;
    Board board_;
    std::vector<Move> moves_;
    std::vector<UndoInfo> undos_;
    std::vector<std::uint64_t> hashes_;
    std::vector<std::optional<int>> times_;
    std::vector<std::pair<Move, std::optional<int>>> redo_;
    MoveList legal_;
    std::optional<GameStatus> manualEnd_; // resignation or agreed draw
    bool drawUnclaimed_ = false;          // see playOn()
};

#endif // CHESS_FROM_SCRATCH_GAME_H
