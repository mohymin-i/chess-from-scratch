// Piece sets: reading manifests, finding sets, and the messages for broken ones. No window needed.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>

#include "font_encoding.h"
#include "paths.h"
#include "piece_set.h"
#include "savegame.h"
#include "test_framework.h"

namespace fs = std::filesystem;

namespace {

class TempDir {
public:
    TempDir() {
        std::random_device rd;
        path_ = fs::temp_directory_path() / ("chess-pieces-test-" + std::to_string(rd()) + std::to_string(rd()));
        fs::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    const fs::path& path() const { return path_; }

private:
    fs::path path_;
};

void write(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

// A folder with all twelve image files (their contents don't matter here).
void writeImageSet(const fs::path& folder, const std::string& extension) {
    for (int i = 0; i < 12; ++i) write(folder / (pieceCode(pieceFromSetIndex(i)) + extension), "x");
}

bool mentions(const PieceSet& set, const std::string& text) {
    for (const std::string& p : set.problems) {
        if (p.find(text) != std::string::npos) return true;
    }
    return false;
}

} // namespace

TEST(pieces_indexes_and_codes_round_trip) {
    for (int i = 0; i < 12; ++i) CHECK_EQ(pieceSetIndex(pieceFromSetIndex(i)), i);
    CHECK_EQ(pieceCode({PieceType::King, Color::White}), std::string("wK"));
    CHECK_EQ(pieceCode({PieceType::Knight, Color::Black}), std::string("bN"));
    CHECK_EQ(pieceSetIndex({PieceType::Pawn, Color::Black}), 11);
}

TEST(pieces_glyphs_parse_as_characters_or_code_points) {
    CHECK_EQ(parsePieceGlyph("U+2654"), std::string("♔"));
    CHECK_EQ(parsePieceGlyph(" u+265f "), std::string("♟"));
    CHECK_EQ(parsePieceGlyph("♚"), std::string("♚"));
    CHECK_EQ(parsePieceGlyph("k"), std::string("k"));
    CHECK_EQ(parsePieceGlyph("U+1F600"), std::string("\U0001F600"));
    CHECK(parsePieceGlyph("").empty());
    CHECK(parsePieceGlyph("kq").empty());          // two characters
    CHECK(parsePieceGlyph("U+").empty());
    CHECK(parsePieceGlyph("U+ZZ").empty());
    CHECK(parsePieceGlyph("U+D800").empty());      // a surrogate, not a character
    CHECK(parsePieceGlyph("U+110000").empty());    // past the end of Unicode
    CHECK(parsePieceGlyph("\xE2\x99").empty());    // cut-off UTF-8
}

TEST(pieces_image_set_without_manifest) {
    TempDir dir;
    writeImageSet(dir.path() / "wood", ".png");
    const PieceSet set = loadPieceSet(dir.path() / "wood", false);
    CHECK(set.usable());
    CHECK_EQ(set.name, std::string("wood"));
    CHECK(set.kind == PieceSetKind::Images);
    CHECK_EQ(set.files[pieceSetIndex({PieceType::Queen, Color::Black})].filename().string(), std::string("bQ.png"));
}

TEST(pieces_image_set_prefers_svg_and_takes_explicit_files) {
    TempDir dir;
    const fs::path f = dir.path() / "mixed";
    writeImageSet(f, ".png");
    write(f / "wK.svg", "x");
    write(f / "king-black.webp", "x");
    write(f / "pieces.ini", "# a comment\nname = Mixed Bag\nauthor = Someone\nlicense = CC0\nscale = 1.2\n"
                            "file.bK = king-black.webp\n");
    const PieceSet set = loadPieceSet(f, false);
    CHECK(set.usable());
    CHECK_EQ(set.name, std::string("Mixed Bag"));
    CHECK_EQ(set.author, std::string("Someone"));
    CHECK_EQ(set.scale, 1.2f);
    CHECK_EQ(set.files[0].filename().string(), std::string("wK.svg"));
    CHECK_EQ(set.files[6].filename().string(), std::string("king-black.webp"));
}

// The scale is read the same way in every locale and on every macOS version (no floating-point from_chars).
TEST(pieces_scale_reads_decimals_and_rejects_the_rest) {
    TempDir dir;
    int sets = 0;
    const auto scaleOf = [&](const std::string& text) {
        const fs::path f = dir.path() / ("set" + std::to_string(++sets));
        writeImageSet(f, ".png");
        write(f / "pieces.ini", "scale = " + text + "\n");
        return loadPieceSet(f, false);
    };
    CHECK_EQ(scaleOf("0.85").scale, 0.85f);
    CHECK_EQ(scaleOf(".75").scale, 0.75f);
    CHECK_EQ(scaleOf("1").scale, 1.0f);
    CHECK_EQ(scaleOf("1.").scale, 1.0f);
    CHECK_EQ(scaleOf("9").scale, 1.5f);  // clamped
    CHECK_EQ(scaleOf("-1").scale, 0.5f); // clamped
    for (const char* bad : {"1,2", "1.2.3", ".", "-", "1e0", "nan", "inf", "+1", "0x1"}) {
        const PieceSet set = scaleOf(bad);
        CHECK_EQ(set.scale, 1.0f);
        CHECK(!set.problems.empty());
    }
}

TEST(pieces_problems_name_the_fault) {
    TempDir dir;
    // Two files missing.
    const fs::path a = dir.path() / "a";
    writeImageSet(a, ".png");
    fs::remove(a / "bN.png");
    fs::remove(a / "wQ.png");
    PieceSet set = loadPieceSet(a, false);
    CHECK(!set.usable());
    CHECK(mentions(set, "Missing wQ and bN"));

    // An empty folder.
    fs::create_directories(dir.path() / "empty");
    CHECK(mentions(loadPieceSet(dir.path() / "empty", false), "No piece images"));

    // Bad manifest lines, each reported.
    const fs::path b = dir.path() / "b";
    writeImageSet(b, ".svg");
    write(b / "pieces.ini", "name = B\nno equals here\ntype = images\ncolour = red\nscale = big\n"
                            "file.wK = ../../etc/passwd\nfile.wQ = notes.txt\n");
    write(b / "notes.txt", "x");
    set = loadPieceSet(b, false);
    CHECK(mentions(set, "line 2 has no \"=\""));
    CHECK(mentions(set, "line 4: unknown setting \"colour\""));
    CHECK(mentions(set, "scale \"big\" isn't a number"));
    CHECK(mentions(set, "should be a file name in the set's folder")); // can't reach outside the folder
    CHECK(mentions(set, "notes.txt isn't a supported image"));

    // An unknown type.
    const fs::path c = dir.path() / "c";
    write(c / "pieces.ini", "type = hologram\n");
    CHECK(mentions(loadPieceSet(c, false), "type \"hologram\" should be images, sprite or font"));
}

TEST(pieces_sprite_sets) {
    TempDir dir;
    const fs::path f = dir.path() / "sheet";
    write(f / "all.png", "x");
    write(f / "pieces.ini", "type = sprite\nfile = all.png\ncolumns = P N B R Q K\nwhite = bottom\n");
    PieceSet set = loadPieceSet(f, false);
    CHECK(set.usable());
    CHECK(set.kind == PieceSetKind::Sprite);
    CHECK(!set.whiteOnTop);
    CHECK(set.columns[0] == PieceType::Pawn);
    CHECK(set.columns[5] == PieceType::King);

    write(f / "pieces.ini", "type = sprite\nfile = all.png\ncolumns = KQRBNN\nwhite = left\n");
    set = loadPieceSet(f, false);
    CHECK(mentions(set, "should list K, Q, R, B, N and P once each"));
    CHECK(mentions(set, "white \"left\" should be top or bottom"));

    write(f / "pieces.ini", "type = sprite\n");
    CHECK(mentions(loadPieceSet(f, false), "needs \"file = \""));
}

TEST(pieces_font_sets) {
    TempDir dir;
    const fs::path f = dir.path() / "font";
    write(f / "chess.ttf", "x");
    write(f / "pieces.ini", "type = font\nfile = chess.ttf\n");
    PieceSet set = loadPieceSet(f, false);
    CHECK(set.usable());
    // The Unicode defaults: a white piece is the solid symbol under the outline one; a black piece the solid one.
    CHECK_EQ(set.glyphs[0], std::string("♔"));
    CHECK_EQ(set.fills[0], std::string("♚"));
    CHECK_EQ(set.fills[pieceSetIndex({PieceType::Pawn, Color::Black})], std::string("♟"));
    CHECK(set.glyphs[pieceSetIndex({PieceType::Pawn, Color::Black})].empty());

    // A custom map, with an explicitly empty fill.
    write(f / "pieces.ini", "type = font\nfile = chess.ttf\nglyph.wK = k\nfill.wK =\nglyph.bK = U+006C\n");
    set = loadPieceSet(f, false);
    CHECK(set.usable());
    CHECK_EQ(set.glyphs[0], std::string("k"));
    CHECK(set.fills[0].empty());
    CHECK_EQ(set.glyphs[6], std::string("l"));

    // Nothing to draw, a bad character, and a file that isn't a font.
    write(f / "notes.txt", "x");
    write(f / "pieces.ini", "type = font\nfile = notes.txt\nglyph.wK =\nfill.wK =\nglyph.wQ = U+XYZ\n");
    set = loadPieceSet(f, false);
    CHECK(mentions(set, "wK has neither a fill nor a glyph"));
    CHECK(mentions(set, "glyph.wQ \"U+XYZ\" should be one character"));
    CHECK(mentions(set, "notes.txt isn't a TrueType or OpenType font"));
}

TEST(pieces_finding_sets) {
    TempDir bundled, user;
    writeImageSet(bundled.path() / "zeta", ".svg");
    write(bundled.path() / "zeta" / "pieces.ini", "name = Zeta\n");
    writeImageSet(bundled.path() / "alpha", ".svg");
    write(bundled.path() / "alpha" / "pieces.ini", "name = alpha\n");
    writeImageSet(user.path() / "alpha", ".png"); // same id as a bundled set: the bundled one wins
    writeImageSet(user.path() / "mine", ".png");
    fs::create_directories(user.path() / ".hidden");
    write(user.path() / "stray-file.txt", "x");

    const std::vector<PieceSet> sets = findPieceSets({bundled.path()}, {user.path(), user.path() / "missing"});
    CHECK_EQ(sets.size(), std::size_t{4});
    CHECK_EQ(sets[0].id, std::string("builtin"));
    CHECK_EQ(sets[1].id, std::string("alpha")); // sorted by name, case aside
    CHECK(sets[1].bundled);
    CHECK_EQ(sets[1].files[0].extension().string(), std::string(".svg"));
    CHECK_EQ(sets[2].id, std::string("zeta"));
    CHECK_EQ(sets[3].id, std::string("mine"));
    CHECK(!sets[3].bundled);
}

TEST(pieces_folder_and_file_names_in_any_script) {
    TempDir user;
    const std::string name = "\xe5\xaf\xbe\xe5\xb1\x80"; // 対局
    const fs::path folder = user.path() / pathFromUtf8(name);
    writeImageSet(folder, ".png");
    write(folder / pathFromUtf8(name + ".png"), "x");
    write(folder / "pieces.ini", "file.wK = " + name + ".png\n");
    const std::vector<PieceSet> sets = findPieceSets({}, {user.path()});
    CHECK_EQ(sets.size(), std::size_t{2});
    CHECK(sets[1].usable());
    CHECK_EQ(sets[1].id, name);
    CHECK_EQ(pathToUtf8(sets[1].files[0].filename()), name + ".png");

    // A manifest saved in another encoding is reported, not a crash.
    write(folder / "pieces.ini", "file.wK = caf\xe9.png\n");
    CHECK(!loadPieceSet(folder, false).usable());
}

TEST(pieces_bundled_sets_are_complete) {
    // Every set that ships with the app reads cleanly and credits its author and license.
    const std::vector<PieceSet> sets = findPieceSets({fs::path(CHESS_SOURCE_ASSETS) / "pieces"}, {});
    CHECK(sets.size() >= 5);
    for (const PieceSet& set : sets) {
        CHECK(set.usable());
        for (const std::string& p : set.problems) std::printf("    %s: %s\n", set.id.c_str(), p.c_str());
        CHECK(!set.author.empty());
        CHECK(!set.license.empty());
        if (set.kind != PieceSetKind::BuiltIn) {
            const bool hasLicenseFile = fs::exists(set.folder / "LICENSE.txt") || fs::exists(set.folder / "OFL.txt");
            CHECK(hasLicenseFile);
        }
    }
}

TEST(pieces_builtin_extensions_and_path_validation) {
    const PieceSet builtin = builtInPieceSet();
    CHECK(builtin.usable());
    CHECK(builtin.kind == PieceSetKind::BuiltIn);
    CHECK_EQ(builtin.id, std::string("builtin"));
    CHECK(builtin.bundled);

    CHECK(isPieceImageExtension(".svg"));
    CHECK(isPieceImageExtension(".SVG"));
    CHECK(isPieceImageExtension(".Png"));
    CHECK(isPieceImageExtension(".webp"));
    CHECK(isPieceImageExtension(".jpg"));
    CHECK(isPieceImageExtension(".jpeg"));
    CHECK(isPieceImageExtension(".bmp"));
    CHECK(!isPieceImageExtension(".gif"));
    CHECK(!isPieceImageExtension("png"));
    CHECK(!isPieceImageExtension(""));

    CHECK(!userPieceSetFolder().empty() || std::getenv("HOME") == nullptr);

    TempDir dir;
    // Empty pieces.ini falls back to default image discovery.
    const fs::path emptyIni = dir.path() / "plain";
    writeImageSet(emptyIni, ".webp");
    write(emptyIni / "pieces.ini", "# only a comment\n\n");
    const PieceSet webp = loadPieceSet(emptyIni, false);
    CHECK(webp.usable());
    CHECK_EQ(webp.files[0].extension().string(), std::string(".webp"));

    // Sprite columns without spaces and "type = image" singular alias, plus .otf font.
    const fs::path spriteDir = dir.path() / "compact_sprite";
    write(spriteDir / "sheet.png", "x");
    write(spriteDir / "pieces.ini", "type = sprite\nfile = sheet.png\ncolumns = PNBRQK\nwhite = top\n");
    const PieceSet sprite = loadPieceSet(spriteDir, false);
    CHECK(sprite.usable());
    CHECK(sprite.whiteOnTop);
    CHECK(sprite.columns[0] == PieceType::Pawn);

    const fs::path fontDir = dir.path() / "otf_font";
    write(fontDir / "pieces.otf", "x");
    write(fontDir / "pieces.ini", "type = font\nfile = pieces.otf\n");
    CHECK(loadPieceSet(fontDir, false).usable());

    // Subfolder or absolute path in file.wK is rejected.
    const fs::path badPath = dir.path() / "badpath";
    writeImageSet(badPath, ".png");
    fs::create_directories(badPath / "sub");
    write(badPath / "sub" / "wK.png", "x");
    write(badPath / "pieces.ini", "type = image\nfile.wK = sub/wK.png\n");
    CHECK(mentions(loadPieceSet(badPath, false), "should be a file name in the set's folder"));
}

TEST(pieces_extra_pieces_are_optional) {
    std::vector<std::string> codes;
    for (int i = 0; i < NUM_PIECE_SLOTS; ++i) {
        codes.push_back(pieceCode(i));
        for (int j = 0; j < i; ++j) CHECK(codes[static_cast<std::size_t>(j)] != codes.back());
    }
    CHECK_EQ(pieceCode(extraPieceIndex(ExtraPiece::Giraffe, Color::White)), std::string("wZ"));
    CHECK_EQ(pieceCode(extraPieceIndex(ExtraPiece::WarEngine, Color::Black)), std::string("bW"));

    TempDir dir;
    const fs::path folder = dir.path() / "set";
    writeImageSet(folder, ".svg");
    const int giraffe = extraPieceIndex(ExtraPiece::Giraffe, Color::White);
    CHECK(loadPieceSet(folder, false).usable());
    CHECK(loadPieceSet(folder, false).files[giraffe].empty());
    write(folder / "wZ.png", "x"); // found by its name
    write(folder / "camel.svg", "x");
    write(folder / "pieces.ini", "file.bC = camel.svg\n");
    const PieceSet set = loadPieceSet(folder, false);
    CHECK(set.usable());
    CHECK_EQ(pathToUtf8(set.files[giraffe].filename()), std::string("wZ.png"));
    CHECK_EQ(pathToUtf8(set.files[extraPieceIndex(ExtraPiece::Camel, Color::Black)].filename()), std::string("camel.svg"));
    // One that's named has to be there.
    write(folder / "pieces.ini", "file.bC = dromedary.svg\n");
    CHECK(mentions(loadPieceSet(folder, false), "dromedary.svg"));
}

TEST(pieces_every_tamerlane_piece_has_a_look) {
    for (int i = 0; i < tamerlane::NUM_KINDS; ++i) {
        const auto kind = static_cast<tamerlane::Kind>(i);
        const PieceLook look = pieceLook(kind);
        CHECK(look.standard || look.extra);
        CHECK_EQ(look.standard == PieceType::Pawn, tamerlane::isPawn(kind));
        CHECK_EQ(look.emblem.has_value() || look.trips > 0, tamerlane::isPawn(kind)); // pawns can be told apart
        const bool ofKings = kind == tamerlane::Kind::PawnOfKings; // shows the king, though it becomes a prince
        if (look.emblem) CHECK(*look.emblem == (ofKings ? tamerlane::Kind::King : tamerlane::promotesTo(kind)));
    }
}

TEST(pieces_manifests_can_have_comments) {
    // The examples in docs/PIECE_SETS.md.
    TempDir dir;
    const fs::path folder = dir.path() / "set";
    write(folder / "f.ttf", "x");
    write(folder / "pieces.ini",
          "type = font          # a comment\nfile = f.ttf\nglyph.wK = k        # outline\nfill.wK = U+00E0    # its fill\n"
          "glyph.bK = l\nfill.bK =           # empty: no fill layer\nglyph.wQ = #\n");
    const PieceSet set = loadPieceSet(folder, false);
    CHECK(set.usable());
    CHECK_EQ(set.glyphs[pieceSetIndex({PieceType::King, Color::White})], std::string("k"));
    CHECK_EQ(set.fills[pieceSetIndex({PieceType::King, Color::White})], std::string("\u00E0"));
    CHECK(set.fills[pieceSetIndex({PieceType::King, Color::Black})].empty());
    CHECK_EQ(set.glyphs[pieceSetIndex({PieceType::Queen, Color::White})], std::string("#")); // a character like any other
    write(folder / "sheet#1.png", "x"); // part of the name
    write(folder / "pieces.ini", "type = sprite\nfile = sheet#1.png\ncolumns = K Q R B N P   # the default\nwhite = top # row\n");
    CHECK(loadPieceSet(folder, false).usable());
}

TEST(pieces_fonts_from_before_unicode) {
    // A font's table directory with nothing but a character table, listing these (platform, encoding) pairs.
    using Encodings = std::vector<std::pair<int, int>>;
    const auto font = [](const Encodings& encodings) {
        const auto u16 = [](int v) { return std::string{static_cast<char>(v >> 8), static_cast<char>(v & 0xFF)}; };
        std::string d = u16(1) + u16(0) + u16(1) + u16(0) + u16(0) + u16(0); // version, one table
        d += "cmap" + u16(0) + u16(0) + u16(0) + u16(28) + u16(0) + u16(100);
        d += u16(0) + u16(static_cast<int>(encodings.size()));
        for (const auto& [platform, encoding] : encodings) d += u16(platform) + u16(encoding) + u16(0) + u16(60);
        return d;
    };
    const auto becomes = [&](const Encodings& before, const Encodings& after) {
        std::string d = font(before);
        acceptOldEncodings(d);
        return d == font(after);
    };
    CHECK(becomes({{3, 0}}, {{3, 1}}));                 // Windows "symbol"
    CHECK(becomes({{1, 0}}, {{3, 1}}));                 // old Macs
    CHECK(becomes({{1, 0}, {3, 0}}, {{1, 0}, {3, 1}})); // the symbol table when there are both
    for (const Encodings& fine : {Encodings{{0, 3}, {1, 0}}, Encodings{{1, 0}, {3, 1}}, Encodings{{3, 0}, {3, 10}}, Encodings{}}) {
        CHECK(becomes(fine, fine));
    }
    // Anything else is left alone, wherever it stops.
    const std::string whole = font({{1, 0}, {3, 0}});
    for (std::size_t n = 0; n < whole.size(); ++n) {
        std::string cut = whole.substr(0, n);
        acceptOldEncodings(cut);
        CHECK_EQ(cut.size(), n);
    }
}
