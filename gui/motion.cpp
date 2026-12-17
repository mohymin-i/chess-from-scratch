#include "motion.h"

#include <algorithm>
#include <cmath>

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

motion::Entrance motion::entrance(double age, bool animate) {
    const float a = static_cast<float>(age);
    return {easeOut(a / FAST), animate ? 1 - easeOut(a / NORMAL) : 0.0f};
}

motion::Pop motion::pop(double age, bool animate) {
    const float a = static_cast<float>(age);
    return {easeOut(a / FAST), animate ? 0.9f + 0.1f * spring(a / SLOW) : 1.0f};
}

float motion::shimmer(double now) {
    const double phase = std::fmod(now, static_cast<double>(SHIMMER)) / SHIMMER;
    return static_cast<float>(phase < 0 ? phase + 1 : phase);
}

// ---- Glide ----

float Glide::progress(double now) const {
    return std::clamp(static_cast<float>((now - start_) / seconds()), 0.0f, 1.0f);
}

GlideRect Glide::at(double now) const {
    const float p = progress(now);
    if (p >= 1) return to_;
    const float e = curve_ == Curve::Spring ? motion::spring(p) : motion::easeOut(p);
    const auto mix = [e](float a, float b) { return a + (b - a) * e; };
    return {mix(from_.x, to_.x), mix(from_.y, to_.y), std::max(0.0f, mix(from_.w, to_.w)),
            std::max(0.0f, mix(from_.h, to_.h))};
}

GlideRect Glide::update(int option, GlideRect target, double now, bool animate) {
    if (!placed_ || !animate) {
        // The first frame appears in place rather than flying in from a corner; without motion, every frame does.
        placed_ = true;
        option_ = option;
        from_ = to_ = target;
        start_ = now - seconds();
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

// ---- Follow ----

void Follow::update(float targetX, float targetY, float dt) {
    tx_ = targetX;
    ty_ = targetY;
    // A damped spring (stiffness 400, damping ratio 0.7), stepped in small steps so any frame rate looks the same.
    constexpr float STIFFNESS = 400;
    constexpr float DAMPING = 28;
    constexpr float STEP = 1.0f / 240;
    float left = std::clamp(dt, 0.0f, 1.0f / 30);
    while (left > 0) {
        const float h = std::min(STEP, left);
        vx_ += (STIFFNESS * (tx_ - x_) - DAMPING * vx_) * h;
        vy_ += (STIFFNESS * (ty_ - y_) - DAMPING * vy_) * h;
        x_ += vx_ * h;
        y_ += vy_ * h;
        left -= h;
    }
    if (settled()) {
        x_ = tx_;
        y_ = ty_;
        vx_ = vy_ = 0;
    }
}

bool Follow::settled() const {
    return std::abs(tx_ - x_) < 0.05f && std::abs(ty_ - y_) < 0.05f && std::abs(vx_) < 0.5f && std::abs(vy_) < 0.5f;
}

// ---- CheckMark ----

void CheckMark::update(bool checked, double now, bool animate) {
    if (seen_ && checked == checked_) return;
    changedAt_ = seen_ && animate ? now : -1e9;
    seen_ = true;
    checked_ = checked;
}

float CheckMark::scale(double now) const {
    const float t = static_cast<float>(now - changedAt_);
    return checked_ ? motion::spring(t / motion::NORMAL) : 1 - motion::easeOut(t / motion::FAST);
}

float CheckMark::fill(double now) const {
    const float e = motion::easeOut(static_cast<float>(now - changedAt_) / motion::FAST);
    return checked_ ? e : 1 - e;
}

// ---- HoldToConfirm ----

bool HoldToConfirm::update(bool held, double now) {
    // Frames keep coming while a button is held. A long gap means it was off screen (say the game ended under the
    // player's finger and the button went away), so a press from then is forgotten rather than counted as let go.
    constexpr double GAP_SECONDS = 0.5;
    if (pressed_ && now - lastUpdate_ > GAP_SECONDS) pressed_ = false;
    lastUpdate_ = now;

    if (held) {
        if (!pressed_) {
            pressed_ = true;
            confirmed_ = false;
            pressStart_ = now;
            hintUntil_ = -1e9;
        }
        heldUntil_ = now;
        if (!confirmed_ && now - pressStart_ >= HOLD_SECONDS) {
            confirmed_ = true;
            return true;
        }
        return false;
    }
    if (pressed_) {
        pressed_ = false;
        if (confirmed_) {
            releasedFill_ = 0; // it acted: the fill just clears
        } else {
            releasedFill_ = std::clamp(static_cast<float>((heldUntil_ - pressStart_) / HOLD_SECONDS), 0.0f, 1.0f);
            releasedAt_ = now;
            hintUntil_ = now + HINT_SECONDS;
        }
    }
    return false;
}

float HoldToConfirm::fill(double now) const {
    if (pressed_) {
        if (confirmed_) return 1;
        return std::clamp(static_cast<float>((now - pressStart_) / HOLD_SECONDS), 0.0f, 1.0f);
    }
    const float t = static_cast<float>((now - releasedAt_) / motion::FAST);
    if (t >= 1) return 0;
    return releasedFill_ * (1 - motion::easeOut(t));
}

bool HoldToConfirm::animating(double now) const {
    return pressed_ ? !confirmed_ : fill(now) > 0;
}
