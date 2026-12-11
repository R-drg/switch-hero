#include "pitch.hpp"
#include <algorithm>
#include <cmath>

namespace fret {
float midiFromHz(double hz) { return float(69 + 12 * std::log2(hz / 440)); }
double hzFromMidi(float midi) { return 440 * std::pow(2.0, (double(midi) - 69) / 12); }
const char *noteName(float midi, int &octave) {
    static const char *const names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int n = int(std::lround(midi));
    octave = n / 12 - 1;
    return names[((n % 12) + 12) % 12];
}

PitchDetector::PitchDetector(int sampleRate)
    : inputRate(std::max(8000, sampleRate)), factor(std::max(1, int(std::lround(inputRate / 16000.0)))),
      rate(inputRate / factor), size(size_t(std::lround(window * rate))), hopSize(size_t(std::lround(hop * rate))),
      tauMin(size_t(std::floor(rate / highestHz))), tauMax(size_t(std::ceil(rate / lowestHz))), ring(size, 0),
      frame(size, 0), diff(tauMax + 2, 0) {
    // A fourth-order Butterworth low-pass (two biquads) at 3 kHz, ahead of
    // the decimation: the fundamental and the first few harmonics are all
    // YIN needs, and what is left above would fold back as noise.
    const double fc = std::min(3000.0, .4 * rate), w0 = 2 * 3.14159265358979 * fc / inputRate;
    const double qs[2] = {.5412, 1.3066};
    for (int k = 0; k < 2; ++k) {
        const double alpha = std::sin(w0) / (2 * qs[k]), c = std::cos(w0), a0 = 1 + alpha;
        low[k] = {float((1 - c) / 2 / a0), float((1 - c) / a0), float((1 - c) / 2 / a0), float(-2 * c / a0),
                  float((1 - alpha) / a0)};
    }
}
void PitchDetector::reset() {
    std::fill(ring.begin(), ring.end(), 0.0f);
    for (auto &b : low)
        b.z1 = b.z2 = 0;
    written = sinceHop = phase = hopSamples = 0;
    hopEnergy = background = 0;
    lastOnset = -1e9, lastOnsetEnergy = 0;
}
void PitchDetector::feed(const float *samples, size_t count, double time, std::vector<PitchFrame> &out) {
    for (size_t i = 0; i < count; ++i) {
        const float x = samples[i];
        hopEnergy += double(x) * x;
        ++hopSamples;
        const float y = low[1].run(low[0].run(x));
        if (++phase < size_t(factor))
            continue;
        phase = 0;
        ring[written % size] = y;
        ++written;
        if (++sinceHop < hopSize)
            continue;
        sinceHop = 0;
        // The window ends with the sample just taken.
        const double end = time + double(i + 1) / inputRate;
        if (written >= size)
            analyse(end - window / 2, out);
        else
            hopEnergy = 0, hopSamples = 0;
    }
}
void PitchDetector::analyse(double time, std::vector<PitchFrame> &out) {
    PitchFrame f;
    f.time = time;
    // Onsets come from the raw input, hop by hop: a clap is mostly above the
    // low-pass. Loud, well above the recent average, and not right after
    // another one, unless far louder than it (a clap just after a drum hit
    // leaking in from a speaker, or one that started at the very end of the
    // hop before).
    const double energy = hopSamples ? hopEnergy / double(hopSamples) : 0;
    hopEnergy = 0, hopSamples = 0;
    const double loud = std::pow(10.0, -40 / 10.0), before = std::max(background, 1e-7);
    if (energy > loud && energy > 8 * before && (time - lastOnset > .08 || energy > 8 * lastOnsetEnergy)) {
        f.onset = true, f.onsetLevel = float(10 * std::log10(energy)), f.onsetRise = float(10 * std::log10(energy / before));
        lastOnset = time, lastOnsetEnergy = energy;
    }
    background = background * .9 + energy * .1;

    const size_t start = written % size;
    double mean = 0;
    for (size_t j = 0; j < size; ++j)
        mean += frame[j] = ring[(start + j) % size];
    mean /= double(size);
    double power = 0;
    for (auto &v : frame) {
        v -= float(mean);
        power += double(v) * v;
    }
    f.level = float(10 * std::log10(power / double(size) + 1e-12));
    if (f.level < gate) {
        out.push_back(f);
        return;
    }
    // YIN: the difference between the window and itself shifted by tau,
    // d(tau) = e(0) + e(tau) - 2 r(tau), over an integration window that
    // leaves room for the longest period.
    const size_t w = size - tauMax;
    const float *x = frame.data();
    double e0 = 0;
    for (size_t j = 0; j < w; ++j)
        e0 += double(x[j]) * x[j];
    double et = e0;
    diff[0] = 0;
    for (size_t tau = 1; tau <= tauMax; ++tau) {
        et += double(x[tau + w - 1]) * x[tau + w - 1] - double(x[tau - 1]) * x[tau - 1];
        // Four running sums, so the compiler can keep them in one vector
        // register (NEON on the console); this loop is nearly all the cost.
        const float *y = x + tau;
        float r[4] = {0, 0, 0, 0};
        size_t j = 0;
        for (; j + 4 <= w; j += 4)
            for (size_t k = 0; k < 4; ++k)
                r[k] += x[j + k] * y[j + k];
        for (; j < w; ++j)
            r[0] += x[j] * y[j];
        const double cross = double(r[0]) + r[1] + r[2] + r[3];
        diff[tau] = float(std::max(0.0, e0 + et - 2 * cross));
    }
    // Cumulative mean normalised difference: 1 means no better than average,
    // near 0 means the signal repeats at that period.
    double sum = 0;
    for (size_t tau = 1; tau <= tauMax; ++tau) {
        sum += diff[tau];
        diff[tau] = sum > 0 ? float(diff[tau] * double(tau) / sum) : 1.0f;
    }
    diff[0] = 1;
    constexpr float threshold = .15f, unvoiced = .35f;
    size_t best = 0;
    for (size_t tau = std::max<size_t>(tauMin, 2); tau < tauMax; ++tau)
        if (diff[tau] < threshold) {
            while (tau + 1 < tauMax && diff[tau + 1] < diff[tau])
                ++tau;
            best = tau;
            break;
        }
    if (!best) {
        // Nothing clearly periodic: the deepest dip, if it is deep enough.
        best = std::max<size_t>(tauMin, 2);
        for (size_t tau = best; tau < tauMax; ++tau)
            if (diff[tau] < diff[best])
                best = tau;
        if (diff[best] > unvoiced) {
            out.push_back(f);
            return;
        }
    }
    // A parabola through the dip and its neighbours places it between samples.
    const double a = diff[best - 1], b = diff[best], c = diff[best + 1];
    const double bend = a - 2 * b + c;
    const double shift = bend > 0 ? std::clamp((a - c) / (2 * bend), -1.0, 1.0) : 0;
    const double hz = rate / (double(best) + shift);
    f.clarity = std::clamp(1 - float(b), 0.0f, 1.0f);
    if (hz >= lowestHz * .95 && hz <= highestHz * 1.05)
        f.pitch = midiFromHz(hz);
    out.push_back(f);
}
} // namespace fret
