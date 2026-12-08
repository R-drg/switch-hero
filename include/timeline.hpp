#pragma once
// What happens over a song for the part being played, for the progress bar:
// the part's star power phrases, solos, Big Rock Ending and breaks, and the
// chart's named sections. Built once when a song starts, so drawing the bar
// never walks the chart.
#include "song.hpp"
#include <vector>

namespace fret {
struct Span {
    double start = 0, end = 0; // seconds of song time
};
// A break is a stretch at least this long with nothing to play: no note starts
// and no sustain rings. Five seconds is two and a half measures of 4/4 at 120
// BPM; shorter rests are part of the riff rather than a pause worth marking.
constexpr double breakSeconds = 5;
struct Timeline {
    double length = 0; // the bar runs from 0 to here
    std::vector<Span> overdrive, solos, breaks;
    Span bre;                      // the Big Rock Ending; empty (end <= start) when the part has none
    std::vector<Section> sections; // the chart's own, in order; none when it names none
    // The section being played at `time`, as an index into sections, or -1
    // before the first one.
    int sectionAt(double time) const;
};
// `length` is how long the song runs (the audio can outlast the notes); the
// timeline never ends before the part's last note does. Star phrases and solos
// with no notes in this part are left out, as are breaks inside the ending.
Timeline buildTimeline(const Song &song, const Track &track, double length);
} // namespace fret
