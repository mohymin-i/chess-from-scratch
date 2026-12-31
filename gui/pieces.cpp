#include "pieces.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {

using Path = std::vector<ImVec2>;

// A point of a smooth outline; `sharp` points are corners.
struct Knot {
    float x, y;
    bool sharp = false;
};

Path roundedRect(float x0, float y0, float x1, float y1, float r) {
    Path p;
    const float pi = 3.14159265f;
    const ImVec2 centers[4] = {{x1 - r, y0 + r}, {x1 - r, y1 - r}, {x0 + r, y1 - r}, {x0 + r, y0 + r}};
    for (int c = 0; c < 4; ++c) {
        const float start = -pi / 2 + c * pi / 2;
        for (int i = 0; i <= 4; ++i) {
            const float a = start + (pi / 2) * i / 4;
            p.push_back({centers[c].x + r * std::cos(a), centers[c].y + r * std::sin(a)});
        }
    }
    return p;
}

Path ellipse(float cx, float cy, float rx, float ry) {
    Path p;
    constexpr int N = 28;
    for (int i = 0; i < N; ++i) {
        const float a = 2 * 3.14159265f * i / N;
        p.push_back({cx + rx * std::cos(a), cy + ry * std::sin(a)});
    }
    return p;
}

Path polygon(std::initializer_list<ImVec2> points) { return Path(points); }

// A closed Catmull-Rom curve through the knots, with corners at the sharp ones.
Path smooth(const std::vector<Knot>& k) {
    Path p;
    const int n = static_cast<int>(k.size());
    constexpr int STEPS = 8;
    for (int i = 0; i < n; ++i) {
        const Knot& a = k[i];
        const Knot& b = k[(i + 1) % n];
        // At a corner the curve leaves along the straight line, as if the neighbor were the corner itself.
        const Knot& before = a.sharp ? a : k[(i + n - 1) % n];
        const Knot& after = b.sharp ? b : k[(i + 2) % n];
        for (int s = 0; s < STEPS; ++s) {
            const float t = static_cast<float>(s) / STEPS;
            const float t2 = t * t;
            const float t3 = t2 * t;
            const auto blend = [&](float p0, float p1, float p2, float p3) {
                return 0.5f * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 +
                               (-p0 + 3 * p1 - 3 * p2 + p3) * t3);
            };
            p.push_back({blend(before.x, a.x, b.x, after.x), blend(before.y, a.y, b.y, after.y)});
        }
    }
    return p;
}

struct Detail {
    Path points;
    bool dot = false; // a filled shape instead of a line
};

struct Shape {
    std::vector<Path> parts; // back to front
    std::vector<Detail> details;
};

Path base() { return roundedRect(0.21f, 0.80f, 0.79f, 0.89f, 0.03f); }

Shape pawn() {
    Shape s;
    s.parts.push_back(smooth({{0.31f, 0.80f, true}, {0.37f, 0.66f}, {0.43f, 0.55f}, {0.45f, 0.50f, true},
                              {0.55f, 0.50f, true}, {0.57f, 0.55f}, {0.63f, 0.66f}, {0.69f, 0.80f, true}}));
    s.parts.push_back(roundedRect(0.36f, 0.47f, 0.64f, 0.53f, 0.03f));
    s.parts.push_back(ellipse(0.5f, 0.33f, 0.12f, 0.12f));
    s.parts.push_back(roundedRect(0.25f, 0.79f, 0.75f, 0.88f, 0.03f));
    return s;
}

Shape knight() {
    Shape s;
    s.parts.push_back(smooth({{0.28f, 0.80f, true}, {0.31f, 0.66f}, {0.40f, 0.55f}, {0.45f, 0.49f, true},
                              {0.33f, 0.50f}, {0.24f, 0.53f}, {0.18f, 0.51f, true}, {0.15f, 0.44f},
                              {0.18f, 0.38f}, {0.29f, 0.26f}, {0.35f, 0.19f}, {0.39f, 0.10f, true},
                              {0.45f, 0.17f}, {0.55f, 0.16f}, {0.68f, 0.22f}, {0.77f, 0.37f}, {0.80f, 0.56f},
                              {0.76f, 0.80f, true}}));
    s.parts.push_back(base());
    s.details.push_back({ellipse(0.33f, 0.30f, 0.026f, 0.032f), true});
    s.details.push_back({ellipse(0.195f, 0.44f, 0.014f, 0.014f), true});
    s.details.push_back({polygon({{0.50f, 0.21f}, {0.62f, 0.28f}, {0.69f, 0.41f}, {0.71f, 0.56f}})});
    return s;
}

Shape bishop() {
    Shape s;
    s.parts.push_back(polygon({{0.40f, 0.70f}, {0.36f, 0.80f}, {0.64f, 0.80f}, {0.60f, 0.70f}}));
    s.parts.push_back(smooth({{0.5f, 0.18f, true}, {0.60f, 0.27f}, {0.67f, 0.40f}, {0.66f, 0.52f},
                              {0.60f, 0.65f, true}, {0.40f, 0.65f, true}, {0.34f, 0.52f}, {0.33f, 0.40f},
                              {0.40f, 0.27f}}));
    s.parts.push_back(ellipse(0.5f, 0.14f, 0.05f, 0.05f));
    s.parts.push_back(roundedRect(0.33f, 0.63f, 0.67f, 0.71f, 0.03f));
    s.parts.push_back(base());
    s.details.push_back({polygon({{0.585f, 0.31f}, {0.47f, 0.45f}})});
    return s;
}

Shape rook() {
    Shape s;
    s.parts.push_back(polygon({{0.32f, 0.74f}, {0.35f, 0.40f}, {0.65f, 0.40f}, {0.68f, 0.74f}}));
    s.parts.push_back(polygon({{0.27f, 0.41f}, {0.27f, 0.17f}, {0.36f, 0.17f}, {0.36f, 0.24f}, {0.45f, 0.24f},
                               {0.45f, 0.17f}, {0.55f, 0.17f}, {0.55f, 0.24f}, {0.64f, 0.24f}, {0.64f, 0.17f},
                               {0.73f, 0.17f}, {0.73f, 0.41f}}));
    s.parts.push_back(roundedRect(0.26f, 0.72f, 0.74f, 0.80f, 0.02f));
    s.parts.push_back(base());
    s.details.push_back({polygon({{0.30f, 0.33f}, {0.70f, 0.33f}})});
    return s;
}

Shape queen() {
    Shape s;
    s.parts.push_back(polygon({{0.27f, 0.72f}, {0.17f, 0.32f}, {0.35f, 0.55f}, {0.37f, 0.25f}, {0.46f, 0.53f},
                               {0.50f, 0.21f}, {0.54f, 0.53f}, {0.63f, 0.25f}, {0.65f, 0.55f}, {0.83f, 0.32f},
                               {0.73f, 0.72f}}));
    for (const ImVec2 c : {ImVec2(0.17f, 0.29f), ImVec2(0.37f, 0.22f), ImVec2(0.50f, 0.175f), ImVec2(0.63f, 0.22f),
                           ImVec2(0.83f, 0.29f)}) {
        s.parts.push_back(ellipse(c.x, c.y, 0.045f, 0.045f));
    }
    s.parts.push_back(roundedRect(0.26f, 0.70f, 0.74f, 0.80f, 0.03f));
    s.parts.push_back(base());
    return s;
}

Shape king() {
    Shape s;
    s.parts.push_back(polygon({{0.47f, 0.32f}, {0.47f, 0.21f}, {0.42f, 0.21f}, {0.42f, 0.16f}, {0.47f, 0.16f},
                               {0.47f, 0.09f}, {0.53f, 0.09f}, {0.53f, 0.16f}, {0.58f, 0.16f}, {0.58f, 0.21f},
                               {0.53f, 0.21f}, {0.53f, 0.32f}}));
    s.parts.push_back(ellipse(0.5f, 0.41f, 0.085f, 0.105f));
    s.parts.push_back(smooth({{0.29f, 0.72f, true}, {0.21f, 0.53f}, {0.24f, 0.43f}, {0.34f, 0.39f}, {0.44f, 0.43f},
                              {0.50f, 0.50f, true}, {0.56f, 0.43f}, {0.66f, 0.39f}, {0.76f, 0.43f}, {0.79f, 0.53f},
                              {0.71f, 0.72f, true}}));
    s.parts.push_back(roundedRect(0.27f, 0.70f, 0.73f, 0.80f, 0.03f));
    s.parts.push_back(base());
    return s;
}

// ---- Tamerlane chess ----

// A king's crown without the cross: the heir's.
Shape prince() {
    Shape s;
    s.parts.push_back(polygon({{0.30f, 0.72f}, {0.24f, 0.42f}, {0.38f, 0.56f}, {0.50f, 0.34f}, {0.62f, 0.56f},
                               {0.76f, 0.42f}, {0.70f, 0.72f}}));
    for (const ImVec2 c : {ImVec2(0.24f, 0.39f), ImVec2(0.50f, 0.30f), ImVec2(0.76f, 0.39f)}) {
        s.parts.push_back(ellipse(c.x, c.y, 0.045f, 0.045f));
    }
    s.parts.push_back(roundedRect(0.28f, 0.70f, 0.72f, 0.80f, 0.03f));
    s.parts.push_back(base());
    return s;
}

// The king's body under a star instead of a cross.
Shape adventitiousKing() {
    Shape s;
    Path star;
    for (int i = 0; i < 10; ++i) {
        const float a = -3.14159265f / 2 + static_cast<float>(i) * 3.14159265f / 5;
        const float r = i % 2 ? 0.055f : 0.13f;
        star.push_back({0.5f + r * std::cos(a), 0.22f + r * std::sin(a)});
    }
    s.parts.push_back(ellipse(0.5f, 0.42f, 0.085f, 0.105f));
    s.parts.push_back(star);
    s.parts.push_back(smooth({{0.29f, 0.72f, true}, {0.21f, 0.53f}, {0.24f, 0.43f}, {0.34f, 0.39f}, {0.44f, 0.43f},
                              {0.50f, 0.50f, true}, {0.56f, 0.43f}, {0.66f, 0.39f}, {0.76f, 0.43f}, {0.79f, 0.53f},
                              {0.71f, 0.72f, true}}));
    s.parts.push_back(roundedRect(0.27f, 0.70f, 0.73f, 0.80f, 0.03f));
    s.parts.push_back(base());
    return s;
}

// A spiked helmet.
Shape general() {
    Shape s;
    s.parts.push_back(polygon({{0.47f, 0.32f}, {0.50f, 0.12f}, {0.53f, 0.32f}}));
    s.parts.push_back(smooth({{0.28f, 0.66f, true}, {0.28f, 0.50f}, {0.36f, 0.36f}, {0.50f, 0.30f}, {0.64f, 0.36f},
                              {0.72f, 0.50f}, {0.72f, 0.66f, true}}));
    s.parts.push_back(roundedRect(0.23f, 0.62f, 0.77f, 0.71f, 0.03f));
    s.parts.push_back(polygon({{0.30f, 0.71f}, {0.70f, 0.71f}, {0.66f, 0.80f}, {0.34f, 0.80f}}));
    s.parts.push_back(base());
    s.details.push_back({polygon({{0.50f, 0.34f}, {0.50f, 0.61f}})});
    s.details.push_back({polygon({{0.36f, 0.61f}, {0.38f, 0.48f}, {0.44f, 0.38f}})});
    s.details.push_back({polygon({{0.64f, 0.61f}, {0.62f, 0.48f}, {0.56f, 0.38f}})});
    return s;
}

// A turban with a jewel and a feather.
Shape vizier() {
    Shape s;
    s.parts.push_back(smooth({{0.50f, 0.34f, true}, {0.47f, 0.22f}, {0.53f, 0.10f, true}, {0.59f, 0.20f},
                              {0.55f, 0.34f, true}}));
    s.parts.push_back(smooth({{0.36f, 0.62f, true}, {0.36f, 0.74f}, {0.40f, 0.80f, true}, {0.60f, 0.80f, true},
                              {0.64f, 0.74f}, {0.64f, 0.62f, true}}));
    s.parts.push_back(ellipse(0.5f, 0.48f, 0.27f, 0.17f));
    s.parts.push_back(base());
    s.details.push_back({polygon({{0.26f, 0.55f}, {0.36f, 0.50f}, {0.46f, 0.42f}, {0.52f, 0.33f}})});
    s.details.push_back({polygon({{0.36f, 0.62f}, {0.50f, 0.56f}, {0.62f, 0.46f}, {0.68f, 0.37f}})});
    s.details.push_back({ellipse(0.50f, 0.49f, 0.035f, 0.045f), true});
    return s;
}

// Head and long neck, with spots.
Shape giraffe() {
    Shape s;
    s.parts.push_back(polygon({{0.43f, 0.17f}, {0.41f, 0.06f}, {0.45f, 0.06f}, {0.48f, 0.17f}}));
    s.parts.push_back(polygon({{0.50f, 0.17f}, {0.51f, 0.06f}, {0.55f, 0.06f}, {0.55f, 0.18f}}));
    s.parts.push_back(smooth({{0.34f, 0.80f, true}, {0.43f, 0.62f}, {0.45f, 0.45f}, {0.43f, 0.34f, true},
                              {0.33f, 0.35f}, {0.24f, 0.36f}, {0.20f, 0.32f}, {0.24f, 0.26f}, {0.36f, 0.20f},
                              {0.46f, 0.15f}, {0.56f, 0.16f}, {0.66f, 0.14f, true}, {0.61f, 0.23f}, {0.60f, 0.36f},
                              {0.64f, 0.56f}, {0.74f, 0.80f, true}}));
    s.parts.push_back(base());
    s.details.push_back({ellipse(0.42f, 0.245f, 0.022f, 0.026f), true});
    s.details.push_back({ellipse(0.53f, 0.40f, 0.032f, 0.038f), true});
    s.details.push_back({ellipse(0.50f, 0.53f, 0.030f, 0.036f), true});
    s.details.push_back({ellipse(0.59f, 0.57f, 0.030f, 0.036f), true});
    s.details.push_back({ellipse(0.48f, 0.69f, 0.036f, 0.040f), true});
    s.details.push_back({ellipse(0.61f, 0.71f, 0.036f, 0.040f), true});
    return s;
}

// From the side: a round head, a big ear, a tusk, and the trunk curling up.
Shape elephant() {
    Shape s;
    s.parts.push_back(smooth({{0.36f, 0.80f, true}, {0.37f, 0.68f}, {0.34f, 0.62f, true}, {0.29f, 0.68f},
                              {0.21f, 0.73f}, {0.13f, 0.69f}, {0.11f, 0.61f, true}, {0.17f, 0.60f, true},
                              {0.20f, 0.64f}, {0.24f, 0.60f}, {0.25f, 0.48f}, {0.28f, 0.33f}, {0.40f, 0.21f},
                              {0.56f, 0.18f}, {0.72f, 0.25f}, {0.81f, 0.42f}, {0.82f, 0.62f}, {0.79f, 0.80f, true}}));
    s.parts.push_back(smooth({{0.50f, 0.32f}, {0.64f, 0.29f}, {0.73f, 0.40f}, {0.72f, 0.56f}, {0.62f, 0.67f},
                              {0.52f, 0.58f}, {0.47f, 0.44f}}));
    s.parts.push_back(smooth({{0.36f, 0.56f, true}, {0.30f, 0.60f}, {0.22f, 0.53f, true}, {0.29f, 0.53f},
                              {0.35f, 0.49f, true}}));
    s.parts.push_back(base());
    s.details.push_back({ellipse(0.38f, 0.39f, 0.024f, 0.028f), true});
    return s;
}

// Standing, with its hump, neck and head.
Shape camel() {
    Shape s;
    s.parts.push_back(smooth({{0.30f, 0.80f, true}, {0.33f, 0.62f}, {0.27f, 0.55f}, {0.22f, 0.42f}, {0.21f, 0.33f, true},
                              {0.12f, 0.33f}, {0.09f, 0.27f}, {0.15f, 0.21f}, {0.25f, 0.19f}, {0.31f, 0.24f},
                              {0.32f, 0.36f}, {0.37f, 0.44f}, {0.44f, 0.42f}, {0.50f, 0.28f}, {0.58f, 0.22f},
                              {0.66f, 0.28f}, {0.72f, 0.42f}, {0.81f, 0.52f}, {0.82f, 0.66f}, {0.80f, 0.80f, true},
                              {0.69f, 0.80f, true}, {0.67f, 0.69f}, {0.55f, 0.65f}, {0.44f, 0.69f},
                              {0.42f, 0.80f, true}}));
    s.parts.push_back(base());
    s.details.push_back({ellipse(0.215f, 0.255f, 0.020f, 0.022f), true});
    s.details.push_back({polygon({{0.46f, 0.47f}, {0.58f, 0.51f}, {0.70f, 0.47f}})});
    return s;
}

// A catapult: a frame on two wheels, the arm with its stone, and the counterweight.
Shape warEngine() {
    Shape s;
    s.parts.push_back(polygon({{0.30f, 0.70f}, {0.47f, 0.34f}, {0.55f, 0.34f}, {0.72f, 0.70f}, {0.63f, 0.70f},
                               {0.51f, 0.44f}, {0.39f, 0.70f}}));
    s.parts.push_back(polygon({{0.21f, 0.19f}, {0.25f, 0.13f}, {0.80f, 0.46f}, {0.76f, 0.52f}}));
    s.parts.push_back(ellipse(0.20f, 0.17f, 0.085f, 0.085f));
    s.parts.push_back(roundedRect(0.70f, 0.44f, 0.86f, 0.60f, 0.02f));
    s.parts.push_back(roundedRect(0.18f, 0.68f, 0.82f, 0.77f, 0.02f));
    s.parts.push_back(ellipse(0.31f, 0.80f, 0.095f, 0.095f));
    s.parts.push_back(ellipse(0.69f, 0.80f, 0.095f, 0.095f));
    s.details.push_back({ellipse(0.31f, 0.80f, 0.026f, 0.026f), true});
    s.details.push_back({ellipse(0.69f, 0.80f, 0.026f, 0.026f), true});
    return s;
}

const Shape& extraShape(ExtraPiece piece) {
    // In the order of ExtraPiece. The picket is a bishop here; see pieceLook().
    static const std::array<Shape, NUM_EXTRA_PIECES> all = {prince(), adventitiousKing(), general(), vizier(), giraffe(),
                                                            bishop(), elephant(),         camel(),   warEngine()};
    return all[static_cast<std::size_t>(piece)];
}

const std::array<Shape, 6>& shapes() {
    static const std::array<Shape, 6> all = {pawn(), knight(), bishop(), rook(), queen(), king()};
    return all;
}

void drawShape(ImDrawList* draw, const Shape& shape, Color color, ImVec2 at, float size, const Theme& theme, float alpha) {
    const bool white = color == Color::White;
    const ImU32 fill = toU32(white ? theme.whitePiece : theme.blackPiece, alpha);
    const ImU32 line = toU32(white ? theme.whitePieceLine : theme.blackPieceLine, alpha);
    const ImU32 detail = toU32(white ? theme.whitePieceLine : theme.blackPieceDetail, alpha);
    const float thickness = std::max(1.0f, size * 0.03f);

    std::vector<ImVec2> scaled;
    const auto transform = [&](const Path& path) {
        scaled.resize(path.size());
        for (std::size_t i = 0; i < path.size(); ++i) {
            scaled[i] = ImVec2(at.x + path[i].x * size, at.y + path[i].y * size);
        }
    };
    for (const Path& part : shape.parts) {
        transform(part);
        draw->AddConcavePolyFilled(scaled.data(), static_cast<int>(scaled.size()), fill);
        draw->AddPolyline(scaled.data(), static_cast<int>(scaled.size()), line, ImDrawFlags_Closed, thickness);
    }
    for (const Detail& d : shape.details) {
        transform(d.points);
        if (d.dot) {
            draw->AddConvexPolyFilled(scaled.data(), static_cast<int>(scaled.size()), detail);
        } else {
            draw->AddPolyline(scaled.data(), static_cast<int>(scaled.size()), detail, ImDrawFlags_None,
                              thickness * 0.9f);
        }
    }
}

} // namespace

void drawPiece(ImDrawList* draw, Piece piece, ImVec2 at, float size, const Theme& theme, float alpha) {
    drawShape(draw, shapes()[static_cast<std::size_t>(piece.type)], piece.color, at, size, theme, alpha);
}

void drawExtraPiece(ImDrawList* draw, ExtraPiece piece, Color color, ImVec2 at, float size, const Theme& theme, float alpha) {
    drawShape(draw, extraShape(piece), color, at, size, theme, alpha);
}
