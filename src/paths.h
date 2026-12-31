// File paths as UTF-8 text.
//
// The app's text is UTF-8 everywhere: SDL, Dear ImGui, PGN files and settings. std::filesystem::path's own conversions
// aren't on Windows, where path(std::string) and path::string() use the system's legacy code page: a name such as
// "対局.pgn" gets garbled one way and throws the other. So use these to turn a path into text, or text into a path.
#ifndef CHESS_FROM_SCRATCH_PATHS_H
#define CHESS_FROM_SCRATCH_PATHS_H

#include <filesystem>
#include <string>
#include <string_view>

// The path as UTF-8, with the system's own separators. Never throws for an odd file name: characters that can't be
// written in UTF-8 become '?'.
std::string pathToUtf8(const std::filesystem::path& path);

// The path a UTF-8 text names. Empty if the text isn't valid UTF-8 and the system can't use it as it is (Windows).
std::filesystem::path pathFromUtf8(std::string_view text);

#endif // CHESS_FROM_SCRATCH_PATHS_H
