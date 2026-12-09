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

// How the song list is ordered and split under headers. The values are what
// settings.cfg keeps as sort_mode, so the first three mean what they always did.
enum class ListOrder { Title, Artist, Stars, Year, Genre, Source, Length, Difficulty };
constexpr int ListOrders = 8;
// The order ZR steps through them in.
ListOrder nextListOrder(ListOrder order);
// A song's group under an order. The header is English text for tr() with its
// "{}" filled by `arg` ("{}s" and "1990" read "1990s"); groups run in `rank`
// order, then by `key`, which tells them apart. Left/right jump from group to
// group, except by artist, where they jump between first letters (`letter`):
// a big library holds hundreds of artists.
struct ListGroup {
    int rank = 0;
    std::string key, label, arg;
    char letter = 0;
    bool operator==(const ListGroup &o) const { return rank == o.rank && key == o.key; }
};
// `stars` is the song's best stars, or -1 when it was never played; only the
// Stars order uses it.
ListGroup listGroup(const LibraryEntry &e, ListOrder order, int stars = -1);
// Positions in `entries` in list order: by group, then by title, or by year
// or length and then title under those orders. `stars` holds each song's best
// stars for the Stars order, and may be empty for the others.
std::vector<size_t> sortLibrary(const std::vector<LibraryEntry> &entries, ListOrder order,
                                const std::vector<int> &stars = {});
// A row of the song list: a song, or a header over the songs of a group.
struct ListRow {
    size_t entry = 0; // the song, or for a header the first song under it
    bool header = false;
    ListGroup group; // header rows only
};
// The rows the list draws for `shown` (positions in `entries`, in list order):
// each song, with a header before the first of every group.
std::vector<ListRow> listRows(const std::vector<LibraryEntry> &entries, const std::vector<size_t> &shown,
                              ListOrder order, const std::vector<int> &stars = {});
// Where left/right lands from the song on row `at`, as the header row of a
// group: right on the next group, left back on the start of this one or, from
// its first song, of the one before; both go round at the ends. Artists that
// share a first letter count as one group here.
size_t jumpTarget(const std::vector<ListRow> &rows, size_t at, bool right);
} // namespace fret
