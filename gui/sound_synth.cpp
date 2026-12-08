#include "sound_synth.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {

constexpr double PI = 3.14159265358979323846;

class Track {
public:
    Track(int sampleRate, double seconds)
        : rate_(sampleRate), samples_(static_cast<std::size_t>(seconds * sampleRate) + 1, 0.0f) {}

    // A piece set down on a wooden board: a few inharmonic partials that die away within tens of milliseconds,
    // plus a very short burst of noise for the contact click.
    void knock(double start, double pitch, double gain) {
        constexpr double RATIOS[] = {1.0, 2.76, 5.40};
        constexpr double LEVELS[] = {1.0, 0.45, 0.20};
        constexpr double DECAYS[] = {0.032, 0.017, 0.009}; // seconds to fall to 1/e
        for (int p = 0; p < 3; ++p) tone(start, pitch * RATIOS[p], gain * LEVELS[p], DECAYS[p]);
        noise(start, gain * 0.35, 0.0016);
    }

    // A struck bell-like note: the fundamental and two quieter overtones, ringing longer.
    void bell(double start, double pitch, double gain, double decay) {
        tone(start, pitch, gain, decay);
        tone(start, pitch * 2.0, gain * 0.30, decay * 0.6);
        tone(start, pitch * 3.0, gain * 0.10, decay * 0.35);
    }

    // An exponentially decaying sine, with a half-millisecond fade in so it never clicks.
    void tone(double start, double freq, double gain, double decay) {
        const std::size_t first = index(start);
        const std::size_t length = std::min(samples_.size() - first, static_cast<std::size_t>(decay * 7 * rate_));
        const double attack = 0.0005 * rate_;
        for (std::size_t i = 0; i < length; ++i) {
            const double t = static_cast<double>(i) / rate_;
            const double env = std::exp(-t / decay) * std::min(1.0, static_cast<double>(i) / attack);
            samples_[first + i] += static_cast<float>(gain * env * std::sin(2 * PI * freq * t));
        }
    }

    void noise(double start, double gain, double decay) {
        const std::size_t first = index(start);
        const std::size_t length = std::min(samples_.size() - first, static_cast<std::size_t>(decay * 7 * rate_));
        std::uint32_t state = 0x9E3779B9u; // fixed seed: the same sound every time
        for (std::size_t i = 0; i < length; ++i) {
            state = state * 1664525u + 1013904223u;
            const double white = static_cast<double>(state >> 8) / (1u << 24) * 2 - 1;
            const double t = static_cast<double>(i) / rate_;
            samples_[first + i] += static_cast<float>(gain * std::exp(-t / decay) * white);
        }
    }

    std::vector<float> finish() {
        // Keep a little headroom, then fade the last few milliseconds to exact silence.
        float peak = 0;
        for (const float s : samples_) peak = std::max(peak, std::abs(s));
        if (peak > 0.9f) {
            for (float& s : samples_) s *= 0.9f / peak;
        }
        const std::size_t fade = std::min(samples_.size(), static_cast<std::size_t>(0.005 * rate_));
        for (std::size_t i = 0; i < fade; ++i) {
            samples_[samples_.size() - 1 - i] *= static_cast<float>(i) / static_cast<float>(fade);
        }
        if (!samples_.empty()) samples_.front() = 0;
        return std::move(samples_);
    }

private:
    std::size_t index(double seconds) const {
        return std::min(samples_.size() - 1, static_cast<std::size_t>(seconds * rate_));
    }

    int rate_;
    std::vector<float> samples_;
};

} // namespace

std::vector<float> synthesize(SoundEffect effect, int sampleRate) {
    sampleRate = std::max(8000, sampleRate);
    switch (effect) {
        case SoundEffect::Move: {
            Track t(sampleRate, 0.22);
            t.knock(0, 700, 0.8);
            return t.finish();
        }
        case SoundEffect::Capture: {
            Track t(sampleRate, 0.28);
            t.knock(0, 560, 1.0);
            t.knock(0.045, 830, 0.5);
            return t.finish();
        }
        case SoundEffect::Castle: {
            Track t(sampleRate, 0.32);
            t.knock(0, 680, 0.8);
            t.knock(0.09, 760, 0.65);
            return t.finish();
        }
        case SoundEffect::Check: {
            Track t(sampleRate, 0.9);
            t.knock(0, 700, 0.8);
            t.bell(0.02, 1318.5, 0.22, 0.16); // E6
            return t.finish();
        }
        case SoundEffect::GameEnd: {
            Track t(sampleRate, 2.4);
            t.knock(0, 700, 0.7);
            t.bell(0.08, 659.25, 0.30, 0.30); // E5
            t.bell(0.26, 987.77, 0.30, 0.45); // B5
            return t.finish();
        }
    }
    return {};
}
