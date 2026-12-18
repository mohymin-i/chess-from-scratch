// Whether colors can be seen and told apart: the arithmetic, then the app's themes held to it.
#include <cmath>
#include <set>
#include <string>

#include "contrast.h"
#include "palette.h"
#include "settings.h"
#include "test_framework.h"

namespace {
bool near(float actual, float expected, float tolerance) { return std::abs(actual - expected) <= tolerance; }

float differenceFor(Vision vision, const Rgba& a, const Rgba& b) {
    return colorDifference(simulate(a, vision), simulate(b, vision));
}

// Which highlights can't be seen on those squares, for a failed test to show: empty when they all can.
std::string faintOn(const Palette& p, const std::string& boardStyle, Vision vision = Vision::Typical) {
    static const char* const names[] = {"last move", "selected square", "legal moves",    "pre-move",
                                        "check",     "own arrow",       "engine's arrow", "hint"};
    std::string list;
    for (const FaintHighlight& f : faintHighlights(p, squaresOf(p, boardStyle), vision)) {
        list += std::string(list.empty() ? p.theme : ",") + " " + names[static_cast<int>(f.highlight)];
    }
    return list;
}

constexpr Rgba BLACK = rgba(0x000000);
constexpr Rgba WHITE = rgba(0xffffff);
} // namespace

TEST(contrast_reads_hex_colors) {
    constexpr Rgba c = rgba(0xff8000, 0.5f);
    CHECK_EQ(c.r, 1.0f);
    CHECK(near(c.g, 0.502f, 0.001f));
    CHECK_EQ(c.b, 0.0f);
    CHECK_EQ(c.a, 0.5f);
    CHECK_EQ(rgba(0x123456).a, 1.0f);
}

TEST(contrast_blends_a_tint_over_a_square) {
    const Rgba half = blend(rgba(0xffffff, 0.5f), BLACK);
    CHECK(near(half.r, 0.5f, 1e-6f) && near(half.g, 0.5f, 1e-6f) && near(half.b, 0.5f, 1e-6f));
    CHECK_EQ(half.a, 1.0f);
    CHECK_EQ(colorDifference(blend(rgba(0xff0000, 0.0f), WHITE), WHITE), 0.0f);          // clear: the square
    CHECK_EQ(colorDifference(blend(rgba(0xff0000, 1.0f), WHITE), rgba(0xff0000)), 0.0f); // opaque: the tint
}

TEST(contrast_ratio_matches_published_values) {
    CHECK(near(contrastRatio(BLACK, WHITE), 21.0f, 0.01f));
    CHECK(near(contrastRatio(WHITE, BLACK), 21.0f, 0.01f)); // in either order
    CHECK(near(contrastRatio(rgba(0x2f81f7), rgba(0x2f81f7)), 1.0f, 1e-6f));
    CHECK(near(contrastRatio(rgba(0x767676), WHITE), 4.54f, 0.01f)); // the lightest gray WCAG passes on white
    CHECK(near(contrastRatio(rgba(0xff0000), WHITE), 4.00f, 0.01f));
}

TEST(contrast_difference_sees_both_lightness_and_hue) {
    CHECK(near(colorDifference(BLACK, WHITE), 100.0f, 0.1f));
    CHECK_EQ(colorDifference(rgba(0x769656), rgba(0x769656)), 0.0f);
    // One step of one channel can't be seen; a blue and an orange equally light can't be missed.
    CHECK(colorDifference(rgba(0x808080), rgba(0x818080)) < 1);
    const Rgba blue = rgba(0x0969da);
    const Rgba orange = rgba(0xbc4c00);
    CHECK(contrastRatio(blue, orange) < 1.1f);
    CHECK(colorDifference(blue, orange) > 30);
}

TEST(contrast_simulated_color_blindness_confuses_red_with_green_only) {
    const Rgba red = rgba(0xcf222e);
    const Rgba green = rgba(0x1a7f37);
    const Rgba blue = rgba(0x0969da);
    const Rgba yellow = rgba(0xffd33d);
    for (const Vision vision : {Vision::Protanopia, Vision::Deuteranopia}) {
        CHECK(differenceFor(vision, red, green) < differenceFor(Vision::Typical, red, green) / 2);
        CHECK(differenceFor(vision, blue, yellow) > differenceFor(Vision::Typical, blue, yellow) * 0.9f);
        // Grays carry no hue to lose.
        for (const Rgba& gray : {BLACK, rgba(0x808080), WHITE}) {
            CHECK(colorDifference(simulate(gray, vision), gray) < 0.1f);
        }
        CHECK_EQ(simulate(rgba(0xcf222e, 0.4f), vision).a, 0.4f);
    }
    CHECK_EQ(colorDifference(simulate(red, Vision::Typical), red), 0.0f);
    // Reds look dark to someone without red cones, and not to someone without green ones.
    CHECK(contrastRatio(simulate(red, Vision::Protanopia), BLACK) < contrastRatio(red, BLACK) * 0.8f);
    CHECK(contrastRatio(simulate(red, Vision::Deuteranopia), BLACK) > contrastRatio(red, BLACK));
}

TEST(palette_is_found_by_the_theme_s_name) {
    std::set<std::string> names;
    for (const Palette& p : palettes()) {
        CHECK_EQ(&findPalette(p.theme), &p); // so no two share a name
        names.insert(p.theme);
    }
    CHECK(names.count(AppSettings{}.theme) == 1);
    CHECK_EQ(std::string(findPalette("No Such Theme").theme), AppSettings{}.theme);
    CHECK_EQ(std::string(squareColors().front().name), AppSettings{}.boardStyle);
}

TEST(palette_squares_come_from_the_board_style_or_the_theme) {
    const Palette& dark = findPalette("GitHub Dark");
    CHECK_EQ(colorDifference(squaresOf(dark, "Theme").dark, dark.darkSquare), 0.0f);
    CHECK_EQ(colorDifference(squaresOf(dark, "No Such Style").light, dark.lightSquare), 0.0f);
    CHECK_EQ(colorDifference(squaresOf(dark, "Brown").light, rgba(0xf0d9b5)), 0.0f);
}

TEST(every_theme_s_highlights_show_on_its_own_board) {
    for (const Palette& p : palettes()) {
        CHECK_EQ(faintOn(p, "Theme"), "");
    }
}

TEST(a_highlight_too_like_its_square_is_found) {
    // Dark dots on dark squares.
    const Palette& light = findPalette("VS Code Light+");
    const auto onSlate = faintHighlights(light, squaresOf(light, "Slate"));
    CHECK_EQ(onSlate.size(), 1u);
    CHECK(onSlate[0].highlight == Highlight::LegalMoves && onSlate[0].onDark && !onSlate[0].onLight);

    // A highlight the color of the light squares.
    Palette p = findPalette("GitHub Dark");
    p.lightSquare = p.lastMove;
    p.lightSquare.a = 1;
    const auto faint = faintHighlights(p, squaresOf(p, "Theme"));
    CHECK(!faint.empty() && faint[0].highlight == Highlight::LastMove && faint[0].onLight && !faint[0].onDark);

    // The red glow of check on green squares, for someone who can't tell the two apart.
    const Palette& dark = findPalette("GitHub Dark");
    const auto glowIsFaint = [&](Vision vision) {
        for (const FaintHighlight& f : faintHighlights(dark, squaresOf(dark, "Green"), vision))
            if (f.highlight == Highlight::Check) return f.onDark;
        return false;
    };
    CHECK(!glowIsFaint(Vision::Typical));
    CHECK(glowIsFaint(Vision::Deuteranopia));
}
