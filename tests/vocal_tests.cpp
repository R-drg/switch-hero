// Vocals: the chart read from PART VOCALS and HARM1-3, the pitch detector,
// and the phrase scoring, checked end to end with a synthetic singer: a sine
// that follows the chart, fed through the real detector.
#include "mic_input.hpp"
#include "pitch.hpp"
#include "vocals.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>

using namespace fret;
int checks = 0;
void check(bool value, const char *message) {
    ++checks;
    if (!value)
        throw std::runtime_error(message);
}
void near(double a, double b, double tolerance, const char *message) { check(std::abs(a - b) <= tolerance, message); }

namespace {
// A MIDI file, built from events at absolute ticks.
struct Track {
    std::vector<std::pair<uint32_t, std::string>> events;
    void meta(uint32_t tick, int type, const std::string &text) {
        std::string e(1, char(0xff));
        e += char(type);
        e += vlq(uint32_t(text.size())) + text;
        events.push_back({tick, e});
    }
    void note(uint32_t start, uint32_t end, int pitch, const std::string &lyric = "") {
        events.push_back({start, std::string{char(0x90), char(pitch), char(100)}});
        events.push_back({end, std::string{char(0x80), char(pitch), char(0)}});
        if (!lyric.empty())
            meta(start, 5, lyric);
    }
    static std::string vlq(uint32_t v) {
        std::string out(1, char(v & 127));
        while (v >>= 7)
            out.insert(out.begin(), char((v & 127) | 128));
        return out;
    }
    std::string bytes() const {
        auto sorted = events;
        // Note-offs before note-ons on the same tick, as MIDI writers do.
        std::stable_sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) {
            if (a.first != b.first)
                return a.first < b.first;
            return (uint8_t(a.second[0]) == 0x80) > (uint8_t(b.second[0]) == 0x80);
        });
        std::string body;
        uint32_t previous = 0;
        for (const auto &[tick, e] : sorted)
            body += vlq(tick - previous) + e, previous = tick;
        body += std::string("\x00\xff\x2f\x00", 4);
        const uint32_t n = uint32_t(body.size());
        return std::string("MTrk") + char(n >> 24) + char(n >> 16) + char(n >> 8) + char(n) + body;
    }
};
// 120 BPM at 480 ticks a beat: 960 ticks a second.
std::string chartFile() {
    Track tempo;
    tempo.meta(0, 0x51, std::string("\x07\xa1\x20", 3));
    Track lead;
    lead.meta(0, 3, "PART VOCALS");
    // Phrase 0, marked twice (105 and 106) the way old charts do: words
    // joined by "-" and "=", and a slide straight off "world".
    lead.note(480, 2400, 105), lead.note(480, 2000, 106);
    lead.note(480, 720, 60, "Hel-"), lead.note(720, 960, 62, "lo"), lead.note(1000, 1440, 64, "world");
    lead.note(1440, 1680, 67, "+"), lead.note(1800, 2200, 65, "well="), lead.note(2200, 2380, 65, "done");
    // Phrase 1, overdrive: a talkie, then a line break (lyric shift), and a
    // slide across a gap.
    lead.note(2880, 4800, 105), lead.note(2880, 4800, 116), lead.note(3400, 3420, 1);
    lead.note(2880, 3360, 57, "talk#"), lead.note(3400, 3840, 59, "sing"), lead.note(3900, 4400, 52, "+");
    // Phrase 2, overdrive, after a range shift.
    lead.note(5280, 5520, 0);
    lead.note(5280, 7200, 105), lead.note(5280, 7200, 116);
    lead.note(5280, 5760, 69, "la"), lead.note(5760, 6240, 71, "la"), lead.note(6300, 7000, 72, "end");
    // Phrase 3: percussion only, with one hidden hit.
    lead.note(7680, 9600, 105);
    for (uint32_t t : {7680u, 8160u, 8640u, 9120u})
        lead.note(t, t + 60, 96);
    lead.note(7920, 7980, 97);
    // Phrase 4, after a gap long enough to deploy overdrive in.
    lead.note(10560, 12480, 105);
    lead.note(10560, 11520, 64, "long"), lead.note(11520, 12380, 60, "note");
    lead.meta(9700, 1, "[idle]");

    Track h1, h2, h3;
    h1.meta(0, 3, "HARM1");
    h1.note(480, 2400, 105), h1.note(2880, 4800, 105), h1.note(2880, 4800, 116);
    h1.note(480, 960, 60, "Ah"), h1.note(2880, 3840, 59, "Oh");
    h2.meta(0, 3, "HARM2");
    h2.note(480, 2400, 105);
    h2.note(480, 960, 64, "Ah"), h2.note(1000, 1440, 67, "+$"), h2.note(1800, 2200, 64, "ooh$");
    h3.meta(0, 3, "HARM3");
    // HARM3 comes in a little ahead of HARM1's phrase and runs past its end.
    h3.note(2860, 5600, 52, "Mm");
    const std::string tracks = tempo.bytes() + lead.bytes() + h1.bytes() + h2.bytes() + h3.bytes();
    return std::string("MThd\x00\x00\x00\x06\x00\x01\x00\x05\x01\xe0", 14) + tracks;
}

// A singer that follows a part: a sine on each note's target pitch (slides
// glide), `semitones` away from it, `late` seconds behind, with a short burst
// of noise on each scored percussion note when `taps`, and claps at `claps`.
std::vector<float> sing(const VocalPart &part, double seconds, float semitones, double late, bool taps,
                        std::vector<double> claps = {}) {
    const int rate = 48000;
    std::vector<float> out(size_t(seconds * rate), 0.0f);
    double phase = 0;
    for (size_t i = 0; i < out.size(); ++i) {
        const double t = double(i) / rate - late;
        const VocalNote *on = nullptr;
        for (const auto &n : part.notes)
            if (t >= (n.slide ? std::min(n.time, n.glideStart) : n.time) && t < n.end)
                on = &n;
        if (!on)
            continue;
        const double hz = hzFromMidi(targetPitch(*on, t) + semitones);
        phase += 2 * 3.14159265358979 * hz / rate;
        out[i] = float(.1 * std::sin(phase) + .03 * std::sin(2 * phase));
    }
    std::mt19937 random(7);
    std::uniform_real_distribution<float> noise(-.6f, .6f);
    auto burst = [&](double at) {
        for (size_t i = size_t(std::max(0.0, at) * rate), k = 0; k < size_t(.015 * rate) && i < out.size(); ++i, ++k)
            out[i] += noise(random);
    };
    if (taps)
        for (const auto &p : part.percussion)
            if (p.scored)
                burst(p.time + late);
    for (double at : claps)
        burst(at);
    return out;
}
// Runs audio through the detector and into a session, as the game does:
// phrases are rated as the song clock passes them.
void perform(VocalSession &session, const std::vector<float> &audio) {
    PitchDetector detector(48000);
    std::vector<PitchFrame> frames;
    frames.reserve(64);
    for (size_t at = 0; at < audio.size(); at += 960) {
        frames.clear();
        detector.feed(audio.data() + at, std::min<size_t>(960, audio.size() - at), double(at) / 48000, frames);
        for (const auto &f : frames) {
            session.update(f.time);
            session.sing({f.time, f.pitch, f.level, float(PitchDetector::hop), f.onset, f.onsetLevel, f.onsetRise});
        }
    }
    session.update(double(audio.size()) / 48000 + 1);
}
std::vector<int> ratingsOf(const VocalSession &s) {
    std::vector<int> out;
    for (const auto &p : s.phrases)
        out.push_back(p.rating);
    return out;
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("scratch folder required");
        const fs::path dir = fs::path(argv[1]) / "vocals-song";
        fs::remove_all(dir);
        fs::create_directories(dir);
        std::ofstream(dir / "song.ogg") << "x";
        std::ofstream(dir / "notes.mid", std::ios::binary) << chartFile();
        // A chart with only vocals is still a song.
        const Song song = loadSong(dir);
        check(song.tracks.empty() && hasVocals(song) && hasHarmonies(song), "a vocals-only chart loads");

        // ---------------------------------------------------------- the chart
        const auto &lead = song.vocals[LeadVocals];
        check(lead.notes.size() == 14, "pitched notes, without markers or percussion");
        check(lead.phrases.size() == 5, "phrases 105 and 106 merge where they overlap");
        near(lead.phrases[0].time, .5, 1e-9, "phrase start in seconds");
        near(lead.phrases[0].endTime, 2.5, 1e-9, "the longer of two overlapping markers wins");
        check(!lead.phrases[0].overdrive && lead.phrases[1].overdrive && lead.phrases[2].overdrive,
              "note 116 marks overdrive phrases");
        const auto &talk = lead.notes[6];
        check(talk.talkie && !talk.lenient && talk.lyric == "talk", "a # lyric is a talkie");
        const auto &adjacent = lead.notes[3], &gapped = lead.notes[8];
        check(adjacent.slide && adjacent.lyric.empty() && gapped.slide, "a + lyric is a slide");
        near(adjacent.glideFrom, 64, 1e-6, "a slide glides from the note before");
        near(adjacent.glideStart, adjacent.time, 1e-9, "with no gap the glide starts on the note");
        near(adjacent.glideEnd, adjacent.time + .075, 1e-9, "and takes a tenth of a second at most");
        near(gapped.glideStart, lead.notes[7].end, 1e-9, "a gap before a slide is the glide");
        near(gapped.glideEnd, gapped.time, 1e-9, "the glide ends where the note starts");
        near(targetPitch(gapped, (gapped.glideStart + gapped.glideEnd) / 2), (59 + 52) / 2.0, 1e-4,
             "halfway through a glide the target is halfway");
        near(targetPitch(gapped, gapped.time + .1), 52, 1e-6, "after the glide the target is the note");
        check(lead.notes[4].lyric == "well-" && lead.notes[4].joinNext, "= shows a hyphen and joins");
        check(lead.percussion.size() == 5 && std::count_if(lead.percussion.begin(), lead.percussion.end(),
                                                            [](const Percussion &p) { return p.scored; }) == 4,
              "96 is scored percussion, 97 is not");
        check(lead.percussion.front().phrase == 3, "percussion belongs to its phrase");
        check(lead.rangeShifts.size() == 1, "note 0 is a range shift");
        near(lead.rangeShifts[0].time, 5.5, 1e-9, "range shift time");
        // Lines: phrases, split where note 1 shifts the lyrics.
        check(lead.lines.size() == 5, "lines: phrases split at lyric shifts, none for percussion");
        check(lead.lines[0].line() == "Hello world well-done" && lead.lines[1].line() == "talk" &&
                  lead.lines[2].line() == "sing" && lead.lines[3].line() == "la la end",
              "line text");
        near(lead.lines[2].startTime, 3400 / 960.0, 1e-9, "a lyric shift starts a line");
        // Harmonies score on HARM1's phrases; HARM3 has no markers and uses
        // HARM2's lines, or its scoring phrase where those do not reach.
        const auto &h2 = song.vocals[Harmony2], &h3 = song.vocals[Harmony3];
        check(h2.phrases.size() == 2 && h3.phrases.size() == 2, "harmony parts share HARM1's phrases");
        check(h3.phrases[1].overdrive && h3.notes[0].phrase == 1, "and its overdrive");
        near(h3.phrases[1].time, 2860 / 960.0, 1e-9, "a note just ahead of a phrase starts it");
        check(h2.notes[1].hidden && h2.lines.size() == 1 && h2.lines[0].line() == "Ah", "$ hides a lyric");
        check(h3.lines.size() == 1 && h3.lines[0].line() == "Mm" && std::abs(h3.lines[0].startTime - 2860 / 960.0) < 1e-9,
              "a harmony outside every line shows on its phrase");
        check(std::string(vocalPartName(Harmony2)) == "Harmony 2", "part names");

        // ---------------------------------------------------------- pitch
        check(pitchDistance(60, 72) < 1e-6 && std::abs(pitchDistance(66, 60) - 6) < 1e-6 &&
                  std::abs(pitchDistance(59.5f, 60) - .5f) < 1e-6 && std::abs(pitchDistance(71, 60) - 1) < 1e-5,
              "pitch distance ignores the octave");
        near(nearestOctave(48.2f, 60), 60.2, 1e-4, "the arrow is drawn in the target's octave");
        // The lane fits the notes ahead, with room around them.
        const auto windows = pitchWindows({&lead}, lead);
        check(windows.size() == 2, "a window before the range shift and one after");
        float low = 0, high = 0;
        laneRange(windows, 7, low, high);
        check(low <= 69 - 2.5f && high >= 72 + 2.5f && high - low >= 15 - 1e-4, "the range after a shift fits its notes");
        laneRange(windows, 5.5 + .125, low, high);
        check(low < windows[1].low || high > windows[1].high, "the range slides in");

        {
            // Sines land within a tenth of a semitone, at 48 and 44.1 kHz.
            for (int rate : {48000, 44100})
                for (double hz : {82.41, 110.0, 196.0, 261.63, 440.0, 659.26, 880.0, 1046.5}) {
                    PitchDetector d(rate);
                    std::vector<float> x(size_t(rate / 2));
                    for (size_t i = 0; i < x.size(); ++i)
                        x[i] = float(.3 * std::sin(2 * 3.14159265358979 * hz * double(i) / rate));
                    std::vector<PitchFrame> frames;
                    d.feed(x.data(), x.size(), 0, frames);
                    check(frames.size() >= 40, "a frame every 10 ms");
                    std::vector<float> pitches;
                    for (const auto &f : frames)
                        if (f.pitch >= 0)
                            pitches.push_back(f.pitch);
                    check(pitches.size() == frames.size(), "a steady sine is voiced throughout");
                    std::sort(pitches.begin(), pitches.end());
                    near(pitches.front(), midiFromHz(hz), .1, "a sine's pitch, low side");
                    near(pitches.back(), midiFromHz(hz), .1, "a sine's pitch, high side");
                }
            PitchDetector d(48000);
            std::vector<float> x(48000, 0.0f);
            std::vector<PitchFrame> frames;
            d.feed(x.data(), x.size(), 0, frames);
            check(std::all_of(frames.begin(), frames.end(), [](const PitchFrame &f) { return f.pitch < 0 && !f.onset; }),
                  "silence is unvoiced");
            // White noise has no pitch.
            std::mt19937 random(3);
            std::uniform_real_distribution<float> noise(-.3f, .3f);
            for (auto &v : x)
                v = noise(random);
            frames.clear();
            d.reset();
            d.feed(x.data(), x.size(), 0, frames);
            const auto voiced = std::count_if(frames.begin(), frames.end(), [](const PitchFrame &f) { return f.pitch >= 0; });
            check(voiced * 20 < std::ptrdiff_t(frames.size()), "noise is unvoiced");
            // A quiet hum under the gate is not a voice.
            for (size_t i = 0; i < x.size(); ++i)
                x[i] = float(.0005 * std::sin(2 * 3.14159265358979 * 220 * double(i) / 48000));
            frames.clear();
            d.reset();
            d.feed(x.data(), x.size(), 0, frames);
            check(std::all_of(frames.begin(), frames.end(), [](const PitchFrame &f) { return f.pitch < 0; }),
                  "below the gate is unvoiced");
            // One clap, one onset, where it happened.
            std::fill(x.begin(), x.end(), 0.0f);
            for (size_t i = 24000; i < 24000 + 600; ++i)
                x[i] = noise(random) * 2;
            frames.clear();
            d.reset();
            d.feed(x.data(), x.size(), 10, frames);
            std::vector<double> onsets;
            for (const auto &f : frames)
                if (f.onset)
                    onsets.push_back(f.time);
            check(onsets.size() == 1, "a clap is one onset");
            near(onsets[0], 10.5, .05, "at the clap");
            // The cost, for the README: seconds of work per second of singing.
            const auto audio = sing(lead, 13, 0, 0, false);
            const auto started = std::chrono::steady_clock::now();
            PitchDetector timed(48000);
            for (int round = 0; round < 3; ++round)
                for (size_t at = 0; at < audio.size(); at += 1024) {
                    frames.clear();
                    timed.feed(audio.data() + at, std::min<size_t>(1024, audio.size() - at), 0, frames);
                }
            const double spent = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            std::cout << "pitch detector: " << spent / (3 * 13) * 1000 << " ms per second of audio\n";
        }

        // ---------------------------------------------------------- scoring
        const double length = 14;
        const int awesome = int(VocalRating::Awesome);
        {
            // Sung right, every phrase is Awesome, on every difficulty, and the
            // overdrive it earns deploys with a clap in the gap after phrase 3.
            for (int d = 0; d < 4; ++d) {
                VocalSession s(song, lead, d);
                perform(s, sing(lead, length, 0, 0, true, {10.75}));
                const auto r = ratingsOf(s);
                check(std::all_of(r.begin(), r.end(), [&](int x) { return x == awesome; }), "a perfect singer is awesome");
                check(s.streak == 5 && s.bestStreak == 5 && s.ratings[size_t(awesome)] == 5, "the streak counts phrases");
                check(s.percussionHit == 4 && s.percussionTotal == 4, "taps on the mic hit the percussion");
                check(s.accuracy() > .99 && s.onPitch / s.pitched > .85, "accuracy and time on pitch");
                if (d == 3) {
                    check(s.deployedAt > 10.7 && s.deployedAt < 10.85, "a clap between phrases deploys overdrive");
                    check(s.meter > .8, "the meter climbs");
                }
            }
            // An octave down is still on pitch.
            VocalSession low(song, lead, 3);
            perform(low, sing(lead, length, -12, 0, true));
            const auto r = ratingsOf(low);
            check(std::all_of(r.begin(), r.end(), [&](int x) { return x == awesome; }), "an octave off still scores");
            check(low.powerActive == false && low.power >= .5 - 1e-9, "overdrive is earned but not deployed without a clap");
        }
        {
            // Points: syllables times the rating's weight times the multiplier,
            // which grows with the streak and doubles in overdrive.
            VocalSession s(song, lead, 3);
            perform(s, sing(lead, length, 0, 0, true, {10.75}));
            // Five syllables at x1 (the slide is not one), two at x2, three at
            // x3, four taps at x4, then two syllables at x4 doubled by overdrive.
            const double expected = 50 * (5 * 1 + 2 * 2 + 3 * 3 + 4 * 4 + 2 * 8);
            near(s.score, expected, 1e-6, "phrase points");
        }
        {
            // Silence is awful, and fails the song unless no-fail is on.
            VocalSession s(song, lead, 0);
            perform(s, std::vector<float>(size_t(length * 48000), 0.0f));
            check(s.ratings[size_t(VocalRating::Awful)] == 5 && s.failed && s.meter <= 0, "silence is awful and fails");
            VocalSession safe(song, lead, 0);
            safe.noFail = true;
            perform(safe, std::vector<float>(size_t(length * 48000), 0.0f));
            check(!safe.failed && safe.accuracy() < 1e-9, "no-fail keeps the singer in");
        }
        {
            // A tritone off is as far from the note as a pitch can be: the sung
            // phrases are awful on every difficulty; only the talkie and the
            // taps score.
            for (int d = 0; d < 4; ++d) {
                VocalSession s(song, lead, d);
                s.noFail = true;
                perform(s, sing(lead, length, 6, 0, true));
                const auto r = ratingsOf(s);
                check(r[0] == 0 && r[2] == 0 && r[4] == 0, "a tritone off is awful");
                check(r[1] < awesome && r[3] == awesome, "the talkie scores by voice, the taps by onset");
            }
            // Two semitones off: fine on Easy, awful on Expert.
            VocalSession easy(song, lead, 0), expert(song, lead, 3);
            expert.noFail = true;
            perform(easy, sing(lead, length, 2, 0, false));
            perform(expert, sing(lead, length, 2, 0, false));
            check(ratingsOf(easy)[0] == awesome && ratingsOf(expert)[0] == 0, "difficulty sets the pitch tolerance");
        }
        {
            // A singer a little behind still scores well; far behind does not.
            VocalSession close(song, lead, 3), far(song, lead, 3);
            far.noFail = true;
            perform(close, sing(lead, length, 0, .04, true));
            perform(far, sing(lead, length, 0, .3, false));
            const auto c = ratingsOf(close);
            check(std::all_of(c.begin(), c.end(), [](int x) { return x >= int(VocalRating::Strong); }),
                  "40 ms late is still strong or better");
            check(far.accuracy() < close.accuracy() - .1, "300 ms late scores less");
        }
        {
            // Harmonies: each part is scored on its own notes in HARM1's
            // phrases; a phrase a part rests through is never rated for it.
            VocalSession s(song, song.vocals[Harmony3], 3);
            perform(s, sing(song.vocals[Harmony3], length, 0, 0, false));
            check(s.phrases[0].rating == -1 && s.phrases[1].rating == awesome && s.rated() == 1,
                  "a harmony rests through phrases it does not sing, and is rated after its last note");
        }
        {
            // Practice: phrases before the loop are set aside.
            VocalSession s(song, lead, 3);
            s.startAt(5);
            perform(s, sing(lead, length, 0, 0, true));
            check(s.phrases[0].rating == -2 && s.phrases[1].rating == -2 && s.phrases[2].rating == awesome &&
                      s.accuracy() > .99,
                  "practice skips the phrases before the loop");
        }
        {
            // A clap at the mic, a 10 ms hiss: judged on its full loudness, not
            // on the voice band its `level` is measured in, where most of a
            // clap's sound does not reach.
            std::mt19937 random(11);
            std::uniform_real_distribution<float> hiss(-.45f, .45f);
            auto clapAt = [&](std::vector<float> &audio, double at) {
                for (size_t i = size_t(at * 48000), k = 0; k < 480; ++i, ++k)
                    audio[i] += hiss(random);
            };
            auto onsetsIn = [](const std::vector<float> &audio, double from, double to) {
                PitchDetector d(48000);
                std::vector<PitchFrame> frames, out;
                d.feed(audio.data(), audio.size(), 0, frames);
                for (const auto &f : frames)
                    if (f.onset && f.time >= from && f.time <= to)
                        out.push_back(f);
                return out;
            };
            std::vector<float> audio(size_t(length * 48000), 0.0f);
            clapAt(audio, 10.75);
            const auto clap = onsetsIn(audio, 10.7, 10.8);
            VocalSession s(song, lead, 3);
            s.noFail = true, s.power = .5;
            check(clap.size() == 1 && clap[0].level < s.deployLevel && clap[0].onsetLevel >= s.deployLevel + 5,
                  "a clap is far louder than its level in the voice band");
            perform(s, audio);
            check(s.deployedAt > 10.7 && s.deployedAt < 10.85, "a clap between phrases deploys overdrive");

            // Music from a speaker: a bass line and a hi-hat every eighth of a
            // second, as loud at the mic as singing. The hats are attacks, but
            // neither loud nor sharp enough to be a clap at the mic; a clap
            // over them still is.
            std::uniform_real_distribution<float> noise(-1, 1);
            for (size_t i = size_t(9 * 48000); i < size_t(12 * 48000); ++i) {
                const double t = double(i) / 48000, hat = std::fmod(t, .125);
                audio[i] = float(.02 * std::sin(2 * 3.14159265358979 * 82 * t) +
                                 (hat < .03 ? .2 * std::exp(-hat / .006) * noise(random) : 0));
            }
            const auto hats = onsetsIn(audio, 10.4, 10.7);
            VocalSession bleed(song, lead, 3);
            bleed.noFail = true, bleed.power = .5;
            perform(bleed, audio);
            check(hats.size() >= 2 && !bleed.powerActive && bleed.deployedAt < 0,
                  "hi-hats leaking in from a speaker do not deploy overdrive");
            clapAt(audio, 10.75);
            VocalSession over(song, lead, 3);
            over.noFail = true, over.power = .5;
            perform(over, audio);
            check(over.deployedAt > 10.7 && over.deployedAt < 10.85, "a clap over the music does");

            // A loud shout does too.
            std::fill(audio.begin(), audio.end(), 0.0f);
            for (size_t i = size_t(10.7 * 48000), k = 0; k < 9600; ++i, ++k)
                audio[i] = float(.3 * std::sin(2 * 3.14159265358979 * 220 * double(k) / 48000));
            VocalSession shout(song, lead, 3);
            shout.noFail = true, shout.power = .5;
            perform(shout, audio);
            check(shout.deployedAt > 10.65 && shout.deployedAt < 10.8, "a shout between phrases deploys overdrive");

            // The end of the last word, a hard consonant just after the phrase,
            // does not: claps count from a little after a phrase ends.
            std::fill(audio.begin(), audio.end(), 0.0f);
            const double end = s.phrases.back().until;
            clapAt(audio, end + .2);
            VocalSession tail(song, lead, 3);
            tail.noFail = true, tail.power = .5;
            perform(tail, audio);
            check(tail.betweenPhrases(end + .2) && !tail.canDeploy(end + .2) && tail.deployedAt < 0,
                  "a consonant at the end of a phrase does not deploy overdrive");
        }
        {
            // The CLAP! cue and the deploy agree, moment by moment: a clap
            // deploys exactly when canDeploy() says it would.
            VocalSession s(song, lead, 3);
            s.noFail = true, s.power = .5;
            int cued = 0, agreed = 0, steps = 0;
            for (double t = 0; t < length; t += .01, ++steps) {
                s.sing({t, -1, -99, .01f});
                VocalSession probe = s;
                const bool cue = probe.canDeploy(t);
                probe.sing({t, -1, -60, .01f, true, -10, 30});
                cued += cue, agreed += probe.powerActive == cue;
            }
            check(agreed == steps && cued > 50, "a clap deploys exactly when the cue shows");
            check(s.canDeploy(10.75) && !s.canDeploy(1) && !s.canDeploy(11.1), "the cue shows between phrases only");
            check(!s.canDeploy(10.2), "but not straight after one");
            check(!s.canDeploy(7.7), "nor just before a percussion section");
            s.power = .25;
            check(!s.canDeploy(10.75), "nor without half a bar");
            s.power = 1, s.activate();
            check(!s.canDeploy(10.75), "nor while it burns");
        }
        {
            // The microphone to open: a USB input whenever one is listed on
            // automatic, only one when asked for, and never the headset in its place.
            const std::vector<std::string> none = {"BuiltInHeadset"}, usb = {"BuiltInHeadset", "Uac_3"};
            check(chooseMicInput("", usb).kind == MicChoice::Usb && chooseMicInput("", usb).name == "Uac_3",
                  "automatic opens a listed USB microphone, by its current name");
            check(chooseMicInput("", none).kind == MicChoice::Headset, "automatic falls back to the headset jack");
            check(chooseMicInput("usb", none).kind == MicChoice::NoUsb, "asking for USB with none listed is an error");
            check(chooseMicInput("headset", usb).kind == MicChoice::Headset, "the headset jack, even with USB plugged in");
            check(chooseMicInput("Uac_0", usb).kind == MicChoice::Usb, "an old stored name counts as automatic");
            // Boost: 3 dB steps from 0 to +36.
            check(clampBoost(-6) == 0 && clampBoost(40) == 36 && clampBoost(13) == 12, "boost steps and range");
            near(boostGain(0), 1, 1e-6, "no boost");
            near(boostGain(30), std::pow(10.0, 1.5), 1e-3, "+30 dB is about 31.6 times");
            // Auto-level, from measured frame levels (dBFS).
            auto frames = [](float level) { return std::vector<float>(300, level); };
            const float gate = -55;
            const auto headset = autoLevel(frames(-67), frames(-38), 0, gate);
            check(headset.verdict == AutoLevel::Good && headset.boost == 6, "a headset needs a little boost");
            const auto usbMic = autoLevel(frames(-93), frames(-65), 0, gate);
            check(usbMic.verdict == AutoLevel::Good && usbMic.boost == 30 && usbMic.quiet < gate - 5 && usbMic.sung > -40,
                  "a quiet USB mic is boosted until the room nears the gate, the voice well above it");
            check(autoLevel(frames(-93 + 12), frames(-65 + 12), 12, gate).boost == 30,
                  "measured through a boost already set, the answer is the same");
            auto bumpy = frames(-93);
            std::fill(bumpy.begin(), bumpy.begin() + 40, -75.0f);
            check(autoLevel(bumpy, frames(-65), 0, gate).boost == 12,
                  "the room's louder moments, not its average, keep clear of the gate");
            check(autoLevel(frames(-60), frames(-14), 0, gate).boost == 0, "a loud mic gets no boost");
            const auto noisy = autoLevel(frames(-52), frames(-44), 0, gate);
            check(noisy.verdict == AutoLevel::Noisy, "singing barely above the room is a noisy room");
            const auto faint = autoLevel(frames(-115), frames(-90), 0, gate);
            check(faint.verdict == AutoLevel::Quiet && faint.boost == 36, "too quiet even at full boost");
            const auto silent = autoLevel(frames(-80), frames(-79), 9, gate);
            check(silent.verdict == AutoLevel::NoVoice && silent.boost == 9, "no singing heard keeps the boost");
        }
        fs::remove_all(dir);
        std::cout << checks << " vocal checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAILED: " << e.what() << " (after " << checks << " checks)\n";
        return 1;
    }
}
