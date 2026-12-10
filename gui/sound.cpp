#include "sound.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr int SAMPLE_RATE = 48000;
}

SoundPlayer::SoundPlayer() {
    audioStarted_ = SDL_InitSubSystem(SDL_INIT_AUDIO);
    if (!audioStarted_) return;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 1, SAMPLE_RATE};
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!stream_) return;
    for (int i = 0; i < NUM_SOUND_EFFECTS; ++i) clips_[i] = synthesize(static_cast<SoundEffect>(i), SAMPLE_RATE);
    SDL_ResumeAudioStreamDevice(stream_);
}

SoundPlayer::~SoundPlayer() {
    if (stream_) SDL_DestroyAudioStream(stream_);
    if (audioStarted_) SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void SoundPlayer::play(SoundEffect effect, int volume) {
    if (!stream_ || volume <= 0) return;
    const std::vector<float>& clip = clips_[static_cast<int>(effect)];
    // Perceived loudness is roughly logarithmic, so the slider maps to gain on a curve.
    const float v = static_cast<float>(std::clamp(volume, 0, 100)) / 100.0f;
    const float gain = v * v;
    scratch_.resize(clip.size());
    std::transform(clip.begin(), clip.end(), scratch_.begin(), [gain](float s) { return s * gain; });
    SDL_ClearAudioStream(stream_);
    SDL_PutAudioStreamData(stream_, scratch_.data(), static_cast<int>(scratch_.size() * sizeof(float)));
}
