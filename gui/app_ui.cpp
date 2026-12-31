// The workbench around the board: menu bar, activity bar, side bar views, moves column, bottom panel, status bar,
// command palette and notifications.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <utility>
#include <vector>

#include "app.h"
#include "chess960.h"
#include "eval_graph.h"
#include "palette.h"
#include "paths.h"
#include "pieces.h"
#include "san.h"
#include "savegame.h"
#include "type_scale.h"
#include "typed_move.h"
#include "widgets.h"
#include "wording.h"

namespace {

#ifdef __APPLE__
constexpr bool MAC = true;
#else
constexpr bool MAC = false;
#endif

// Keyboard shortcut labels in each platform's own style: "⇧⌘P" on a Mac, "Ctrl+Shift+P" elsewhere.
std::string keys(bool ctrl, bool shift, const char* key) {
    std::string s;
    if (MAC) {
        if (shift) s += "\xe2\x87\xa7"; // ⇧
        if (ctrl) s += "\xe2\x8c\x98";  // ⌘
        return s + key;
    }
    if (ctrl) s += "Ctrl+";
    if (shift) s += "Shift+";
    return s + key;
}


ImVec2 operator+(ImVec2 a, ImVec2 b) { return {a.x + b.x, a.y + b.y}; }

ImVec4 mix(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

bool beginPane(const char* id, ImVec2 pos, ImVec2 size, const ImVec4& bg, ImVec2 padding = {0, 0},
               ImGuiWindowFlags extra = 0) {
    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, bg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
    const bool open = ImGui::Begin(id, nullptr,
                                   ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                       ImGuiWindowFlags_NoFocusOnAppearing | extra);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    return open;
}

// ---- Icons, drawn as shapes so they need no icon font ----

void iconFiles(ImDrawList* d, ImVec2 c, float s, ImU32 col) {
    const float t = std::max(1.5f, s * 0.07f);
    d->AddRect({c.x - s * 0.22f, c.y - s * 0.32f}, {c.x + s * 0.18f, c.y + s * 0.22f}, col, s * 0.04f, 0, t);
    d->AddRect({c.x - s * 0.08f, c.y - s * 0.18f}, {c.x + s * 0.32f, c.y + s * 0.36f}, col, s * 0.04f, 0, t);
}

void iconGear(ImDrawList* d, ImVec2 c, float s, ImU32 col, ImU32 bg) {
    const float r = s * 0.27f;
    for (int i = 0; i < 8; ++i) {
        const float a = i * 3.14159265f / 4;
        const ImVec2 dir(std::cos(a), std::sin(a));
        d->AddLine({c.x + dir.x * r * 0.8f, c.y + dir.y * r * 0.8f}, {c.x + dir.x * r * 1.45f, c.y + dir.y * r * 1.45f},
                   col, s * 0.13f);
    }
    d->AddCircleFilled(c, r, col, 24);
    d->AddCircleFilled(c, r * 0.45f, bg, 16);
}

void iconChart(ImDrawList* d, ImVec2 c, float s, ImU32 col) {
    const float t = std::max(1.5f, s * 0.07f);
    const ImVec2 pts[] = {{c.x - s * 0.32f, c.y + s * 0.18f}, {c.x - s * 0.12f, c.y - s * 0.04f},
                          {c.x + s * 0.04f, c.y + s * 0.08f}, {c.x + s * 0.32f, c.y - s * 0.26f}};
    d->AddPolyline(pts, 4, col, ImDrawFlags_None, t);
    d->AddLine({c.x - s * 0.36f, c.y + s * 0.32f}, {c.x + s * 0.36f, c.y + s * 0.32f}, col, t);
}

void iconKnight(ImDrawList* d, ImVec2 c, float s, ImU32 line, ImU32 fill, const Theme& base) {
    Theme t = base;
    t.whitePiece = ImGui::ColorConvertU32ToFloat4(fill);
    t.whitePieceLine = ImGui::ColorConvertU32ToFloat4(line);
    drawPiece(d, {PieceType::Knight, Color::White}, {c.x - s * 0.5f, c.y - s * 0.5f}, s, t);
}

enum class Nav { First, Prev, Next, Last };

void iconNav(ImDrawList* d, ImVec2 c, float s, ImU32 col, Nav which) {
    const float h = s * 0.28f;
    const float w = s * 0.24f;
    const bool right = which == Nav::Next || which == Nav::Last;
    const float dir = right ? 1.0f : -1.0f;
    const ImVec2 tip(c.x + dir * w * 0.5f, c.y);
    d->AddTriangleFilled({tip.x - dir * w, c.y - h}, {tip.x - dir * w, c.y + h}, tip, col);
    if (which == Nav::First || which == Nav::Last) {
        d->AddRectFilled({tip.x + (right ? 0.0f : -s * 0.08f), c.y - h}, {tip.x + (right ? s * 0.08f : 0.0f), c.y + h},
                         col);
    }
}

// Problems-panel style icons for move labels: info for inaccuracies, warning for mistakes, error for blunders.
void iconSeverity(ImDrawList* d, ImVec2 c, float s, MoveQuality q, const Theme& t) {
    const float r = s * 0.42f;
    if (q == MoveQuality::Blunder) {
        d->AddCircleFilled(c, r, ImGui::GetColorU32(t.danger), 20);
        const float k = r * 0.45f;
        d->AddLine({c.x - k, c.y - k}, {c.x + k, c.y + k}, ImGui::GetColorU32(t.editor), s * 0.12f);
        d->AddLine({c.x - k, c.y + k}, {c.x + k, c.y - k}, ImGui::GetColorU32(t.editor), s * 0.12f);
    } else if (q == MoveQuality::Mistake) {
        d->AddTriangleFilled({c.x, c.y - r}, {c.x + r * 1.1f, c.y + r * 0.85f}, {c.x - r * 1.1f, c.y + r * 0.85f},
                             ImGui::GetColorU32(t.warning));
        d->AddLine({c.x, c.y - r * 0.35f}, {c.x, c.y + r * 0.3f}, ImGui::GetColorU32(t.editor), s * 0.11f);
        d->AddCircleFilled({c.x, c.y + r * 0.6f}, s * 0.06f, ImGui::GetColorU32(t.editor));
    } else {
        d->AddCircleFilled(c, r, ImGui::GetColorU32(t.info), 20);
        d->AddLine({c.x, c.y - r * 0.05f}, {c.x, c.y + r * 0.55f}, ImGui::GetColorU32(t.editor), s * 0.11f);
        d->AddCircleFilled({c.x, c.y - r * 0.42f}, s * 0.06f, ImGui::GetColorU32(t.editor));
    }
}

const char* qualityGlyph(MoveQuality q) {
    switch (q) {
        case MoveQuality::Inaccuracy: return "?!";
        case MoveQuality::Mistake: return "?";
        case MoveQuality::Blunder: return "??";
        default: return "";
    }
}

bool isProblem(MoveQuality q) {
    return q == MoveQuality::Inaccuracy || q == MoveQuality::Mistake || q == MoveQuality::Blunder;
}

std::string formatScore(int whiteScore) {
    char buf[32];
    if (search::isMateScore(whiteScore)) {
        const int moves = search::mateInMoves(whiteScore);
        std::snprintf(buf, sizeof buf, "%s#%d", moves < 0 ? "-" : "", std::abs(moves));
    } else {
        std::snprintf(buf, sizeof buf, "%+.2f", whiteScore / 100.0);
    }
    return buf;
}

// "White is better (+1.50)". A mate already says how far off it is.
std::string verdictWithScore(int whiteScore) {
    const std::string verdict = verdictText(whiteScore);
    return search::isMateScore(whiteScore) ? verdict : verdict + " (" + formatScore(whiteScore) + ")";
}

std::string formatNodes(std::uint64_t n) {
    char buf[32];
    if (n >= 1'000'000) std::snprintf(buf, sizeof buf, "%.1fM", n / 1e6);
    else if (n >= 1000) std::snprintf(buf, sizeof buf, "%.0fk", n / 1e3);
    else std::snprintf(buf, sizeof buf, "%llu", static_cast<unsigned long long>(n));
    return buf;
}

// "12. Nf3 Nc6 13. Bb5" from a line of moves starting at `board`.
std::string lineToSan(Board board, const std::vector<Move>& line, int maxMoves) {
    std::string out;
    int count = 0;
    for (const Move m : line) {
        if (count++ >= maxMoves) break;
        const bool white = board.sideToMove() == Color::White;
        if (white || out.empty()) {
            out += std::to_string(board.fullmoveNumber()) + (white ? ". " : "... ");
        }
        out += toSan(board, m) + " ";
        board.makeMove(m);
    }
    return out;
}

// Does every character of `query` appear in `text`, in order (ignoring case)? The palette's fuzzy match.
bool fuzzyMatch(const std::string& text, const char* query) {
    std::size_t i = 0;
    for (const char* q = query; *q; ++q) {
        if (*q == ' ') continue;
        const char want = static_cast<char>(std::tolower(static_cast<unsigned char>(*q)));
        while (i < text.size() && std::tolower(static_cast<unsigned char>(text[i])) != want) ++i;
        if (i == text.size()) return false;
        ++i;
    }
    return true;
}

} // namespace

// ---- widgets.h ----

void tip(const std::string& text) {
    if (!ImGui::BeginTooltip()) return;
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 20);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

void caption(const std::string& text, const Theme& t, float indent) {
    ImGui::PushFont(nullptr, type::SMALL);
    // Closer to its control than to the next one.
    const float up = indent > 0 ? ImGui::GetStyle().ItemSpacing.y : 0;
    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + indent, ImGui::GetCursorPosY() - up));
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(t.textMuted, "%s", text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
}

// ---------- Style ----------

void App::rebuildStyle() {
    scale_ = displayScale_ * settings_.uiScale;
    ImGuiIO& io = ImGui::GetIO();
    if (!uiFont_) {
        // System fonts, so nothing has to be bundled: the platform's interface font for text, its code font for
        // moves and PGN, and a symbol font merged into both for arrows and keyboard glyphs. Then one with Chinese,
        // Japanese and Korean characters, if there is one: names can come from another player.
        const char* uiFonts[] = {"/System/Library/Fonts/SFNS.ttf", "/System/Library/Fonts/Helvetica.ttc",
                                 "C:\\Windows\\Fonts\\segoeui.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                                 "/usr/share/fonts/TTF/DejaVuSans.ttf",
                                 "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf"};
        const char* monoFonts[] = {"/System/Library/Fonts/SFNSMono.ttf", "/System/Library/Fonts/Menlo.ttc",
                                   "C:\\Windows\\Fonts\\consola.ttf",
                                   "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
                                   "/usr/share/fonts/TTF/DejaVuSansMono.ttf"};
        const char* symbolFonts[] = {"/System/Library/Fonts/Apple Symbols.ttf", "C:\\Windows\\Fonts\\seguisym.ttf",
                                     "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"};
        const char* eastAsianFonts[] = {
            "/System/Library/Fonts/PingFang.ttc", "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
            "C:\\Windows\\Fonts\\msyh.ttc", "C:\\Windows\\Fonts\\YuGothR.ttc", "C:\\Windows\\Fonts\\malgun.ttf",
            "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf"};
        // Adds the first of these fonts that's there to the last one loaded, for the characters that one lacks.
        const auto merge = [&](const char* const* paths, std::size_t n, const char* into) {
            for (std::size_t i = 0; i < n; ++i) {
                if (!std::filesystem::exists(paths[i]) || std::string(paths[i]) == into) continue;
                ImFontConfig config;
                config.MergeMode = true;
                if (io.Fonts->AddFontFromFileTTF(paths[i], 0, &config)) return;
            }
        };
        const auto load = [&](const char* const* paths, std::size_t n) -> ImFont* {
            for (std::size_t i = 0; i < n; ++i) {
                if (!std::filesystem::exists(paths[i])) continue;
                if (ImFont* f = io.Fonts->AddFontFromFileTTF(paths[i])) {
                    merge(symbolFonts, std::size(symbolFonts), paths[i]);
                    merge(eastAsianFonts, std::size(eastAsianFonts), paths[i]);
                    return f;
                }
            }
            return nullptr;
        };
        uiFont_ = load(uiFonts, std::size(uiFonts));
        if (!uiFont_) uiFont_ = io.Fonts->AddFontDefault();
        io.FontDefault = uiFont_; // otherwise it's the first one loaded, which can be a chess font
        monoFont_ = load(monoFonts, std::size(monoFonts));
        if (!monoFont_) monoFont_ = uiFont_;
    }
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle();
    applyTheme(theme());
    style.ScaleAllSizes(scale_);
    // Scaling rounds down, which would take every outline away below 100%.
    style.FrameBorderSize = std::max(1.0f, style.FrameBorderSize);
    style.PopupBorderSize = std::max(1.0f, style.PopupBorderSize);
    style.FontSizeBase = type::BODY;
    style.FontScaleMain = settings_.uiScale;
    style.FontScaleDpi = displayScale_;
    styleDirty_ = false;
}

// ---------- Small widgets ----------

bool App::primaryButton(const char* label, ImVec2 size) {
    const Theme& t = theme();
    const ImGuiStyle& style = ImGui::GetStyle();
    // The button stays put where it's clicked; only its drawing leans a few pixels towards the mouse, on a spring, as
    // if pulled. Not for touch, where there's no pointer hovering over it.
    // As for ImGui::Button, 0 means as big as the label needs.
    const ImVec2 labelSize = ImGui::CalcTextSize(label, nullptr, true);
    if (size.x == 0) size.x = labelSize.x + 2 * style.FramePadding.x;
    if (size.y == 0) size.y = labelSize.y + 2 * style.FramePadding.y;
    const bool clicked = ImGui::InvisibleButton(label, size);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const ImGuiIO& io = ImGui::GetIO();
    float pullX = 0;
    float pullY = 0;
    if (hovered && motionOn() && io.MouseSource == ImGuiMouseSource_Mouse) {
        const float halfW = std::max(1.0f, (p1.x - p0.x) / 2);
        const float halfH = std::max(1.0f, (p1.y - p0.y) / 2);
        pullX = std::clamp((io.MousePos.x - (p0.x + halfW)) / halfW, -1.0f, 1.0f) * px(5);
        pullY = std::clamp((io.MousePos.y - (p0.y + halfH)) / halfH, -1.0f, 1.0f) * px(3);
    }
    Follow& lean = leans_[ImGui::GetItemID()];
    lean.update(pullX, pullY, io.DeltaTime);
    if (!lean.settled()) animatedThisFrame_ = true;

    // Drawn as ImGui::Button would, in the primary colors, moved by the lean. GetColorU32 keeps the disabled fade.
    const ImVec2 off(std::round(lean.x() * 2) / 2, std::round(lean.y() * 2) / 2);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(ImVec2(p0.x + off.x, p0.y + off.y), ImVec2(p1.x + off.x, p1.y + off.y),
                     ImGui::GetColorU32(hovered ? t.buttonHover : t.button), style.FrameRounding);
    const char* end = std::strstr(label, "##");
    const ImVec2 ts = ImGui::CalcTextSize(label, end);
    const ImVec2 text(std::max(p0.x + style.FramePadding.x, p0.x + (p1.x - p0.x - ts.x) * style.ButtonTextAlign.x),
                      p0.y + (p1.y - p0.y - ts.y) * style.ButtonTextAlign.y);
    d->AddText(ImVec2(std::round(text.x + off.x), std::round(text.y + off.y)), ImGui::GetColorU32(t.buttonText), label,
               end);
    return clicked;
}

std::pair<ImVec2, ImVec2> App::glideTo(Glide& glide, int option, ImVec2 origin, ImVec2 min, ImVec2 max) {
    const double now = ImGui::GetTime();
    const GlideRect r = glide.update(option, {min.x - origin.x, min.y - origin.y, max.x - min.x, max.y - min.y}, now,
                                     motionOn());
    if (glide.moving(now)) animatedThisFrame_ = true;
    const ImVec2 p0(origin.x + r.x, origin.y + r.y);
    return {p0, ImVec2(p0.x + r.w, p0.y + r.h)};
}

bool App::chipRow(const char* id, const char* const* labels, int count, int& selected, Glide& glide) {
    const Theme& t = theme();
    const ImGuiStyle& style = ImGui::GetStyle();
    ImGui::PushID(id);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float avail = ImGui::GetContentRegionAvail().x;

    // Lay the chips out first; they're drawn afterwards, so the highlight can go between their backgrounds and
    // their labels.
    struct Chip {
        ImVec2 min;
        ImVec2 max;
        bool hovered;
    };
    std::vector<Chip> chips(count);
    bool changed = false;
    float x = 0;
    for (int i = 0; i < count; ++i) {
        const ImVec2 size(ImGui::CalcTextSize(labels[i]).x + style.FramePadding.x * 2, ImGui::GetFrameHeight());
        if (i && x + size.x < avail) ImGui::SameLine();
        else if (i) x = 0;
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##chip", size) && selected != i) {
            selected = i;
            changed = true;
        }
        ImGui::PopID();
        chips[i] = {ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ImGui::IsItemHovered()};
        x += size.x + style.ItemSpacing.x;
    }

    ImDrawList* d = ImGui::GetWindowDrawList();
    const float rounding = style.FrameRounding;
    const float border = style.FrameBorderSize;
    for (const Chip& c : chips) {
        d->AddRectFilled(c.min, c.max, toU32(c.hovered ? t.secondaryButtonHover : t.secondaryButton), rounding);
        if (border > 0) d->AddRect(c.min, c.max, toU32(t.border), rounding, 0, border);
    }
    if (selected >= 0 && selected < count) {
        const Chip& c = chips[selected];
        const auto [p0, p1] = glideTo(glide, selected, origin, c.min, c.max);
        // Opaque, so it covers the chips it passes over: the accent tint over the side bar, as a chosen chip had.
        d->AddRectFilled(p0, p1, toU32(mix(t.sideBar, t.accent, c.hovered ? 0.30f : 0.22f)), rounding);
        d->AddRect(p0, p1, toU32(t.accent), rounding, 0, std::max(border, 1.0f));
    }
    for (int i = 0; i < count; ++i) {
        const ImVec2 ts = ImGui::CalcTextSize(labels[i]);
        const ImVec2 at(std::round((chips[i].min.x + chips[i].max.x - ts.x) / 2),
                        std::round((chips[i].min.y + chips[i].max.y - ts.y) / 2));
        d->AddText(at, toU32(t.text), labels[i]);
    }
    ImGui::PopID();
    return changed;
}

void App::focusRing() {
    if (!ImGui::IsItemActive()) return;
    const Theme& t = theme();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const float w = px(3);
    ImDrawList* d = ImGui::GetWindowDrawList();
    // Just outside the field, so past the window's clipping, which stops half a padding short of its edge.
    d->PushClipRect(ImGui::GetWindowPos(),
                    ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowWidth(),
                           ImGui::GetWindowPos().y + ImGui::GetWindowHeight()),
                    false);
    d->AddRect(ImVec2(p0.x - w / 2, p0.y - w / 2), ImVec2(p1.x + w / 2, p1.y + w / 2),
               ImGui::GetColorU32(withAlpha(t.accent, 0.3f)), ImGui::GetStyle().FrameRounding + w / 2, 0, w);
    d->PopClipRect();
}

void App::skeletonLine(float w, float sheen, float lineH) {
    const float textH = ImGui::GetTextLineHeight();
    const float h = lineH > 0 ? lineH : textH;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(w, h));
    // As tall as lowercase letters, in the middle of the line, with ragged widths given by the caller.
    const float barH = std::round(textH * 0.5f);
    const ImVec2 p0(pos.x, std::round(pos.y + (h - barH) / 2));
    skeletonBox(p0, ImVec2(pos.x + w, p0.y + barH), sheen);
}

void App::skeletonBox(ImVec2 p0, ImVec2 p1, float sheen) {
    const Theme& t = theme();
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p0, p1, ImGui::GetColorU32(withAlpha(t.text, t.dark ? 0.09f : 0.08f)), px(3));
    if (!motionOn()) return;
    const float band = px(70);
    if (sheen + band < p0.x || sheen - band > p1.x) return;
    const ImU32 clear = ImGui::GetColorU32(withAlpha(t.text, 0));
    const ImU32 lit = ImGui::GetColorU32(withAlpha(t.text, t.dark ? 0.09f : 0.07f));
    d->PushClipRect(p0, p1, true);
    d->AddRectFilledMultiColor(ImVec2(sheen - band, p0.y), ImVec2(sheen, p1.y), clear, lit, lit, clear);
    d->AddRectFilledMultiColor(ImVec2(sheen, p0.y), ImVec2(sheen + band, p1.y), lit, clear, clear, lit);
    d->PopClipRect();
}

bool App::checkbox(const char* label, bool& value) {
    const Theme& t = theme();
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 ts = ImGui::CalcTextSize(label);
    const float box = ImGui::GetFrameHeight();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    // The box and its label are one button, as in ImGui::Checkbox.
    const bool clicked = ImGui::InvisibleButton(label, ImVec2(box + style.ItemInnerSpacing.x + ts.x, box));
    if (clicked) value = !value;
    const bool hovered = ImGui::IsItemHovered();
    const double now = ImGui::GetTime();
    CheckMark& mark = checkMarks_[ImGui::GetItemID()];
    mark.update(value, now, motionOn());
    if (mark.animating(now)) animatedThisFrame_ = true;

    // GetColorU32 applies the style's alpha, so a checkbox inside BeginDisabled() fades like ImGui's own. A ticked
    // box keeps the accent color while hovered (ImGui's swaps it for the field color, which hides a white tick on a
    // light theme), just a little lighter.
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec4 off = hovered ? mix(t.input, t.text, 0.06f) : t.input;
    const ImVec4 on = hovered ? mix(t.accent, ImVec4(1, 1, 1, 1), 0.12f) : t.accent;
    const ImVec2 b1(pos.x + box, pos.y + box);
    d->AddRectFilled(pos, b1, ImGui::GetColorU32(mix(off, on, mark.fill(now))), style.FrameRounding);
    if (style.FrameBorderSize > 0) {
        // Stronger than other borders: an empty box is nothing but its outline.
        d->AddRect(pos, b1, ImGui::GetColorU32(value ? t.accent : t.textMuted), style.FrameRounding, 0, style.FrameBorderSize);
    }
    if (const float scale = mark.scale(now); scale > 0.01f) {
        // ImGui's check mark (RenderCheckMark), scaled about the middle of the box.
        const float pad = std::max(1.0f, std::trunc(box / 6.0f));
        const float sz0 = box - pad * 2;
        const float thickness = std::max(sz0 / 5.0f, 1.0f);
        const float sz = sz0 - thickness * 0.5f;
        const ImVec2 o(pos.x + pad + thickness * 0.25f, pos.y + pad + thickness * 0.25f);
        const float third = sz / 3;
        const float bx = o.x + third;
        const float by = o.y + sz - third * 0.5f;
        const ImVec2 c(pos.x + box / 2, pos.y + box / 2);
        const ImVec2 pts[] = {{bx - third, by - third}, {bx, by}, {bx + third * 2, by - third * 2}};
        for (const ImVec2& p : pts) d->PathLineTo(ImVec2(c.x + (p.x - c.x) * scale, c.y + (p.y - c.y) * scale));
        d->PathStroke(ImGui::GetColorU32(t.buttonText), ImDrawFlags_None, std::max(1.0f, thickness * std::min(scale, 1.0f)));
    }
    d->AddText(ImVec2(b1.x + style.ItemInnerSpacing.x, pos.y + style.FramePadding.y), ImGui::GetColorU32(ImGuiCol_Text),
               label);
    return clicked;
}

bool App::holdButton(const char* label, const char* hint, HoldToConfirm& hold) {
    const Theme& t = theme();
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 ts = ImGui::CalcTextSize(label);
    ImGui::InvisibleButton(label, ImVec2(ts.x + style.FramePadding.x * 2, ImGui::GetFrameHeight()));
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const bool hovered = ImGui::IsItemHovered();
    // Sliding off the button lets go of it, as lifting the finger would.
    const bool held = ImGui::IsItemActive() && hovered;
    const double now = ImGui::GetTime();
    const bool confirmed = hold.update(held, now);
    if (hold.animating(now)) animatedThisFrame_ = true;

    ImDrawList* d = ImGui::GetWindowDrawList();
    const float rounding = style.FrameRounding;
    const float fill = hold.fill(now);
    d->AddRectFilled(p0, p1, toU32(hovered ? t.secondaryButtonHover : t.secondaryButton), rounding);
    if (fill > 0) {
        // The whole rounded button in the danger color, cut off where the fill has reached, so its corners stay round.
        d->PushClipRect(p0, ImVec2(p0.x + (p1.x - p0.x) * fill, p1.y), true);
        d->AddRectFilled(p0, p1, toU32(t.danger, 0.4f), rounding);
        d->PopClipRect();
    }
    if (style.FrameBorderSize > 0) {
        d->AddRect(p0, p1, toU32(fill > 0 ? t.danger : t.border), rounding, 0, style.FrameBorderSize);
    }
    d->AddText(ImVec2(std::round((p0.x + p1.x - ts.x) / 2), std::round((p0.y + p1.y - ts.y) / 2)), toU32(t.text),
               label);

    // Under the button rather than at the mouse, so it reads as the button's own message.
    if (hold.hintVisible(now) || (!ImGui::IsItemActive() && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))) {
        ImGui::SetNextWindowPos(ImVec2(p0.x, p1.y + px(6)));
        tip(hint);
    }
    return confirmed;
}

bool App::sectionHeader(const char* label, bool defaultOpen) {
    const Theme& t = theme();
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, t.hover);
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, t.hover);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(px(4), px(4)));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f); // flat, like VS Code's side bar sections
    ImGui::PushStyleColor(ImGuiCol_Text, t.textMuted);
    ImGui::PushFont(nullptr, type::SMALL);
    const bool open = ImGui::CollapsingHeader(label, defaultOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0);
    ImGui::PopFont();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);
    return open;
}

void App::sideBarTitle(const char* title) {
    const float h = px(40); // as tall as the tab strip next to it
    ImGui::SetCursorPos(ImVec2(px(12), (h - ImGui::GetTextLineHeight()) / 2));
    ImGui::TextUnformatted(title);
    ImGui::SetCursorPosY(h);
}

// ---------- The frame ----------

void App::frame() {
    animatedThisFrame_ = false;
    // Piece set changes happen here, before anything is drawn, so no texture is freed while a draw list uses it.
    pieces_.beginFrame();
    if (rescanPieceSets_) {
        rescanPieceSets_ = false;
        scanPieceSets();
    }
    if (pendingPieceSet_) {
        const int index = *pendingPieceSet_;
        pendingPieceSet_.reset();
        choosePieceSet(index, true);
    }
    {
        std::optional<std::filesystem::path> open;
        std::optional<std::filesystem::path> save;
        std::optional<std::pair<std::filesystem::path, ExportFile>> exported;
        {
            std::lock_guard lock(dialogMutex_);
            open.swap(dialogOpen_);
            save.swap(dialogSave_);
            exported.swap(dialogExport_);
        }
        if (exported) writeExport(exported->first, exported->second);
        if (open) openPath(*open);
        if (save) savePath(save->extension().empty() ? save->replace_extension(".pgn") : *save);
    }
    pollOnline();
    pollWorkers();
    updateClocks();
    updateTutor();
    startBotIfNeeded();
    updateAnalysis();
    updateHint();

    const std::string title = "Chess from Scratch \xe2\x80\x94 " + gameTitle();
    if (title != windowTitle_) {
        windowTitle_ = title;
        SDL_SetWindowTitle(window_, title.c_str());
    }

    handleShortcuts();
    drawMenuBar();

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 origin = vp->WorkPos;
    const ImVec2 full = vp->WorkSize;
    const float statusH = std::round(px(28));
    const float activityW = std::round(px(48));
    const float bodyH = full.y - statusH;
    float sideW = settings_.showSideBar ? std::round(px(static_cast<float>(settings_.sideBarWidth))) : 0;
    sideW = std::min(sideW, std::max(0.0f, full.x - activityW - px(420)));
    const float mainX = origin.x + activityW + sideW;
    const float mainW = full.x - activityW - sideW;
    float panelH = settings_.showPanel ? std::round(px(static_cast<float>(settings_.panelHeight))) : 0;
    panelH = std::min(panelH, bodyH * 0.6f);
    // In a short window the board comes first: the panel gives way, down to its tabs, before the board gets tiny.
    const float boardNeeds = px(388); // the tab, the breadcrumbs, both players and a small board
    if (panelH > 0) panelH = std::min(panelH, std::max(px(40), bodyH - boardNeeds));

    // Behind the panes, so where one starts a fraction of a pixel late the gap looks like a border and not a black line.
    ImGui::GetBackgroundDrawList()->AddRectFilled(origin, ImVec2(origin.x + full.x, origin.y + full.y),
                                                  toU32(theme().border));
    drawActivityBar(origin, ImVec2(activityW, bodyH));
    if (sideW > 0) drawSideBar(ImVec2(origin.x + activityW, origin.y), ImVec2(sideW, bodyH));
    drawEditor(ImVec2(mainX, origin.y), ImVec2(mainW, bodyH - panelH));
    if (panelH > 0) drawPanel(ImVec2(mainX, origin.y + bodyH - panelH), ImVec2(mainW, panelH));
    drawStatusBar(ImVec2(origin.x, origin.y + bodyH), ImVec2(full.x, statusH));

    // Splitters: drag the side bar's edge or the panel's top edge to resize them.
    const auto splitter = [&](const char* id, ImVec2 pos, ImVec2 size, bool horizontal, int& value, int lo, int hi,
                              float sign) {
        ImGui::SetNextWindowPos(pos);
        ImGui::SetNextWindowSize(size);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1)); // the default minimum of 32 would eat clicks
        ImGui::Begin(id, nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoFocusOnAppearing);
        ImGui::PopStyleVar(2);
        ImGui::InvisibleButton("##drag", size);
        const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
        if (hot) ImGui::SetMouseCursor(horizontal ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
        if (ImGui::IsItemActive()) {
            const float delta = horizontal ? ImGui::GetIO().MouseDelta.x : ImGui::GetIO().MouseDelta.y;
            value = std::clamp(value + static_cast<int>(std::lround(sign * delta / scale_)), lo, hi);
        }
        if (ImGui::IsItemDeactivated()) saveSettings();
        if (hot) {
            ImGui::GetWindowDrawList()->AddRectFilled(pos, pos + size, toU32(theme().accent));
        }
        ImGui::End();
    };
    const float grip = px(4);
    if (sideW > 0) {
        splitter("##sideSplit", ImVec2(mainX - grip / 2, origin.y), ImVec2(grip, bodyH), true, settings_.sideBarWidth,
                 180, 600, 1);
    }
    if (panelH > 0) {
        splitter("##panelSplit", ImVec2(mainX, origin.y + bodyH - panelH - grip / 2), ImVec2(mainW, grip), false,
                 settings_.panelHeight, 80, 600, -1);
    }

    drawModals();
    drawCommandPalette();
    drawToasts(ImVec2(origin.x + full.x - px(14), origin.y + bodyH - px(12)));
}

// ---------- Menu bar ----------

void App::drawMenuBar() {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(px(8), px(7)));
    if (!ImGui::BeginMainMenuBar()) {
        ImGui::PopStyleVar();
        return;
    }
    ImGui::PopStyleVar();
    const Theme& t = theme();
    // A small knight as the app's mark, where VS Code shows its logo.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float h = ImGui::GetFrameHeight();
        iconKnight(ImGui::GetWindowDrawList(), ImVec2(p.x + h * 0.5f, p.y + h * 0.5f), h * 0.75f, toU32(t.accent),
                   toU32(t.titleBar), t);
        ImGui::Dummy(ImVec2(h, h));
    }
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New Game", keys(true, false, "N").c_str())) newGameAsChosen();
        ImGui::Separator();
        if (ImGui::MenuItem("Open...", keys(true, false, "O").c_str())) openFileDialog();
        if (ImGui::MenuItem("Save", keys(true, false, "S").c_str())) saveToGamesFolder();
        if (ImGui::MenuItem("Save As...", keys(true, true, "S").c_str())) saveFileDialog();
        if (ImGui::BeginMenu("Export")) {
            if (ImGui::MenuItem("Reviewed Game (PGN)...")) exportAnnotatedGame();
            if (ImGui::MenuItem("Mistakes to Practice (EPD)...")) exportMistakes();
            if (ImGui::MenuItem("Table of Saved Games (CSV)...")) exportGameTable();
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Copy Game (PGN)")) copyPgn();
        if (ImGui::MenuItem("Copy Position (FEN)", keys(true, true, "C").c_str())) copyFen();
        if (ImGui::MenuItem("Paste Game or Position", keys(true, true, "V").c_str())) pasteFromClipboard();
        ImGui::Separator();
        if (ImGui::MenuItem("Quit", keys(true, false, "Q").c_str())) quit_ = true;
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Game")) {
        const bool over = status().isOver();
        if (ImGui::MenuItem("Take Back", keys(true, false, "Z").c_str(), false,
                            plies() > 0 || proposed_ || tamerlaneProposed_)) {
            takeback();
        }
        if (ImGui::MenuItem("Type a Move", "M", false, !over && !setup_)) typeMove();
        if (ImGui::MenuItem("Hint", "H", false, canAskHint())) askHint();
        if (ImGui::MenuItem("Offer a Draw", nullptr, false, !over && plies() > 0 && !aside_)) offerDraw();
        if (ImGui::MenuItem("Resign", nullptr, false, !over && !aside_)) {
            if (settings_.confirmResign) resignConfirm_ = true;
            else resign();
        }
        if (ImGui::MenuItem("Rematch", nullptr, false, over)) rematch();
        const bool here = setup_ || (plies() > 0 && canPlayFromHere());
        if (ImGui::MenuItem("Play from Here", nullptr, false, here)) playFromHere();
        if (setup_ ? ImGui::MenuItem("Back to the Game") : ImGui::MenuItem("Set Up a Position")) {
            setup_ ? backToGame() : startSetup();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Review Game", nullptr, false, plies() > 0 && analysisAllowed())) startReview();
        if (practice_ ? ImGui::MenuItem("Stop Practicing")
                      : ImGui::MenuItem("Practice Your Mistakes", nullptr, false, s_.review.has_value())) {
            practice_ ? backToGame() : startPractice();
        }
        if (ImGui::MenuItem("Evaluation Bar", keys(true, false, "E").c_str(), settings_.showEvalBar)) toggleEvalBar();
        ImGui::Separator();
        if (ImGui::MenuItem("Invite a Friend", nullptr, false, !online_)) {
            hostOnline();
            view_ = View::Play;
            settings_.showSideBar = true;
        }
        if (ImGui::MenuItem("Leave Online Game", nullptr, false, online_ != nullptr)) {
            if (!askToLeaveOnline({})) leaveOnline();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        if (ImGui::MenuItem("Command Palette...", keys(true, true, "P").c_str())) {
            paletteOpen_ = true;
            paletteJustOpened_ = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Side Bar", keys(true, false, "B").c_str(), settings_.showSideBar)) {
            settings_.showSideBar = !settings_.showSideBar;
        }
        if (ImGui::MenuItem("Panel", keys(true, false, "J").c_str(), settings_.showPanel)) {
            settings_.showPanel = !settings_.showPanel;
        }
        if (ImGui::MenuItem("Flip Board", "F")) s_.flipped = !s_.flipped;
        ImGui::Separator();
        if (ImGui::BeginMenu("Theme")) {
            for (const Theme& th : builtInThemes()) {
                if (ImGui::MenuItem(th.name.c_str(), nullptr, th.name == settings_.theme)) {
                    settings_.theme = th.name;
                    styleDirty_ = true;
                    saveSettings();
                }
            }
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Zoom In", keys(true, false, "=").c_str())) {
            settings_.uiScale = std::min(2.0f, settings_.uiScale + 0.1f);
            styleDirty_ = true;
        }
        if (ImGui::MenuItem("Zoom Out", keys(true, false, "-").c_str())) {
            settings_.uiScale = std::max(0.75f, settings_.uiScale - 0.1f);
            styleDirty_ = true;
        }
        if (ImGui::MenuItem("Reset Zoom", keys(true, false, "0").c_str())) {
            settings_.uiScale = 1.0f;
            styleDirty_ = true;
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Help")) {
        if (ImGui::MenuItem("Keyboard Shortcuts")) openShortcuts_ = true;
        if (ImGui::MenuItem("About Chess from Scratch")) openAbout_ = true;
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

// ---------- Activity bar ----------

void App::drawActivityBar(ImVec2 pos, ImVec2 size) {
    const Theme& t = theme();
    beginPane("##activity", pos, size, t.activityBar);
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float cell = size.x;
    std::optional<std::pair<ImVec2, ImVec2>> marker; // the open view's edge marker, which glides between icons
    const auto item = [&](int index, View v, const char* label, bool bottom) {
        const ImVec2 at = bottom ? ImVec2(pos.x, pos.y + size.y - cell * (index + 1)) : ImVec2(pos.x, pos.y + cell * index);
        ImGui::SetCursorScreenPos(at);
        ImGui::PushID(index + (bottom ? 100 : 0));
        const bool clicked = ImGui::InvisibleButton("##item", ImVec2(cell, cell));
        ImGui::PopID();
        const bool active = settings_.showSideBar && view_ == v;
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) tip(label);
        if (clicked) {
            // As in VS Code: clicking the open view's icon hides the side bar.
            if (active) {
                settings_.showSideBar = false;
            } else {
                view_ = v;
                settings_.showSideBar = true;
            }
        }
        const ImU32 col = toU32(active || hovered ? t.activityIconActive : t.activityIcon);
        if (active) marker = glideTo(activityGlide_, static_cast<int>(v), pos, at, ImVec2(at.x + px(2), at.y + cell));
        const ImVec2 c(at.x + cell * 0.5f, at.y + cell * 0.5f);
        const float s = cell * 0.62f;
        switch (v) {
            case View::Explorer: iconFiles(d, c, s, col); break;
            case View::Play: iconKnight(d, c, s * 1.05f, col, toU32(t.activityBar), t); break;
            case View::Review: iconChart(d, c, s, col); break;
            case View::Settings: iconGear(d, c, s, col, toU32(t.activityBar)); break;
        }
    };
    item(0, View::Explorer, "Games", false);
    item(1, View::Play, "Play", false);
    item(2, View::Review, "Review", false);
    item(0, View::Settings, "Settings", true);
    if (marker) d->AddRectFilled(marker->first, marker->second, toU32(t.accent));
    else activityGlide_.reset(); // the side bar is hidden: appear in place when it's back
    ImGui::End();
}

// ---------- Side bar ----------

void App::drawSideBar(ImVec2 pos, ImVec2 size) {
    const Theme& t = theme();
    beginPane("##sidebar", pos, size, t.sideBar);
    ImGui::GetWindowDrawList()->AddLine(ImVec2(pos.x + size.x - 1, pos.y), ImVec2(pos.x + size.x - 1, pos.y + size.y),
                                        toU32(t.border));
    switch (view_) {
        case View::Explorer: sideBarTitle("Games"); break;
        case View::Play: sideBarTitle("Play"); break;
        case View::Review: sideBarTitle(practice_ ? "Practice" : "Review"); break;
        case View::Settings: sideBarTitle("Settings"); break;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(12), px(4)));
    ImGui::BeginChild("##sideContent", ImVec2(size.x - 1, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    switch (view_) {
        case View::Explorer: drawExplorerView(); break;
        case View::Play: drawPlayView(); break;
        case View::Review: practice_ ? drawPracticeView() : drawReviewView(); break;
        case View::Settings: drawSettingsView(); break;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::End();
}

std::vector<std::filesystem::path> App::savedGameFiles() const {
    std::vector<std::filesystem::path> files;
    const std::filesystem::path dir = gamesFolder();
    std::error_code ec;
    if (!dir.empty() && std::filesystem::is_directory(dir, ec)) {
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            const std::string ext = pathToUtf8(entry.path().extension());
            if (entry.is_regular_file() && (ext == ".pgn" || ext == ".fen")) files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end(), std::greater<>()); // file names start with the date
    return files;
}

void App::drawExplorerView() {
    const Theme& t = theme();
    const std::filesystem::path dir = gamesFolder();
    if (Clock::now() - explorerScanned_ > std::chrono::seconds(3)) {
        explorerScanned_ = Clock::now();
        explorerFiles_ = savedGameFiles();
    }

    if (sectionHeader("Open game")) {
        ImGui::Indent(px(8));
        ImGui::TextUnformatted(gameTitle().c_str());
        const int moves = (plies() + 1) / 2;
        ImGui::TextColored(t.textMuted, "%s \xc2\xb7 %d %s", statusText().c_str(), moves,
                           moves == 1 ? "move" : "moves");
        if (!s_.openFile.empty()) ImGui::TextColored(t.textMuted, "%s", pathToUtf8(s_.openFile.filename()).c_str());
        ImGui::Unindent(px(8));
        ImGui::Spacing();
    }
    if (gameFile_) drawGameFile();
    if (sectionHeader("Saved games")) {
        if (explorerFiles_.empty()) {
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(t.textMuted, "No saved games yet. Press %s to save this one.",
                               keys(true, false, "S").c_str());
            ImGui::PopTextWrapPos();
        }
        for (const auto& path : explorerFiles_) {
            const bool current = path == s_.openFile;
            ImGui::PushID(pathToUtf8(path).c_str());
            const ImVec2 p = ImGui::GetCursorScreenPos();
            if (ImGui::Selectable("##file", current, 0, ImVec2(0, ImGui::GetTextLineHeight() + px(4)))) openPath(path);
            if (ImGui::IsItemHovered()) tip(pathToUtf8(path));
            ImDrawList* d = ImGui::GetWindowDrawList();
            const float h = ImGui::GetTextLineHeight() + px(4);
            // A small file glyph, then the name without its extension.
            d->AddRect(ImVec2(p.x + px(6), p.y + h * 0.18f), ImVec2(p.x + px(16), p.y + h * 0.82f),
                       toU32(t.accent), px(1.5f), 0, px(1.4f));
            d->AddText(ImVec2(p.x + px(24), p.y + px(2)), toU32(t.text), pathToUtf8(path.stem()).c_str());
            ImGui::PopID();
        }
        ImGui::Spacing();
        if (ImGui::Button("Open...")) openFileDialog();
        ImGui::SameLine();
        if (ImGui::Button("Save")) saveToGamesFolder();
        ImGui::SameLine();
        if (!dir.empty() && ImGui::Button("Show folder")) showFolder(dir);
    }
}

void App::drawGameFile() {
    const Theme& t = theme();
    const std::string count = std::to_string(gameFile_->size()) + " games in ";
    const std::string name =
        gameFile_->path().empty() ? "the clipboard's text" : pathToUtf8(gameFile_->path().filename());
    if (!sectionHeader((count + name + "###gameFile").c_str())) return;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputTextWithHint("##searchGames", "Search: a name, a year, an event", gameFileSearch_,
                                 sizeof gameFileSearch_)) {
        gameFile_->search(gameFileSearch_);
        scrollToGame_ = true;
    }
    focusRing();
    const std::vector<int>& shown = gameFile_->shown();
    const float line = ImGui::GetTextLineHeight();
    const float rowH = std::round(line + px(type::SMALL + 13));
    // About half the side bar at most, so the saved games stay in reach.
    const float most = std::max(4 * rowH, std::round(ImGui::GetWindowHeight() * 0.45f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0));
    ImGui::BeginChild("##gameList", ImVec2(0, std::min(most, rowH * std::max<float>(1, shown.size()))));
    if (shown.empty()) ImGui::TextColored(t.textMuted, "No game matches");
    if (scrollToGame_) {
        const auto at = std::lower_bound(shown.begin(), shown.end(), s_.fileGame);
        const bool there = at != shown.end() && *at == s_.fileGame;
        const float y = there ? static_cast<float>(at - shown.begin()) * rowH : 0;
        ImGui::SetScrollY(y - (ImGui::GetWindowHeight() - rowH) / 2);
        scrollToGame_ = false;
    }
    int pressed = -1;
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(shown.size()), rowH);
    while (clipper.Step()) {
        for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
            const int game = shown[static_cast<std::size_t>(row)];
            ImGui::PushID(game);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x - 2 * px(8);
            if (ImGui::Selectable("##game", game == s_.fileGame, 0, ImVec2(0, rowH))) pressed = game;
            const std::string& title = gameFile_->title(game);
            const std::string& details = gameFile_->details(game);
            const std::string fittedTitle = fitText(title, w);
            ImDrawList* d = ImGui::GetWindowDrawList();
            d->AddText(ImVec2(p.x + px(8), p.y + px(4)), toU32(t.text), fittedTitle.c_str());
            ImGui::PushFont(nullptr, type::SMALL);
            const std::string fittedDetails = fitText(details, w);
            d->AddText(ImVec2(p.x + px(8), p.y + px(6) + line), toU32(t.textMuted), fittedDetails.c_str());
            ImGui::PopFont();
            if ((fittedTitle != title || fittedDetails != details) &&
                ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                tip(title + "\n" + details);
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::Spacing();
    if (pressed >= 0) openFromFile(pressed);
}

void App::drawPlayView() {
    const Theme& t = theme();
    const auto& bots = builtInBots();
    if (setup_) {
        drawSetupSection();
    } else if (sectionHeader("Game")) {
        const char* labels[] = {"Standard", "Chess960", "Tamerlane"};
        chipRow("##variant", labels, NUM_VARIANTS, newGameVariant_, newGameVariantGlide_);
        if (newGameVariant_ == static_cast<int>(Variant::Chess960)) {
            caption("The pieces behind the pawns start in a different order.", t);
            bool random = settings_.chess960Start < 0;
            if (checkbox("Random start position", random)) {
                settings_.chess960Start = random ? -1 : CHESS960_STANDARD_POSITION;
                saveSettings();
            }
            if (settings_.chess960Start >= 0) {
                int number = settings_.chess960Start;
                ImGui::SetNextItemWidth(px(130));
                if (ImGui::InputInt("##start960", &number)) {
                    settings_.chess960Start = std::clamp(number, 0, NUM_CHESS960_POSITIONS - 1);
                }
                if (ImGui::IsItemDeactivatedAfterEdit()) saveSettings();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) tip("The position's number, 0 to 959. 518 is standard chess.");
                ImGui::SameLine();
                ImGui::PushFont(monoFont_, type::BODY);
                ImGui::TextColored(t.textMuted, "%s", chess960BackRank(settings_.chess960Start).c_str());
                ImGui::PopFont();
            }
        } else if (newGameVariant_ == static_cast<int>(Variant::Tamerlane)) {
            caption("The great chess of Timur's court: 112 squares, and giraffes, camels and elephants.", t);
            const char* setups[] = {"Masculine", "Feminine", "Third"};
            if (chipRow("##setup", setups, tamerlane::NUM_SETUPS, settings_.tamerlaneSetup, tamerlaneSetupGlide_)) saveSettings();
            caption("The three starting arrangements in the old books.", t);
        }
        if (ImGui::Button("Set up a position...")) startSetup();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            tip("Put the pieces where you like and play from there. Your game waits meanwhile.");
        }
        ImGui::Spacing();
    }
    if (sectionHeader("Opponent")) {
        const float rowH = ImGui::GetTextLineHeight() + px(type::SMALL + 15);
        // The rows go on top; the chosen row's highlight goes under them once it's known where that row is.
        ImDrawList* list = ImGui::GetWindowDrawList();
        list->ChannelsSplit(2);
        list->ChannelsSetCurrent(1);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImVec2 chosenMin;
        ImVec2 chosenMax;
        for (int i = 0; i <= static_cast<int>(bots.size()); ++i) {
            ImGui::PushID(i);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x;
            if (ImGui::Selectable("##opponent", false, 0, ImVec2(0, rowH))) newGameOpponent_ = i;
            if (newGameOpponent_ == i) {
                chosenMin = ImGui::GetItemRectMin();
                chosenMax = ImGui::GetItemRectMax();
            }
            ImDrawList* d = ImGui::GetWindowDrawList();
            const float line = ImGui::GetTextLineHeight();
            const float pad = px(8);
            const std::string name = i == 0 ? "Two players" : bots[i - 1].name;
            const bool rated = setup_ || newGameVariant_ != static_cast<int>(Variant::Tamerlane);
            const std::string about = i == 0 ? "Take turns on this computer" : bots[i - 1].tagline;
            d->AddText(ImVec2(p.x + pad, p.y + px(6)), toU32(t.text), name.c_str());
            ImGui::PushFont(nullptr, type::SMALL);
            const float small = ImGui::GetTextLineHeight();
            if (i > 0) {
                // The ratings come from standard chess, so they'd say nothing about Tamerlane chess.
                std::string strength = "Level " + std::to_string(bots[i - 1].level);
                if (rated) strength += " \xc2\xb7 " + std::to_string(bots[i - 1].approxRating);
                const float sw = ImGui::CalcTextSize(strength.c_str()).x;
                d->AddText(ImVec2(p.x + w - sw - pad, p.y + px(6) + (line - small) / 2), toU32(t.textMuted),
                           strength.c_str());
            }
            d->AddText(ImVec2(p.x + pad, p.y + px(9) + line), toU32(t.textMuted), fitText(about, w - 2 * pad).c_str());
            ImGui::PopFont();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip) && i > 0) {
                if (rated) {
                    tip(about + ". " + bots[i - 1].description + " Rated about " +
                        std::to_string(bots[i - 1].approxRating) + ".");
                } else {
                    tip("Level " + std::to_string(bots[i - 1].level) + " of " + std::to_string(bots.size()) + ".");
                }
            }
            ImGui::PopID();
        }
        list->ChannelsSetCurrent(0);
        const auto [h0, h1] = glideTo(opponentGlide_, newGameOpponent_, origin, chosenMin, chosenMax);
        list->AddRectFilled(h0, h1, toU32(t.selection));
        list->ChannelsMerge();
        ImGui::Spacing();
    }
    if (newGameOpponent_ > 0 && sectionHeader("Play as")) {
        const char* labels[] = {"White", "Black", "Random"};
        chipRow("##playAs", labels, 3, newGameColor_, newGameColorGlide_);
        ImGui::Spacing();
    }
    if (sectionHeader("Clock")) {
        int clock = newGameClock_.index();
        if (chipRow("##clock", ClockChoice::LABELS.data(), static_cast<int>(ClockChoice::LABELS.size()), clock,
                    newGameClockGlide_)) {
            newGameClock_.choose(clock);
        }
        if (newGameClock_.isCustom()) {
            int minutes = newGameClock_.minutes();
            int increment = newGameClock_.increment();
            bool changed = false;
            bool done = false;
            const auto field = [&](const char* id, const char* label, int& value) {
                ImGui::SetNextItemWidth(px(110));
                changed = ImGui::InputInt(id, &value) || changed;
                done = ImGui::IsItemDeactivatedAfterEdit() || done;
                focusRing();
                ImGui::SameLine();
                ImGui::TextUnformatted(label);
            };
            field("##clockMinutes", "minutes each", minutes);
            field("##clockIncrement", "seconds a move", increment);
            if (changed) newGameClock_.setCustom(minutes, increment);
            if (done) {
                settings_.customClock = newGameClock_.custom().toPgnTag();
                saveSettings();
            }
        }
        if (const auto chosen = chosenClock()) {
            caption(clockDescription(chosen->baseMs, chosen->incrementMs), t);
        }
        ImGui::Spacing();
    }
    ImGui::Spacing();
    if (setup_) {
        ImGui::BeginDisabled(!setup_->editor.problem().empty());
        if (primaryButton("Play this position", ImVec2(-1, px(38)))) playSetup();
        ImGui::EndDisabled();
        if (setup_ && ImGui::Button("Back to the game", ImVec2(-1, px(34)))) backToGame();
        return;
    }
    if (primaryButton("Start game", ImVec2(-1, px(38)))) newGameAsChosen();
    if (plies() > 0 && canPlayFromHere()) {
        if (ImGui::Button("Play from this position", ImVec2(-1, px(34)))) playFromHere();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) tip("A new game that starts as the board is now");
    }
    ImGui::Spacing();
    ImGui::Spacing();
    if (sectionHeader("Play online", online_ != nullptr)) {
        drawOnlineSection();
        ImGui::Spacing();
    }
    if (sectionHeader("This game")) {
        ImGui::TextUnformatted(gameTitle().c_str());
        const GameStatus s = status();
        ImGui::TextColored(s.isOver() ? t.text : t.textMuted, "%s", statusText().c_str());
        if (s_.timeControl) {
            ImGui::TextColored(t.textMuted, "Clock %s",
                               clockName(s_.timeControl->baseMs, s_.timeControl->incrementMs).c_str());
        }
        ImGui::Spacing();
        ImGui::BeginDisabled(plies() == 0 && !proposed_ && !tamerlaneProposed_);
        if (ImGui::Button("Take back")) takeback();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (s.isOver()) {
            if (ImGui::Button("Rematch")) rematch();
        } else {
            // Holding the button takes the place of "Are you sure?" here; the menu and the command palette still ask.
            const bool resignNow = settings_.confirmResign ? holdButton("Resign", "Hold to resign", resignHold_)
                                                           : ImGui::Button("Resign");
            if (resignNow) resign();
        }
        ImGui::SameLine();
        if (ImGui::Button("Flip")) s_.flipped = !s_.flipped;
        if (onlineGameOn()) {
            const bool offered = online_->session.drawOffered(true);
            ImGui::BeginDisabled(offered);
            if (ImGui::Button(offered ? "Draw offered###draw" : "Offer a draw###draw")) offerDraw();
            ImGui::EndDisabled();
        } else if (!s.isOver()) {
            ImGui::BeginDisabled(plies() == 0 || aside_.has_value());
            if (ImGui::Button("Offer a draw")) offerDraw();
            ImGui::EndDisabled();
        }
        if (s_.tamerlane) {
            ImGui::Spacing();
            if (sectionHeader("How the pieces move", false)) drawTamerlanePieceList();
        }
        if (!analysisAllowed()) return; // no hints
        // Hint, on the same line if the side bar is wide enough.
        // While a bot is to move, it counts the player's hints: the bot has none to use.
        const int toMove = static_cast<int>(s_.game.board().sideToMove());
        const int left = s_.hints[s_.sides[toMove].human() ? toMove : 1 - toMove].left();
        const std::string hint = hintThinking_                      ? "Thinking...###hint"
                                 : hintStep() == Hints::Step::Piece ? "Show move###hint"
                                                                    : "Hint (" + std::to_string(left) + ")###hint";
        const float hintW = ImGui::CalcTextSize(hint.c_str(), nullptr, true).x + 2 * ImGui::GetStyle().FramePadding.x;
        const float right = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + hintW;
        if (right <= ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x) ImGui::SameLine();
        ImGui::BeginDisabled(!canAskHint());
        if (ImGui::Button(hint.c_str())) askHint();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            tip("Shows the piece to move, then the move (H). " + std::to_string(Hints::PER_GAME) + " per game.");
        }
    }
}

void App::drawReviewView() {
    const Theme& t = theme();
    // While a review runs, the results' layout is already there, with what's known filled in (names, row labels) and
    // a shimmering placeholder for each number still to come, so nothing moves when the numbers arrive. They then
    // fade up over where the placeholders were.
    const bool loading = reviewWorker_.busy();
    const double now = ImGui::GetTime();
    const float band = px(70);
    const float sheen = ImGui::GetWindowPos().x - band + (ImGui::GetWindowWidth() + 2 * band) * motion::shimmer(now);
    const motion::Entrance in = loading ? motion::Entrance{} : motion::entrance(now - reviewShownAt_, motionOn());
    if (!in.done()) animatedThisFrame_ = true;
    const float rise = in.offset * px(6);
    if (!loading && !s_.review && !analysisAllowed()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(t.textMuted, "%s",
                           s_.tamerlane ? "Reviews are for standard chess and Chess960. The engine behind them doesn't know "
                                        "Tamerlane chess."
                                      : "You can review this game once it's over.");
        ImGui::PopTextWrapPos();
    } else if (!loading && !s_.review) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(t.textMuted,
                           "Find your mistakes, see the better moves, and get an accuracy score.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        ImGui::BeginDisabled(s_.game.moves().empty());
        if (primaryButton("Review game", ImVec2(-1, px(38)))) startReview();
        ImGui::EndDisabled();
    } else {
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * in.alpha);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + rise);
        const PlayerSummary placeholder;
        const auto summary = [&](Color c) -> const PlayerSummary& {
            return loading ? placeholder : s_.review->player(c);
        };
        // Accuracy cards side by side.
        const float w = (ImGui::GetContentRegionAvail().x - px(8)) / 2;
        for (int c = 0; c < 2; ++c) {
            if (c) ImGui::SameLine(0, px(8));
            const PlayerSummary& s = summary(static_cast<Color>(c));
            ImGui::PushID(c);
            ImGui::PushStyleColor(ImGuiCol_ChildBg, t.dark ? withAlpha(t.text, 0.04f) : withAlpha(t.text, 0.03f));
            ImGui::PushStyleColor(ImGuiCol_Border, t.border);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, t.rounding);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(12), px(10)));
            ImGui::BeginChild("##card", ImVec2(w, 0),
                              ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);
            ImGui::PopStyleVar();
            ImGui::TextUnformatted(fitText(playerName(static_cast<Color>(c)), ImGui::GetContentRegionAvail().x).c_str());
            ImGui::PushFont(nullptr, type::FIGURE);
            if (loading) {
                skeletonLine(ImGui::CalcTextSize("00.0%").x, sheen);
            } else {
                ImGui::Text("%.1f%%", s.accuracy);
            }
            ImGui::PopFont();
            caption("Accuracy", t);
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(2);
            ImGui::PopID();
        }
        ImGui::Spacing();
        const float graphH = px(88);
        if (loading) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float graphW = ImGui::GetContentRegionAvail().x;
            ImGui::Dummy(ImVec2(graphW, graphH));
            skeletonBox(p, ImVec2(p.x + graphW, p.y + graphH), sheen);
        } else {
            drawEvalGraph(graphH);
        }
        caption("White's winning chances", t);
        ImGui::Spacing();
        if (ImGui::BeginTable("##summary", 3, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch, 2.0f);
            ImGui::TableSetupColumn("White", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("Black", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableNextRow();
            for (const char* heading : {"", "White", "Black"}) {
                ImGui::TableNextColumn();
                caption(heading, t);
            }
            const auto row = [&](const char* label, int white, int black, MoveQuality quality) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                // The same icon as in the lists of moves, so the color is never the only sign, nor hard to read as text.
                const float line = ImGui::GetTextLineHeight();
                const ImVec2 p = ImGui::GetCursorScreenPos();
                iconSeverity(ImGui::GetWindowDrawList(), ImVec2(p.x + line / 2, p.y + line / 2), line, quality, t);
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + line + px(6));
                ImGui::TextUnformatted(label);
                for (const int n : {white, black}) {
                    ImGui::TableNextColumn();
                    if (loading) {
                        skeletonLine(ImGui::CalcTextSize("00").x, sheen);
                    } else {
                        ImGui::Text("%d", n);
                    }
                }
            };
            const PlayerSummary& white = summary(Color::White);
            const PlayerSummary& black = summary(Color::Black);
            row("Inaccuracies", white.inaccuracies, black.inaccuracies, MoveQuality::Inaccuracy);
            row("Mistakes", white.mistakes, black.mistakes, MoveQuality::Mistake);
            row("Blunders", white.blunders, black.blunders, MoveQuality::Blunder);
            // In pawns, which players know, rather than the engine's centipawns.
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextColored(t.textMuted, "Avg. pawns lost");
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                tip("How much each move gave away on average, measured in pawns. Lower is better.");
            }
            for (const int loss : {white.averageCentipawnLoss, black.averageCentipawnLoss}) {
                ImGui::TableNextColumn();
                if (loading) skeletonLine(ImGui::CalcTextSize("0.0").x, sheen);
                else ImGui::Text("%.1f", loss / 100.0);
            }
            ImGui::EndTable();
        }
        ImGui::Spacing();
        const bool momentsOpen = sectionHeader("Key moments");
        if (momentsOpen && loading) {
            const float h = ImGui::GetTextLineHeight() + px(4);
            for (const float f : {0.72f, 0.55f, 0.64f}) skeletonLine(ImGui::GetContentRegionAvail().x * f, sheen, h);
        } else if (momentsOpen) {
            bool any = false;
            for (int i = 0; i < static_cast<int>(s_.review->moves.size()); ++i) {
                const MoveAnalysis& m = s_.review->moves[i];
                if (m.quality != MoveQuality::Mistake && m.quality != MoveQuality::Blunder) continue;
                any = true;
                const Board& before = s_.positions[i];
                const int number = before.fullmoveNumber();
                const std::string label = std::to_string(number) + (before.sideToMove() == Color::White ? ". " : "... ") +
                                          s_.san[i] + qualityGlyph(m.quality);
                ImGui::PushID(i);
                const ImVec2 p = ImGui::GetCursorScreenPos();
                const float h = ImGui::GetTextLineHeight() + px(4);
                if (ImGui::Selectable("##moment", s_.viewPly == i + 1, 0, ImVec2(0, h))) setView(i + 1, false);
                ImDrawList* d = ImGui::GetWindowDrawList();
                iconSeverity(d, ImVec2(p.x + px(10), p.y + h / 2), h * 0.8f, m.quality, t);
                d->AddText(ImVec2(p.x + px(22), p.y + px(2)), ImGui::GetColorU32(t.text), label.c_str());
                const std::string best = toSan(before, m.best) + " was better";
                d->AddText(ImVec2(p.x + px(22) + ImGui::CalcTextSize(label.c_str()).x + px(10), p.y + px(2)),
                           ImGui::GetColorU32(t.textMuted), best.c_str());
                ImGui::PopID();
            }
            if (!any) ImGui::TextColored(t.success, "No mistakes or blunders. Clean game!");
        }
        ImGui::Spacing();
        if (loading) {
            const int total = std::max(1, reviewWorker_.total());
            ImGui::TextColored(t.textMuted, "Reviewing move %d of %d", reviewWorker_.done(), total);
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, t.accent);
            ImGui::ProgressBar(static_cast<float>(reviewWorker_.done()) / total, ImVec2(-1, px(6)), "");
            ImGui::PopStyleColor();
            if (ImGui::Button("Cancel")) reviewWorker_.cancel();
        } else {
            const bool practice = hasMistakesToPractice() && primaryButton("Practice mistakes", ImVec2(-1, px(38)));
            if (ImGui::Button("Review again")) startReview();
            ImGui::SameLine();
            if (ImGui::Button("Export...")) exportAnnotatedGame();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                tip("Save the game with this review in it, to open in other chess programs");
            }
            if (practice) startPractice(); // last, because it takes this review off the screen
        }
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - rise);
        ImGui::PopStyleVar(); // Alpha
    }
    ImGui::Spacing();
    if (sectionHeader("Analysis")) {
        bool on = settings_.showEvalBar;
        if (checkbox("Evaluation bar", on)) toggleEvalBar();
        caption("Who's winning, and the engine's best move", t,
                ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
    }
}

void App::drawEvalGraph(float height) {
    const Theme& t = theme();
    const std::vector<float> chances = whiteChances(s_.game, *s_.review);
    // On whole pixels, so the thin lines are the same all along, and a pixel inside the frame, clear of its corners.
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 frame0(std::round(at.x), std::round(at.y));
    const ImVec2 frame1(std::round(at.x + ImGui::GetContentRegionAvail().x), std::round(at.y + height));
    const ImVec2 p0(frame0.x + 1, frame0.y + 1);
    const ImVec2 p1(frame1.x - 1, frame1.y - 1);
    const EvalGraph g{p0.x, p0.y, p1.x - p0.x, p1.y - p0.y, plies()};
    ImGui::InvisibleButton("##evalGraph", ImVec2(frame1.x - at.x, height));
    if (chances.empty()) return;

    // Mistakes and blunders have the same icons as in the lists of moves. The worst go on top.
    std::vector<int> marked;
    for (const MoveQuality quality : {MoveQuality::Mistake, MoveQuality::Blunder}) {
        for (std::size_t i = 0; i + 1 < chances.size(); ++i) {
            if (s_.review->moves[i].quality == quality) marked.push_back(static_cast<int>(i) + 1);
        }
    }

    // Pressing goes to the move under the mouse, and dragging runs through the game.
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool pressed = ImGui::IsItemActive();
    std::optional<int> hovered;
    if (pressed && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) hovered = g.plyAt(mouse.x);
    else if (pressed || ImGui::IsItemHovered()) hovered = g.pick(mouse.x, mouse.y, chances, marked, px(7));
    if (pressed && *hovered != s_.viewPly) setView(*hovered, false);

    // White's share under the line and Black's over it, as in the evaluation bar.
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImU32 white = ImGui::GetColorU32(WHITE_SHARE);
    const auto point = [&](int ply) {
        return ImVec2(g.plyX(ply), g.chanceY(chances[static_cast<std::size_t>(ply)]));
    };
    const int last = static_cast<int>(chances.size()) - 1;
    d->AddRectFilled(frame0, frame1, ImGui::GetColorU32(BLACK_SHARE), px(2));
    // One slice for each move. Smoothed edges would leave a seam between two slices, so only the line on top has them.
    const ImDrawListFlags flags = d->Flags;
    d->Flags &= ~ImDrawListFlags_AntiAliasedFill;
    for (int ply = 0; ply < last; ++ply) {
        const ImVec2 a = point(ply);
        const ImVec2 b = point(ply + 1);
        d->AddQuadFilled(a, b, ImVec2(b.x, p1.y), ImVec2(a.x, p1.y), white);
    }
    d->Flags = flags;
    for (int ply = 0; ply <= last; ++ply) d->PathLineTo(point(ply));
    d->PathStroke(white, ImDrawFlags_None, px(1.5f));
    const float middle = std::round(g.chanceY(50));
    d->AddRectFilled(ImVec2(p0.x, middle), ImVec2(p1.x, middle + 1), ImGui::GetColorU32(t.textMuted));
    d->AddRect(frame0, frame1, ImGui::GetColorU32(t.border), px(2));

    // The side bar's color goes around everything drawn on top, so it shows on White's share and on Black's.
    const ImU32 ring = ImGui::GetColorU32(t.sideBar);
    const auto upright = [&](int ply, const ImVec4& color) {
        const float w = std::max(1.0f, std::round(px(2)));
        const float x = std::round(g.plyX(ply) - w / 2);
        d->AddRectFilled(ImVec2(x - 1, p0.y), ImVec2(x + w + 1, p1.y), ring);
        d->AddRectFilled(ImVec2(x, p0.y), ImVec2(x + w, p1.y), ImGui::GetColorU32(color));
    };
    if (hovered && *hovered != s_.viewPly) upright(*hovered, t.textMuted);
    upright(s_.viewPly, t.accent);
    for (const int ply : marked) {
        d->AddCircleFilled(point(ply), px(6.5f), ring);
        iconSeverity(d, point(ply), px(11), s_.review->moves[static_cast<std::size_t>(ply) - 1].quality, t);
    }
    if (s_.viewPly <= last && std::find(marked.begin(), marked.end(), s_.viewPly) == marked.end()) {
        d->AddCircleFilled(point(s_.viewPly), px(6), ring);
        d->AddCircleFilled(point(s_.viewPly), px(4), ImGui::GetColorU32(t.accent));
    }

    if (hovered) {
        std::string text = "Start of the game";
        if (*hovered > 0) {
            const std::size_t move = static_cast<std::size_t>(*hovered) - 1;
            text = numberedMove(*hovered - 1);
            if (move < s_.review->moves.size()) text += qualityGlyph(s_.review->moves[move].quality);
        }
        if (*hovered <= last) text += "\n" + chancesText(chances[static_cast<std::size_t>(*hovered)]);
        tip(text);
    }
}

void App::drawSettingsView() {
    const Theme& t = theme();
    // What a setting does goes under it when its name isn't enough; details that can wait are in its tooltip.
    const float labelX = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x;
    const auto toggle = [&](const char* label, bool& value, const char* about = nullptr, const char* more = nullptr) {
        const bool changed = checkbox(label, value);
        if (changed) saveSettings();
        if (more && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) tip(more);
        if (about) caption(about, t, labelX);
        return changed;
    };
    if (sectionHeader("Appearance")) {
        ImGui::TextColored(t.textMuted, "Color theme");
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##theme", settings_.theme.c_str())) {
            for (const Theme& th : builtInThemes()) {
                if (ImGui::Selectable(th.name.c_str(), th.name == settings_.theme)) {
                    settings_.theme = th.name;
                    styleDirty_ = true;
                    saveSettings();
                }
            }
            ImGui::EndCombo();
        }
        ImGui::Spacing();
        ImGui::TextColored(t.textMuted, "Board");
        // Each board style as a small 2x2 preview.
        const float cell = px(14);
        for (int i = 0; i < static_cast<int>(boardStyles().size()); ++i) {
            const BoardStyle& b = boardStyles()[i];
            const ImVec4 light = i == 0 ? t.lightSquare : b.light;
            const ImVec4 dark = i == 0 ? t.darkSquare : b.dark;
            if (i) ImGui::SameLine();
            ImGui::PushID(i);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("##board", ImVec2(cell * 2 + px(6), cell * 2 + px(6)))) {
                settings_.boardStyle = b.name;
                saveSettings();
            }
            if (ImGui::IsItemHovered()) tip(i == 0 ? "Match the theme" : b.name.c_str());
            ImDrawList* d = ImGui::GetWindowDrawList();
            const ImVec2 o(p.x + px(3), p.y + px(3));
            for (int r = 0; r < 2; ++r)
                for (int c = 0; c < 2; ++c)
                    d->AddRectFilled(ImVec2(o.x + c * cell, o.y + r * cell), ImVec2(o.x + (c + 1) * cell, o.y + (r + 1) * cell),
                                     toU32((r + c) % 2 ? dark : light));
            if (findBoardStyle(settings_.boardStyle) == i) {
                d->AddRect(p, ImVec2(p.x + cell * 2 + px(6), p.y + cell * 2 + px(6)), toU32(t.accent), t.rounding, 0,
                           px(2));
            }
            ImGui::PopID();
        }
        if (const std::string warning = contrastWarning(settings_); !warning.empty()) {
            const float line = ImGui::GetTextLineHeight();
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const ImVec2 center(p.x + line / 2, p.y + line / 2);
            iconSeverity(ImGui::GetWindowDrawList(), center, line, MoveQuality::Mistake, t);
            ImGui::Dummy(ImVec2(line, line));
            ImGui::SameLine();
            ImGui::PushTextWrapPos(0);
            ImGui::TextUnformatted((warning + " Try another board or theme.").c_str());
            ImGui::PopTextWrapPos();
        }
        ImGui::Spacing();
        drawPieceSetPicker();
        ImGui::Spacing();
        ImGui::TextColored(t.textMuted, "Interface size");
        int percent = static_cast<int>(std::lround(settings_.uiScale * 100));
        ImGui::SetNextItemWidth(-1);
        if (ImGui::SliderInt("##scale", &percent, 75, 200, "%d%%")) settings_.uiScale = percent / 100.0f;
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            styleDirty_ = true;
            saveSettings();
        }
        toggle("Reduce motion", settings_.reduceMotion, "Pieces and highlights jump instead of sliding");
        ImGui::Spacing();
    }
    if (sectionHeader("Board")) {
        toggle("Coordinates", settings_.showCoordinates);
        toggle("Legal move dots", settings_.showLegalMoves);
        toggle("Highlight the last move", settings_.highlightLastMove);
        ImGui::BeginDisabled(settings_.reduceMotion);
        toggle("Animate moves", settings_.animateMoves,
               settings_.reduceMotion ? "Off while Reduce motion is on" : nullptr);
        ImGui::EndDisabled();
        ImGui::Spacing();
    }
    if (sectionHeader("Playing")) {
        toggle("Always promote to a queen", settings_.autoQueen);
        if (toggle("Pre-moves", settings_.premoves, "Choose your next move while a bot thinks",
                   "It's played if it's still legal. Right-click or Esc cancels it.") &&
            !settings_.premoves) {
            cancelPremove();
        }
        toggle("Confirm moves", settings_.confirmMoves, "Press Enter or click again to play a move",
               "Esc or a click elsewhere takes the move back. Pre-moves don't ask.");
        toggle("Bots move instantly", settings_.instantBotMoves);
        toggle("Confirm resigning", settings_.confirmResign, nullptr,
               "Hold the Resign button to resign. The menu asks first.");
        bool tutor = settings_.tutor;
        if (checkbox("Tutor mode", tutor)) toggleTutor();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            tip("For games against bots. Clocks stop while you decide, and the game is marked as assisted.");
        }
        caption("Offers to take back a clear mistake", t, labelX);
        bool eval = settings_.showEvalBar;
        if (checkbox("Evaluation bar", eval)) toggleEvalBar();
        caption("Who's winning, and the engine's best move", t, labelX);
        ImGui::Spacing();
    }
    if (sectionHeader("Sound")) {
        toggle("Sound effects", settings_.sound);
        ImGui::BeginDisabled(!settings_.sound);
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderInt("##volume", &settings_.volume, 0, 100, "Volume %d%%");
        // Let the player hear the level they picked.
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            sound_.play(SoundEffect::Move, settings_.volume);
            saveSettings();
        }
        ImGui::EndDisabled();
        ImGui::Spacing();
    }
    if (sectionHeader("Files")) {
        caption("Your game is saved after every move, and comes back when the app reopens.", t);
        toggle("Keep every game", settings_.keepGames, "Saves a game in Games when another takes its place");
        if (const std::filesystem::path folder = gamesFolder(); !folder.empty()) {
            if (ImGui::Button("Show saved games")) showFolder(folder);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) tip(pathToUtf8(folder));
        }
        ImGui::Spacing();
    }
    if (holdButton("Restore default settings", "Hold to restore", restoreDefaultsHold_)) {
        const int w = settings_.windowWidth;
        const int h = settings_.windowHeight;
        settings_ = AppSettings{};
        settings_.windowWidth = w;
        settings_.windowHeight = h;
        styleDirty_ = true;
        stopUnusedAnalysis();
        if (!settings_.tutor) playOn(); // an offer left open would have no mode to belong to
        for (int i = 0; i < static_cast<int>(pieceSets_.size()); ++i) {
            if (pieceSets_[i].id == settings_.pieceSet) pendingPieceSet_ = i; // switched to on the next frame
        }
        saveSettings();
        notify("Default settings restored", t.info);
    }
}

// ---------- Editor: the tab, breadcrumbs, board and moves ----------

void App::drawEditor(ImVec2 pos, ImVec2 size) {
    const Theme& t = theme();
    beginPane("##editor", pos, size, t.editor);
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float tabH = std::round(px(40));
    const float crumbH = std::round(px(28));

    // Tab strip with the one open game, styled like an editor tab.
    d->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + tabH), toU32(t.tabBar));
    d->AddLine(ImVec2(pos.x, pos.y + tabH - 1), ImVec2(pos.x + size.x, pos.y + tabH - 1), toU32(t.border));
    const std::string tabLabel = gameTitle();
    const float tabW = ImGui::CalcTextSize(tabLabel.c_str()).x + px(56);
    d->AddRectFilled(pos, ImVec2(pos.x + tabW, pos.y + tabH), toU32(t.tabActive));
    d->AddRectFilled(pos, ImVec2(pos.x + tabW, pos.y + px(2)), toU32(t.accent));
    d->AddLine(ImVec2(pos.x + tabW, pos.y), ImVec2(pos.x + tabW, pos.y + tabH), toU32(t.border));
    iconKnight(d, ImVec2(pos.x + px(18), pos.y + tabH / 2), px(18), toU32(t.accent), toU32(t.tabActive), t);
    d->AddText(ImVec2(pos.x + px(32), pos.y + (tabH - ImGui::GetTextLineHeight()) / 2), toU32(t.text),
               tabLabel.c_str());
    // A dot like VS Code's unsaved marker while the game has moves that aren't saved to a file.
    if (s_.unsaved && plies() > 0) {
        d->AddCircleFilled(ImVec2(pos.x + tabW - px(14), pos.y + tabH / 2), px(4), toU32(t.textMuted));
    }

    // Breadcrumbs: where in the game the board is.
    const float crumbY = pos.y + tabH;
    std::string crumbs = eventName(); // the tab above already names the players
    if (setup_) {
        crumbs = setup_->editor.problem();
        if (crumbs.empty()) crumbs = "Set up a position";
    } else if (s_.viewPly > 0) {
        crumbs += "  \xe2\x80\xba  " + numberedMove(s_.viewPly - 1);
    } else {
        crumbs += "  \xe2\x80\xba  Start";
    }
    ImGui::PushFont(nullptr, type::SMALL);
    // Setting up a position: the two ways out, which are also in the side bar when there is one.
    if (setup_) {
        const char* labels[] = {"Play this position", "Cancel"};
        const float h = std::round(ImGui::GetTextLineHeight() + px(6));
        float right = pos.x + size.x - px(16);
        int pressed = -1;
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(px(8), px(3)));
        for (int i = 0; i < 2; ++i) {
            const float w = ImGui::CalcTextSize(labels[i]).x + 2 * px(8);
            ImGui::SetCursorScreenPos(ImVec2(right - w, crumbY + std::round((crumbH - h) / 2)));
            ImGui::BeginDisabled(i == 0 && !setup_->editor.problem().empty());
            if (ImGui::Button(labels[i], ImVec2(w, h))) pressed = i;
            ImGui::EndDisabled();
            right -= w + px(8);
        }
        ImGui::PopStyleVar();
        crumbs = fitText(crumbs, right - pos.x - px(16));
        if (pressed == 0) playSetup();
        else if (pressed == 1) backToGame();
    }
    const std::string opening(openingShown());
    float crumbsEnd = pos.x + size.x - px(16); // what's on the right starts there
    if (!live()) {
        const char* play = "Play from here";
        const float w = ImGui::CalcTextSize(play).x + 2 * px(8);
        const float room = size.x - px(16) - ImGui::CalcTextSize(crumbs.c_str()).x - px(12) - w - px(12) - px(16);
        // Where it's tight the notice gets shorter, and then the button goes: the Game menu has it too.
        const char* back = "Earlier position \xc2\xb7 press End to return";
        const bool shorter = ImGui::CalcTextSize(back).x > room && ImGui::CalcTextSize("Earlier position").x <= room;
        if (shorter) back = "Earlier position";
        const float x = pos.x + size.x - ImGui::CalcTextSize(back).x - px(16);
        d->AddText(ImVec2(x, crumbY + (crumbH - ImGui::GetTextLineHeight()) / 2), toU32(t.warning), back);
        const float left = x - px(12) - w;
        crumbsEnd = x - px(16);
        if (ImGui::CalcTextSize(back).x <= room && canPlayFromHere()) {
            crumbsEnd = left - px(16);
            const float h = std::round(ImGui::GetTextLineHeight() + px(6));
            ImGui::SetCursorScreenPos(ImVec2(left, crumbY + std::round((crumbH - h) / 2)));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(px(8), px(3)));
            const bool pressed = ImGui::Button(play, ImVec2(w, h));
            ImGui::PopStyleVar();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                tip("Starts a new game from this position, against the opponent and with the clock chosen in Play");
            }
            if (pressed) playFromHere();
        }
    }
    if (!setup_ && live() && !status().isOver() && (s_.sides[0].human() || s_.sides[1].human())) {
        const float left = pos.x + px(16) + ImGui::CalcTextSize(crumbs.c_str()).x + px(16);
        crumbsEnd = drawMoveField(left, crumbsEnd, crumbY, crumbH);
    }
    // The opening's name goes last. Where it's tight it takes the event's place, and gets cut if that's not enough.
    const ImVec2 crumbsAt(pos.x + px(16), crumbY + (crumbH - ImGui::GetTextLineHeight()) / 2);
    if (!opening.empty()) {
        const float room = crumbsEnd - crumbsAt.x;
        const std::string whole = crumbs + "  \xe2\x80\xba  " + opening;
        const std::string shorter =
            (s_.viewPly > 0 ? numberedMove(s_.viewPly - 1) + "  \xe2\x80\xba  " : std::string()) + opening;
        crumbs = ImGui::CalcTextSize(whole.c_str()).x <= room ? whole : fitText(shorter, room);
        const ImVec2 end(crumbsAt.x + ImGui::CalcTextSize(crumbs.c_str()).x, crumbY + crumbH);
        if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(ImVec2(crumbsAt.x, crumbY), end)) tip(opening);
    }
    d->AddText(crumbsAt, toU32(t.textMuted), crumbs.c_str());
    ImGui::PopFont();

    const float contentY = crumbY + crumbH;
    const float movesW = size.x > px(760) && !setup_ ? std::round(px(264)) : 0;
    drawBoardArea(ImVec2(pos.x, contentY), ImVec2(size.x - movesW, pos.y + size.y - contentY));
    if (movesW > 0) drawMovesColumn(ImVec2(pos.x + size.x - movesW, contentY), ImVec2(movesW, pos.y + size.y - contentY));
    ImGui::End();
}

float App::drawMoveField(float left, float right, float y, float height) {
    const Theme& t = theme();
    const float w = px(150);
    if (right - w < left) return right;
    const int frame = ImGui::GetFrameCount();
    // Back from an earlier position, or the next game: carry on typing if that's what the player was doing.
    if (moveFieldUsed_ && moveFieldFrame_ != frame - 1) focusMoveField_ = true;
    moveFieldFrame_ = frame;
    if (std::exchange(focusMoveField_, false)) ImGui::SetKeyboardFocusHere();
    const float h = std::round(ImGui::GetTextLineHeight() + px(8));
    ImGui::SetCursorScreenPos(ImVec2(right - w, y + std::round((height - h) / 2)));
    ImGui::SetNextItemWidth(w);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(px(8), px(4)));
    if (!moveProblem_.empty()) ImGui::PushStyleColor(ImGuiCol_Border, t.warning);
    const bool entered = ImGui::InputTextWithHint("##move", "Type a move (M)", moveText_, sizeof moveText_,
                                                  ImGuiInputTextFlags_EnterReturnsTrue);
    if (!moveProblem_.empty()) ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    focusRing();
    moveFieldUsed_ = ImGui::IsItemActive() || entered; // Enter lets go of the keyboard
    if (ImGui::IsItemEdited()) moveProblem_.clear();
    if (!moveProblem_.empty()) {
        ImGui::SetNextWindowPos(ImVec2(right, ImGui::GetItemRectMax().y + px(5)), ImGuiCond_Always, ImVec2(1, 0));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyle().Colors[ImGuiCol_PopupBg]);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(10), px(6)));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
        ImGui::Begin("##moveProblem", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();
        ImGui::TextUnformatted(moveProblem_.c_str());
        ImGui::End();
    }
    if (entered) {
        focusMoveField_ = true; // for the next move
        if (moveText_[0]) playTypedMove();
        else pressedEnter();
    }
    return right - w - px(16);
}

void App::playTypedMove() {
    if (!humanToMove() || s_.tutor.waiting()) {
        moveProblem_ = "It isn't your turn yet"; // the move stays in the field
        return;
    }
    cancelProposed();
    const auto play = [&](const auto& typed, const auto& how) {
        moveProblem_ = typed.problem;
        if (!typed.move) return;
        moveText_[0] = 0;
        how(*typed.move);
    };
    if (s_.tamerlane) {
        play(readTypedMove(s_.tamerlane->position(), moveText_),
             [this](tamerlane::Move move) { proposeTamerlaneMove(move, true); });
    } else {
        play(readTypedMove(s_.game.board(), moveText_), [this](Move move) { playOrPropose(move, true); });
    }
}

void App::typeMove() {
    if (setup_) return;
    if (!live()) setView(plies(), false);
    focusMoveField_ = true;
}

void App::pressedEnter() {
    if (s_.tutor.offering() && live()) takeback();
    else if (practice_ && !proposed_) practiceEnter();
    else confirmProposed();
}

void App::drawMovesColumn(ImVec2 pos, ImVec2 size) {
    const Theme& t = theme();
    // A child of the editor window, so it always draws over the editor's contents.
    ImGui::SetCursorScreenPos(pos);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, t.panel);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##moves", size, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddLine(pos, ImVec2(pos.x, pos.y + size.y), toU32(t.border));
    ImGui::SetCursorPos(ImVec2(px(14), px(6)));
    caption("Moves", t);

    const float toolbarH = std::round(px(44));
    ImGui::SetCursorPos(ImVec2(1, px(30)));
    ImGui::BeginChild("##moveList", ImVec2(size.x - 1, size.y - px(30) - toolbarH));
    if (s_.san.empty()) {
        ImGui::SetCursorPosX(px(14));
        ImGui::TextColored(t.textMuted, "No moves yet");
    }
    // The rows touch, so a highlight is exactly its row and the numbers line up with their moves.
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0));
    ImGui::PushFont(monoFont_, type::BODY);
    const float rowH = ImGui::GetTextLineHeight() + px(6);
    const float gutterW = ImGui::CalcTextSize("000").x + px(14);
    const float colW = (ImGui::GetContentRegionAvail().x - gutterW) / 2;
    const int n = static_cast<int>(s_.san.size());
    const bool blackFirst = (s_.tamerlane ? s_.tamerlane->positions().front().sideToMove()
                                        : s_.game.startingBoard().sideToMove()) == Color::Black;
    const int firstNumber =
        s_.tamerlane ? s_.tamerlane->positions().front().moveNumber() : s_.game.startingBoard().fullmoveNumber();
    static int lastScrolled = -1;
    // The current move's highlight glides from move to move: drawn under the moves once its place is known.
    d = ImGui::GetWindowDrawList();
    ImDrawList* list = d;
    list->ChannelsSplit(2);
    list->ChannelsSetCurrent(1);
    const ImVec2 listOrigin = ImGui::GetCursorScreenPos(); // scrolls with the moves
    std::optional<std::pair<ImVec2, ImVec2>> currentCell;
    // Moves laid out like lines of code: the move number in the gutter, then white's and black's moves.
    for (int row = 0, i = 0; i < n; ++row) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        char number[16];
        std::snprintf(number, sizeof number, "%d", firstNumber + row);
        const float numW = ImGui::CalcTextSize(number).x;
        const bool rowCurrent = s_.viewPly > 0 && (s_.viewPly - 1 == i || (s_.viewPly - 1 == i + 1));
        d = ImGui::GetWindowDrawList();
        d->AddText(ImVec2(p.x + gutterW - numW - px(10), p.y + px(3)),
                   toU32(rowCurrent ? t.text : t.textMuted), number);
        for (int side = 0; side < 2; ++side) {
            const int ply = i;
            const bool empty = (row == 0 && side == 0 && blackFirst) || ply >= n;
            ImGui::SetCursorScreenPos(ImVec2(p.x + gutterW + side * colW, p.y));
            if (empty) {
                if (!(row == 0 && side == 0 && blackFirst)) break;
                ImGui::Dummy(ImVec2(colW, rowH));
                continue;
            }
            const bool current = s_.viewPly == ply + 1;
            ImGui::PushID(ply);
            if (ImGui::Selectable("##move", false, 0, ImVec2(colW - px(4), rowH))) setView(ply + 1, false);
            ImGui::PopID();
            const ImVec2 cell = ImGui::GetItemRectMin();
            if (current) currentCell = {cell, ImGui::GetItemRectMax()};
            std::string text = s_.san[ply];
            ImVec4 color = current ? t.text : withAlpha(t.text, 0.85f);
            if (s_.review && ply < static_cast<int>(s_.review->moves.size())) {
                const MoveQuality q = s_.review->moves[ply].quality;
                if (isProblem(q)) {
                    const ImVec4 qc = q == MoveQuality::Blunder ? t.danger : q == MoveQuality::Mistake ? t.warning : t.info;
                    const float tw = ImGui::CalcTextSize(text.c_str()).x;
                    d->AddText(ImVec2(cell.x + px(6) + tw, cell.y + px(3)), toU32(qc), qualityGlyph(q));
                }
            }
            d->AddText(ImVec2(cell.x + px(6), cell.y + px(3)), toU32(color), text.c_str());
            if (current && lastScrolled != s_.viewPly) {
                ImGui::SetScrollHereY(0.5f);
                lastScrolled = s_.viewPly;
            }
            ++i;
        }
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + rowH));
    }
    if (n > 0) ImGui::Dummy(ImVec2(0, 0)); // the last row may end below its last move, by less than a pixel
    if (status().isOver()) {
        ImGui::SetCursorPos(ImVec2(gutterW + px(6), ImGui::GetCursorPosY() + px(3)));
        ImGui::TextUnformatted(resultToken(status()).c_str());
    }
    if (s_.viewPly == 0) lastScrolled = 0;
    list->ChannelsSetCurrent(0);
    if (currentCell) {
        const auto [h0, h1] = glideTo(moveGlide_, s_.viewPly, listOrigin, currentCell->first, currentCell->second);
        list->AddRectFilled(h0, h1, toU32(t.selection));
    } else {
        moveGlide_.reset(); // at the start: appear in place on the first move rather than fly in from elsewhere
    }
    list->ChannelsMerge();
    ImGui::PopFont();
    ImGui::PopStyleVar(); // ItemSpacing
    ImGui::EndChild();

    // Toolbar: step through the game.
    const float y = pos.y + size.y - toolbarH;
    d = ImGui::GetWindowDrawList();
    d->AddLine(ImVec2(pos.x, y), ImVec2(pos.x + size.x, y), toU32(t.border));
    const float bw = (size.x - px(20)) / 4;
    const Nav navs[] = {Nav::First, Nav::Prev, Nav::Next, Nav::Last};
    const char* tips[] = {"Start (Home)", "Back (\xe2\x86\x90)", "Forward (\xe2\x86\x92)", "Latest (End)"};
    for (int i = 0; i < 4; ++i) {
        ImGui::SetCursorScreenPos(ImVec2(pos.x + px(10) + i * bw, y + px(6)));
        ImGui::PushID(i);
        const bool enabled = i < 2 ? s_.viewPly > 0 : !live();
        ImGui::BeginDisabled(!enabled);
        if (ImGui::Button("##nav", ImVec2(bw - px(4), toolbarH - px(12)))) {
            const int last = plies();
            setView(i == 0 ? 0 : i == 1 ? s_.viewPly - 1 : i == 2 ? s_.viewPly + 1 : last, i == 2);
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) tip(tips[i]);
        const ImVec2 mn = ImGui::GetItemRectMin();
        const ImVec2 mx = ImGui::GetItemRectMax();
        iconNav(d, ImVec2((mn.x + mx.x) / 2, (mn.y + mx.y) / 2), toolbarH - px(12),
                toU32(enabled ? t.text : t.textMuted), navs[i]);
        ImGui::PopID();
    }
    ImGui::EndChild();
}

// ---------- Bottom panel ----------

void App::drawPanel(ImVec2 pos, ImVec2 size) {
    const Theme& t = theme();
    beginPane("##panel", pos, size, t.panel);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddLine(pos, ImVec2(pos.x + size.x, pos.y), toU32(t.border));

    int problems = 0;
    if (s_.review) {
        for (const MoveAnalysis& m : s_.review->moves) problems += isProblem(m.quality) ? 1 : 0;
    }
    // Tabs: uppercase labels, the active one underlined, as in VS Code's panel.
    const float tabH = std::round(px(40));
    float x = pos.x + px(12);
    std::pair<ImVec2, ImVec2> underline; // the open tab's, which springs between tabs
    const auto tab = [&](PanelTab which, const char* label, int badge) {
        ImGui::PushFont(nullptr, type::SMALL);
        const ImVec2 ts = ImGui::CalcTextSize(label);
        const std::string count = badge > 0 ? std::to_string(badge) : "";
        const ImVec2 cs = ImGui::CalcTextSize(count.c_str());
        const float w = ts.x + (badge > 0 ? cs.x + px(16) : 0) + px(16);
        ImGui::SetCursorScreenPos(ImVec2(x, pos.y));
        ImGui::PushID(label);
        if (ImGui::InvisibleButton("##tab", ImVec2(w, tabH))) panelTab_ = which;
        ImGui::PopID();
        const bool active = panelTab_ == which;
        const bool hovered = ImGui::IsItemHovered();
        const float ty = pos.y + (tabH - ts.y) / 2;
        d->AddText(ImVec2(x + px(8), ty), toU32(active || hovered ? t.text : t.textMuted), label);
        if (badge > 0) {
            const ImVec2 b0(x + px(8) + ts.x + px(6), ty - px(1));
            d->AddRectFilled(b0, ImVec2(b0.x + cs.x + px(10), b0.y + cs.y + px(2)), toU32(t.statusBar), px(10));
            d->AddText(ImVec2(b0.x + px(5), b0.y + px(1)), toU32(t.statusText), count.c_str());
        }
        if (active) {
            underline = glideTo(panelTabGlide_, static_cast<int>(which), pos, ImVec2(x + px(8), pos.y + tabH - px(4)),
                                ImVec2(x + w - px(8), pos.y + tabH - px(3)));
        }
        x += w;
        ImGui::PopFont();
    };
    tab(PanelTab::Problems, "Problems", problems);
    tab(PanelTab::Engine, "Engine", 0);
    tab(PanelTab::Pgn, "PGN", 0);
    d->AddRectFilled(underline.first, underline.second, toU32(t.accent));
    focusPanelTab_ = false;

    // Close button on the right, like the panel's "x".
    {
        const float s = px(22);
        ImGui::SetCursorScreenPos(ImVec2(pos.x + size.x - s - px(10), pos.y + (tabH - s) / 2));
        if (ImGui::InvisibleButton("##closePanel", ImVec2(s, s))) settings_.showPanel = false;
        const ImVec2 c(pos.x + size.x - s / 2 - px(10), pos.y + tabH / 2);
        if (ImGui::IsItemHovered()) {
            d->AddRectFilled(ImVec2(c.x - s / 2, c.y - s / 2), ImVec2(c.x + s / 2, c.y + s / 2), toU32(t.hover), px(4));
            tip("Hide panel (" + keys(true, false, "J") + ")");
        }
        const float k = s * 0.22f;
        d->AddLine(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), toU32(t.textMuted), px(1.5f));
        d->AddLine(ImVec2(c.x - k, c.y + k), ImVec2(c.x + k, c.y - k), toU32(t.textMuted), px(1.5f));
    }

    ImGui::SetCursorScreenPos(ImVec2(pos.x + 1, pos.y + tabH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(16), px(2)));
    ImGui::BeginChild("##panelContent", ImVec2(size.x - 2, size.y - tabH), ImGuiChildFlags_AlwaysUseWindowPadding);
    switch (panelTab_) {
        case PanelTab::Problems: {
            if (!s_.review && !analysisAllowed()) {
                ImGui::TextColored(t.textMuted, "%s",
                                   practice_      ? "The review is back once you're done practicing."
                                   : setup_       ? "Play the position first, then review the game."
                                   : s_.tamerlane ? "Reviews are for standard chess and Chess960."
                                                  : "You can review this game once it's over.");
                break;
            }
            if (!s_.review) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(t.textMuted, "%s",
                                   s_.game.moves().empty() ? "Play a game, then review it to find mistakes."
                                                         : "Review this game to find mistakes.");
                ImGui::SameLine();
                ImGui::BeginDisabled(s_.game.moves().empty() || reviewWorker_.busy());
                if (ImGui::Button(reviewWorker_.busy() ? "Reviewing..." : "Review game")) startReview();
                ImGui::EndDisabled();
                break;
            }
            if (problems == 0) ImGui::TextColored(t.success, "No mistakes found. Well played!");
            for (int i = 0; i < static_cast<int>(s_.review->moves.size()); ++i) {
                const MoveAnalysis& m = s_.review->moves[i];
                if (!isProblem(m.quality)) continue;
                const Board& before = s_.positions[i];
                ImGui::PushID(i);
                const ImVec2 p = ImGui::GetCursorScreenPos();
                const float h = ImGui::GetTextLineHeight() + px(4);
                if (ImGui::Selectable("##problem", s_.viewPly == i + 1, 0, ImVec2(0, h))) setView(i + 1, false);
                d = ImGui::GetWindowDrawList();
                iconSeverity(d, ImVec2(p.x + px(8), p.y + h / 2), h * 0.8f, m.quality, t);
                const std::string where = std::to_string(before.fullmoveNumber()) +
                                          (before.sideToMove() == Color::White ? ". " : "... ") + s_.san[i] +
                                          qualityGlyph(m.quality);
                std::string label = toString(m.quality);
                if (!label.empty()) label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
                char loss[128];
                std::snprintf(loss, sizeof loss, "%s. %s was better. Winning chances fell from %.0f%% to %.0f%%.",
                              label.c_str(), toSan(before, m.best).c_str(), m.winChanceBefore, m.winChanceAfter);
                d->AddText(ImVec2(p.x + px(22), p.y + px(2)), toU32(t.text), where.c_str());
                d->AddText(ImVec2(p.x + px(22) + ImGui::CalcTextSize(where.c_str()).x + px(12), p.y + px(2)),
                           toU32(t.textMuted), loss);
                ImGui::PopID();
            }
            break;
        }
        case PanelTab::Engine: {
            if (!analysisAllowed()) {
                ImGui::TextColored(t.textMuted, "%s",
                                   practice_      ? "The engine is off while you practice."
                                   : setup_       ? "The engine is off while you set up a position."
                                   : s_.tamerlane ? "The engine plays standard chess and Chess960."
                                                  : "The engine is off while you play online.");
                break;
            }
            if (!settings_.showEvalBar) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(t.textMuted, "The engine is off, so it can't spoil your game.");
                ImGui::SameLine();
                if (ImGui::Button("Turn on")) toggleEvalBar();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) tip(keys(true, false, "E"));
                break;
            }
            const std::optional<AnalysisWorker::Info> info = currentAnalysis();
            if (botWorker_.busy()) {
                ImGui::TextColored(t.textMuted, "Paused while %s thinks",
                                   playerName(s_.game.board().sideToMove()).c_str());
            } else if (!info) {
                ImGui::TextColored(t.textMuted, "Starting...");
            } else {
                // The verdict in words first, then the line to play, and the engine's own numbers last.
                ImGui::TextUnformatted(verdictWithScore(info->whiteScore).c_str());
                ImGui::PushTextWrapPos(0);
                ImGui::TextWrapped("Best line: %s", lineToSan(viewedBoard(), info->pv, 16).c_str());
                ImGui::PopTextWrapPos();
                char stats[96];
                std::snprintf(stats, sizeof stats, "Depth %d \xc2\xb7 %s positions \xc2\xb7 %.1f s%s", info->depth,
                              formatNodes(info->nodes).c_str(), info->timeMs / 1000.0, info->finished ? " \xc2\xb7 done" : "");
                caption(stats, t);
            }
            break;
        }
        case PanelTab::Pgn: {
            const std::string pgn = gameText(false);
            if (ImGui::Button("Copy game")) copyPgn();
            ImGui::SameLine();
            if (ImGui::Button("Copy position")) copyFen();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                tip(s_.tamerlane ? "The position on the board, as text" : "The position on the board, as FEN");
            }
            ImGui::SameLine();
            if (ImGui::Button("Save as...")) saveFileDialog();
            ImGui::PushFont(monoFont_, type::SMALL);
            ImGui::PushTextWrapPos(0);
            ImGui::TextUnformatted(pgn.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopFont();
            break;
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::End();
}

// ---------- Status bar ----------

void App::drawStatusBar(ImVec2 pos, ImVec2 size) {
    const Theme& t = theme();
    beginPane("##status", pos, size, t.statusBar);
    ImDrawList* d = ImGui::GetWindowDrawList();
    ImGui::PushFont(nullptr, type::SMALL);
    const float textY = pos.y + (size.y - ImGui::GetTextLineHeight()) / 2;
    float left = pos.x;
    float right = pos.x + size.x;
    const auto item = [&](const std::string& text, bool alignRight, const char* about, const std::function<void()>& onClick,
                          bool spinner = false) {
        const float spin = spinner ? size.y * 0.7f : 0;
        const float w = ImGui::CalcTextSize(text.c_str()).x + px(20) + spin;
        const float x = alignRight ? right - w : left;
        ImGui::SetCursorScreenPos(ImVec2(x, pos.y));
        ImGui::PushID(text.c_str());
        const bool clicked = ImGui::InvisibleButton("##status", ImVec2(w, size.y));
        ImGui::PopID();
        if (ImGui::IsItemHovered() && onClick) {
            d->AddRectFilled(ImVec2(x, pos.y), ImVec2(x + w, pos.y + size.y), toU32(t.statusItemHover));
        }
        if (ImGui::IsItemHovered() && about) tip(about);
        if (clicked && onClick) onClick();
        if (spinner) {
            // A turning arc, like VS Code's sync icon while work is running.
            const float a = static_cast<float>(ImGui::GetTime()) * 6.0f;
            const ImVec2 c(x + px(10) + spin * 0.35f, pos.y + size.y / 2);
            d->PathArcTo(c, spin * 0.3f, a, a + 4.2f, 16);
            d->PathStroke(toU32(t.statusText), ImDrawFlags_None, px(1.6f));
        }
        d->AddText(ImVec2(x + px(10) + spin, textY), toU32(t.statusText), text.c_str());
        if (alignRight) right -= w;
        else left += w;
    };

    item(statusText(), false, nullptr, nullptr);
    if (proposed_) {
        item("Play " + toSan(s_.game.board(), *proposed_) + "? Enter for yes, Esc for no", false, "Play this move",
             [this] { confirmProposed(); });
    }
    if (tamerlaneProposed_) {
        item("Play " + tamerlane::toSan(s_.tamerlane->position(), *tamerlaneProposed_) + "? Enter for yes, Esc for no", false,
             "Play this move", [this] { confirmProposed(); });
    }
    if (online_) {
        const bool here = online_->session.peerPresent();
        const std::string text = here                      ? "Online with " + onlineName()
                                 : online_->started        ? "Waiting for " + onlineName() + " to come back"
                                 : online_->session.isHost() ? "Waiting for a friend to join"
                                                             : "Connecting";
        item(text, false, "Show the online game", [this] { view_ = View::Play; settings_.showSideBar = true; }, !here);
    }
    if (botThinking()) {
        item(playerName(sideToMove()) + " is thinking", false, nullptr, nullptr, true);
    }
    if (hintThinking_) item("Finding a hint", false, nullptr, nullptr, true);
    if (s_.tutor.offering() && live()) {
        item("Take " + s_.san.back() + " back? Enter for yes, Esc to play on", false, "Have another go at this move",
             [this] { takeback(); });
    } else if (s_.tutor.offering()) {
        item("The tutor is waiting for an answer", false, "Go to your last move and the tutor's offer",
             [this] { setView(plies(), false); });
    } else if (s_.tutor.checking() && Clock::now() - s_.turnStart > std::chrono::milliseconds(300)) {
        item("Tutor is looking at your move", false, nullptr, nullptr, true); // usually done before it's worth saying
    }
    if (reviewWorker_.busy()) {
        item("Reviewing " + std::to_string(reviewWorker_.done()) + "/" + std::to_string(reviewWorker_.total()), false,
             "Show the review", [this] { view_ = View::Review; settings_.showSideBar = true; }, true);
    }
    if (!live()) item("Viewing move " + std::to_string((s_.viewPly + 1) / 2), false, "Press End to return", [this] {
        setView(plies(), false);
    });

    item("Theme: " + theme().name, true, "Switch to the next theme", [this] {
        const auto& all = builtInThemes();
        settings_.theme = all[(findTheme(settings_.theme) + 1) % all.size()].name;
        styleDirty_ = true;
        saveSettings();
    });
    if (evalBarShown()) {
        const std::optional<AnalysisWorker::Info> info = currentAnalysis();
        const std::string text =
            info ? verdictWithScore(info->whiteScore) : "Evaluating...";
        item(text, true, "Show the engine's best line", [this] {
            settings_.showPanel = true;
            panelTab_ = PanelTab::Engine;
        });
    }
    if (s_.timeControl) {
        item("Clock " + clockName(s_.timeControl->baseMs, s_.timeControl->incrementMs), true,
             clockDescription(s_.timeControl->baseMs, s_.timeControl->incrementMs).c_str(), nullptr);
    }
    {
        const int moveNumber = (plies() + 1) / 2;
        item("Move " + std::to_string(std::max(1, moveNumber)), true, nullptr, nullptr);
    }
    ImGui::PopFont();
    ImGui::End();
}

// ---------- Command palette, notifications and dialogs ----------

void App::showFolder(const std::filesystem::path& folder) {
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
#ifdef _WIN32
    SDL_OpenURL(pathToUtf8(folder).c_str()); // Windows opens folders by their plain path
#else
    // A file URL, with everything but unreserved characters and slashes percent-encoded ("Application Support").
    std::string url = "file://";
    for (const unsigned char c : pathToUtf8(folder)) {
        if (std::isalnum(c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~') {
            url += static_cast<char>(c);
        } else {
            static const char* hex = "0123456789ABCDEF";
            url += '%';
            url += hex[c >> 4];
            url += hex[c & 15];
        }
    }
    SDL_OpenURL(url.c_str());
#endif
}

void App::drawPieceSetPicker() {
    const Theme& t = theme();
    ImGui::TextColored(t.textMuted, "Pieces");
    // Each set as a card: a white knight on a light square and a black queen on a dark one, with its name.
    const float gap = px(6);
    const float sq = px(28);
    const float pad = px(4);
    const float cardW = std::max(sq * 2 + pad * 2, px(84));
    const float cardH = sq + pad * 3 + ImGui::GetTextLineHeight();
    const int perRow = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + gap) / (cardW + gap)));
    const ImVec4 light = lightSquareColor();
    const ImVec4 dark = darkSquareColor();
    for (int i = 0; i < static_cast<int>(pieceSets_.size()); ++i) {
        const PieceSet& set = pieceSets_[i];
        const std::vector<std::string>& problems = pieces_.prepare(set);
        const bool usable = problems.empty();
        if (i % perRow) ImGui::SameLine(0, gap);
        ImGui::PushID(i);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##set", ImVec2(cardW, cardH)) && usable) pendingPieceSet_ = i;
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) {
            ImGui::BeginTooltip();
            ImGui::TextUnformatted(set.name.c_str());
            if (!set.author.empty()) ImGui::TextColored(t.textMuted, "by %s", set.author.c_str());
            if (!set.license.empty()) ImGui::TextColored(t.textMuted, "License: %s", set.license.c_str());
            if (!set.bundled) ImGui::TextColored(t.textMuted, "From your pieces folder");
            for (const std::string& problem : problems) ImGui::TextColored(t.danger, "%s", problem.c_str());
            for (const std::string& warning : pieces_.warnings(set)) ImGui::TextColored(t.warning, "%s", warning.c_str());
            ImGui::EndTooltip();
        }
        ImDrawList* d = ImGui::GetWindowDrawList();
        const ImVec2 p1(p.x + cardW, p.y + cardH);
        if (hovered && usable) d->AddRectFilled(p, p1, toU32(ImGui::GetStyle().Colors[ImGuiCol_FrameBgHovered]), t.rounding);
        const float fade = usable ? 1.0f : 0.35f;
        const ImVec2 board(p.x + (cardW - sq * 2) / 2, p.y + pad);
        d->AddRectFilled(board, ImVec2(board.x + sq, board.y + sq), toU32(withAlpha(light, fade)));
        d->AddRectFilled(ImVec2(board.x + sq, board.y), ImVec2(board.x + sq * 2, board.y + sq), toU32(withAlpha(dark, fade)));
        pieces_.draw(set, d, {PieceType::Knight, Color::White}, board, sq, t, fade);
        pieces_.draw(set, d, {PieceType::Queen, Color::Black}, ImVec2(board.x + sq, board.y), sq, t, fade);
        const std::string name = fitText(set.name, cardW - pad * 2);
        const float textW = ImGui::CalcTextSize(name.c_str()).x;
        d->AddText(ImVec2(p.x + (cardW - textW) / 2, board.y + sq + pad), toU32(usable ? t.text : t.textMuted),
                   name.c_str());
        if (!usable) {
            // A small warning badge in the corner: hover for the reasons.
            const ImVec2 c(p1.x - px(8), p.y + px(8));
            d->AddCircleFilled(c, px(6), toU32(t.danger));
            d->AddText(ImVec2(c.x - ImGui::CalcTextSize("!").x / 2, c.y - ImGui::GetTextLineHeight() / 2),
                       toU32(t.buttonText), "!");
        }
        if (i == pieceSetIndex_) d->AddRect(p, p1, toU32(t.accent), t.rounding, ImDrawFlags_None, px(2));
        ImGui::PopID();
    }
    if (ImGui::Button("Add your own...")) showFolder(userPieceSetFolder());
    if (ImGui::IsItemHovered()) {
        tip("Opens your pieces folder. Add a folder there with 12 images named wK, wQ ... bP (SVG or PNG), a sprite "
            "sheet or a chess font, then press Reload.");
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload")) rescanPieceSets_ = true;
}

void App::buildCommands() {
    commands_.clear();
    const auto add = [&](std::string name, std::string shortcut, std::function<void()> run) {
        commands_.push_back({std::move(name), std::move(shortcut), std::move(run)});
    };
    add("Game: New Game", keys(true, false, "N"), [this] { newGameAsChosen(); });
    for (int i = 0; i < NUM_VARIANTS; ++i) {
        const auto variant = static_cast<Variant>(i);
        const std::string name(variant == Variant::Standard ? "Standard Chess" : variantName(variant));
        add("Game: New Game of " + name, "", [this, i] {
            newGameVariant_ = i;
            newGameAsChosen();
        });
    }
    add("Game: Invite a Friend to Play Online", "", [this] {
        if (!online_) hostOnline();
        view_ = View::Play;
        settings_.showSideBar = true;
    });
    add("Game: Offer a Draw", "", [this] { offerDraw(); });
    add("Game: Leave Online Game", "", [this] {
        if (online_ && !askToLeaveOnline({})) leaveOnline();
    });
    for (int i = 0; i < static_cast<int>(builtInBots().size()); ++i) {
        const BotSettings& b = builtInBots()[i];
        add("Game: Play " + b.name + " (level " + std::to_string(b.level) + ")", "", [this, i] {
            newGameOpponent_ = i + 1;
            newGameAsChosen();
        });
    }
    add("Game: Two Players on This Computer", "", [this] {
        newGameOpponent_ = 0;
        newGameAsChosen();
    });
    add("Game: Rematch", "", [this] { rematch(); });
    add("Game: Play from Here", "", [this] { playFromHere(); });
    add("Game: Set Up a Position", "", [this] { startSetup(); });
    add("Game: Back to the Game", "", [this] { backToGame(); });
    add("Game: Take Back", keys(true, false, "Z"), [this] { takeback(); });
    add("Game: Type a Move", "M", [this] { typeMove(); });
    add("Game: Hint", "H", [this] { askHint(); });
    add("Game: Toggle Tutor Mode", "", [this] {
        toggleTutor();
        notify(settings_.tutor ? "Tutor mode is on" : "Tutor mode is off", theme().info);
    });
    add("Game: Resign", "", [this] {
        if (settings_.confirmResign) resignConfirm_ = true;
        else resign();
    });
    add("Game: Review Game", "", [this] { startReview(); });
    add("Game: Practice Your Mistakes", "", [this] { startPractice(); });
    add("Game: Stop Practicing", "", [this] { backToGame(); });
    add("Game: Toggle Evaluation Bar", keys(true, false, "E"), [this] { toggleEvalBar(); });
    add("Board: Flip", "F", [this] { s_.flipped = !s_.flipped; });
    add("Board: Go to Start", "Home", [this] { setView(0, false); });
    add("Board: Go to Latest Move", "End", [this] { setView(plies(), false); });
    add("Game: Next Game in the File", "", [this] {
        if (s_.fileGame + 1 < (gameFile_ ? gameFile_->size() : 0)) openFromFile(s_.fileGame + 1);
        scrollToGame_ = true;
    });
    add("Game: Previous Game in the File", "", [this] {
        if (s_.fileGame > 0) openFromFile(s_.fileGame - 1);
        scrollToGame_ = true;
    });
    add("File: Open...", keys(true, false, "O"), [this] { openFileDialog(); });
    add("File: Save", keys(true, false, "S"), [this] { saveToGamesFolder(); });
    add("File: Save As...", keys(true, true, "S"), [this] { saveFileDialog(); });
    add("File: Copy Game (PGN)", "", [this] { copyPgn(); });
    add("File: Copy Position (FEN)", keys(true, true, "C"), [this] { copyFen(); });
    add("File: Paste Game or Position", keys(true, true, "V"), [this] { pasteFromClipboard(); });
    add("File: Export Reviewed Game (PGN)", "", [this] { exportAnnotatedGame(); });
    add("File: Export Mistakes to Practice (EPD)", "", [this] { exportMistakes(); });
    add("File: Export Table of Saved Games (CSV)", "", [this] { exportGameTable(); });
    add("View: Show All Commands", keys(true, true, "P"), [this] {
        paletteOpen_ = true;
        paletteJustOpened_ = true;
        paletteQuery_[0] = 0;
        paletteSelection_ = 0;
    });
    add("View: Toggle Side Bar", keys(true, false, "B"), [this] { settings_.showSideBar = !settings_.showSideBar; });
    add("View: Toggle Panel", keys(true, false, "J"), [this] { settings_.showPanel = !settings_.showPanel; });
    add("View: Show Games", "", [this] { view_ = View::Explorer; settings_.showSideBar = true; });
    add("View: Show Play", "", [this] { view_ = View::Play; settings_.showSideBar = true; });
    add("View: Show Review", "", [this] { view_ = View::Review; settings_.showSideBar = true; });
    add("View: Show Problems", "", [this] { settings_.showPanel = true; panelTab_ = PanelTab::Problems; });
    add("View: Show Engine", "", [this] { settings_.showPanel = true; panelTab_ = PanelTab::Engine; });
    add("View: Show PGN", "", [this] { settings_.showPanel = true; panelTab_ = PanelTab::Pgn; });
    add("Preferences: Open Settings", keys(true, false, ","), [this] {
        view_ = View::Settings;
        settings_.showSideBar = true;
    });
    for (const Theme& th : builtInThemes()) {
        const std::string name = th.name;
        add("Preferences: Color Theme: " + name, "", [this, name] {
            settings_.theme = name;
            styleDirty_ = true;
            saveSettings();
        });
    }
    for (const BoardStyle& b : boardStyles()) {
        const std::string name = b.name;
        add("Preferences: Board: " + (name == "Theme" ? std::string("Match Theme") : name), "", [this, name] {
            settings_.boardStyle = name;
            saveSettings();
        });
    }
    for (int i = 0; i < static_cast<int>(pieceSets_.size()); ++i) {
        add("Preferences: Pieces: " + pieceSets_[i].name, "", [this, i] { pendingPieceSet_ = i; });
    }
    add("Preferences: Show Piece Sets Folder", "", [] { showFolder(userPieceSetFolder()); });
    add("Preferences: Reload Piece Sets", "", [this] { rescanPieceSets_ = true; });
    add("Preferences: Toggle Sound Effects", "", [this] {
        settings_.sound = !settings_.sound;
        saveSettings();
        notify(settings_.sound ? "Sound effects on" : "Sound effects off", theme().info);
    });
    add("View: Zoom In", keys(true, false, "="), [this] {
        settings_.uiScale = std::min(2.0f, settings_.uiScale + 0.1f);
        styleDirty_ = true;
    });
    add("View: Zoom Out", keys(true, false, "-"), [this] {
        settings_.uiScale = std::max(0.75f, settings_.uiScale - 0.1f);
        styleDirty_ = true;
    });
    add("View: Reset Zoom", keys(true, false, "0"), [this] {
        settings_.uiScale = 1.0f;
        styleDirty_ = true;
    });
    add("Help: Keyboard Shortcuts", "", [this] { openShortcuts_ = true; });
    add("Help: About", "", [this] { openAbout_ = true; });
}

bool App::runCommand(const std::string& name) {
    for (const Command& c : commands_) {
        if (c.name == name) {
            c.run();
            return true;
        }
    }
    return false;
}

void App::handleShortcuts() {
    const ImGuiIO& io = ImGui::GetIO();
    constexpr ImGuiInputFlags G = ImGuiInputFlags_RouteGlobal;
    const auto openPalette = [this] {
        paletteOpen_ = true;
        paletteJustOpened_ = true;
        paletteQuery_[0] = 0;
        paletteSelection_ = 0;
    };
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_P, G) || ImGui::Shortcut(ImGuiKey_F1, G)) openPalette();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_N, G)) newGameAsChosen();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_O, G)) openFileDialog();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, G)) saveToGamesFolder();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S, G)) saveFileDialog();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_C, G)) copyFen();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_V, G)) pasteFromClipboard();
    // Cmd/Ctrl+Z in a text field undoes typing, not a move.
    if (!io.WantTextInput && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z, G)) takeback();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_B, G)) settings_.showSideBar = !settings_.showSideBar;
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_J, G)) settings_.showPanel = !settings_.showPanel;
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_E, G)) toggleEvalBar();
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Comma, G)) {
        view_ = View::Settings;
        settings_.showSideBar = true;
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Q, G)) quit_ = true;
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Equal, G)) {
        settings_.uiScale = std::min(2.0f, settings_.uiScale + 0.1f);
        styleDirty_ = true;
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Minus, G)) {
        settings_.uiScale = std::max(0.75f, settings_.uiScale - 0.1f);
        styleDirty_ = true;
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_0, G)) {
        settings_.uiScale = 1.0f;
        styleDirty_ = true;
    }
    // Single keys only when no text field or popup wants them.
    if (paletteOpen_ || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) return;
    // The field for typing moves has no use for the arrow keys while it's empty.
    const bool typing = io.WantTextInput;
    if (typing && !(moveFieldUsed_ && moveFieldFrame_ == ImGui::GetFrameCount() - 1 && !moveText_[0])) return;
    const int last = plies();
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) setView(s_.viewPly - 1, false);
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) setView(s_.viewPly + 1, true);
    if (ImGui::IsKeyPressed(ImGuiKey_Home, false) || ImGui::IsKeyPressed(ImGuiKey_UpArrow, false)) setView(0, false);
    if (ImGui::IsKeyPressed(ImGuiKey_End, false) || ImGui::IsKeyPressed(ImGuiKey_DownArrow, false)) setView(last, false);
    if (!typing) {
        if (ImGui::IsKeyPressed(ImGuiKey_M, false) && !io.KeyCtrl && !io.KeySuper) typeMove();
        if (ImGui::IsKeyPressed(ImGuiKey_F, false) && !io.KeyCtrl && !io.KeySuper) s_.flipped = !s_.flipped;
        if (ImGui::IsKeyPressed(ImGuiKey_H, false) && !io.KeyCtrl && !io.KeySuper) askHint();
        if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) {
            pressedEnter();
        }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        // Escape also leaves a text field. It says no to a question first, and the player goes on typing.
        if (typing && (proposed_ || tamerlaneProposed_ || s_.tutor.offering())) focusMoveField_ = true;
        if (s_.tutor.offering() && live()) playOn();
        input_.reset();
        tamerlaneInput_.reset();
        cancelProposed();
        arrows_.clear();
        tamerlaneArrows_.clear();
        stopHint();
        for (Hints& h : s_.hints) h.hide();
        cancelPremove();
    }
}

void App::drawCommandPalette() {
    if (!paletteOpen_) return;
    const Theme& t = theme();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float w = std::min(px(620), vp->WorkSize.x * 0.8f);
    // It fades in and drops the last few pixels from the top edge.
    if (paletteJustOpened_) paletteOpenedAt_ = ImGui::GetTime();
    const motion::Entrance in = motion::entrance(ImGui::GetTime() - paletteOpenedAt_, motionOn());
    if (!in.done()) animatedThisFrame_ = true;
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + (vp->WorkSize.x - w) / 2, vp->WorkPos.y + px(8) - in.offset * px(8)));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, in.alpha);
    ImGui::SetNextWindowSize(ImVec2(w, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyle().Colors[ImGuiCol_PopupBg]);
    ImGui::PushStyleColor(ImGuiCol_Border, t.border);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, t.rounding + 2);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(6), px(6)));
    ImGui::Begin("##palette", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);

    if (paletteJustOpened_) {
        ImGui::SetKeyboardFocusHere();
        ImGui::SetWindowFocus();
        paletteJustOpened_ = false;
    }
    ImGui::SetNextItemWidth(-1);
    ImGui::PushStyleColor(ImGuiCol_Border, mix(t.border, t.accent, 0.7f));
    const bool enter = ImGui::InputTextWithHint("##query", "Type a command", paletteQuery_, sizeof paletteQuery_,
                                                ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::PopStyleColor();
    focusRing();
    if (ImGui::IsItemEdited()) paletteSelection_ = 0;

    std::vector<int> matches;
    for (int i = 0; i < static_cast<int>(commands_.size()); ++i) {
        if (fuzzyMatch(commands_[i].name, paletteQuery_)) matches.push_back(i);
    }
    const int count = static_cast<int>(matches.size());
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) paletteSelection_ = std::min(count - 1, paletteSelection_ + 1);
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) paletteSelection_ = std::max(0, paletteSelection_ - 1);
    paletteSelection_ = std::clamp(paletteSelection_, 0, std::max(0, count - 1));

    std::function<void()> run;
    const float rowH = ImGui::GetTextLineHeight() + px(8);
    ImGui::BeginChild("##results", ImVec2(0, std::min(count, 12) * rowH + px(4)));
    const double now = ImGui::GetTime();
    // Each row is placed from the first, so a risen row doesn't push down the next (and nothing moves the cursor
    // after the last row, which ImGui would take as stretching the list).
    const float firstY = ImGui::GetCursorPosY();
    const float step = rowH + ImGui::GetStyle().ItemSpacing.y;
    for (int k = 0; k < count; ++k) {
        const Command& c = commands_[matches[k]];
        // As the palette opens, the results rise in one after another. Only then: filtering as you type shows the
        // new results at once.
        const motion::Entrance rowIn =
            motion::entrance(now - paletteOpenedAt_ - motion::STAGGER * std::min(k, 12), motionOn());
        if (!rowIn.done()) animatedThisFrame_ = true;
        ImGui::SetCursorPosY(firstY + k * step + rowIn.offset * px(6));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * rowIn.alpha);
        ImGui::PushID(k);
        const bool selected = k == paletteSelection_;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::Selectable("##cmd", selected, 0, ImVec2(0, rowH))) run = c.run;
        if (selected && (ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_UpArrow))) {
            ImGui::SetScrollHereY();
        }
        ImDrawList* d = ImGui::GetWindowDrawList();
        d->AddText(ImVec2(p.x + px(8), p.y + px(4)), ImGui::GetColorU32(t.text), c.name.c_str());
        if (!c.shortcut.empty()) {
            const float sw = ImGui::CalcTextSize(c.shortcut.c_str()).x;
            const float right = p.x + ImGui::GetContentRegionAvail().x;
            d->AddRect(ImVec2(right - sw - px(14), p.y + px(3)), ImVec2(right - px(4), p.y + rowH - px(3)),
                       ImGui::GetColorU32(t.border), px(3));
            d->AddText(ImVec2(right - sw - px(9), p.y + px(4)), ImGui::GetColorU32(t.textMuted), c.shortcut.c_str());
        }
        ImGui::PopID();
        ImGui::PopStyleVar(); // Alpha
    }
    if (count == 0) ImGui::TextColored(t.textMuted, "  No matching commands");
    ImGui::EndChild();
    if (enter && count > 0) run = commands_[matches[paletteSelection_]].run;
    const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape);
    const bool lostFocus = !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !paletteJustOpened_;
    ImGui::End();
    ImGui::PopStyleVar(); // Alpha
    if (run || escape || lostFocus) {
        paletteOpen_ = false;
        paletteQuery_[0] = 0;
    }
    if (run) run();
}

void App::drawToasts(ImVec2 bottomRight) {
    const Theme& t = theme();
    const auto now = Clock::now();
    while (!toasts_.empty() && now - toasts_.front().shown > std::chrono::milliseconds(4500)) toasts_.pop_front();
    ImDrawList* d = ImGui::GetForegroundDrawList();
    float y = bottomRight.y;
    const float w = px(380);
    ImGui::PushFont(uiFont_, type::BODY);
    for (auto it = toasts_.rbegin(); it != toasts_.rend(); ++it) {
        const float age = std::chrono::duration<float>(now - it->shown).count();
        // Each fades in as it rises the last few pixels into place, and fades out at the end.
        const motion::Entrance in = motion::entrance(age, motionOn());
        const float alpha = std::clamp(std::min(in.alpha, (4.5f - age) / 0.4f), 0.0f, 1.0f);
        const ImVec2 ts = ImGui::CalcTextSize(it->text.c_str(), nullptr, false, w - px(44));
        const float h = ts.y + px(24);
        const float rise = in.offset * px(10);
        const ImVec2 p0(bottomRight.x - w, y - h + rise);
        const ImVec2 p1(bottomRight.x, y + rise);
        const ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_PopupBg];
        d->AddRectFilled(ImVec2(p0.x + px(2), p0.y + px(3)), ImVec2(p1.x + px(2), p1.y + px(3)),
                         IM_COL32(0, 0, 0, static_cast<int>(60 * alpha)), t.rounding);
        d->AddRectFilled(p0, p1, toU32(bg, alpha), t.rounding);
        d->AddRect(p0, p1, toU32(t.border, alpha), t.rounding);
        d->AddCircleFilled(ImVec2(p0.x + px(18), p0.y + h / 2), px(5), toU32(it->color, alpha));
        d->AddText(nullptr, 0, ImVec2(p0.x + px(34), p0.y + px(12)), toU32(t.text, alpha), it->text.c_str(), nullptr,
                   w - px(44));
        // Clicking a notification dismisses it.
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsMouseHoveringRect(p0, p1, false)) it->shown = {};
        y -= h + px(8);
    }
    ImGui::PopFont();
}

void App::drawModals() {
    const Theme& t = theme();
    const double now = ImGui::GetTime();
    const auto open = [&](bool& requested, const char* name) {
        if (!requested) return;
        ImGui::OpenPopup(name);
        requested = false;
        modalOpenedAt_ = now;
    };
    open(resignConfirm_, "Resign?");
    open(drawConfirm_, "Draw?");
    open(openShortcuts_, "Keyboard Shortcuts");
    open(openAbout_, "About");
    open(openLeave_, "Leave?");
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 center(vp->WorkPos.x + vp->WorkSize.x / 2, vp->WorkPos.y + vp->WorkSize.y / 2);
    // A dialog fades in as it rises the last few pixels to the middle (ImGui fades the dimming behind it). Placed
    // every frame only while it rises, so one with a title bar can still be dragged away afterwards.
    const motion::Entrance in = motion::entrance(now - modalOpenedAt_, motionOn());
    if (!in.done()) animatedThisFrame_ = true;
    const auto place = [&] {
        if (in.offset > 0) {
            ImGui::SetNextWindowPos(ImVec2(center.x, center.y + in.offset * px(12)), ImGuiCond_Always,
                                    ImVec2(0.5f, 0.5f));
        } else {
            ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        }
    };
    place();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(20), px(16)));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, in.alpha);
    if (ImGui::BeginPopupModal("Resign?", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        ImGui::PushFont(nullptr, type::HEADING);
        ImGui::TextUnformatted("Resign this game?");
        ImGui::PopFont();
        ImGui::TextColored(t.textMuted, "%s wins the game.",
                           playerName(s_.sides[0].human() != s_.sides[1].human()
                                          ? (s_.sides[0].human() ? Color::Black : Color::White)
                                          : opposite(sideToMove()))
                               .c_str());
        ImGui::Spacing();
        // Darker than the danger color, which is too light for white text on some themes.
        const ImVec4 dangerButton = mix(t.danger, ImVec4(0, 0, 0, 1), 0.25f);
        ImGui::PushStyleColor(ImGuiCol_Button, dangerButton);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, withAlpha(dangerButton, 0.85f));
        ImGui::PushStyleColor(ImGuiCol_Text, t.buttonText);
        if (ImGui::Button("Resign", ImVec2(px(110), 0))) {
            resign();
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(3);
        ImGui::SameLine();
        if (ImGui::Button("Keep playing", ImVec2(px(130), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    place();
    if (ImGui::BeginPopupModal("Draw?", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        ImGui::PushFont(nullptr, type::HEADING);
        ImGui::TextUnformatted("Agree to a draw?");
        ImGui::PopFont();
        ImGui::TextColored(t.textMuted, "Only if both players want it.");
        ImGui::Spacing();
        if (status().isOver()) ImGui::CloseCurrentPopup(); // a clock ran out while this was open
        if (ImGui::Button("Agree", ImVec2(px(110), 0))) {
            if (!status().isOver()) agreeDraw();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Keep playing", ImVec2(px(130), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    place();
    if (ImGui::BeginPopupModal("Leave?", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        ImGui::PushFont(nullptr, type::HEADING);
        ImGui::TextUnformatted("Leave the online game?");
        ImGui::PopFont();
        ImGui::TextColored(t.textMuted, "Leaving now resigns it. %s wins.", onlineName().c_str());
        ImGui::Spacing();
        if (!online_) ImGui::CloseCurrentPopup(); // it ended while this was open
        if (ImGui::Button("Leave", ImVec2(px(110), 0))) {
            leaveOnline();
            if (leaveThen_) leaveThen_();
            leaveThen_ = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Keep playing", ImVec2(px(130), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            leaveThen_ = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    place();
    if (ImGui::BeginPopupModal("Keyboard Shortcuts", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const std::pair<std::string, std::string> rows[] = {
            {"Command palette", keys(true, true, "P")}, {"New game", keys(true, false, "N")},
            {"Open / Save", keys(true, false, "O") + " / " + keys(true, false, "S")},
            {"Type a move", "M"}, {"Take back", keys(true, false, "Z")}, {"Hint", "H"}, {"Flip board", "F"},
            {"Step through moves", "\xe2\x86\x90 \xe2\x86\x92"}, {"Start / latest", "Home / End"},
            {"Evaluation bar", keys(true, false, "E")}, {"Side bar / panel", keys(true, false, "B") + " / " + keys(true, false, "J")},
            {"Copy position / paste", keys(true, true, "C") + " / " + keys(true, true, "V")},
            {"Zoom", keys(true, false, "=") + " " + keys(true, false, "-") + " " + keys(true, false, "0")},
            {"Draw an arrow", "Right-drag on the board"}, {"Confirm a move", "Enter"},
            {"Tutor: take back / play on", "Enter / Esc"},
            {"Cancel, or clear the board's marks", "Esc"},
        };
        if (ImGui::BeginTable("##keys", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_PadOuterX)) {
            for (const auto& [what, key] : rows) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(what.c_str());
                ImGui::TableNextColumn();
                ImGui::TextColored(t.textMuted, "%s", key.c_str());
            }
            ImGui::EndTable();
        }
        ImGui::Spacing();
        if (ImGui::Button("Close", ImVec2(px(90), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    place();
    if (ImGui::BeginPopupModal("About", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushFont(nullptr, type::HEADING);
        ImGui::TextUnformatted("Chess from Scratch");
        ImGui::PopFont();
        ImGui::TextColored(t.textMuted, "Version %s", CHESS_VERSION);
        ImGui::TextColored(t.textMuted, "Rules, engine and bots written from scratch in C++");
        ImGui::TextColored(t.textMuted, "Drawn with SDL3, SDL3_image and Dear ImGui");
        ImGui::Spacing();
        ImGui::TextUnformatted("Piece sets");
        for (const PieceSet& set : pieceSets_) {
            if (!set.bundled || set.kind == PieceSetKind::BuiltIn) continue;
            ImGui::TextColored(t.textMuted, "%s by %s (%s)", set.name.c_str(), set.author.c_str(), set.license.c_str());
        }
        ImGui::TextColored(t.textMuted, "Each set's license is in its folder under assets/pieces.");
        ImGui::Spacing();
        if (ImGui::Button("Close", ImVec2(px(90), 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}
