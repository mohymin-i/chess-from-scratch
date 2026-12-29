#include "contrast.h"

#include <algorithm>
#include <cmath>

namespace {

// sRGB channels are stored with a gamma curve; light adds up in linear terms.
float toLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
float toGamma(float c) {
    c = std::clamp(c, 0.0f, 1.0f);
    return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1 / 2.4f) - 0.055f;
}

// WCAG's relative luminance: 0 for black, 1 for white.
float luminance(const Rgba& c) {
    return 0.2126f * toLinear(c.r) + 0.7152f * toLinear(c.g) + 0.0722f * toLinear(c.b);
}

struct Lab {
    float l, a, b;
};

// Björn Ottosson's OKLab.
Lab toOklab(const Rgba& c) {
    const float r = toLinear(c.r);
    const float g = toLinear(c.g);
    const float b = toLinear(c.b);
    const float l = std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float m = std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float s = std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    return {0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
            1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
            0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s};
}

using Matrix = std::array<std::array<float, 3>, 3>;
constexpr Matrix PROTANOPIA = {{{0.152286f, 1.052583f, -0.204868f},
                                {0.114503f, 0.786281f, 0.099216f},
                                {-0.003882f, -0.048116f, 1.051998f}}};
constexpr Matrix DEUTERANOPIA = {{{0.367322f, 0.860646f, -0.227968f},
                                  {0.280085f, 0.672501f, 0.047413f},
                                  {-0.011820f, 0.042940f, 0.968881f}}};

} // namespace

Rgba blend(const Rgba& over, const Rgba& under) {
    const auto mix = [&](float o, float u) { return o * over.a + u * (1 - over.a); };
    return {mix(over.r, under.r), mix(over.g, under.g), mix(over.b, under.b), 1};
}

float contrastRatio(const Rgba& a, const Rgba& b) {
    const float x = luminance(a);
    const float y = luminance(b);
    return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f);
}

Rgba readableOn(const Rgba& background) {
    const Rgba black = rgba(0x000000);
    const Rgba white = rgba(0xffffff);
    return contrastRatio(black, background) >= contrastRatio(white, background) ? black : white;
}

float colorDifference(const Rgba& a, const Rgba& b) {
    const Lab x = toOklab(a);
    const Lab y = toOklab(b);
    return 100 * std::hypot(x.l - y.l, x.a - y.a, x.b - y.b);
}

Rgba simulate(const Rgba& color, Vision vision) {
    if (vision == Vision::Typical) return color;
    const Matrix& m = vision == Vision::Protanopia ? PROTANOPIA : DEUTERANOPIA;
    const std::array<float, 3> linear = {toLinear(color.r), toLinear(color.g), toLinear(color.b)};
    const auto channel = [&](int row) {
        return toGamma(m[row][0] * linear[0] + m[row][1] * linear[1] + m[row][2] * linear[2]);
    };
    return {channel(0), channel(1), channel(2), color.a};
}
