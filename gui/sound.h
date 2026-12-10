// Plays the synthesized sound effects through SDL's audio stream. If there's no audio device, it stays quiet.
#ifndef CHESS_FROM_SCRATCH_SOUND_H
#define CHESS_FROM_SCRATCH_SOUND_H

#include <SDL3/SDL.h>

#include <array>
#include <vector>

#include "sound_synth.h"

class SoundPlayer {
public:
    SoundPlayer();
    ~SoundPlayer();
    SoundPlayer(const SoundPlayer&) = delete;
    SoundPlayer& operator=(const SoundPlayer&) = delete;

    // `volume` is 0 to 100. A new sound cuts off the one playing, as a new move replaces the last.
    void play(SoundEffect effect, int volume);

private:
    bool audioStarted_ = false;
    SDL_AudioStream* stream_ = nullptr;
    std::array<std::vector<float>, NUM_SOUND_EFFECTS> clips_;
    std::vector<float> scratch_;
};

#endif // CHESS_FROM_SCRATCH_SOUND_H
