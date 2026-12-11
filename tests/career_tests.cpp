// Career mode rules: setlists, unlocks, cash and the save file.
#include "career.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>
#include <string>

using namespace fret;
using namespace fret::career;

namespace {
int failures = 0;
void check(bool ok, const char *what) {
    if (!ok) {
        std::cerr << "FAIL: " << what << '\n';
        ++failures;
    }
}
// A song for the setlist tests: a .chart of 120 guitar notes `gap` ticks
// apart (closer is heavier) on the difficulties in `diffs` (bit d for
// difficulty d), a song.ini with diff_guitar unless `rating` is unrated, and
// an empty audio file, which is all loadSong looks for.
void makeSong(const fs::path &folder, const std::string &name, int rating, int gap, unsigned diffs = 15) {
    fs::create_directories(folder);
    std::ofstream ini(folder / "song.ini");
    ini << "[song]\nname = " << name << "\nartist = Band\n";
    if (rating != unrated)
        ini << "diff_guitar = " << rating << "\n";
    std::ofstream(folder / "song.ogg").flush();
    std::ofstream chart(folder / "notes.chart");
    chart << "[Song]\n{\n  Resolution = 192\n}\n[SyncTrack]\n{\n  0 = B 120000\n}\n";
    static const char *const sections[] = {"EasySingle", "MediumSingle", "HardSingle", "ExpertSingle"};
    for (int d = 0; d < 4; ++d) {
        if (!((diffs >> d) & 1))
            continue;
        chart << "[" << sections[d] << "]\n{\n";
        for (int n = 0; n < 120; ++n)
            chart << "  " << n * gap << " = N " << n % 5 << " 0\n";
        chart << "}\n";
    }
}
std::string padded(int i) {
    std::string s = std::to_string(i);
    return std::string(3 - std::min<size_t>(3, s.size()), '0') + s;
}
std::set<std::string> folders(const std::vector<Tier> &tiers) {
    std::set<std::string> out;
    for (const auto &t : tiers)
        for (const auto &g : t.songs)
            out.insert(g.folder);
    return out;
}
// Easiest venue first, every song of a venue no heavier than the next
// venue's, and the heaviest of each closing it as its encore.
bool ladder(const std::vector<Tier> &tiers) {
    for (size_t t = 0; t < tiers.size(); ++t) {
        const auto &s = tiers[t].songs;
        if (s.empty() || !std::is_sorted(s.begin(), s.end(), [](const Gig &a, const Gig &b) { return a.rating < b.rating; }))
            return false;
        if (t + 1 < tiers.size() && (tiers[t + 1].songs.empty() || s.back().rating > tiers[t + 1].songs.front().rating))
            return false;
    }
    return true;
}
} // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / "switch-hero-career-test";
    fs::remove_all(root);
    fs::create_directories(root);
    // Forty songs rated 0..6 in a scrambled order, plus two without a rating.
    std::vector<SetlistSong> pool;
    for (int i = 0; i < 42; ++i) {
        const fs::path folder = root / ("song" + std::to_string(i));
        fs::create_directories(folder);
        std::ofstream ini(folder / "song.ini");
        ini << "[song]\nname = Song " << i << "\n";
        if (i < 40)
            ini << "diff_guitar = " << (i * 7) % 7 << "\n"; // spread over 0..6 below
        pool.push_back({folder, "Song " + std::to_string(i), "Band"});
    }
    for (int i = 0; i < 40; ++i) {
        std::ofstream ini(root / ("song" + std::to_string(i)) / "song.ini");
        ini << "[song]\nname = Song " << i << "\ndiff_guitar = " << (i * 3) % 7 << "\n";
    }
    check(ratingOf(root / "song0") == 0 && ratingOf(root / "song1") == 3, "song.ini ratings are read");
    check(ratingOf(root / "song41") == -1, "a missing rating is -1");

    const auto tiers = buildSetlists(pool, 3);
    check(tiers.size() == 8, "a big library makes eight venues");
    check(tiers.front().venue == 0 && tiers.back().venue == 7, "venues run from the garage to the stadium");
    for (const auto &t : tiers) {
        check(t.songs.size() == 5, "each venue has four songs and an encore");
        for (const auto &g : t.songs)
            check((g.rating < 0 ? 3.5 : g.rating) <= (t.songs.back().rating < 0 ? 3.5 : t.songs.back().rating),
                  "the encore is the hardest song of its venue");
    }
    check((tiers.front().songs.front().rating) <= (tiers.back().songs.front().rating), "the career gets harder");
    check(buildSetlists({}, 3).empty(), "no songs, no career");
    check(buildSetlists({pool[0], pool[1], pool[2]}, 3).size() == 1, "a tiny library still makes one venue");

    // Weighing charts by their notes: denser and chordier is harder.
    auto chartOf = [](double gap, int chordEvery) {
        Track t;
        for (int i = 0; i < 240; ++i) {
            Note n;
            n.time = i * gap;
            n.mask = uint8_t(chordEvery && i % chordEvery == 0 ? 0b00011 : 1 << (i % 3));
            t.notes.push_back(n);
        }
        return t;
    };
    check(chartWeight(chartOf(.5, 0)) < chartWeight(chartOf(.25, 0)), "more notes a second weigh more");
    check(chartWeight(chartOf(.25, 0)) < chartWeight(chartOf(.25, 2)), "chords weigh more");
    check(chartWeight(Track{}) == 0, "an empty chart weighs nothing");

    Career c;
    c.active = true, c.band = "Test Band", c.difficulty = 3, c.tiers = tiers;
    Scores scores;
    auto clear = [&](const Gig &g, int stars) { scores.submit(g.folder, "Guitar", 3, {1000, stars, 90, false}); };
    check(c.tierOpen(scores, 0) && !c.tierOpen(scores, 1), "only the first venue starts open");
    check(!c.encoreOpen(scores, 0), "the encore starts locked");
    clear(tiers[0].songs[0], 3);
    clear(tiers[0].songs[1], 4);
    check(!c.encoreOpen(scores, 0), "two songs are not enough for the encore");
    scores.submit(tiers[0].songs[2].folder, "Guitar", 2, {1000, 5, 99, true});
    check(!c.encoreOpen(scores, 0), "a clear at another difficulty does not count");
    clear(tiers[0].songs[2], 5);
    check(c.encoreOpen(scores, 0), "three songs open the encore");
    check(!c.tierOpen(scores, 1), "the next venue waits for the encore");
    clear(tiers[0].songs[4], 3);
    check(c.tierOpen(scores, 1) && !c.tierOpen(scores, 2), "the encore opens the next venue");
    check(c.tierStars(scores, 0) == 15 && c.totalStars(scores) == 15, "stars add up");

    check(c.award(tiers[0].songs[0], 0, 3) == 3 * Career::rate(0), "new stars pay");
    check(c.award(tiers[0].songs[0], 0, 3) == 0, "the same stars never pay twice");
    check(c.award(tiers[0].songs[0], 0, 5) == 2 * Career::rate(0), "only the extra stars pay");
    check(Career::rate(7) > Career::rate(0), "bigger venues pay more");
    const int cash = c.cash;

    c.owned.insert("guitar-gold");
    c.guitar = "guitar-gold", c.pyro = true;
    check(c.owns("guitar-teal") && c.owns("guitar-gold") && !c.owns("jacket-silver"), "free items are always owned");
    const fs::path file = root / "career.cfg";
    c.save(file);
    Career back;
    back.load(file);
    check(back.active && back.band == "Test Band" && back.difficulty == 3, "save keeps the band");
    check(back.cash == cash && back.guitar == "guitar-gold" && back.pyro && back.owns("guitar-gold"), "save keeps the shop");
    check(back.tiers.size() == tiers.size() && back.tiers[3].songs[2].folder == tiers[3].songs[2].folder,
          "save keeps the setlists");
    check(back.award(tiers[0].songs[0], 0, 5) == 0, "save keeps what was paid");
    check(!back.stale, "a saved career is current");
    {
        std::ofstream old(root / "old.cfg");
        old << "switch-hero career 1\nband\tOld\ntier\t0\ngig\tsong0\tSong 0\tBand\t0\n";
    }
    Career old;
    old.load(root / "old.cfg");
    check(old.active && old.stale && old.band == "Old", "a career from before the ladder loads, marked for rebuilding");
    Career none;
    none.load(root / "missing.cfg");
    check(!none.active, "no file, no career");

    // Harder careers go past the stadium: one more venue, and its boss, per step.
    {
        std::vector<SetlistSong> big;
        for (int i = 0; i < 60; ++i) {
            const fs::path folder = root / ("big" + std::to_string(i));
            fs::create_directories(folder);
            std::ofstream(folder / "song.ini") << "[song]\nname = Big " << i << "\ndiff_guitar = " << i % 7 << "\n";
            big.push_back({folder, "Big " + std::to_string(i), "Band"});
        }
        const int wantTiers[4] = {8, 9, 10, 11};
        for (int d = 0; d < 4; ++d) {
            const auto ladder = buildSetlists(big, d);
            check(ladder.size() == size_t(wantTiers[d]), "one more venue per step of difficulty");
            for (size_t t = 8; t < ladder.size(); ++t)
                check(ladder[t].venue == extraVenues[t - 8] && ladder[t].rival == int(t) - 4,
                      "the venues past the stadium come with their bosses");
            check(ladder[7].venue == 7 && ladder[7].rival == 2, "the stadium is still the eighth stop");
        }
        // A career from before those venues is dealt again on Medium and up.
        std::ofstream(root / "v2.cfg") << "switch-hero career 2\nband\tOld\ndifficulty\t3\ntier\t0\ngig\tbig0\tBig 0\tBand\t0\n";
        Career v2;
        v2.load(root / "v2.cfg");
        check(v2.stale && v2.staleFrom == 2, "a version 2 career on Expert gets the new venues");
        std::ofstream(root / "v2e.cfg") << "switch-hero career 2\nband\tOld\ndifficulty\t0\ntier\t0\ngig\tbig0\tBig 0\tBand\t0\n";
        Career easy;
        easy.load(root / "v2e.cfg");
        check(!easy.stale, "an Easy career has no venues to gain");
    }

    // The band career: its own star record, and the Inferno after the stadium.
    {
        Career band;
        band.active = true, band.bandMode = true, band.band = "Band", band.difficulty = 3, band.tiers = tiers;
        Gig boss{"devil", "Shout at the Devil", "Motley Crue", -1};
        addFinalBoss(band.tiers, boss);
        const size_t inferno = band.tiers.size() - 1;
        check(band.tiers[inferno].venue == infernoVenue && band.tiers[inferno].rival == 3 && band.tiers[inferno].songs.empty(),
              "the Inferno hosts only the final boss");
        check(venues().size() == 12 && std::string(venues()[infernoVenue].name) == "The Inferno", "twelve venues, one of them hot");
        check(band.stars(scores, tiers[0].songs[0]) == 0, "a band career ignores solo scores");
        band.recordBand(tiers[0].songs[0], 4);
        band.recordBand(tiers[0].songs[0], 2);
        check(band.stars(scores, tiers[0].songs[0]) == 4, "the band keeps its best stars");
        for (const auto &t : tiers)
            for (const auto &g : t.songs)
                band.recordBand(g, 3);
        band.beaten = {0, 1};
        check(!band.tierOpen(scores, inferno) && !band.duelOpen(scores, inferno), "the Inferno waits for the stadium's rival");
        band.beaten.insert(2);
        check(band.tierOpen(scores, inferno) && band.duelOpen(scores, inferno), "beating MK-77 opens the Inferno");
        band.save(root / "band.cfg");
        Career back;
        back.load(root / "band.cfg");
        check(back.bandMode && back.stars(scores, tiers[0].songs[0]) == 4, "save keeps the band record");
        check(back.tiers.size() == band.tiers.size() && back.tiers.back().rival == 3 &&
                  back.tiers.back().duel.folder == "devil" && back.tiers.back().venue == infernoVenue,
              "save keeps the Inferno");
        check(bandAverage({5, 3}) == 4 && bandAverage({5, 4, 4, 2}) == 3 && bandAverage({}) == 0,
              "band stars are everyone's average, rounded down");
    }

    // Setlists from a big library read only some charts: the songs are ordered
    // by song.ini's rating and spread over, and weights.cache keeps what was read.
    {
        const fs::path lib = root / "library";
        std::vector<SetlistSong> songs;
        size_t perRating[7] = {};
        // Ratings alternate by name, low and high, so only an order by rating
        // spreads the charts read evenly over them.
        auto tierOf = [](int i) { return i % 2 ? 6 - (i / 2) % 3 : (i / 2) % 3; };
        for (int i = 0; i < 300; ++i) {
            const int r = tierOf(i), level = r * 3 + (i * 7) % 4; // heavier with the rating, give or take
            makeSong(lib / ("a" + padded(i)), "Song " + padded(i), r, 420 - 12 * level);
            songs.push_back({lib / ("a" + padded(i)), "Song " + padded(i), "Band"});
            ++perRating[r];
        }
        // Songs whose song.ini says they have no guitar part (their charts are
        // the heaviest of all, so they would show if they were read).
        for (int i = 0; i < 10; ++i) {
            makeSong(lib / ("n" + padded(i)), "No Guitar " + padded(i), noGuitar, 60);
            songs.push_back({lib / ("n" + padded(i)), "No Guitar " + padded(i), "Band"});
        }
        auto ratingOfName = [&](const fs::path &folder) { return tierOf(std::stoi(folder.filename().string().substr(1))); };
        WeightCache cache;
        std::vector<std::pair<size_t, size_t>> calls;
        auto record = [&](size_t read, size_t total) { calls.push_back({read, total}); };
        const auto tiers = buildSetlists(songs, 3, &cache, record);
        check(cache.size() == 165, "only three charts per place of the longest career are read");
        check(!calls.empty() && calls.back() == std::pair<size_t, size_t>(165, 165), "the count reaches every chart to read");
        bool counted = true;
        for (size_t c = 0; c < calls.size(); ++c)
            counted = counted && calls[c].first <= calls[c].second && (c == 0 || calls[c].first >= calls[c - 1].first);
        check(counted, "the count only goes up, and never past the total");
        size_t sampled[7] = {};
        bool noGuitarRead = false;
        for (const auto &entry : cache) {
            const fs::path folder = entry.first;
            noGuitarRead = noGuitarRead || folder.filename().string()[0] == 'n';
            if (folder.filename().string()[0] == 'a')
                ++sampled[ratingOfName(folder)];
        }
        check(!noGuitarRead, "songs without a guitar part are never read");
        bool even = true;
        for (int r = 0; r < 7; ++r)
            even = even && std::abs(double(sampled[r]) - double(perRating[r]) * 165 / 300) <= 1;
        check(even, "the charts read are spread evenly over the song.ini ratings");
        check(tiers.size() == 11 && tiers.front().venue == 0 && tiers.back().venue == extraVenues[2],
              "a big library still fills every venue of an Expert career");
        bool five = true;
        for (const auto &t : tiers)
            five = five && t.songs.size() == 5;
        check(five, "five songs a venue");
        check(ladder(tiers), "venues run from the lightest charts to the heaviest, each closed by its heaviest");
        bool weighed = true;
        for (const auto &f : folders(tiers))
            weighed = weighed && f[0] == 'a' && cache.count((lib / f).string());
        check(weighed, "every song dealt was weighed on its chart");

        // The cache: nothing to read again, at this difficulty or any other.
        calls.clear();
        check(folders(buildSetlists(songs, 3, &cache, record)) == folders(tiers) && calls.back().second == 0,
              "with the cache nothing is read and the setlists are the same");
        calls.clear();
        buildSetlists(songs, 0, &cache, record);
        check(calls.back().second == 0, "one read serves a career at any difficulty");
        const fs::path file = root / "weights.cache";
        saveWeightCache(file, cache);
        const auto loaded = loadWeightCache(file);
        check(loaded == cache, "weights.cache keeps every weight exactly");
        auto fromFile = loaded;
        check(folders(buildSetlists(songs, 3, &fromFile)) == folders(tiers), "weights read back deal the same setlists");

        // A chart that changes is read again: new size, new time, new files.
        const fs::path changed = cache.begin()->first;
        std::ofstream(changed / "notes.chart", std::ios::app) << "// edited\n";
        calls.clear();
        buildSetlists(songs, 3, &cache, record);
        check(calls.back() == std::pair<size_t, size_t>(1, 1), "a chart that grew is read again");
        fs::last_write_time(changed / "notes.chart", fs::last_write_time(changed / "notes.chart") - std::chrono::hours(1));
        calls.clear();
        buildSetlists(songs, 3, &cache, record);
        check(calls.back() == std::pair<size_t, size_t>(1, 1), "a chart saved again is read again");
        std::ofstream(changed / "album.png").flush();
        calls.clear();
        buildSetlists(songs, 3, &cache, record);
        check(calls.back() == std::pair<size_t, size_t>(1, 1), "a folder with new files is read again");
        // Only songs still in the library are kept.
        auto fewer = songs;
        fewer.erase(std::remove_if(fewer.begin(), fewer.end(), [&](const SetlistSong &s) { return s.folder == changed; }),
                    fewer.end());
        buildSetlists(fewer, 3, &cache);
        bool kept = true;
        for (const auto &entry : cache)
            kept = kept && std::any_of(fewer.begin(), fewer.end(), [&](const SetlistSong &s) { return s.folder.string() == entry.first; });
        check(kept && !cache.count(changed.string()), "songs gone from the library leave the cache");

        std::ofstream(root / "bad.cache") << "switch-hero weights 1\nnot a cache line\n";
        std::ofstream(root / "old.cache") << "switch-hero weights 0\n";
        check(loadWeightCache(root / "bad.cache").empty() && loadWeightCache(root / "old.cache").empty() &&
                  loadWeightCache(root / "none.cache").empty(),
              "a damaged, old or missing cache is ignored");

        // Ratings the caller already knows are used as they are.
        auto known = songs;
        for (auto &s : known)
            s.rating = s.folder.filename().string()[0] == 'n' ? noGuitar : ratingOfName(s.folder);
        check(folders(buildSetlists(known, 3)) == folders(tiers), "known ratings deal what song.ini does");
        for (auto &s : known)
            s.rating = noGuitar;
        size_t read = 0;
        check(buildSetlists(known, 3, nullptr, [&](size_t r, size_t) { read = r; }).empty() && read == 0,
              "songs known to have no guitar part are never read");
        // Without ratings to order the library by, every chart is read.
        for (auto &s : known)
            s.rating = s.folder.filename().string()[0] == 'n' ? noGuitar : unrated;
        check(ladder(buildSetlists(known, 3, nullptr, [&](size_t r, size_t) { read = r; })) && read == 300,
              "an unrated library has every chart read");
    }
    // When the spread finds too few songs to fill the venues at the career's
    // difficulty, the rest are read and only songs charted at it are dealt.
    {
        const fs::path lib = root / "expert-only";
        std::vector<SetlistSong> songs;
        std::set<std::string> easy;
        for (int i = 0; i < 240; ++i) {
            const std::string name = "b" + padded(i);
            makeSong(lib / name, "Song " + padded(i), (i * 3) % 7, 420 - 36 * ((i * 3) % 7), i % 8 ? 8u : 9u);
            songs.push_back({lib / name, "Song " + padded(i), "Band"});
            if (i % 8 == 0)
                easy.insert(name);
        }
        size_t read = 0, total = 0;
        const auto tiers = buildSetlists(songs, 0, nullptr, [&](size_t r, size_t n) { read = r, total = n; });
        check(read == 240 && total == 240, "too few songs at the career's difficulty: every chart is read");
        const auto dealt = folders(tiers);
        check(tiers.size() == 6 && std::includes(easy.begin(), easy.end(), dealt.begin(), dealt.end()),
              "only songs charted at the career's difficulty are dealt");
    }
    // A small library has every chart read and is dealt as before; a chart
    // that cannot be read is remembered too.
    {
        const fs::path lib = root / "small";
        std::vector<SetlistSong> songs;
        for (int i = 0; i < 30; ++i) {
            makeSong(lib / ("s" + padded(i)), "Small " + padded(i), i % 7, 420 - 12 * i);
            songs.push_back({lib / ("s" + padded(i)), "Small " + padded(i), "Band"});
        }
        makeSong(lib / "broken", "Broken", 3, 200);
        fs::remove(lib / "broken" / "song.ogg"); // no audio: it cannot be played
        songs.push_back({lib / "broken", "Broken", "Band"});
        WeightCache cache;
        size_t read = 0, total = 0;
        const auto tiers = buildSetlists(songs, 3, &cache, [&](size_t r, size_t n) { read = r, total = n; });
        check(read == 31 && cache.size() == 31 && !cache[(lib / "broken").string()].readable,
              "a small library has every chart read");
        check(tiers.size() == 6 && tiers[1].venue == 1 && tiers[2].venue == 3 && tiers.back().venue == 7 && ladder(tiers) &&
                  !folders(tiers).count("broken"),
              "thirty songs make six venues of five, from the garage to the stadium");
        check(tiers.front().songs.front().folder == "s000" && tiers.back().songs.back().folder == "s029",
              "the lightest chart opens the career, and the heaviest dealt closes it");
        buildSetlists(songs, 3, &cache, [&](size_t r, size_t n) { read = r, total = n; });
        check(total == 0, "an unreadable chart is not read again until it changes");
    }

    fs::remove_all(root);
    if (failures)
        return EXIT_FAILURE;
    std::cout << "career: all checks passed\n";
    return EXIT_SUCCESS;
}
