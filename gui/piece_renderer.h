// Draws pieces from any piece set (see piece_set.h). Image sets are rasterized once per size and kept as textures,
// SVGs at exactly the size they're drawn so they stay sharp; fonts go through ImGui's own font atlas. A set that
// fails to load draws as the built-in pieces, so a broken set can never stop the board from showing.
#ifndef CHESS_FROM_SCRATCH_PIECE_RENDERER_H
#define CHESS_FROM_SCRATCH_PIECE_RENDERER_H

#include <SDL3/SDL.h>

#include <array>
#include <map>
#include <string>
#include <vector>

#include "imgui.h"
#include "piece_set.h"
#include "theme.h"

class PieceRenderer {
public:
    explicit PieceRenderer(SDL_Renderer* renderer);
    ~PieceRenderer();
    PieceRenderer(const PieceRenderer&) = delete;
    PieceRenderer& operator=(const PieceRenderer&) = delete;

    // Loads every file of `set` and checks it, once (later calls return the same answer). The result is the list of
    // reasons it can't be drawn; empty means it's ready.
    const std::vector<std::string>& prepare(const PieceSet& set);
    // Things that work but are probably mistakes, such as an image without transparency. Valid after prepare().
    const std::vector<std::string>& warnings(const PieceSet& set);
    // Forgets what was loaded, so files changed on disk are read again.
    void reload();

    // Draws `piece` filling the square with top-left corner `at` and side `size` (in points).
    void draw(const PieceSet& set, ImDrawList* draw, Piece piece, ImVec2 at, float size, const Theme& theme,
              float alpha = 1.0f);
    // The same for a piece of Tamerlane chess, with the built-in drawing of any that the set doesn't have.
    void draw(const PieceSet& set, ImDrawList* draw, tamerlane::Piece piece, ImVec2 at, float size, const Theme& theme,
              float alpha = 1.0f);

    // Call once a frame, before drawing: frees textures that haven't been used for a while.
    void beginFrame();

    // Whether this build can load image files (SDL3_image was found when it was built).
    static bool canLoadImages();

private:
    struct Texture {
        SDL_Texture* texture = nullptr;
        int width = 0;
        int height = 0;
    };
    struct Sized {
        std::array<Texture, NUM_PIECE_SLOTS> pieces{};
        long lastUsed = 0;
    };
    struct Loaded {
        std::vector<std::string> problems;
        std::vector<std::string> warnings;
        PieceSetKind kind = PieceSetKind::BuiltIn;
        std::array<std::string, NUM_PIECE_SLOTS> svg;          // file contents, for pieces that are SVG
        std::array<SDL_Surface*, NUM_PIECE_SLOTS> raster{};    // premultiplied RGBA, for the others
        std::array<float, NUM_PIECE_SLOTS> aspect{};           // width / height
        std::map<int, Sized> sizes;               // by pixel size
        ImFont* font = nullptr;
        bool fontMeasured = false;
        float fontExtent = 1;                     // the biggest piece's size at the reference font size
        float fontCenterY = 0;                    // the middle of all pieces, from the top of the line
        std::array<float, NUM_PIECE_SLOTS> fontCenterX{};
        std::array<std::string, NUM_PIECE_SLOTS> fills;  // the set's, as this font spells them (see font_check.h)
        std::array<std::string, NUM_PIECE_SLOTS> glyphs;
    };

    Loaded& load(const PieceSet& set);
    void loadImages(const PieceSet& set, Loaded& loaded, int first, int last);
    void loadSprite(const PieceSet& set, Loaded& loaded);
    void loadFont(const PieceSet& set, Loaded& loaded);
    // Takes ownership of `surface`: converts it to premultiplied RGBA and stores it as piece `index`.
    void storeRaster(Loaded& loaded, int index, SDL_Surface* surface, const std::string& name);
    Texture& texture(Loaded& loaded, int index, int pixels);
    void measureFont(Loaded& loaded);
    // Draws the set's own piece `index`; false if it has none, or can't be drawn.
    bool drawFromSet(const PieceSet& set, ImDrawList* draw, int index, ImVec2 at, float size, const Theme& theme,
                     float alpha);
    void freeLoaded(Loaded& loaded);

    SDL_Renderer* renderer_;
    std::map<std::string, Loaded> sets_;   // by folder
    std::map<std::string, ImFont*> fonts_; // by file: ImGui owns them, and they survive reload()
    long frame_ = 0;
};

#endif // CHESS_FROM_SCRATCH_PIECE_RENDERER_H
