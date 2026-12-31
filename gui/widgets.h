// Small pieces of text the app's screens share. The rest of its widgets are members of App.
#ifndef CHESS_FROM_SCRATCH_WIDGETS_H
#define CHESS_FROM_SCRATCH_WIDGETS_H

#include <string>

#include "theme.h"

// The two sides in the evaluation bar and graph: the same in every theme, since they stand for the pieces.
inline constexpr ImVec4 WHITE_SHARE{0.93f, 0.93f, 0.92f, 1};
inline constexpr ImVec4 BLACK_SHARE{0.17f, 0.17f, 0.18f, 1};

// A tooltip that wraps, so a sentence doesn't stretch across the window.
void tip(const std::string& text);
// A short explanation under a control, smaller and quieter than the control itself.
void caption(const std::string& text, const Theme& t, float indent = 0);

#endif // CHESS_FROM_SCRATCH_WIDGETS_H
