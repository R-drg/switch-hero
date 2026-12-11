#pragma once
// Vocals: singing into a microphone along with the chart's PART VOCALS (or
// one of its HARM1-3 harmony parts), scored on pitch phrase by phrase.
//
// The chart model (VocalNote, VocalPhrase, VocalPart) lives in song.hpp; this
// file reads it out of the MIDI tracks and scores a singer against it. The
// microphone and the pitch detector are in mic.hpp and pitch.hpp: they hand
// the score SungFrames, one per 10 ms of audio, already on the song clock.
#include "song.hpp"
#include <array>

namespace fret {
// ---------------------------------------------------------------- the chart
struct MidiNote {
    Tick start, end;
    int pitch;
};
// One vocal track's notes and text events, as read from the MIDI, into
// `part`. Everything stays in ticks until finishVocals().
void readVocalPart(VocalPart &part, const std::vector<MidiNote> &notes,
                   const std::vector<std::pair<Tick, std::string>> &texts);
// Once the tempo map is known: scoring phrases, lyric lines, slides and every
// time in seconds. Harmony parts all score on HARM1's phrases; HARM2 and HARM3
// show their words on HARM2's lines when it marks any, else on HARM1's.
void finishVocals(Song &song);
// The part names as the game shows them, by VocalPartIndex.
const char *vocalPartName(int part);
bool hasVocals(const Song &song);
bool hasHarmonies(const Song &song);

// Pitch, in MIDI note numbers. Vocals are scored without regard to the
// octave: a low voice singing a high part an octave down is on pitch.
// How far a sung pitch is from the target, 0 to 6 semitones.
float pitchDistance(float sung, float target);
// The octave of `sung` closest to `target`, for drawing the singer's arrow
// next to the notes.
float nearestOctave(float sung, float target);
// What the singer should be on at `time` during `note`: its pitch, gliding
// in from the note before on a slide.
float targetPitch(const VocalNote &note, double time);

// The lane's pitch range. From `time` the lane shows low to high, sliding to
// it from the previous range over `shift` seconds. With range shifts charted
// (note 0) each one starts a window fitted to its notes; without them, a
// song whose notes span more than the lane can show well re-fits phrase by
// phrase, and the rest keep one range throughout.
struct PitchWindow {
    double time = -1e9, shift = 0;
    float low = 48, high = 72;
};
std::vector<PitchWindow> pitchWindows(const std::vector<const VocalPart *> &parts, const VocalPart &shifts);
void laneRange(const std::vector<PitchWindow> &windows, double time, float &low, float &high);

// ---------------------------------------------------------------- scoring
// Each phrase is rated when it ends, by how much of it was sung on pitch
// against how much the difficulty asks for (see VocalTuning).
enum class VocalRating { Awful, Messy, Ok, Good, Strong, Awesome };
constexpr int VocalRatings = 6;
const char *ratingName(VocalRating rating); // "AWESOME", ... (English; translate for display)

// What the singer was doing over one hop of audio, on the song clock.
struct SungFrame {
    double time = 0;   // the middle of the hop
    float pitch = -1;  // MIDI note number, or negative when no pitch was heard
    float level = -99; // loudness, dBFS
    float length = .01f;
    bool onset = false; // a sudden loud attack: a clap or a tap on the mic
    float onsetLevel = -99; // how loud the attack was, unfiltered, dBFS
    float onsetRise = 0;    // and how far it rose over the sound before it, dB
};

// The difficulty's tolerances. A frame inside a note counts in full within
// `full` semitones of the target (after the octave is set aside), fading to
// nothing at `zero`; a phrase's meter is full once `share` of its notes'
// length has been sung that way.
struct VocalTuning {
    float full, zero, share;
    static VocalTuning of(int difficulty);
};

struct VocalSession {
    const Song *song;
    const VocalPart *part;
    int difficulty = 3;
    VocalTuning tuning;
    // The run, in the same terms as a guitar Session, so the HUD, the stage,
    // the band meter and the standings read a singer like any other player.
    double score = 0, power = 0, meter = .5, lastTime = -1e9;
    bool powerActive = false, noFail = false, failed = false;
    int streak = 0, bestStreak = 0; // phrases in a row rated Good or better
    std::array<int, VocalRatings> ratings{};
    // Seconds sung on pitch, out of the pitched notes' length, over the
    // phrases rated so far: "% on pitch".
    double onPitch = 0, pitched = 0;
    int percussionHit = 0, percussionTotal = 0;
    // Voice below this is not a voice: talkies and the meter ignore it (dBFS,
    // the same gate the pitch detector uses).
    float gate = -55;
    // A clap, tap or loud shout right at the mic between phrases deploys
    // overdrive: an attack at least this loud over the full band (dBFS; a
    // clap is mostly hiss above where a voice is measured, so `level` would
    // make it sound far quieter than it is), rising at least `deployRise` dB
    // over the sound just before it. Music leaking in from a speaker, even as
    // loud as the singing, stays under both (measurements in the README).
    static constexpr float deployLevel = -20, deployRise = 15;
    static bool clapAtMic(float onsetLevel, float onsetRise) {
        return onsetLevel >= deployLevel && onsetRise >= deployRise;
    }

    // Numbers, documented in the README.
    static constexpr double ratingWeight[VocalRatings] = {0, .2, .4, .6, .8, 1};
    static constexpr double ratingMeter[VocalRatings] = {-.10, -.05, 0, .03, .06, .08};
    static constexpr double ratingFill[VocalRatings] = {0, .2, .4, .6, .8, 1};
    static constexpr double pointsPerSyllable = 50, percussionWindow = .15, percussionCredit = .25;
    // Nor does a clap deploy in the tap window after a percussion note, or
    // this long before one: it is more likely an early tap.
    static constexpr double percussionAhead = 1;
    // Nor until this long after a phrase ends, so the end of its last word (a
    // consonant, a breath) cannot deploy it.
    static constexpr double deployGrace = .4;
    static constexpr double reach = .06; // a note also takes frames this far before and after it
    // A phrase is rated once a frame from after it arrives, or failing that
    // this long after it ends.
    static constexpr double rateDelay = .5;

    struct PhraseState {
        double until = 0; // when its last note ends: it is rated after that
        double credit = 0, needed = 0;
        double onPitch = 0, pitched = 0; // seconds, pitched notes only
        int size = 0;    // syllables and percussion: what the phrase is worth
        int rating = -1; // a VocalRating once rated; -1 before, -2 when skipped (practice)
        double ratedAt = -1e9;
    };
    std::vector<PhraseState> phrases;
    std::vector<float> noteCredit;
    std::vector<double> noteFrom, noteTo; // where each note takes frames from and to
    std::vector<char> percussionDone;
    size_t nextPhrase = 0, cursor = 0;
    int lastRated = -1; // the phrase just rated, for the pop-up
    // The singer's latest pitch, for the arrow and its trail.
    float lastPitch = -1, lastLevel = -99;
    double lastPitchAt = -1e9, deployedAt = -1e9;

    VocalSession(const Song &s, const VocalPart &p, int difficulty);
    // Practice: phrases before `time` are set aside, never rated.
    void startAt(double time);
    void sing(const SungFrame &frame);
    // Rates the phrases that have ended and burns overdrive. Call every frame.
    void update(double time);
    // Overdrive, from a button; the microphone deploys it between phrases.
    void activate();
    int multiplier() const { return std::min(4, 1 + streak) * (powerActive ? 2 : 1); }
    // The phrase being sung at `time`, or the next one; -1 after the last.
    int phraseAt(double time) const;
    // Outside every phrase this part sings, with `after` seconds to spare
    // after each (and a tenth of a second before).
    bool betweenPhrases(double time, double after = .1) const;
    // Whether a clap, tap or shout at `time` would deploy overdrive: half a
    // bar or more, not already burning, between phrases (past the grace after
    // one) and clear of percussion. sing() deploys on exactly this, and the
    // lane's CLAP! cue shows while it holds.
    bool canDeploy(double time) const;
    // How full a phrase's meter is: 1 is full, and it can run over.
    double fill(size_t phrase) const;
    // The share of the phrases rated so far that was filled, weighted by
    // length: what the stars are worth.
    double accuracy() const;
    bool inRed() const { return meter < meterRed; }
    static constexpr double meterRed = .28; // the same red as a guitar Session's
    int rated() const;
    bool complete(double time) const { return nextPhrase >= phrases.size() && time > song->duration + 1; }

  private:
    void rate(size_t phrase, double time);
};
} // namespace fret
