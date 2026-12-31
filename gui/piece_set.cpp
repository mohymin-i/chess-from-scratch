#include "piece_set.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <map>
#include <optional>
#include <system_error>

#include "paths.h"
#include "savegame.h"

namespace fs = std::filesystem;

namespace {

constexpr PieceType ORDER[6] = {PieceType::King, PieceType::Queen, PieceType::Rook,
                                PieceType::Bishop, PieceType::Knight, PieceType::Pawn};
constexpr char LETTERS[6] = {'K', 'Q', 'R', 'B', 'N', 'P'};
// Preferred first: vector files stay sharp at any size.
constexpr const char* EXTENSIONS[] = {".svg", ".png", ".webp", ".jpg", ".jpeg", ".bmp"};

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

// A decimal number such as "1.2", ".85" or "-1". Not std::from_chars, whose floating-point version Apple's library
// only has from macOS 26 on (the release app runs on macOS 11), and not strtof, which reads "1,2" in some locales.
std::optional<float> parseDecimal(std::string_view s) {
    const bool negative = !s.empty() && s.front() == '-';
    if (negative) s.remove_prefix(1);
    double digits = 0, divisor = 1;
    bool any = false, point = false;
    for (const char c : s) {
        if (c == '.' && !point) {
            point = true;
        } else if (c >= '0' && c <= '9') {
            digits = digits * 10 + (c - '0');
            if (point) divisor *= 10;
            any = true;
        } else {
            return std::nullopt;
        }
    }
    if (!any) return std::nullopt;
    return static_cast<float>((negative ? -digits : digits) / divisor);
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool isFile(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}

void appendUtf8(std::string& out, char32_t c) {
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

// Is `s` exactly one well-formed UTF-8 character?
bool isOneUtf8Character(std::string_view s) {
    if (s.empty()) return false;
    const auto b = static_cast<unsigned char>(s[0]);
    std::size_t length = b < 0x80 ? 1 : (b >> 5) == 0x6 ? 2 : (b >> 4) == 0xE ? 3 : (b >> 3) == 0x1E ? 4 : 0;
    if (length == 0 || s.size() != length) return false;
    for (std::size_t i = 1; i < length; ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) return false;
    }
    return true;
}

// The image file for `code` ("wK") in `folder`, trying each extension; empty if there's none.
fs::path findImage(const fs::path& folder, const std::string& code) {
    for (const char* ext : EXTENSIONS) {
        const fs::path p = folder / (code + ext);
        if (isFile(p)) return p;
    }
    return {};
}

std::string describeList(const std::vector<std::string>& items) {
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out += i + 1 == items.size() ? " and " : ", ";
        out += items[i];
    }
    return out;
}

void setUnicodeDefaults(PieceSet& set) {
    // White: the black (solid) symbol as the fill, the white (outline) symbol on top. Black: the solid symbol.
    for (int i = 0; i < 6; ++i) {
        std::string white, black;
        appendUtf8(white, static_cast<char32_t>(0x2654 + i)); // ♔ ♕ ♖ ♗ ♘ ♙ in K Q R B N P order
        appendUtf8(black, static_cast<char32_t>(0x265A + i)); // ♚ ♛ ♜ ♝ ♞ ♟
        set.fills[i] = black;
        set.glyphs[i] = white;
        set.fills[i + 6] = black;
        set.glyphs[i + 6].clear();
    }
}

} // namespace

int pieceSetIndex(Piece piece) {
    const int type = static_cast<int>(std::find(std::begin(ORDER), std::end(ORDER), piece.type) - std::begin(ORDER));
    return type + (piece.color == Color::Black ? 6 : 0);
}

Piece pieceFromSetIndex(int index) {
    return {ORDER[index % 6], index < 6 ? Color::White : Color::Black};
}

int extraPieceIndex(ExtraPiece piece, Color color) {
    return NUM_STANDARD_SLOTS + static_cast<int>(piece) + (color == Color::Black ? NUM_EXTRA_PIECES : 0);
}

std::string pieceCode(Piece piece) { return pieceCode(pieceSetIndex(piece)); }

std::string pieceCode(int index) {
    // The same letters as in a Tamerlane game's notation (tamerlane::kindCode).
    constexpr char EXTRA_LETTERS[NUM_EXTRA_PIECES] = {'S', 'A', 'G', 'V', 'Z', 'T', 'E', 'C', 'W'};
    if (index < NUM_STANDARD_SLOTS) return std::string(1, index < 6 ? 'w' : 'b') + LETTERS[index % 6];
    const int extra = index - NUM_STANDARD_SLOTS;
    return std::string(1, extra < NUM_EXTRA_PIECES ? 'w' : 'b') + EXTRA_LETTERS[extra % NUM_EXTRA_PIECES];
}

PieceLook pieceLook(tamerlane::Kind kind) {
    using K = tamerlane::Kind;
    PieceLook look;
    switch (kind) {
        case K::King: look.standard = PieceType::King; return look;
        case K::Rook: look.standard = PieceType::Rook; return look;
        case K::Knight: look.standard = PieceType::Knight; return look;
        case K::Picket:
            look.standard = PieceType::Bishop;
            look.extra = ExtraPiece::Picket;
            return look;
        case K::Prince: look.extra = ExtraPiece::Prince; return look;
        case K::AdventitiousKing: look.extra = ExtraPiece::AdventitiousKing; return look;
        case K::General: look.extra = ExtraPiece::General; return look;
        case K::Vizier: look.extra = ExtraPiece::Vizier; return look;
        case K::Giraffe: look.extra = ExtraPiece::Giraffe; return look;
        case K::Elephant: look.extra = ExtraPiece::Elephant; return look;
        case K::Camel: look.extra = ExtraPiece::Camel; return look;
        case K::WarEngine: look.extra = ExtraPiece::WarEngine; return look;
        case K::PawnOfPawns: look.trips = 1; break;
        case K::PawnOfPawnsSecond: look.trips = 2; break;
        case K::PawnOfPawnsThird: look.trips = 3; break;
        case K::PawnOfKings: look.emblem = K::King; break;
        default: look.emblem = tamerlane::promotesTo(kind); break;
    }
    look.standard = PieceType::Pawn;
    return look;
}

std::string parsePieceGlyph(std::string_view text) {
    text = trim(text);
    if (text.size() > 2 && (text[0] == 'U' || text[0] == 'u') && text[1] == '+') {
        unsigned value = 0;
        const char* begin = text.data() + 2;
        const char* end = text.data() + text.size();
        const auto [ptr, ec] = std::from_chars(begin, end, value, 16);
        if (ec != std::errc() || ptr != end || value == 0 || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) {
            return {};
        }
        std::string out;
        appendUtf8(out, static_cast<char32_t>(value));
        return out;
    }
    return isOneUtf8Character(text) ? std::string(text) : std::string();
}

PieceSet builtInPieceSet() {
    PieceSet set;
    set.id = "builtin";
    set.name = "Classic";
    set.author = "Chess from Scratch";
    set.license = "Same as the app";
    set.kind = PieceSetKind::BuiltIn;
    set.bundled = true;
    return set;
}

bool isPieceImageExtension(const std::string& extension) {
    const std::string e = lower(extension);
    return std::any_of(std::begin(EXTENSIONS), std::end(EXTENSIONS), [&](const char* x) { return e == x; });
}

PieceSet loadPieceSet(const fs::path& folder, bool bundled) {
    PieceSet set;
    set.folder = folder;
    set.id = pathToUtf8(folder.filename());
    set.name = set.id;
    set.bundled = bundled;
    set.kind = PieceSetKind::Images;

    std::map<std::string, std::string> values; // key -> value, for the type-specific keys below
    std::vector<std::pair<int, std::string>> order; // line number and key, for messages
    const fs::path manifest = folder / "pieces.ini";
    if (isFile(manifest)) {
        const std::optional<std::string> text = readWholeFile(manifest);
        if (!text) {
            set.problems.push_back("Couldn't read pieces.ini");
            return set;
        }
        std::string_view rest = *text;
        int lineNumber = 0;
        while (!rest.empty()) {
            ++lineNumber;
            const std::size_t eol = rest.find('\n');
            std::string_view line = trim(rest.substr(0, eol));
            rest = eol == std::string_view::npos ? std::string_view() : rest.substr(eol + 1);
            if (line.empty() || line.front() == '#') continue;
            const std::size_t eq = line.find('=');
            if (eq == std::string_view::npos) {
                set.problems.push_back("pieces.ini line " + std::to_string(lineNumber) + " has no \"=\"");
                continue;
            }
            const std::string key = lower(trim(line.substr(0, eq)));
            std::string_view value = trim(line.substr(eq + 1));
            // A comment can follow the value, after a space. The # needs one after it too, so that a # can still be part
            // of a name, or the character for a piece.
            for (std::size_t i = value.find('#'); i != std::string_view::npos; i = value.find('#', i + 1)) {
                const bool before = i == 0 || std::isspace(static_cast<unsigned char>(value[i - 1]));
                const bool after = i + 1 < value.size() && std::isspace(static_cast<unsigned char>(value[i + 1]));
                if (!before || !after) continue;
                value = trim(value.substr(0, i));
                break;
            }
            values[key] = std::string(value);
            order.emplace_back(lineNumber, key);
        }
    }

    const auto take = [&](const std::string& key) -> std::optional<std::string> {
        const auto it = values.find(key);
        if (it == values.end()) return std::nullopt;
        std::string v = it->second;
        values.erase(it);
        return v;
    };
    if (auto v = take("name"); v && !v->empty()) set.name = *v;
    if (auto v = take("author")) set.author = *v;
    if (auto v = take("license")) set.license = *v;
    if (auto v = take("source")) set.source = *v;
    if (auto v = take("scale")) {
        if (const std::optional<float> s = parseDecimal(*v)) set.scale = std::clamp(*s, 0.5f, 1.5f);
        else set.problems.push_back("scale \"" + *v + "\" isn't a number");
    }
    if (auto v = take("type")) {
        const std::string t = lower(*v);
        if (t == "images" || t == "image") set.kind = PieceSetKind::Images;
        else if (t == "sprite") set.kind = PieceSetKind::Sprite;
        else if (t == "font") set.kind = PieceSetKind::Font;
        else set.problems.push_back("type \"" + *v + "\" should be images, sprite or font");
    }

    const auto checkFile = [&](const std::string& name) -> fs::path {
        // Only plain file names: a set can't point outside its own folder.
        const fs::path p = pathFromUtf8(name);
        if (p.empty() || p.has_parent_path() || p.is_absolute() || name == "." || name == "..") {
            set.problems.push_back("\"" + name + "\" should be a file name in the set's folder");
            return {};
        }
        if (!isFile(folder / p)) {
            set.problems.push_back("Missing " + name);
            return {};
        }
        return folder / p;
    };

    // The image of one piece: the file the manifest names, or else the one with the piece's name.
    const auto takeImage = [&](int index) -> bool {
        const std::string code = pieceCode(index);
        const std::optional<std::string> named = take("file." + lower(code));
        if (!named) {
            set.files[index] = findImage(folder, code);
            return !set.files[index].empty();
        }
        const fs::path p = checkFile(*named);
        if (!p.empty() && !isPieceImageExtension(pathToUtf8(p.extension()))) {
            set.problems.push_back(*named + " isn't a supported image (svg, png, webp, jpg or bmp)");
        }
        set.files[index] = p;
        return true; // or already reported
    };
    const auto takeExtraImages = [&] {
        for (int i = NUM_STANDARD_SLOTS; i < NUM_PIECE_SLOTS; ++i) takeImage(i);
    };

    switch (set.kind) {
        case PieceSetKind::BuiltIn:
            break;
        case PieceSetKind::Images: {
            std::vector<std::string> missing;
            for (int i = 0; i < NUM_STANDARD_SLOTS; ++i) {
                if (!takeImage(i)) missing.push_back(pieceCode(i));
            }
            takeExtraImages();
            if (missing.size() == 12) {
                set.problems.push_back("No piece images: expected files named wK.svg or wK.png and so on");
            } else if (!missing.empty()) {
                set.problems.push_back("Missing " + describeList(missing) + " (an svg, png, webp, jpg or bmp file)");
            }
            break;
        }
        case PieceSetKind::Sprite: {
            if (auto v = take("file")) {
                set.file = checkFile(*v);
                if (!set.file.empty() && !isPieceImageExtension(pathToUtf8(set.file.extension()))) {
                    set.problems.push_back(*v + " isn't a supported image (svg, png, webp, jpg or bmp)");
                }
            } else {
                set.problems.push_back("A sprite set needs \"file = \" naming its image");
            }
            if (auto v = take("columns")) {
                std::string letters;
                for (const char c : *v) {
                    if (!std::isspace(static_cast<unsigned char>(c))) letters += static_cast<char>(std::toupper(c));
                }
                std::string sorted = letters;
                std::sort(sorted.begin(), sorted.end());
                if (sorted != "BKNPQR") {
                    set.problems.push_back("columns \"" + *v + "\" should list K, Q, R, B, N and P once each");
                } else {
                    for (int c = 0; c < 6; ++c) {
                        const int i = static_cast<int>(std::find(std::begin(LETTERS), std::end(LETTERS), letters[c]) -
                                                       std::begin(LETTERS));
                        set.columns[c] = ORDER[i];
                    }
                }
            }
            if (auto v = take("white")) {
                const std::string w = lower(*v);
                if (w == "top") set.whiteOnTop = true;
                else if (w == "bottom") set.whiteOnTop = false;
                else set.problems.push_back("white \"" + *v + "\" should be top or bottom");
            }
            takeExtraImages();
            break;
        }
        case PieceSetKind::Font: {
            if (auto v = take("file")) {
                set.file = checkFile(*v);
                const std::string ext = lower(pathToUtf8(set.file.extension()));
                if (!set.file.empty() && ext != ".ttf" && ext != ".otf") {
                    set.problems.push_back(*v + " isn't a TrueType or OpenType font (.ttf or .otf)");
                }
            } else {
                set.problems.push_back("A font set needs \"file = \" naming its font");
            }
            setUnicodeDefaults(set);
            for (int i = 0; i < NUM_PIECE_SLOTS; ++i) {
                const std::string code = lower(pieceCode(i));
                for (const auto& [prefix, target] : {std::pair{"fill.", &set.fills}, std::pair{"glyph.", &set.glyphs}}) {
                    if (auto v = take(prefix + code)) {
                        if (trim(*v).empty()) {
                            (*target)[i].clear(); // explicitly no character
                        } else if (std::string g = parsePieceGlyph(*v); !g.empty()) {
                            (*target)[i] = g;
                        } else {
                            set.problems.push_back(std::string(prefix) + pieceCode(i) + " \"" +
                                                   *v + "\" should be one character or a code point like U+2654");
                        }
                    }
                }
                if (i < NUM_STANDARD_SLOTS && set.fills[i].empty() && set.glyphs[i].empty()) {
                    set.problems.push_back(pieceCode(i) + " has neither a fill nor a glyph");
                }
            }
            break;
        }
    }

    // Anything left over is a key this kind of set doesn't use: most likely a typo, so say which line.
    for (const auto& [line, key] : order) {
        if (values.count(key)) {
            set.problems.push_back("pieces.ini line " + std::to_string(line) + ": unknown setting \"" + key + "\"");
            values.erase(key);
        }
    }
    return set;
}

std::vector<PieceSet> findPieceSets(const std::vector<fs::path>& bundledFolders,
                                    const std::vector<fs::path>& userFolders) {
    std::vector<PieceSet> sets{builtInPieceSet()};
    const auto scan = [&](const fs::path& root, bool bundled) {
        std::error_code ec;
        if (root.empty() || !fs::is_directory(root, ec)) return;
        std::vector<PieceSet> found;
        for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_directory(ec)) continue;
            const std::string id = pathToUtf8(it->path().filename());
            if (id.empty() || id.front() == '.') continue;
            if (std::any_of(sets.begin(), sets.end(), [&](const PieceSet& s) { return s.id == id; })) continue;
            found.push_back(loadPieceSet(it->path(), bundled));
        }
        std::sort(found.begin(), found.end(), [](const PieceSet& a, const PieceSet& b) {
            return lower(a.name) != lower(b.name) ? lower(a.name) < lower(b.name) : a.id < b.id;
        });
        sets.insert(sets.end(), found.begin(), found.end());
    };
    for (const fs::path& root : bundledFolders) scan(root, true);
    for (const fs::path& root : userFolders) scan(root, false);
    return sets;
}

fs::path userPieceSetFolder() {
    const fs::path dir = appDataDirectory();
    return dir.empty() ? dir : dir / "pieces";
}
