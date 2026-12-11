#pragma once
// Pitch detection for vocals: what note a singer is on, how loud they are,
// and whether they just clapped or tapped the mic. Runs on the microphone's
// own thread, never the render thread.
//
// The method is YIN (de Cheveigné and Kawahara, 2002): the signal is compared
// with itself shifted by each candidate period, and the shortest shift at which
// it repeats well enough is the period. Before that the input is low-passed and
// decimated to about 16 kHz: a voice's fundamental is under 1.1 kHz, and every
// sample dropped is work the console's cores never do.
#include <cstddef>
#include <vector>

namespace fret {
struct PitchFrame {
    double time = 0;    // the middle of the analysis window, on the caller's clock
    float pitch = -1;   // MIDI note number (69 is A 440 Hz); negative when unvoiced
    float level = -99;  // loudness of the window, dBFS
    float clarity = 0;  // how periodic the window is, 0 to 1
    bool onset = false; // a sudden loud attack in this hop
    // How loud the attack was, dBFS, over the hop of raw input: a clap's
    // energy is mostly above the low-pass that `level` is measured after.
    float onsetLevel = -99;
    // How far the attack rose over the sound just before it (the last tenth
    // of a second or so, and never less than -70 dBFS), in dB: a clap at the
    // mic towers over the music leaking in from a speaker; a drum in that
    // music does not.
    float onsetRise = 0;
};
// MIDI note number from a frequency, and back.
float midiFromHz(double hz);
double hzFromMidi(float midi);
// "A4", "C#3": the note a MIDI number is closest to.
const char *noteName(float midi, int &octave);

class PitchDetector {
  public:
    static constexpr double window = .04, hop = .01;
    static constexpr double lowestHz = 65, highestHz = 1100;
    explicit PitchDetector(int sampleRate);
    // Frames quieter than this are unvoiced (dBFS).
    void setGate(float dbfs) { gate = dbfs; }
    float gateLevel() const { return gate; }
    // Feeds mono samples; `time` is when samples[0] was captured. Appends one
    // frame per hop of input to `out`.
    void feed(const float *samples, size_t count, double time, std::vector<PitchFrame> &out);
    void reset();
    int analysisRate() const { return rate; }

  private:
    struct Biquad {
        float b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
        float run(float x) {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    void analyse(double time, std::vector<PitchFrame> &out);
    int inputRate, factor, rate;
    size_t size, hopSize, tauMin, tauMax;
    Biquad low[2];
    std::vector<float> ring, frame, diff;
    size_t written = 0, sinceHop = 0, phase = 0;
    double hopEnergy = 0;
    size_t hopSamples = 0;
    double background = 0; // slow average of the hop energy, for onsets
    double lastOnset = -1e9, lastOnsetEnergy = 0;
    // Measured on a console's headset input: the noise floor sits near -67
    // dBFS and quiet singing near -47, so the default gate lies between.
    float gate = -55;
};
} // namespace fret
