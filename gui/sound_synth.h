// The app's sound effects, synthesized at startup instead of loaded from files: nothing to bundle or license.
// Window-free and device-free, so the tests can check the waveforms.
#ifndef CHESS_FROM_SCRATCH_SOUND_SYNTH_H
#define CHESS_FROM_SCRATCH_SOUND_SYNTH_H

#include <vector>

enum class SoundEffect {
    Move,     // a piece set down on wood
    Capture,  // a heavier knock, with the captured piece knocked aside
    Castle,   // two quick knocks, king then rook
    Check,    // a knock with a soft high ping
    GameEnd,  // a two-note chime
};

constexpr int NUM_SOUND_EFFECTS = 5;

// Mono samples in [-1, 1] at `sampleRate`, starting and ending in silence so they never click.
std::vector<float> synthesize(SoundEffect effect, int sampleRate);

#endif // CHESS_FROM_SCRATCH_SOUND_SYNTH_H
