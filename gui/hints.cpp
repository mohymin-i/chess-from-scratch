#include "hints.h"

#include <algorithm>
#include <charconv>

const Move* Hints::find(std::uint64_t position) const {
    for (const auto& [key, move] : given_) {
        if (key == position) return &move;
    }
    return nullptr;
}

bool Hints::ask(std::uint64_t position) {
    if (!find(position)) return false;
    step_ = step(position) == Step::None ? Step::Piece : Step::Move;
    shownFor_ = position;
    return true;
}

void Hints::give(std::uint64_t position, Move move) {
    if (!find(position)) {
        if (left() <= 0) return;
        ++used_;
        given_.emplace_back(position, move);
    }
    shownFor_ = position;
    step_ = Step::Piece;
}

Move Hints::move(std::uint64_t position) const {
    const Move* m = step(position) == Step::None ? nullptr : find(position);
    return m ? *m : Move();
}

bool Hints::gave(std::uint64_t position, Move move) const {
    const Move* m = find(position);
    return m && *m == move;
}

void Hints::restore(std::string_view used) {
    *this = Hints();
    int n = 0;
    const auto [end, ec] = std::from_chars(used.data(), used.data() + used.size(), n);
    if (end != used.data() + used.size()) return;
    if (ec == std::errc()) used_ = std::clamp(n, 0, PER_GAME);
}
