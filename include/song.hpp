#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace fret {
using Tick = int64_t;
namespace fs = std::filesystem;
enum class Kind { Strum, Hopo, Tap };
struct Tempo {
    Tick tick;
    double bpm;
    double seconds = 0;
};
struct Note {
    Tick tick = 0;
    uint8_t mask = 0; // bits 0..4: frets; bit 5: open
    std::array<Tick, 6> endTick{};
    double time = 0;
    std::array<double, 6> end{};
    Kind kind = Kind::Strum;
    int phrase = -1;
    int solo = -1; // index into Track::solos
};
struct Phrase {
    Tick start, end;
};
struct Track {
    std::string instrument;
    int difficulty = 3;
    std::vector<Note> notes;
    std::vector<Phrase> phrases;
    std::vector<Phrase> solos; // guitar solo ranges, scored with a bonus
};
// A named stretch of the song ("Verse 1", "Guitar Solo"), from the chart's
// section markers. Practice mode loops them; the results break down by them.
struct Section {
    Tick tick = 0;
    double time = 0;
    std::string name;
};
// Sung words, a phrase (one line on screen) at a time, from a .chart's
// "lyric" events or a MIDI's PART VOCALS track.
struct Syllable {
    Tick tick = 0;
    double time = 0;
    std::string text;      // cleaned of pitch and style markers
    bool joinNext = false; // the word goes on in the next syllable: no space between
};
struct LyricPhrase {
    Tick start = 0, end = 0;
    double startTime = 0, endTime = 0;
    std::vector<Syllable> syllables;
    // The phrase as one line, and how many bytes of it are sung by `time`.
    std::string line() const;
    size_t sungBytes(double time) const;
};
// A raw lyric event as charted ("Hel-", "lo#", "+"): the text to show, or
// empty for one that shows nothing (a pitch slide). Sets joinNext.
std::string cleanSyllable(const std::string &raw, bool &joinNext);
// Sung parts, from a MIDI's PART VOCALS (the lead) and HARM1-3 (harmonies).
// See vocals.hpp for how they are read and scored.
struct VocalNote {
    Tick tick = 0, endTick = 0;
    double time = 0, end = 0;
    float pitch = 60;     // MIDI note number: 60 is middle C
    bool talkie = false;  // "#": spoken, scored by voice rather than pitch
    bool lenient = false; // "^": a talkie scored more loosely still
    bool slide = false;   // "+": the syllable before it, gliding to this pitch
    bool hidden = false;  // "$": sung but left out of the lyrics
    std::string lyric;    // as shown; empty for a slide
    bool joinNext = false;
    int phrase = -1;      // index into VocalPart::phrases
    // A slide glides from the pitch before it over [glideStart, glideEnd]:
    // across the gap when there is one, else over the start of the note.
    double glideStart = 0, glideEnd = 0;
    float glideFrom = 60;
};
// A scoring phrase: the meter fills over it and it is rated when it ends.
struct VocalPhrase {
    Tick start = 0, end = 0;
    double time = 0, endTime = 0;
    bool overdrive = false; // rated well, it earns overdrive
};
// Charted taps on the microphone (notes 96 and 97).
struct Percussion {
    Tick tick = 0;
    double time = 0;
    bool scored = true; // 97 is heard in the song but neither shown nor scored
    int phrase = -1;
};
// Note 0: from here the vocal lane re-fits its pitch range to the notes
// ahead, sliding over the marker's length.
struct RangeShift {
    Tick tick = 0, endTick = 0;
    double time = 0, end = 0;
};
struct VocalPart {
    std::vector<VocalNote> notes; // in order, never overlapping
    std::vector<VocalPhrase> phrases;
    std::vector<LyricPhrase> lines; // the words, one line on screen at a time
    std::vector<Percussion> percussion;
    std::vector<RangeShift> rangeShifts;
    // As charted, in ticks: phrase markers (105/106), overdrive (116) and
    // lyric shifts (1, where a long phrase's words go on to a new line).
    std::vector<Phrase> markers, overdrive;
    std::vector<Tick> lyricShifts;
    bool empty() const { return notes.empty(); }
};
// Indexes into Song::vocals.
enum VocalPartIndex { LeadVocals = 0, Harmony1 = 1, Harmony2 = 2, Harmony3 = 3, VocalParts = 4 };
struct Song {
    fs::path folder, chart;
    std::string name, artist;
    int resolution = 192;
    bool midi = false;
    double offset = 0; // Positive: notes later than audio.
    double duration = 0;
    std::map<std::string, std::string> metadata;
    std::vector<Tempo> tempos;
    std::vector<Track> tracks;
    std::vector<Section> sections; // sorted by time; empty when the chart names none
    std::vector<LyricPhrase> lyrics; // in order; empty when the chart has none
    // PART VOCALS, then HARM1 to HARM3; a part the chart lacks is empty.
    std::array<VocalPart, VocalParts> vocals;
    std::vector<fs::path> audio;
    // The background video, when the folder ships a video.webm, and how far
    // into it the song's audio starts: song.ini's video_start_time, in
    // seconds. Positive skips into the video; negative holds it back.
    fs::path video;
    double videoStart = 0;
    std::vector<std::string> warnings;
    double seconds(Tick tick) const;
    double tickAt(double seconds) const;
};
std::string lower(std::string s);
std::string trim(std::string s);
// A chart's section label as a player reads it: "section verse_1a" and Rock
// Band's "prc_verse_1a" both become "Verse 1a".
std::string prettySection(std::string raw);
// The stretches practice mode offers: the chart's sections, or when it names
// none, chunks of eight measures ("Part 1", "Part 2", ...) so every song has some.
std::vector<Section> practiceSections(const Song &song);
Song loadSong(const fs::path &folder);
// Title and artist only, without parsing the chart: song libraries can hold
// hundreds of songs and the list needs nothing else to draw.
struct SongBrief {
    std::string name, artist, error;
};
// The regular files directly inside a folder, from one directory listing.
// Listing a folder on the console's SD card costs milliseconds, and a song
// used to be listed over a hundred times while its stems were looked for, so
// a folder is listed once and every lookup after that is in memory.
struct FolderFiles {
    fs::path folder;
    std::vector<std::string> names, lowered;
    // Set by findSongs for what looks like a song folder but reads as a file
    // (see archiveBitError); it has no files, and peekSong reports why.
    bool asFile = false;
    static FolderFiles list(const fs::path &folder); // empty if it cannot be read
    // Case-insensitive, as Clone Hero is. Empty when there is no such file.
    fs::path find(const std::string &name) const;
    void add(std::string name);
};
SongBrief peekSong(const FolderFiles &files);
SongBrief peekSong(const fs::path &folder);
// Every song folder under root, with its files, from a single walk. A folder
// that cannot be read is skipped without ending the walk. Entries with
// asFile set are folders the console reports as files.
extern const char *const archiveBitError;
std::vector<FolderFiles> findSongs(const fs::path &root);
std::vector<fs::path> scanSongs(const fs::path &root);
// Deletes one song folder and everything in it. Refuses anything that is not
// strictly inside `root`, the library itself included, so a bad path can never
// take the whole songs folder or anything outside it with it.
void deleteSong(const fs::path &root, const fs::path &folder);
std::string difficultyName(int difficulty);
// How a title or artist sorts: colour tags stripped, lower case, and a leading
// "the " dropped, so "The Band" files under B.
std::string sortKey(const std::string &text);
// The letter a sort key files under for jumping through the list: 'A' to 'Z',
// or '#' for anything starting with a digit or symbol.
char jumpLetter(const std::string &key);
} // namespace fret
