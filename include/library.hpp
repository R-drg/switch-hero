#pragma once
// The song list, and a cache of it on the SD card. Walking a big library on
// the console takes seconds (every folder listing and song.ini read is a
// round trip to the SD card), so the game starts from the cached list and
// checks the card again in the background.
#include "song.hpp"
#include <atomic>
#include <cstdint>
#include <functional>

namespace fret {
struct LibraryEntry {
    fs::path folder;
    std::string name, artist, album, genre, error;
    // What the list groups by; see SongBrief.
    std::string icon;
    int year = 0, length = 0, guitarDifficulty = SongBrief::Unrated;
    // The folder's file names when it was read. A song whose files are
    // unchanged reuses what was read rather than opening song.ini again.
    uint64_t signature = 0;
    // Whether the folder ships its own background video (video.webm).
    bool video = false;
};
bool operator==(const LibraryEntry &a, const LibraryEntry &b);

// A fingerprint of a folder's file names, in any order and any case.
uint64_t folderSignature(const FolderFiles &files);

// Every song under root. Folders that match an entry of `known` by path and
// signature are taken from it; the rest are peeked. `progress`, if set, is
// called after each song with (done, total, title). Setting `cancel` stops
// the walk early; the partial list it returns must be thrown away.
using ScanProgress = std::function<void(size_t done, size_t total, const std::string &title)>;
std::vector<LibraryEntry> scanLibrary(const fs::path &root, const std::vector<LibraryEntry> &known,
                                      const ScanProgress &progress = {},
                                      const std::atomic<bool> *cancel = nullptr);

// Empty when the file is missing, from another version, or damaged.
std::vector<LibraryEntry> loadLibraryCache(const fs::path &file);
// Throws when the file cannot be written.
void saveLibraryCache(const fs::path &file, const std::vector<LibraryEntry> &entries);

// Text as the song search compares it: lower case, accents dropped ("Mötley"
// becomes "motley"), colour tags and punctuation removed ("AC/DC" becomes
// "acdc", "Don't" becomes "dont") and runs of spaces made one.
std::string searchFold(const std::string &text);
// The songs a search finds, as positions in `entries`, in order: those whose
// title, artist or album holds every word of `query`, in any order, ignoring
// case, accents and punctuation. A query with no words finds every song.
std::vector<size_t> searchLibrary(const std::vector<LibraryEntry> &entries, const std::string &query);
} // namespace fret
