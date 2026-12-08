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
    std::vector<fs::path> audio;
    // The background video, when the folder ships a video.webm, and how far
    // into it the song's audio starts: song.ini's video_start_time, in
    // seconds. Positive skips into the video; negative holds it back.
    fs::path video;
    double videoStart = 0;
    // song.ini's tags mark this recording as a cover, not the original
    // ("tags = cover"); the artist is then credited as made famous by.
    bool cover = false;
    std::vector<std::string> warnings;
    double seconds(Tick tick) const;
    double tickAt(double seconds) const;
};
std::string lower(std::string s);
std::string trim(std::string s);
// Whether song.ini's tags, a list split by commas or spaces in any case,
// hold `tag`: "Live, COVER" holds "cover".
bool hasTag(const std::string &tags, const std::string &tag);
// A chart's section label as a player reads it: "section verse_1a" and Rock
// Band's "prc_verse_1a" both become "Verse 1a".
std::string prettySection(std::string raw);
// The stretches practice mode offers: the chart's sections, or when it names
// none, chunks of eight measures ("Part 1", "Part 2", ...) so every song has some.
std::vector<Section> practiceSections(const Song &song);
// The song list's track details, from song.ini (or a .chart's [Song] block),
// colour tags stripped. Anything the song doesn't give is empty.
struct SongDetails {
    std::string album, year, genre, charter;
    std::string length; // "m:ss": song.ini's song_length, else where the chart ends
    // The game or pack the song comes from, named by song.ini's `icon` id
    // ("rb3dlc" is "Rock Band 3 DLC"). Empty for an id the list doesn't know.
    std::string source;
};
SongDetails songDetails(const Song &song);
// The year in a year field: its first four digits in a row, so "1985",
// ", 1985" (how .chart files write it) and "1985-06-01" all give "1985".
// Empty when there is no such run.
std::string releaseYear(const std::string &raw);
// The details as labelled rows, top to bottom, leaving out the empty ones.
// The labels are English, to be translated where they are drawn.
std::vector<std::pair<const char *, std::string>> detailRows(const SongDetails &details);
// The album, year and genre on one line, for where rows don't fit:
// "Album (1985)  /  Genre", leaving out what is missing.
std::string detailLine(const SongDetails &details);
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
