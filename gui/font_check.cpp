#include "font_check.h"

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"

std::string checkFont(const std::string& data, std::vector<unsigned>& needed, std::vector<unsigned>& missing) {
    missing.clear();
    const auto* bytes = reinterpret_cast<const unsigned char*>(data.data());
    if (data.size() < 12) return "isn't a font file";
    const int offset = stbtt_GetFontOffsetForIndex(bytes, 0);
    if (offset < 0 || static_cast<std::size_t>(offset) >= data.size()) return "isn't a font file";
    stbtt_fontinfo info;
    if (!stbtt_InitFont(&info, bytes, offset)) return "isn't a font file this app can read";
    for (unsigned& c : needed) {
        if (stbtt_FindGlyphIndex(&info, static_cast<int>(c)) != 0) continue;
        if (c < 0x100 && stbtt_FindGlyphIndex(&info, static_cast<int>(0xF000 + c)) != 0) c += 0xF000;
        else missing.push_back(c);
    }
    return {};
}
