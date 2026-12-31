#include "paths.h"

#include <exception>

namespace fs = std::filesystem;

std::string pathToUtf8(const fs::path& path) {
    try {
        const std::u8string text = path.u8string();
        return std::string(text.begin(), text.end());
    } catch (const std::exception&) {
        // Windows allows file names that aren't valid UTF-16.
        std::string text;
        for (const auto c : path.native()) text += c >= 32 && c < 127 ? static_cast<char>(c) : '?';
        return text;
    }
}

fs::path pathFromUtf8(std::string_view text) {
    try {
        return fs::path(std::u8string(text.begin(), text.end()));
    } catch (const std::exception&) {
        return {};
    }
}
