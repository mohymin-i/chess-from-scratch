// Color arithmetic for judging whether something can be seen, and told apart from something else, by everyone: with
// typical color vision and with the two common kinds of red-green color blindness. Kept free of graphics code so the
// unit tests can hold the themes to it on every platform.
#ifndef CHESS_FROM_SCRATCH_CONTRAST_H
#define CHESS_FROM_SCRATCH_CONTRAST_H

#include <array>
#include <cstdint>

// An sRGB color with channels from 0 to 1, laid out as Dear ImGui's ImVec4 is.
struct Rgba {
    float r = 0;
    float g = 0;
    float b = 0;
    float a = 1;
};

// rgba(0x2f81f7, 0.5f): the color as written in CSS, and how opaque it is.
constexpr Rgba rgba(std::uint32_t hex, float alpha = 1.0f) {
    return {static_cast<float>((hex >> 16) & 0xFF) / 255.0f, static_cast<float>((hex >> 8) & 0xFF) / 255.0f,
            static_cast<float>(hex & 0xFF) / 255.0f, alpha};
}

// What's on screen where `over` is drawn on an opaque `under`.
Rgba blend(const Rgba& over, const Rgba& under);

// WCAG's contrast ratio between two opaque colors, from 1 (the same) to 21 (black on white). It compares lightness
// only, and is the measure for text: 4.5 is easy to read, 3 is enough for large text and icons.
float contrastRatio(const Rgba& a, const Rgba& b);

// Black or white, whichever is easier to read on that background; one of them always reaches 4.5.
Rgba readableOn(const Rgba& background);

// How different two opaque colors look, by lightness and hue together: their distance in the OKLab color space, where
// 0 is the same and black to white is 100. About 2 can just be told apart side by side. This is the measure for a
// tinted square, which can stand out by its hue alone.
float colorDifference(const Rgba& a, const Rgba& b);

enum class Vision {
    Typical,
    Protanopia,   // no red cones: reds also look dark
    Deuteranopia, // no green cones: the most common kind
};
inline constexpr std::array<Vision, 3> ALL_VISIONS = {Vision::Typical, Vision::Protanopia, Vision::Deuteranopia};

// The color as it looks to someone with that color vision, after Machado, Oliveira and Fernandes, "A Physiologically-
// based Model for Simulation of Color Vision Deficiency" (2009). Most color-blind people have a milder form, so what
// passes here passes for them too.
Rgba simulate(const Rgba& color, Vision vision);

#endif // CHESS_FROM_SCRATCH_CONTRAST_H
