// Small pieces of text the app's screens share. The rest of its widgets are members of App.
#ifndef CHESS_FROM_SCRATCH_WIDGETS_H
#define CHESS_FROM_SCRATCH_WIDGETS_H

#include <string>

#include "theme.h"

// A tooltip that wraps, so a sentence doesn't stretch across the window.
void tip(const std::string& text);
// A short explanation under a control, smaller and quieter than the control itself.
void caption(const std::string& text, const Theme& t, float indent = 0);

#endif // CHESS_FROM_SCRATCH_WIDGETS_H
