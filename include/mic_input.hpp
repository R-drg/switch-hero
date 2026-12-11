#pragma once
// Which microphone input to open, how much to boost it, and how to work that
// boost out from a few seconds of quiet and a few of singing. Pure logic, so
// it is tested on its own; mic.cpp and the mic check use it.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace fret {
// The kinds of input, each with a boost of its own: a USB microphone is
// often far quieter (or louder) than a headset on the jack.
enum class MicInput { Headset, Usb, Desktop };
constexpr int MicInputs = 3;

// The console's choice, as Settings::micDevice stores it: "" automatic (a USB
// microphone when one is listed, otherwise the headset jack), "usb" or
// "headset". USB inputs are listed by the console under names that change
// every time one is plugged in, so the choice is never a name.
struct MicChoice {
    enum Kind { Headset, Usb, NoUsb } kind = Headset;
    std::string name; // the listed USB input to open
};
inline MicChoice chooseMicInput(const std::string &setting, const std::vector<std::string> &listed) {
    std::string usb;
    for (const auto &n : listed)
        if (n.rfind("Uac_", 0) == 0) {
            usb = n;
            break;
        }
    if (setting == "headset")
        return {MicChoice::Headset, {}};
    if (!usb.empty())
        return {MicChoice::Usb, usb};
    // Asked for USB and none is there: say so, never quietly use the headset.
    return {setting == "usb" ? MicChoice::NoUsb : MicChoice::Headset, {}};
}

// Mic boost: a gain in dB applied to the samples before the pitch detector,
// so the voice gate, the level meter and claps all hear the boosted signal.
constexpr int micBoostStep = 3, micBoostMax = 36;
inline int clampBoost(int db) { return std::clamp(db / micBoostStep * micBoostStep, 0, micBoostMax); }
inline float boostGain(int db) { return float(std::pow(10.0, clampBoost(db) / 20.0)); }

// Auto-level: frame levels (dBFS, as the detector reports them, with the
// boost in use) from a stretch of quiet and one of singing. The boost it
// picks puts the singing near `singTarget` (a voice on a console's headset
// jack sings around there) without lifting the room's noise to within
// `noiseMargin` of the voice gate.
struct AutoLevel {
    enum Verdict {
        Good,
        Noisy,   // the singing was barely louder than the room
        Quiet,   // still quiet at the boost the noise (or the maximum) allows
        NoVoice, // nothing louder than the quiet was heard: boost unchanged
    } verdict = Good;
    int boost = 0;
    float quiet = -99, sung = -99; // where the room and the voice land with the new boost
};
constexpr float singTarget = -32, noiseMargin = 6, separation = 12;
inline float levelAt(std::vector<float> levels, float share) {
    if (levels.empty())
        return -99;
    std::sort(levels.begin(), levels.end());
    return levels[std::min(levels.size() - 1, size_t(share * float(levels.size())))];
}
inline AutoLevel autoLevel(const std::vector<float> &quietFrames, const std::vector<float> &singFrames,
                           int currentBoost, float gate) {
    // The room at its louder moments, the voice at its steadier ones: the
    // singing has breaths and consonants in it.
    const float quiet = levelAt(quietFrames, .9f) - float(currentBoost);
    const float sung = levelAt(singFrames, .7f) - float(currentBoost);
    AutoLevel out;
    if (sung - quiet < 4) {
        out.verdict = AutoLevel::NoVoice, out.boost = clampBoost(currentBoost);
    } else {
        const float wanted = std::min(singTarget - sung, gate - noiseMargin - quiet);
        out.boost = clampBoost(int(std::floor(std::max(0.0f, wanted))));
        if (sung - quiet < separation)
            out.verdict = AutoLevel::Noisy;
        else if (sung + float(out.boost) < gate + 10)
            out.verdict = AutoLevel::Quiet;
    }
    out.quiet = quiet + float(out.boost), out.sung = sung + float(out.boost);
    return out;
}
} // namespace fret
