// Text sizes, in points before the interface size setting. Everything written in the interface uses one of these, so
// text of the same kind is the same size everywhere, and nothing is smaller than SMALL.
#ifndef CHESS_FROM_SCRATCH_TYPE_SCALE_H
#define CHESS_FROM_SCRATCH_TYPE_SCALE_H

namespace type {
inline constexpr float SMALL = 14;   // descriptions, badges, tabs and the status bar
inline constexpr float BODY = 16;    // everything that isn't one of the others
inline constexpr float HEADING = 19; // the headline of a card or a dialog
inline constexpr float CLOCK = 22;
inline constexpr float FIGURE = 30;  // a number that's the point of its card
inline constexpr float MARK = 12;    // only for a character or two on the board itself: coordinates, the evaluation
} // namespace type

#endif // CHESS_FROM_SCRATCH_TYPE_SCALE_H
