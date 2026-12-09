#include "timeline.hpp"
#include <algorithm>

namespace fret {
int Timeline::sectionAt(double time) const {
    const auto it = std::upper_bound(sections.begin(), sections.end(), time,
                                     [](double t, const Section &s) { return t < s.time; });
    return int(it - sections.begin()) - 1;
}
// A rest from `from` to `to`, kept when it is long enough. The Big Rock
// Ending is its own stretch, so a rest that runs into it is cut at its edges.
static void addBreak(Timeline &t, double from, double to) {
    const Span &e = t.bre;
    if (e.end > e.start && from < e.end && to > e.start) {
        addBreak(t, from, e.start);
        addBreak(t, e.end, to);
    } else if (to - from >= breakSeconds)
        t.breaks.push_back({from, to});
}
Timeline buildTimeline(const Song &song, const Track &track, double length) {
    Timeline out;
    if (track.bre.end > track.bre.start)
        out.bre = {song.seconds(track.bre.start), song.seconds(track.bre.end)};
    std::vector<bool> phraseUsed(track.phrases.size()), soloUsed(track.solos.size());
    double busy = 0; // when the part last had something to play
    for (const auto &n : track.notes) {
        if (n.phrase >= 0 && size_t(n.phrase) < phraseUsed.size())
            phraseUsed[size_t(n.phrase)] = true;
        if (n.solo >= 0 && size_t(n.solo) < soloUsed.size())
            soloUsed[size_t(n.solo)] = true;
        addBreak(out, busy, n.time);
        double end = n.time;
        for (size_t l = 0; l < n.end.size(); ++l)
            if (n.mask & (1 << l))
                end = std::max(end, n.end[l]);
        busy = std::max(busy, end);
    }
    out.length = std::max(length, busy);
    addBreak(out, busy, out.length);
    for (size_t i = 0; i < track.phrases.size(); ++i)
        if (phraseUsed[i])
            out.overdrive.push_back(
                {song.seconds(track.phrases[i].start), song.seconds(track.phrases[i].end)});
    for (size_t i = 0; i < track.solos.size(); ++i)
        if (soloUsed[i])
            out.solos.push_back({song.seconds(track.solos[i].start), song.seconds(track.solos[i].end)});
    out.sections = song.sections;
    return out;
}
} // namespace fret
