#include "variant.h"

#include <exception>

#include "chess960.h"

namespace {
constexpr std::string_view NAMES[NUM_VARIANTS] = {"Standard chess", "Chess960", "Tamerlane chess"};
constexpr std::string_view KEYS[NUM_VARIANTS] = {"standard", "chess960", "tamerlane"};
} // namespace

std::string_view variantName(Variant variant) { return NAMES[static_cast<int>(variant)]; }
std::string_view variantKey(Variant variant) { return KEYS[static_cast<int>(variant)]; }
std::optional<Variant> variantFromKey(std::string_view key) {
    for (int i = 0; i < NUM_VARIANTS; ++i)
        if (KEYS[i] == key) return static_cast<Variant>(i);
    return std::nullopt;
}

std::optional<AnyGame> AnyGame::create(Variant variant, std::string_view start) {
    try {
        if (variant == Variant::Tamerlane) return AnyGame(::tamerlane::Game(::tamerlane::Position::fromText(start)));
        return AnyGame(Game(Board::fromFen(start, variant == Variant::Chess960)));
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

Variant AnyGame::variant() const {
    if (!standard()) return Variant::Tamerlane;
    return standard()->startingBoard().isChess960() ? Variant::Chess960 : Variant::Standard;
}

std::string AnyGame::startText() const {
    return standard() ? standard()->startingBoard().toFen() : tamerlane()->positions().front().toText();
}

bool AnyGame::usualStart() const {
    if (const Game* game = standard()) {
        const Board& start = game->startingBoard();
        return start.isChess960() ? chess960Number(start).has_value() : start.toFen() == Board().toFen();
    }
    const ::tamerlane::Position& start = tamerlane()->positions().front();
    return start.toText() == ::tamerlane::Position::start(start.setup()).toText();
}

Color AnyGame::sideToMove() const {
    return standard() ? standard()->board().sideToMove() : tamerlane()->position().sideToMove();
}

int AnyGame::plies() const {
    return static_cast<int>(standard() ? standard()->moves().size() : tamerlane()->moves().size());
}

GameStatus AnyGame::status() const {
    return std::visit([](const auto& game) { return game.status(); }, game_);
}

bool AnyGame::play(std::string_view move, std::optional<int> thinkMs) {
    if (auto* game = std::get_if<Game>(&game_)) return game->playUci(move, thinkMs);
    auto& game = std::get<::tamerlane::Game>(game_);
    for (const ::tamerlane::Move m : game.legalMoves())
        if (::tamerlane::toText(m) == move) return game.play(m, thinkMs);
    return false;
}

std::vector<std::string> AnyGame::moves() const {
    std::vector<std::string> out;
    if (standard()) {
        for (const Move m : standard()->moves()) out.push_back(toUci(m));
    } else {
        for (const ::tamerlane::Move m : tamerlane()->moves()) out.push_back(::tamerlane::toText(m));
    }
    return out;
}

bool AnyGame::undo() {
    return std::visit([](auto& game) { return game.undo(); }, game_);
}
void AnyGame::resign(Color loser) {
    std::visit([loser](auto& game) { game.resign(loser); }, game_);
}
void AnyGame::agreeDraw() {
    std::visit([](auto& game) { game.agreeDraw(); }, game_);
}
void AnyGame::timeout(Color loser) {
    std::visit([loser](auto& game) { game.timeout(loser); }, game_);
}
