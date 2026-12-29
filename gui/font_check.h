// Checks a font file before Dear ImGui loads it: ImGui asserts on a font it can't read, and draws a "missing"
// character for one the font doesn't have, where the app should say what's wrong.
#ifndef CHESS_FROM_SCRATCH_FONT_CHECK_H
#define CHESS_FROM_SCRATCH_FONT_CHECK_H

#include <string>
#include <vector>

// Is `data` a TrueType or OpenType font with all the characters in `needed`? Returns what's wrong with the file, or ""
// if it's fine. On success each character in `needed` becomes the one to ask the font for: a symbol font keeps "k" at
// U+F06B, say. Characters the font doesn't have are listed in `missing`.
std::string checkFont(const std::string& data, std::vector<unsigned>& needed, std::vector<unsigned>& missing);

#endif // CHESS_FROM_SCRATCH_FONT_CHECK_H
