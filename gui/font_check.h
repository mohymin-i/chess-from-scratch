// Checks a font file before ImGui loads it: ImGui asserts on a broken font, and can't say which characters are
// missing. Uses a private copy of the stb_truetype library that ships with ImGui.
#ifndef CHESS_FROM_SCRATCH_FONT_CHECK_H
#define CHESS_FROM_SCRATCH_FONT_CHECK_H

#include <string>
#include <vector>

// Empty if `data` is a usable TrueType/OpenType font with every code point in `needed`; otherwise what's wrong.
// `missing` gets the code points the font doesn't have.
std::string checkFont(const std::string& data, const std::vector<unsigned>& needed, std::vector<unsigned>& missing);

#endif // CHESS_FROM_SCRATCH_FONT_CHECK_H
