#include "motion.h"

#include <algorithm>

namespace motion {

float easeOut(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const float u = 1 - t;
    return 1 - u * u * u;
}

float spring(float t) {
    // The "back" ease-out: its peak, about 1.1, matches CSS's springy cubic-bezier(0.34, 1.56, 0.64, 1).
    constexpr float c1 = 1.70158f;
    constexpr float c3 = c1 + 1;
    const float u = std::clamp(t, 0.0f, 1.0f) - 1;
    return 1 + c3 * u * u * u + c1 * u * u;
}

} // namespace motion

// ---- Glide ----

float Glide::progress(double now) const {
    return std::clamp(static_cast<float>((now - start_) / motion::SLOW), 0.0f, 1.0f);
}

GlideRect Glide::at(double now) const {
    const float p = progress(now);
    if (p >= 1) return to_;
    const float e = motion::spring(p);
    const auto mix = [e](float a, float b) { return a + (b - a) * e; };
    return {mix(from_.x, to_.x), mix(from_.y, to_.y), std::max(0.0f, mix(from_.w, to_.w)),
            std::max(0.0f, mix(from_.h, to_.h))};
}

GlideRect Glide::update(int option, GlideRect target, double now) {
    if (!placed_) {
        // The first frame: appear in place rather than flying in from a corner.
        placed_ = true;
        option_ = option;
        from_ = to_ = target;
        start_ = now - motion::SLOW;
        return target;
    }
    if (option != option_) {
        from_ = at(now);
        option_ = option;
        start_ = now;
    }
    to_ = target;
    return at(now);
}

bool Glide::moving(double now) const { return placed_ && progress(now) < 1; }
