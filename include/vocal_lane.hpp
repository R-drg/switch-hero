#pragma once
// The vocal lane, drawn in the game's own look: the notes as tubes of light
// scrolling right to left toward a now-line, placed by pitch in the lane's
// current range, the singer's pitch as an arrow with a short trail, the
// phrase meter, the rating each phrase earns, and the lyrics underneath.
// Everything a song needs is worked out in setup(); drawing allocates nothing.
#include "look.hpp"
#include "vocals.hpp"
#include <array>

namespace fret {
// The singer's recent pitch, for the trail behind the arrow.
struct PitchTrail {
    static constexpr size_t capacity = 160; // over a second and a half of frames
    std::array<std::pair<double, float>, capacity> points{};
    size_t count = 0, next = 0;
    void add(double time, float pitch) {
        points[next] = {time, pitch};
        next = (next + 1) % capacity;
        count = std::min(capacity, count + 1);
    }
    void clear() { count = next = 0; }
};
struct VocalSinger {
    const VocalSession *session = nullptr;
    int part = LeadVocals;
    SDL_Color color{168, 255, 62, 255}; // the arrow and trail
    const PitchTrail *trail = nullptr;
};
class VocalLane {
  public:
    // The parts shown: the lead alone, or all three harmonies.
    void setup(const Song &song, bool harmonies);
    // The lane fills (x, y, w, h); the lyrics take `lyrics` more below it.
    void draw(float x, float y, float w, float h, float lyrics, double time, double ui, const VocalSinger *singers,
              size_t count) const;
    static SDL_Color partColor(int part);
    // Seconds of chart shown ahead of the now-line.
    static constexpr double ahead = 3.4;

  private:
    struct Line {
        double start = 0, end = 0;
        std::string text;
        std::vector<size_t> ends;   // where each syllable ends in `text`
        std::vector<double> starts; // when each syllable is sung
    };
    const Song *song = nullptr;
    bool harmonies = false;
    std::vector<int> shown;
    std::vector<PitchWindow> windows;
    std::array<std::vector<Line>, VocalParts> lines;
    bool drawLyrics(float x, float y, float w, float h, double time, int part, bool small, bool faded) const;
};
} // namespace fret
