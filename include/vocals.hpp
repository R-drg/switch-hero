#pragma once
// Vocals: singing into a microphone along with the chart's PART VOCALS (or
// one of its HARM1-3 harmony parts), scored on pitch phrase by phrase.
//
// The chart model (VocalNote, VocalPhrase, VocalPart) lives in song.hpp; this
// file reads it out of the MIDI tracks and scores a singer against it. The
// microphone and the pitch detector are in mic.hpp and pitch.hpp: they hand
// the score SungFrames, one per 10 ms of audio, already on the song clock.
#include "song.hpp"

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
} // namespace fret
