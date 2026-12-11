#pragma once
// Career mode: the band's climb from a garage to a stadium.
//
// Setlists are built from the player's own library, easiest charts first, and
// split into eight venues of four songs plus an encore. Clearing three songs of
// a venue opens its encore; clearing the encore opens the next venue. New stars
// earn the band cash for the shop, which sells looks for the stage. Stars come
// from the same scores.cfg records Quickplay keeps, so a song already beaten in
// Quickplay at the career's difficulty counts.
#include "scores.hpp"
#include "song.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace fret::career {

struct Venue {
    const char *name;  // English; translated for display
    const char *blurb; // one line of story
    int capacity;      // shown on the venue card
};
// Eight venues in career order, then the Inferno (the final boss's lair,
// where only Lived plays), then three venues past the stadium that harder
// careers add, one per step of difficulty: the harbour barge (Medium), the
// glacier festival (Hard) and the orbital arena (Expert), each with a boss.
const std::vector<Venue> &venues();
constexpr int infernoVenue = 8;
constexpr int extraVenues[3] = {9, 10, 11};
// The venue a rival waits at, or -1.
int hostVenue(int rival);

struct Gig { // one song of a setlist
    std::string folder, name, artist;
    int rating = -1; // how hard the chart is to play (chartWeight x 100), -1 when unknown
};
struct Tier {
    int venue = 0;
    std::vector<Gig> songs; // the last one is the encore
    int rival = -1;         // a duel after the encore at the big venues (duel.hpp), or -1
    Gig duel;               // the song of that duel
};

struct Item {
    const char *id, *name; // name in English; translated for display
    enum Kind { Guitar, Jacket, Stage } kind;
    int price;
    unsigned color; // 0xRRGGBB for guitars and jackets
};
const std::vector<Item> &shop();
const Item *findItem(const std::string &id);

struct Career {
    bool active = false;
    // A band career (two to four players): stars come from the band's own
    // record below instead of scores.cfg, and the Inferno waits at the end.
    bool bandMode = false;
    std::map<std::string, int> bandStars; // best band stars per song folder
    std::string band;
    int difficulty = 1; // 0 Easy .. 3 Expert
    std::vector<Tier> tiers;
    int cash = 0;
    std::map<std::string, int> paid; // stars already paid out, per song folder
    std::set<std::string> owned;     // shop item ids
    std::set<int> beaten;            // rivals beaten in a duel
    std::string guitar = "guitar-teal", jacket = "jacket-black";
    bool pyro = false; // fire columns bought and switched on
    bool stale = false; // setlists from before they were ordered by the charts themselves
    int staleFrom = 0;  // the save's version when stale: 1 unordered, 2 before the extra venues

    void load(const fs::path &path);
    void save(const fs::path &path) const;

    // Stars for one gig at the career's difficulty: 0 when never cleared.
    int stars(const Scores &scores, const Gig &gig) const;
    bool cleared(const Scores &scores, const Gig &gig) const;
    bool tierOpen(const Scores &scores, size_t tier) const;
    bool encoreOpen(const Scores &scores, size_t tier) const;
    // The duel opens with the encore cleared; beating it opens the next venue.
    bool duelOpen(const Scores &scores, size_t tier) const;
    static int duelPrize(int rival);
    // Keeps the band's best stars for a gig (band careers only).
    void recordBand(const Gig &gig, int stars);
    int tierStars(const Scores &scores, size_t tier) const;
    int totalStars(const Scores &scores) const;
    // Pays for stars not paid before, at this venue's rate. Returns the cash earned.
    int award(const Gig &gig, size_t tier, int stars);
    static int rate(size_t tier) { return 120 + 90 * int(tier); } // cash per new star
    bool owns(const std::string &id) const;
};

// How hard a chart is to play, from the notes themselves rather than the
// charter's own rating, which no two charters agree on: notes per second over
// the song, its densest four seconds, and how many notes are chords.
double chartWeight(const Track &track);

// song.ini's guitar difficulty (diff_guitar, Rock Band's tiers 0 to 6):
// noGuitar when the song says it has no guitar part, unrated when it does not
// say. unreadRating asks buildSetlists to read it from song.ini.
constexpr int noGuitar = -1, unrated = -2, unreadRating = -3;
// A song the setlists can deal. `rating` is song.ini's diff_guitar when the
// caller already knows it (from a song-list cache, say), or unreadRating.
struct SetlistSong {
    fs::path folder;
    std::string name, artist;
    int rating = unreadRating;
};

// How hard a song's guitar charts are, kept in weights.cache beside the song
// list so setlists can be dealt again without reading the charts. One read
// weighs every difficulty, so any career difficulty can use it.
struct ChartWeights {
    // Still valid while the folder holds the same file names (folderSignature)
    // and the chart file keeps its size and modification time.
    uint64_t signature = 0, size = 0;
    int64_t modified = 0;
    bool readable = true; // false: the chart could not be read (nor played)
    std::array<double, 4> weight{}; // chartWeight of each difficulty's guitar chart, 0 for none
};
bool operator==(const ChartWeights &a, const ChartWeights &b);
inline bool operator!=(const ChartWeights &a, const ChartWeights &b) { return !(a == b); }
using WeightCache = std::map<std::string, ChartWeights>; // by song folder
// Empty when the file is missing, from another version, or damaged.
WeightCache loadWeightCache(const fs::path &file);
// Throws when the file cannot be written.
void saveWeightCache(const fs::path &file, const WeightCache &cache);

// Setlists from the library, as a ladder: each song is weighed on the guitar
// chart it will actually be played on at `difficulty` and the songs are dealt,
// lightest first, into up to eight venues, plus one more venue past the
// stadium for each step of difficulty above Easy (when the library is big
// enough). Songs without a chart at that
// difficulty are left out while there are enough others (they would be played
// on a harder one). Songs whose chart cannot be read fall back to song.ini.
//
// Reading every chart takes long on a big library, so only some are read:
// the songs are ordered by song.ini's rating (unrated ones in the middle,
// those without a guitar part left out unread) and three songs for each place
// of the longest career (165) are weighed, spread evenly from the easiest to
// the hardest, the same ones at every difficulty. The places are then dealt
// from those by their real weights. A small library, or one mostly without
// ratings, has every chart read, as does one where the spread turns up too
// few songs to fill the venues.
//
// `cache`, when given, supplies weights read before (a song still matching
// needs no reading), takes the new ones, and is left holding only `songs`.
// `progress` is called with (charts read, charts to read) as they are read.
using SetlistProgress = std::function<void(size_t read, size_t total)>;
std::vector<Tier> buildSetlists(const std::vector<SetlistSong> &songs, int difficulty, WeightCache *cache = nullptr,
                                const SetlistProgress &progress = {});
// A guitar difficulty from a folder's song.ini, or `missing` when it gives none.
int ratingOf(const fs::path &folder, int missing = -1);
// Gives the venues that host a duel (the club, the festival, the stadium and
// the venues past it) their rival, fighting over the venue's encore. Old
// careers get them on load.
void assignDuels(std::vector<Tier> &tiers);
// The last stop of a band career and of an Expert career: the Inferno, where
// the final boss (duel::finalBoss) plays `song`. Appended after the last venue.
void addFinalBoss(std::vector<Tier> &tiers, const Gig &song);
// The band's stars for a song: the average of everyone's, rounded down, so the
// whole band has to play well for a good result.
int bandAverage(const std::vector<int> &stars);
// An original band name, picked by `seed`.
std::string bandName(unsigned seed);
} // namespace fret::career
