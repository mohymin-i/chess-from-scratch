// Piece sets: the built-in vector pieces, sets of image files (SVG, PNG and other formats), sprite sheets and chess
// fonts. Each set is a folder with a `pieces.ini` manifest. This part reads manifests, finds sets and checks that
// their files are there; it needs no window, so it's tested directly. Drawing is in piece_renderer.h.
//
// pieces.ini is "key = value" lines, like settings.ini:
//
//   name = Chessnut                 shown in the picker; defaults to the folder name
//   author = ...                    credited in the picker and the About box
//   license = Apache-2.0
//   source = https://...
//   type = images                   images (the default), sprite or font
//
//   images: twelve files named wK, wQ, wR, wB, wN, wP, bK, ... with any supported extension (svg, png, jpg, webp,
//           bmp), found automatically. `file.wK = king.svg` names one explicitly.
//   sprite: `file = pieces.png`, one image cut into a 6 x 2 grid. `columns = KQRBNP` gives the order of the
//           columns, `white = top` (or bottom) which row is White's.
//   font:   `file = font.ttf`. Each piece is drawn from up to two characters: a "fill" character in the piece's
//           color first, then a "glyph" character in its outline color on top, because in most chess fonts the
//           white pieces are only outlines. The default map is the Unicode chess symbols (U+2654 to U+265F);
//           `glyph.wK = U+2654` and `fill.wK = U+265A` (or the characters themselves) change it.
//
//   scale = 1.0                     makes the pieces bigger or smaller (0.5 to 1.5)
//
// A set can also bring the pieces that only Tamerlane chess has (ExtraPiece), as wZ, bZ and so on: images and sprite
// sets as image files, fonts as characters. Any that are missing are drawn like the built-in ones.
//
// A folder with the twelve image files and no pieces.ini is accepted too, named after the folder.
#ifndef CHESS_FROM_SCRATCH_PIECE_SET_H
#define CHESS_FROM_SCRATCH_PIECE_SET_H

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "piece.h"
#include "tamerlane.h"

// The pieces of Tamerlane chess that standard chess doesn't have. Its king, rook, knight and pawns look like the ones
// everybody knows, and so does the picket, which moves much like a bishop, unless a set has its own.
enum class ExtraPiece : std::uint8_t { Prince, AdventitiousKing, General, Vizier, Giraffe, Picket, Elephant, Camel, WarEngine };
inline constexpr int NUM_EXTRA_PIECES = 9;

// Every piece a set can have: White's six and Black's six, then White's extra ones and Black's.
inline constexpr int NUM_STANDARD_SLOTS = 12;
inline constexpr int NUM_PIECE_SLOTS = NUM_STANDARD_SLOTS + 2 * NUM_EXTRA_PIECES;

enum class PieceSetKind { BuiltIn, Images, Sprite, Font };

struct PieceSet {
    std::string id; // the folder name; "builtin" for the built-in set
    std::string name;
    std::string author;
    std::string license;
    std::string source;
    PieceSetKind kind = PieceSetKind::BuiltIn;
    std::filesystem::path folder;
    bool bundled = false; // shipped with the app, as opposed to added by the user
    float scale = 1.0f;

    // Images: the file for each piece, by pieceSetIndex() or extraPieceIndex(). Sprite and font: the one file. The files
    // of extra pieces can be empty.
    std::array<std::filesystem::path, NUM_PIECE_SLOTS> files;
    std::filesystem::path file;
    // Sprite: which piece type each column holds, and whether White's row is on top.
    std::array<PieceType, 6> columns{PieceType::King, PieceType::Queen, PieceType::Rook,
                                     PieceType::Bishop, PieceType::Knight, PieceType::Pawn};
    bool whiteOnTop = true;
    // Font: the characters (UTF-8) for each piece; either may be empty, and both for an extra piece.
    std::array<std::string, NUM_PIECE_SLOTS> fills;
    std::array<std::string, NUM_PIECE_SLOTS> glyphs;

    // Reasons the set can't be used. Empty means it can.
    std::vector<std::string> problems;

    bool usable() const { return problems.empty(); }
};

// 0-5 White king, queen, rook, bishop, knight, pawn; 6-11 the same for Black.
int pieceSetIndex(Piece piece);
Piece pieceFromSetIndex(int index);
// 12 and up.
int extraPieceIndex(ExtraPiece piece, Color color);
// "wK", "bN", "wZ" and so on: the file names image sets use.
std::string pieceCode(Piece piece);
std::string pieceCode(int index);

// How a piece of Tamerlane chess is drawn: as one a set has to have (`standard`), or as one it may have (`extra`), with
// `standard` to fall back on for the picket. A pawn is the usual pawn with an emblem: the piece it's named after,
// which is the one it becomes, except that the pawn of kings becomes a prince. The pawn of pawns has a mark for each trip.
struct PieceLook {
    std::optional<PieceType> standard;
    std::optional<ExtraPiece> extra;
    std::optional<tamerlane::Kind> emblem;
    int trips = 0;
};
PieceLook pieceLook(tamerlane::Kind kind);

// A character written as itself ("♔") or as a code point ("U+2654"), as UTF-8. Empty if it's neither.
std::string parsePieceGlyph(std::string_view text);

PieceSet builtInPieceSet();

// Reads a set from its folder: the manifest if there is one, then checks that every file it needs exists. Problems
// name the exact file or line at fault.
PieceSet loadPieceSet(const std::filesystem::path& folder, bool bundled);

// Every set in the given folders (each subfolder is one set), after the built-in one. A set in an earlier folder
// wins over one with the same id in a later folder. Within a folder, sets are sorted by name.
std::vector<PieceSet> findPieceSets(const std::vector<std::filesystem::path>& bundledFolders,
                                    const std::vector<std::filesystem::path>& userFolders);

// The folder for the user's own sets: "pieces" in appDataDirectory(). Empty if there's no home folder.
std::filesystem::path userPieceSetFolder();

// File extensions image sets may use, lower case with the dot.
bool isPieceImageExtension(const std::string& extension);

#endif // CHESS_FROM_SCRATCH_PIECE_SET_H
