#include "vocals.hpp"
#include <algorithm>
#include <cmath>
#include <map>

namespace fret {
namespace {
// Phrase markers, merged where they overlap: Rock Band charts mark many
// phrases twice (105 and 106, from the days of vocal battles).
std::vector<Phrase> merged(std::vector<Phrase> v) {
    std::sort(v.begin(), v.end(), [](const Phrase &a, const Phrase &b) { return a.start < b.start; });
    std::vector<Phrase> out;
    for (const auto &p : v) {
        if (p.end <= p.start)
            continue;
        if (!out.empty() && p.start < out.back().end)
            out.back().end = std::max(out.back().end, p.end);
        else
            out.push_back(p);
    }
    return out;
}
// The range containing `tick`, or -1.
int rangeOf(const std::vector<Phrase> &ranges, Tick tick) {
    auto it = std::upper_bound(ranges.begin(), ranges.end(), tick, [](Tick t, const Phrase &p) { return t < p.start; });
    if (it == ranges.begin())
        return -1;
    --it;
    return tick < it->end ? int(it - ranges.begin()) : -1;
}
// The scoring phrases: the markers, plus phrases made up for notes the
// markers leave out (a chart without any, or a stray note), grouped at
// pauses of two beats.
std::vector<Phrase> scoringRanges(const VocalPart &part, const std::vector<Phrase> &markers, int resolution) {
    std::vector<Phrase> out = markers;
    // A note that comes in just ahead of a marked phrase and runs into it
    // belongs to it: harmonies score on HARM1's markers and often start a
    // little before them.
    for (const auto &n : part.notes) {
        if (rangeOf(out, n.tick) >= 0)
            continue;
        auto next = std::upper_bound(out.begin(), out.end(), n.tick, [](Tick t, const Phrase &p) { return t < p.start; });
        if (next != out.end() && next->start < n.endTick)
            next->start = next == out.begin() ? n.tick : std::max(n.tick, (next - 1)->end);
    }
    const std::vector<Phrase> marked = out;
    Phrase open{-1, -1};
    for (const auto &n : part.notes) {
        if (rangeOf(marked, n.tick) >= 0)
            continue;
        if (open.start >= 0 && n.tick - open.end <= 2 * resolution) {
            open.end = std::max(open.end, n.endTick);
            continue;
        }
        if (open.start >= 0)
            out.push_back(open);
        open = {n.tick, std::max(n.endTick, n.tick + 1)};
    }
    if (open.start >= 0)
        out.push_back(open);
    // A made-up phrase can run into a marked one; it stops where that starts.
    std::sort(out.begin(), out.end(), [](const Phrase &a, const Phrase &b) { return a.start < b.start; });
    for (size_t i = 0; i + 1 < out.size(); ++i)
        out[i].end = std::min(out[i].end, out[i + 1].start);
    return out;
}
void buildLines(Song &s, VocalPart &part, const VocalPart &source) {
    // Lines are the source's phrase markers, split at its lyric shifts.
    std::vector<Phrase> ranges;
    std::vector<Tick> shifts = source.lyricShifts;
    std::sort(shifts.begin(), shifts.end());
    for (const auto &m : merged(source.markers)) {
        Tick from = m.start;
        for (Tick t : shifts)
            if (t > from && t < m.end)
                ranges.push_back({from, t}), from = t;
        ranges.push_back({from, m.end});
    }
    part.lines.clear();
    int current = -1;
    Tick adhocEnd = -1;
    for (const auto &n : part.notes) {
        if (n.slide || n.hidden || n.lyric.empty())
            continue;
        const int r = rangeOf(ranges, n.tick);
        const bool same = r >= 0 ? r == current : current == -2 && n.tick < adhocEnd;
        if (!same) {
            if (!part.lines.empty())
                part.lines.back().syllables.back().joinNext = false;
            LyricPhrase line;
            if (r >= 0) {
                line.start = ranges[size_t(r)].start, line.end = ranges[size_t(r)].end;
            } else {
                // Outside every marked line: the note's scoring phrase is the line.
                const auto &p = part.phrases[size_t(std::max(0, n.phrase))];
                line.start = std::min(n.tick, p.start), line.end = std::max(n.endTick, p.end);
                adhocEnd = line.end;
            }
            current = r >= 0 ? r : -2;
            part.lines.push_back(std::move(line));
        }
        part.lines.back().syllables.push_back({n.tick, n.time, n.lyric, n.joinNext});
    }
    if (!part.lines.empty())
        part.lines.back().syllables.back().joinNext = false;
    for (auto &line : part.lines)
        line.startTime = s.seconds(line.start), line.endTime = s.seconds(line.end);
}
} // namespace

void readVocalPart(VocalPart &part, const std::vector<MidiNote> &notes,
                   const std::vector<std::pair<Tick, std::string>> &texts) {
    part = VocalPart{};
    // The lyric of a note is the text event on its first tick; "[...]" are
    // stage directions, not words.
    std::map<Tick, std::string> lyrics;
    for (const auto &[tick, text] : texts)
        if (!text.empty() && text.front() != '[')
            lyrics.emplace(tick, text);
    std::vector<MidiNote> sorted = notes;
    std::stable_sort(sorted.begin(), sorted.end(), [](const MidiNote &a, const MidiNote &b) { return a.start < b.start; });
    for (const auto &m : sorted) {
        const Phrase range{m.start, m.end};
        if (m.pitch >= 36 && m.pitch <= 84) {
            VocalNote n;
            n.tick = m.start, n.endTick = std::max(m.end, m.start);
            n.pitch = float(m.pitch);
            const auto it = lyrics.find(m.start);
            const std::string raw = it == lyrics.end() ? std::string() : trim(it->second);
            n.talkie = raw.find('#') != std::string::npos || raw.find('^') != std::string::npos;
            n.lenient = raw.find('^') != std::string::npos;
            n.hidden = raw.find('$') != std::string::npos;
            std::string bare;
            for (char c : raw)
                if (c != '#' && c != '^' && c != '$')
                    bare += c;
            n.slide = trim(bare) == "+";
            n.lyric = cleanSyllable(raw, n.joinNext);
            // Two notes never sing at once in one part: a note running into the
            // next one is cut where that one starts, and a second note on the
            // same tick is dropped.
            if (!part.notes.empty() && part.notes.back().tick == n.tick)
                continue;
            if (!part.notes.empty() && part.notes.back().endTick > n.tick)
                part.notes.back().endTick = n.tick;
            part.notes.push_back(std::move(n));
        } else if (m.pitch == 105 || m.pitch == 106)
            part.markers.push_back(range);
        else if (m.pitch == 116)
            part.overdrive.push_back(range);
        else if (m.pitch == 96 || m.pitch == 97)
            part.percussion.push_back({m.start, 0, m.pitch == 96, -1});
        else if (m.pitch == 0)
            part.rangeShifts.push_back({m.start, std::max(m.end, m.start), 0, 0});
        else if (m.pitch == 1)
            part.lyricShifts.push_back(m.start);
    }
    part.markers = merged(part.markers);
    std::sort(part.percussion.begin(), part.percussion.end(),
              [](const Percussion &a, const Percussion &b) { return a.tick < b.tick; });
    std::sort(part.rangeShifts.begin(), part.rangeShifts.end(),
              [](const RangeShift &a, const RangeShift &b) { return a.tick < b.tick; });
}

void finishVocals(Song &s) {
    auto &harm1 = s.vocals[Harmony1], &harm2 = s.vocals[Harmony2];
    for (int k = 0; k < VocalParts; ++k) {
        auto &part = s.vocals[size_t(k)];
        if (part.empty()) {
            part = VocalPart{};
            continue;
        }
        const bool harmony = k != LeadVocals;
        // Harmonies score on HARM1's phrases, so all three parts are rated at
        // the same moments; overdrive is marked on HARM1 too.
        const auto &markers = harmony && !harm1.markers.empty() ? harm1.markers : part.markers;
        std::vector<Phrase> overdrive = part.overdrive;
        if (harmony)
            overdrive.insert(overdrive.end(), harm1.overdrive.begin(), harm1.overdrive.end());
        for (auto &n : part.notes) {
            n.time = s.seconds(n.tick), n.end = s.seconds(n.endTick);
            s.duration = std::max(s.duration, n.end);
        }
        part.phrases.clear();
        for (const auto &r : scoringRanges(part, markers, s.resolution)) {
            VocalPhrase p;
            p.start = r.start, p.end = r.end, p.time = s.seconds(r.start), p.endTime = s.seconds(r.end);
            for (const auto &o : overdrive)
                p.overdrive = p.overdrive || (o.start < r.end && o.end > r.start);
            part.phrases.push_back(p);
        }
        std::vector<Phrase> ranges;
        for (const auto &p : part.phrases)
            ranges.push_back({p.start, p.end});
        for (auto &n : part.notes)
            n.phrase = rangeOf(ranges, n.tick);
        for (auto &p : part.percussion)
            p.time = s.seconds(p.tick), p.phrase = rangeOf(ranges, p.tick);
        for (auto &r : part.rangeShifts)
            r.time = s.seconds(r.tick), r.end = s.seconds(r.endTick);
        // Slides glide in from the note before: across the gap when there is
        // one, otherwise over the first tenth of a second of the note.
        for (size_t i = 0; i < part.notes.size(); ++i) {
            auto &n = part.notes[i];
            n.glideStart = n.glideEnd = n.time, n.glideFrom = n.pitch;
            if (!n.slide || i == 0 || n.talkie)
                continue;
            const auto &before = part.notes[i - 1];
            if (before.talkie || n.time - before.end > 1)
                continue;
            n.glideFrom = before.pitch;
            if (n.time - before.end > .02)
                n.glideStart = before.end, n.glideEnd = n.time;
            else
                n.glideEnd = n.time + std::min(.1, .3 * (n.end - n.time));
        }
    }
    for (int k = 0; k < VocalParts; ++k) {
        auto &part = s.vocals[size_t(k)];
        if (part.empty())
            continue;
        // HARM2 and HARM3 share HARM2's lines when it marks phrases of its own.
        const VocalPart &source = k == LeadVocals ? part
                                : k == Harmony1   ? part
                                : !harm2.markers.empty() ? harm2
                                : !harm1.markers.empty() ? harm1
                                                         : part;
        buildLines(s, part, source);
    }
}

const char *vocalPartName(int part) {
    static const char *const names[VocalParts] = {"Vocals", "Harmony 1", "Harmony 2", "Harmony 3"};
    return names[std::clamp(part, 0, VocalParts - 1)];
}
bool hasVocals(const Song &song) { return !song.vocals[LeadVocals].empty(); }
bool hasHarmonies(const Song &song) {
    return !song.vocals[Harmony1].empty() || !song.vocals[Harmony2].empty() || !song.vocals[Harmony3].empty();
}

float pitchDistance(float sung, float target) {
    float d = std::fmod(sung - target, 12.0f);
    if (d < 0)
        d += 12;
    return std::min(d, 12 - d);
}
float nearestOctave(float sung, float target) { return sung + 12 * std::round((target - sung) / 12); }
float targetPitch(const VocalNote &n, double time) {
    if (!n.slide || time >= n.glideEnd || n.glideEnd <= n.glideStart)
        return n.pitch;
    if (time <= n.glideStart)
        return n.glideFrom;
    const float u = float((time - n.glideStart) / (n.glideEnd - n.glideStart));
    return n.glideFrom + (n.pitch - n.glideFrom) * u;
}

std::vector<PitchWindow> pitchWindows(const std::vector<const VocalPart *> &parts, const VocalPart &shifts) {
    struct Point {
        double time;
        float pitch;
    };
    std::vector<Point> points;
    for (const auto *p : parts)
        if (p)
            for (const auto &n : p->notes)
                points.push_back({n.time, n.pitch});
    std::sort(points.begin(), points.end(), [](const Point &a, const Point &b) { return a.time < b.time; });
    auto span = [&](double from, double to, PitchWindow &w) {
        float low = 1e9f, high = -1e9f;
        for (const auto &pt : points)
            if (pt.time >= from && pt.time < to)
                low = std::min(low, pt.pitch), high = std::max(high, pt.pitch);
        if (low > high)
            return false;
        // A little room above and below, and at least an octave and a half
        // shown, so a phrase of three notes is not stretched across the lane.
        low -= 2.5f, high += 2.5f;
        if (const float grow = 15 - (high - low); grow > 0)
            low -= grow / 2, high += grow / 2;
        w.low = low, w.high = high;
        return true;
    };
    std::vector<PitchWindow> out;
    PitchWindow whole;
    if (!span(-1e18, 1e18, whole))
        return {whole};
    out.push_back(whole);
    if (!shifts.rangeShifts.empty()) {
        // Charted range shifts: each fits the notes up to the next one, and
        // slides in over the length of its marker.
        const auto &rs = shifts.rangeShifts;
        out.clear();
        PitchWindow before;
        out.push_back(span(-1e18, rs.front().time, before) ? before : whole);
        for (size_t k = 0; k < rs.size(); ++k) {
            PitchWindow w;
            if (!span(rs[k].time, k + 1 < rs.size() ? rs[k + 1].time : 1e18, w))
                continue;
            w.time = rs[k].time, w.shift = std::max(.25, rs[k].end - rs[k].time);
            out.push_back(w);
        }
        return out;
    }
    if (whole.high - whole.low <= 20)
        return out;
    // A wide song re-fits phrase by phrase to what the next eight seconds hold,
    // sliding over half a second before each phrase starts.
    const VocalPart *lead = nullptr;
    for (const auto *p : parts)
        if (p && !p->phrases.empty()) {
            lead = p;
            break;
        }
    if (!lead)
        return out;
    out.clear();
    double previousEnd = -1e9;
    for (const auto &ph : lead->phrases) {
        PitchWindow w;
        if (!span(ph.time, std::max(ph.endTime, ph.time + 8), w)) {
            previousEnd = ph.endTime;
            continue;
        }
        w.shift = .5;
        w.time = std::max(previousEnd, ph.time - w.shift);
        w.shift = std::max(.05, ph.time - w.time);
        if (out.empty())
            w.time = -1e9, w.shift = 0;
        else if (std::abs(w.low - out.back().low) < .01f && std::abs(w.high - out.back().high) < .01f) {
            previousEnd = ph.endTime;
            continue;
        }
        out.push_back(w);
        previousEnd = ph.endTime;
    }
    if (out.empty())
        out.push_back(whole);
    return out;
}
void laneRange(const std::vector<PitchWindow> &windows, double time, float &low, float &high) {
    if (windows.empty()) {
        low = 48, high = 72;
        return;
    }
    auto it = std::upper_bound(windows.begin(), windows.end(), time,
                               [](double t, const PitchWindow &w) { return t < w.time; });
    if (it == windows.begin()) {
        low = windows.front().low, high = windows.front().high;
        return;
    }
    const auto &w = *(it - 1);
    low = w.low, high = w.high;
    if (it - 1 == windows.begin() || w.shift <= 0 || time >= w.time + w.shift)
        return;
    const auto &before = *(it - 2);
    // Eased, so the lane settles into its new range rather than stopping dead.
    float u = float((time - w.time) / w.shift);
    u = u * u * (3 - 2 * u);
    low = before.low + (w.low - before.low) * u, high = before.high + (w.high - before.high) * u;
}

// ---------------------------------------------------------------- scoring
const char *ratingName(VocalRating rating) {
    static const char *const names[VocalRatings] = {"AWFUL", "MESSY", "OK", "GOOD", "STRONG", "AWESOME"};
    return names[std::clamp(int(rating), 0, VocalRatings - 1)];
}
VocalTuning VocalTuning::of(int difficulty) {
    // Semitones away from the target (octave set aside) that still count in
    // full, and where a frame stops counting at all; then the share of each
    // phrase's notes that fills its meter. A tritone, the furthest a pitch
    // can be from another, never counts.
    static constexpr VocalTuning table[4] = {
        {3.0f, 4.5f, .50f}, // Easy
        {2.0f, 3.5f, .60f}, // Medium
        {1.3f, 2.5f, .70f}, // Hard
        {.8f, 1.6f, .80f},  // Expert
    };
    return table[std::clamp(difficulty, 0, 3)];
}
VocalSession::VocalSession(const Song &s, const VocalPart &p, int d)
    : song(&s), part(&p), difficulty(d), tuning(VocalTuning::of(d)), phrases(p.phrases.size()),
      noteCredit(p.notes.size(), 0), noteFrom(p.notes.size()), noteTo(p.notes.size()),
      percussionDone(p.percussion.size(), 0) {
    for (size_t k = 0; k < phrases.size(); ++k)
        phrases[k].until = p.phrases[k].endTime;
    const auto &notes = p.notes;
    auto startOf = [&](size_t i) { return notes[i].slide ? std::min(notes[i].time, notes[i].glideStart) : notes[i].time; };
    for (size_t i = 0; i < notes.size(); ++i) {
        // A note also takes the frames just before and after it, up to halfway
        // to its neighbours: a singer a hair early or late still scores.
        const double start = startOf(i), end = notes[i].end;
        const double before = i ? std::max(0.0, start - notes[i - 1].end) / 2 : reach;
        const double after = i + 1 < notes.size() ? std::max(0.0, startOf(i + 1) - end) / 2 : reach;
        noteFrom[i] = start - std::min(reach, before), noteTo[i] = end + std::min(reach, after);
        if (notes[i].phrase < 0)
            continue;
        auto &ph = phrases[size_t(notes[i].phrase)];
        ph.until = std::max(ph.until, end); // a note running past its phrase is sung to its end
        ph.needed += (end - start) * tuning.share;
        ph.size += notes[i].slide ? 0 : 1;
        if (!notes[i].talkie)
            ph.pitched += end - start;
    }
    for (const auto &pc : p.percussion)
        if (pc.scored) {
            ++percussionTotal;
            if (pc.phrase >= 0) {
                auto &ph = phrases[size_t(pc.phrase)];
                ph.needed += percussionCredit * tuning.share, ++ph.size;
            }
        }
}
void VocalSession::startAt(double time) {
    for (size_t k = 0; k < phrases.size(); ++k)
        if (part->phrases[k].time < time && phrases[k].rating == -1)
            phrases[k].rating = -2;
    for (size_t i = 0; i < part->percussion.size(); ++i)
        if (part->percussion[i].scored && part->percussion[i].time < time)
            percussionDone[i] = 1, --percussionTotal;
    lastTime = std::max(lastTime, time);
}
void VocalSession::sing(const SungFrame &f) {
    // Frames come in order, so once one lands past a phrase (and past the
    // frames its last note takes) nothing more can change it: it is rated
    // now, before this frame can deploy overdrive over it.
    while (nextPhrase < phrases.size() && f.time > phrases[nextPhrase].until + reach) {
        if (phrases[nextPhrase].rating == -1)
            rate(nextPhrase, f.time);
        ++nextPhrase;
    }
    if (f.pitch >= 0)
        lastPitch = f.pitch, lastPitchAt = f.time;
    lastLevel = f.level;
    const auto &notes = part->notes;
    // Frames arrive in order; one from before the cursor (a hiccup in the
    // clock) looks the note up again.
    if (cursor > 0 && cursor <= notes.size() && f.time < noteTo[cursor - 1])
        cursor = size_t(std::upper_bound(noteTo.begin(), noteTo.end(), f.time) - noteTo.begin());
    while (cursor < notes.size() && noteTo[cursor] <= f.time)
        ++cursor;
    if (cursor < notes.size() && noteFrom[cursor] <= f.time && notes[cursor].phrase >= 0 &&
        phrases[size_t(notes[cursor].phrase)].rating == -1) {
        const auto &n = notes[cursor];
        auto &ph = phrases[size_t(n.phrase)];
        {
            double earned = 0;
            if (n.talkie)
                // Spoken words are scored on the voice being there, not on pitch.
                earned = f.level >= gate ? f.length * (n.lenient ? 2 : 1) : 0;
            else if (f.pitch >= 0 && f.level >= gate) {
                const float d = pitchDistance(f.pitch, targetPitch(n, f.time));
                const float w = d <= tuning.full ? 1 : d >= tuning.zero ? 0 : (tuning.zero - d) / (tuning.zero - tuning.full);
                earned = f.length * w;
            }
            const double length = n.end - (n.slide ? std::min(n.time, n.glideStart) : n.time);
            const double add = std::clamp(earned, 0.0, std::max(0.0, length - noteCredit[cursor]));
            noteCredit[cursor] += float(add);
            ph.credit += add;
            if (!n.talkie)
                ph.onPitch += add;
        }
    }
    if (!f.onset)
        return;
    // A tap on the mic: the nearest charted percussion note still open.
    const auto &perc = part->percussion;
    auto it = std::lower_bound(perc.begin(), perc.end(), f.time - percussionWindow,
                               [](const Percussion &p, double t) { return p.time < t; });
    size_t best = perc.size();
    for (; it != perc.end() && it->time <= f.time + percussionWindow; ++it) {
        const size_t i = size_t(it - perc.begin());
        if (!it->scored || percussionDone[i])
            continue;
        if (best == perc.size() || std::abs(it->time - f.time) < std::abs(perc[best].time - f.time))
            best = i;
    }
    if (best < perc.size()) {
        percussionDone[best] = 1, ++percussionHit;
        if (perc[best].phrase >= 0 && phrases[size_t(perc[best].phrase)].rating == -1)
            phrases[size_t(perc[best].phrase)].credit += percussionCredit;
        return;
    }
    // A loud sound between phrases deploys overdrive, as clapping into the mic
    // does in the originals.
    if (clapAtMic(f.onsetLevel, f.onsetRise) && canDeploy(f.time)) {
        activate();
        deployedAt = f.time;
    }
}
bool VocalSession::canDeploy(double time) const {
    if (powerActive || power < .5 || !betweenPhrases(time, deployGrace))
        return false;
    // Never a clap a percussion section is asking for.
    const auto &perc = part->percussion;
    auto it = std::lower_bound(perc.begin(), perc.end(), time - percussionWindow,
                               [](const Percussion &p, double t) { return p.time < t; });
    for (; it != perc.end() && it->time <= time + percussionAhead; ++it)
        if (it->scored)
            return false;
    return true;
}
void VocalSession::activate() {
    if (!powerActive && power >= .5)
        powerActive = true;
}
// Without frames (a microphone that stopped), phrases are still rated, a
// little after they end on the song clock.
void VocalSession::update(double time) {
    if (time < lastTime)
        time = lastTime;
    if (powerActive && lastTime > -1e8) {
        // Overdrive lasts 32 beats from full, as a guitar's star power does.
        power = std::max(0.0, power - std::max(0.0, song->tickAt(time) - song->tickAt(lastTime)) / (song->resolution * 32.0));
        if (power <= 0)
            powerActive = false;
    }
    while (nextPhrase < phrases.size() && time > phrases[nextPhrase].until + rateDelay) {
        if (phrases[nextPhrase].rating == -1)
            rate(nextPhrase, time);
        ++nextPhrase;
    }
    lastTime = time;
}
void VocalSession::rate(size_t k, double time) {
    auto &ph = phrases[k];
    if (ph.needed <= 0)
        return; // nothing for this part to sing here (a harmony resting)
    const double f = fill(k);
    int r = 0;
    for (int i = VocalRatings - 1; i > 0; --i)
        if (f >= ratingFill[i] - 1e-9) {
            r = i;
            break;
        }
    score += pointsPerSyllable * std::max(1, ph.size) * ratingWeight[r] * multiplier();
    if (r >= int(VocalRating::Good))
        bestStreak = std::max(bestStreak, ++streak);
    else
        streak = 0;
    const double step = ratingMeter[r] * (ratingMeter[r] > 0 && powerActive ? 2 : 1);
    meter = std::clamp(meter + step, 0.0, 1.0);
    if (meter < 1e-9) // steps of a tenth do not sum to exactly zero
        meter = 0;
    if (meter <= 0 && !noFail)
        failed = true;
    if (part->phrases[k].overdrive && r >= int(VocalRating::Good))
        power = std::min(1.0, power + .25);
    ++ratings[size_t(r)];
    onPitch += ph.onPitch, pitched += ph.pitched;
    ph.rating = r, ph.ratedAt = time, lastRated = int(k);
}
int VocalSession::phraseAt(double time) const {
    const auto &ps = part->phrases;
    auto it = std::lower_bound(ps.begin(), ps.end(), time, [](const VocalPhrase &p, double t) { return p.endTime < t; });
    return it == ps.end() ? -1 : int(it - ps.begin());
}
bool VocalSession::betweenPhrases(double time, double after) const {
    for (size_t k = 0; k < phrases.size(); ++k) {
        const auto &p = part->phrases[k];
        if (phrases[k].needed > 0 && time >= p.time - .1 && time <= phrases[k].until + after)
            return false;
    }
    return true;
}
double VocalSession::fill(size_t k) const {
    const auto &ph = phrases[k];
    return ph.needed > 0 ? ph.credit / ph.needed : 0;
}
double VocalSession::accuracy() const {
    double got = 0, all = 0;
    for (size_t k = 0; k < phrases.size(); ++k)
        if (phrases[k].rating >= 0) {
            all += phrases[k].needed;
            got += std::min(1.0, fill(k)) * phrases[k].needed;
        }
    return all > 0 ? got / all : 0;
}
int VocalSession::rated() const {
    int n = 0;
    for (int r : ratings)
        n += r;
    return n;
}
} // namespace fret
