#include "piece_renderer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

#ifdef CHESS_HAS_SDL_IMAGE
#include <SDL3_image/SDL_image.h>
#endif

#include "font_check.h"
#include "imgui_internal.h" // ImTextCharFromUtf8
#include "pieces.h"
#include "savegame.h"

namespace {

constexpr float FONT_REFERENCE_SIZE = 64.0f;
constexpr long UNUSED_FRAMES = 600; // a size not drawn for this long (about 10 s at 60 fps) is freed

std::string lowerExtension(const std::filesystem::path& p) {
    std::string e = p.extension().string();
    for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e;
}

unsigned firstCodePoint(const std::string& s) {
    if (s.empty()) return 0;
    unsigned c = 0;
    ImTextCharFromUtf8(&c, s.data(), s.data() + s.size());
    return c;
}

std::string hexCodePoint(unsigned c) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "U+%04X", c);
    return buffer;
}

ImU32 colorWithAlpha(const ImVec4& color, float alpha) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(color.x, color.y, color.z, color.w * alpha));
}

} // namespace

PieceRenderer::PieceRenderer(SDL_Renderer* renderer) : renderer_(renderer) {}

PieceRenderer::~PieceRenderer() {
    for (auto& [key, loaded] : sets_) freeLoaded(loaded);
}

bool PieceRenderer::canLoadImages() {
#ifdef CHESS_HAS_SDL_IMAGE
    return true;
#else
    return false;
#endif
}

void PieceRenderer::freeLoaded(Loaded& loaded) {
    for (auto& [px, sized] : loaded.sizes) {
        for (Texture& t : sized.pieces) {
            if (t.texture) SDL_DestroyTexture(t.texture);
        }
    }
    loaded.sizes.clear();
    for (SDL_Surface*& s : loaded.raster) {
        if (s) SDL_DestroySurface(s);
        s = nullptr;
    }
    // Fonts stay in ImGui's atlas: they're small, and removing one that a draw list still uses would crash.
}

void PieceRenderer::reload() {
    for (auto& [key, loaded] : sets_) {
        freeLoaded(loaded);
    }
    sets_.clear(); // read again on next use; fonts_ keeps the fonts already in ImGui's atlas
}

const std::vector<std::string>& PieceRenderer::prepare(const PieceSet& set) { return load(set).problems; }

const std::vector<std::string>& PieceRenderer::warnings(const PieceSet& set) { return load(set).warnings; }

PieceRenderer::Loaded& PieceRenderer::load(const PieceSet& set) {
    const std::string key = set.kind == PieceSetKind::BuiltIn ? std::string("builtin") : set.folder.string();
    if (const auto it = sets_.find(key); it != sets_.end()) return it->second;
    Loaded& loaded = sets_[key];
    loaded.kind = set.kind;
    loaded.problems = set.problems;
    if (!loaded.problems.empty()) return loaded;
    switch (set.kind) {
        case PieceSetKind::BuiltIn: break;
        case PieceSetKind::Images: loadImages(set, loaded); break;
        case PieceSetKind::Sprite: loadSprite(set, loaded); break;
        case PieceSetKind::Font: loadFont(set, loaded); break;
    }
    if (!loaded.problems.empty()) freeLoaded(loaded);
    return loaded;
}

void PieceRenderer::storeRaster(Loaded& loaded, int index, SDL_Surface* surface, const std::string& name) {
    SDL_Surface* rgba = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32);
    const bool hadAlpha = SDL_ISPIXELFORMAT_ALPHA(surface->format);
    SDL_DestroySurface(surface);
    if (!rgba) {
        loaded.problems.push_back("Couldn't convert " + name + ": " + SDL_GetError());
        return;
    }
    if (rgba->w != rgba->h) {
        loaded.warnings.push_back(name + " isn't square (" + std::to_string(rgba->w) + " x " +
                                  std::to_string(rgba->h) + "), so it's centered on its square");
    }
    bool transparent = false;
    if (hadAlpha && SDL_LockSurface(rgba)) {
        for (int y = 0; y < rgba->h && !transparent; ++y) {
            const auto* row = static_cast<const Uint8*>(rgba->pixels) + static_cast<std::ptrdiff_t>(y) * rgba->pitch;
            for (int x = 0; x < rgba->w; ++x) {
                if (row[x * 4 + 3] < 250) {
                    transparent = true;
                    break;
                }
            }
        }
        SDL_UnlockSurface(rgba);
    }
    if (!transparent) loaded.warnings.push_back(name + " has no transparency, so it hides the square under it");
    // Premultiplied alpha, so scaling down doesn't leave dark fringes around the edges.
    SDL_PremultiplySurfaceAlpha(rgba, false);
    loaded.raster[index] = rgba;
    loaded.aspect[index] = static_cast<float>(rgba->w) / static_cast<float>(std::max(1, rgba->h));
}

void PieceRenderer::loadImages(const PieceSet& set, Loaded& loaded) {
#ifdef CHESS_HAS_SDL_IMAGE
    for (int i = 0; i < 12; ++i) {
        const std::filesystem::path& path = set.files[i];
        const std::string name = path.filename().string();
        const std::optional<std::string> bytes = readWholeFile(path);
        if (!bytes) {
            loaded.problems.push_back("Couldn't read " + name);
            continue;
        }
        SDL_IOStream* io = SDL_IOFromConstMem(bytes->data(), bytes->size());
        if (lowerExtension(path) == ".svg") {
            // Kept as text and rasterized at each size it's drawn at. Load it once now to check it and get its shape.
            SDL_Surface* probe = io ? IMG_LoadSVG_IO(io) : nullptr;
            if (io) SDL_CloseIO(io);
            if (!probe || probe->w <= 0 || probe->h <= 0) {
                loaded.problems.push_back(name + " isn't an SVG this app can read");
                if (probe) SDL_DestroySurface(probe);
                continue;
            }
            loaded.aspect[i] = static_cast<float>(probe->w) / static_cast<float>(probe->h);
            if (probe->w != probe->h) {
                loaded.warnings.push_back(name + " isn't square, so it's centered on its square");
            }
            SDL_DestroySurface(probe);
            loaded.svg[i] = *bytes;
        } else {
            SDL_Surface* surface = io ? IMG_Load_IO(io, true) : nullptr;
            if (!surface) {
                loaded.problems.push_back(name + " isn't an image this app can read");
                continue;
            }
            storeRaster(loaded, i, surface, name);
        }
    }
#else
    (void)set;
    loaded.problems.push_back("This copy of the app was built without SDL3_image, so it can't load image files");
#endif
}

void PieceRenderer::loadSprite(const PieceSet& set, Loaded& loaded) {
#ifdef CHESS_HAS_SDL_IMAGE
    const std::string name = set.file.filename().string();
    SDL_Surface* sheet = nullptr;
    if (lowerExtension(set.file) == ".svg") {
        // A vector sheet is rasterized once, big enough for any board.
        const std::optional<std::string> bytes = readWholeFile(set.file);
        SDL_IOStream* io = bytes ? SDL_IOFromConstMem(bytes->data(), bytes->size()) : nullptr;
        sheet = io ? IMG_LoadSizedSVG_IO(io, 6 * 256, 0) : nullptr;
        if (io) SDL_CloseIO(io);
    } else {
        sheet = IMG_Load(set.file.string().c_str());
    }
    if (!sheet) {
        loaded.problems.push_back(name + " isn't an image this app can read");
        return;
    }
    if (sheet->w % 6 != 0 || sheet->h % 2 != 0) {
        loaded.warnings.push_back(name + " is " + std::to_string(sheet->w) + " x " + std::to_string(sheet->h) +
                                  ", which doesn't divide evenly into 6 columns and 2 rows");
    }
    const int cellW = sheet->w / 6;
    const int cellH = sheet->h / 2;
    if (cellW < 8 || cellH < 8) {
        loaded.problems.push_back(name + " is too small to cut into 12 pieces");
        SDL_DestroySurface(sheet);
        return;
    }
    SDL_SetSurfaceBlendMode(sheet, SDL_BLENDMODE_NONE);
    for (int row = 0; row < 2; ++row) {
        const Color color = (row == 0) == set.whiteOnTop ? Color::White : Color::Black;
        for (int col = 0; col < 6; ++col) {
            SDL_Surface* cell = SDL_CreateSurface(cellW, cellH, SDL_PIXELFORMAT_RGBA32);
            const SDL_Rect from{col * cellW, row * cellH, cellW, cellH};
            if (!cell || !SDL_BlitSurface(sheet, &from, cell, nullptr)) {
                loaded.problems.push_back("Couldn't cut " + name + ": " + SDL_GetError());
                if (cell) SDL_DestroySurface(cell);
                continue;
            }
            const Piece piece{set.columns[col], color};
            // Only warn about the sheet as a whole, not about each of its twelve cells.
            const std::size_t before = loaded.warnings.size();
            storeRaster(loaded, pieceSetIndex(piece), cell, name);
            loaded.warnings.resize(before);
        }
    }
    SDL_DestroySurface(sheet);
#else
    (void)set;
    loaded.problems.push_back("This copy of the app was built without SDL3_image, so it can't load image files");
#endif
}

void PieceRenderer::loadFont(const PieceSet& set, Loaded& loaded) {
    const std::string name = set.file.filename().string();
    const std::optional<std::string> bytes = readWholeFile(set.file);
    if (!bytes) {
        loaded.problems.push_back("Couldn't read " + name);
        return;
    }
    std::vector<unsigned> needed;
    for (int i = 0; i < 12; ++i) {
        for (const std::string* s : {&set.fills[i], &set.glyphs[i]}) {
            if (const unsigned c = firstCodePoint(*s)) needed.push_back(c);
        }
    }
    std::vector<unsigned> missing;
    if (const std::string error = checkFont(*bytes, needed, missing); !error.empty()) {
        loaded.problems.push_back(name + " " + error);
        return;
    }
    if (!missing.empty()) {
        std::sort(missing.begin(), missing.end());
        missing.erase(std::unique(missing.begin(), missing.end()), missing.end());
        std::string list;
        for (const unsigned c : missing) list += (list.empty() ? "" : ", ") + hexCodePoint(c);
        loaded.problems.push_back(name + " has no character for " + list);
        return;
    }
    if (const auto it = fonts_.find(set.file.string()); it != fonts_.end()) {
        loaded.font = it->second;
        return;
    }
    // ImGui keeps the data for as long as the atlas lives, and frees it.
    void* copy = IM_ALLOC(bytes->size());
    std::memcpy(copy, bytes->data(), bytes->size());
    ImFontConfig config;
    std::snprintf(config.Name, sizeof config.Name, "%s", set.name.c_str());
    loaded.font = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(copy, static_cast<int>(bytes->size()), 0.0f, &config);
    if (!loaded.font) loaded.problems.push_back("Couldn't load " + name);
    else fonts_[set.file.string()] = loaded.font;
}

void PieceRenderer::measureFont(const PieceSet& set, Loaded& loaded) {
    // All pieces share the font's baseline, so they're centered vertically as a group (a pawn sits lower than a
    // king, as it should) and each one horizontally on its own.
    ImFontBaked* baked = loaded.font->GetFontBaked(FONT_REFERENCE_SIZE);
    float top = 1e9f, bottom = -1e9f, widest = 0;
    for (int i = 0; i < 12; ++i) {
        float x0 = 1e9f, x1 = -1e9f;
        for (const std::string* s : {&set.fills[i], &set.glyphs[i]}) {
            const unsigned c = firstCodePoint(*s);
            if (!c) continue;
            const ImFontGlyph* g = baked->FindGlyph(static_cast<ImWchar>(c));
            if (!g) continue;
            x0 = std::min(x0, g->X0);
            x1 = std::max(x1, g->X1);
            top = std::min(top, g->Y0);
            bottom = std::max(bottom, g->Y1);
        }
        if (x1 > x0) {
            loaded.fontCenterX[i] = (x0 + x1) / 2;
            widest = std::max(widest, x1 - x0);
        }
    }
    loaded.fontExtent = std::max({bottom - top, widest, 1.0f});
    loaded.fontCenterY = (top + bottom) / 2;
    loaded.fontMeasured = true;
}

PieceRenderer::Texture& PieceRenderer::texture(Loaded& loaded, int index, int pixels) {
    Sized& sized = loaded.sizes[pixels];
    sized.lastUsed = frame_;
    Texture& t = sized.pieces[index];
    if (t.texture) return t;
#ifdef CHESS_HAS_SDL_IMAGE
    const float aspect = loaded.aspect[index] > 0 ? loaded.aspect[index] : 1.0f;
    const int w = aspect >= 1 ? pixels : std::max(1, static_cast<int>(std::lround(pixels * aspect)));
    const int h = aspect >= 1 ? std::max(1, static_cast<int>(std::lround(pixels / aspect))) : pixels;
    SDL_Surface* surface = nullptr;
    if (!loaded.svg[index].empty()) {
        SDL_IOStream* io = SDL_IOFromConstMem(loaded.svg[index].data(), loaded.svg[index].size());
        SDL_Surface* drawn = io ? IMG_LoadSizedSVG_IO(io, w, h) : nullptr;
        if (io) SDL_CloseIO(io);
        if (drawn) {
            surface = SDL_ConvertSurface(drawn, SDL_PIXELFORMAT_RGBA32);
            SDL_DestroySurface(drawn);
            if (surface) SDL_PremultiplySurfaceAlpha(surface, false);
        }
    } else if (SDL_Surface* source = loaded.raster[index]) {
        // Halve repeatedly, then make the last step: one big linear step would skip most of the source pixels and
        // look grainy.
        surface = SDL_DuplicateSurface(source);
        while (surface && surface->w >= 2 * w && surface->h >= 2 * h) {
            SDL_Surface* half = SDL_ScaleSurface(surface, surface->w / 2, surface->h / 2, SDL_SCALEMODE_LINEAR);
            SDL_DestroySurface(surface);
            surface = half;
        }
        if (surface && (surface->w != w || surface->h != h)) {
            SDL_Surface* exact = SDL_ScaleSurface(surface, w, h, SDL_SCALEMODE_LINEAR);
            SDL_DestroySurface(surface);
            surface = exact;
        }
    }
    if (surface) {
        t.texture = SDL_CreateTextureFromSurface(renderer_, surface);
        t.width = surface->w;
        t.height = surface->h;
        SDL_DestroySurface(surface);
        if (t.texture) {
            SDL_SetTextureBlendMode(t.texture, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
            SDL_SetTextureScaleMode(t.texture, SDL_SCALEMODE_LINEAR);
        }
    }
#else
    (void)index;
    (void)pixels;
#endif
    return t;
}

void PieceRenderer::beginFrame() {
    ++frame_;
    for (auto& [key, loaded] : sets_) {
        for (auto it = loaded.sizes.begin(); it != loaded.sizes.end();) {
            // Freed only well after its last use, so no draw list still refers to it.
            if (frame_ - it->second.lastUsed > UNUSED_FRAMES) {
                for (Texture& t : it->second.pieces) {
                    if (t.texture) SDL_DestroyTexture(t.texture);
                }
                it = loaded.sizes.erase(it);
            } else {
                ++it;
            }
        }
    }
}

void PieceRenderer::draw(const PieceSet& set, ImDrawList* draw, Piece piece, ImVec2 at, float size,
                         const Theme& theme, float alpha) {
    if (set.kind == PieceSetKind::BuiltIn) {
        drawPiece(draw, piece, at, size, theme, alpha);
        return;
    }
    Loaded& loaded = load(set);
    if (!loaded.problems.empty() || size < 1) {
        drawPiece(draw, piece, at, size, theme, alpha);
        return;
    }
    const int index = pieceSetIndex(piece);
    const float boxed = size * set.scale;

    if (loaded.kind == PieceSetKind::Font) {
        if (!loaded.fontMeasured) measureFont(set, loaded);
        const float fontSize = std::round(boxed * 0.92f * FONT_REFERENCE_SIZE / loaded.fontExtent);
        const float k = fontSize / FONT_REFERENCE_SIZE;
        const ImVec2 pos(at.x + size / 2 - k * loaded.fontCenterX[index], at.y + size / 2 - k * loaded.fontCenterY);
        const bool white = piece.color == Color::White;
        if (!set.fills[index].empty()) {
            draw->AddText(loaded.font, fontSize, pos, colorWithAlpha(white ? theme.whitePiece : theme.blackPiece, alpha),
                          set.fills[index].c_str());
        }
        if (!set.glyphs[index].empty()) {
            draw->AddText(loaded.font, fontSize, pos,
                          colorWithAlpha(white ? theme.whitePieceLine : theme.blackPieceLine, alpha),
                          set.glyphs[index].c_str());
        }
        return;
    }

    // Rasterize at the size it covers on screen, in pixels; even sizes only, so resizing the window makes half as
    // many textures.
    const float density = ImGui::GetIO().DisplayFramebufferScale.x > 0 ? ImGui::GetIO().DisplayFramebufferScale.x : 1;
    int pixels = static_cast<int>(std::lround(boxed * density));
    pixels = std::max(4, pixels + (pixels & 1));
    const Texture& t = texture(loaded, index, pixels);
    if (!t.texture) {
        drawPiece(draw, piece, at, size, theme, alpha);
        return;
    }
    const float w = static_cast<float>(t.width) / density;
    const float h = static_cast<float>(t.height) / density;
    const ImVec2 p0(at.x + (size - w) / 2, at.y + (size - h) / 2);
    // Premultiplied texture: fading scales the color as well as the alpha.
    const auto a = static_cast<int>(std::clamp(alpha, 0.0f, 1.0f) * 255);
    draw->AddImage(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(t.texture)), p0, ImVec2(p0.x + w, p0.y + h),
                   ImVec2(0, 0), ImVec2(1, 1), IM_COL32(a, a, a, a));
}
