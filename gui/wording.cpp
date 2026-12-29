#include "wording.h"

#include <cstdio>
#include <cstdlib>

#include "search.h"

std::string verdictText(int whiteScore) {
    const std::string leader = whiteScore >= 0 ? "White" : "Black";
    if (search::isMateScore(whiteScore)) {
        const int moves = std::abs(search::mateInMoves(whiteScore));
        return moves == 0 ? "Checkmate" : leader + " mates in " + std::to_string(moves);
    }
    // Steps players will know: a third of a pawn is the first move's worth, and a minor piece is usually enough to win.
    const int lead = std::abs(whiteScore);
    if (lead < 30) return "Even";
    if (lead < 100) return leader + " is slightly better";
    if (lead < 300) return leader + " is better";
    return leader + " is winning";
}

std::string clockName(int initialMs, int incrementMs) {
    const int seconds = initialMs / 1000;
    std::string name = std::to_string(seconds / 60);
    if (seconds % 60) {
        char rest[8];
        std::snprintf(rest, sizeof rest, ":%02d", seconds % 60);
        name += rest;
    }
    return name + "+" + std::to_string(incrementMs / 1000);
}

std::string clockDescription(int initialMs, int incrementMs) {
    const auto count = [](int n, const char* what) { return std::to_string(n) + " " + what + (n == 1 ? "" : "s"); };
    const int seconds = initialMs / 1000;
    std::string text = seconds >= 60 ? count(seconds / 60, "minute") : "";
    if (seconds % 60 || seconds == 0) text += (text.empty() ? "" : " ") + count(seconds % 60, "second");
    text += " each";
    if (incrementMs >= 1000) text += ", plus " + count(incrementMs / 1000, "second") + " a move";
    return text;
}
