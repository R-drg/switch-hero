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
    Phrase open{-1, -1};
    for (const auto &n : part.notes) {
        if (rangeOf(markers, n.tick) >= 0)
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
} // namespace fret
