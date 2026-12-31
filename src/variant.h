// The games the app plays, and a game of any of them behind one interface, for code that only passes moves along
// (playing over the network) and doesn't care which board they're made on.
#ifndef CHESS_FROM_SCRATCH_VARIANT_H
#define CHESS_FROM_SCRATCH_VARIANT_H

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "game.h"
#include "tamerlane.h"

enum class Variant : std::uint8_t { Standard, Chess960, Tamerlane };
inline constexpr int NUM_VARIANTS = 3;

std::string_view variantName(Variant variant); // "Chess960", for people
std::string_view variantKey(Variant variant);  // "chess960", for files and messages
std::optional<Variant> variantFromKey(std::string_view key);

class AnyGame {
public:
    explicit AnyGame(const Game& game) : game_(game) {}
    explicit AnyGame(const tamerlane::Game& game) : game_(game) {}
    // `start` is a FEN or, for Tamerlane chess, a position from Position::toText(). nullopt if it isn't valid.
    static std::optional<AnyGame> create(Variant variant, std::string_view start);

    Variant variant() const;
    std::string startText() const;
    // Whether it began the way games of its kind do, rather than from a position someone set up or picked.
    bool usualStart() const;
    const Game* standard() const { return std::get_if<Game>(&game_); }
    const tamerlane::Game* tamerlane() const { return std::get_if<tamerlane::Game>(&game_); }

    Color sideToMove() const;
    int plies() const;
    GameStatus status() const;
    // Moves as "e2e4", "e7e8q" or "e1h1" (Chess960 castling). Returns false for one that isn't legal now.
    bool play(std::string_view move, std::optional<int> thinkMs = std::nullopt);
    std::vector<std::string> moves() const;
    bool undo();
    void resign(Color loser);
    void agreeDraw();
    void timeout(Color loser);

private:
    std::variant<Game, tamerlane::Game> game_;
};

#endif // CHESS_FROM_SCRATCH_VARIANT_H
