#include "library.hpp"
#include "sources.hpp"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <unordered_map>

namespace fret {
bool operator==(const LibraryEntry &a, const LibraryEntry &b) {
    return a.folder == b.folder && a.name == b.name && a.artist == b.artist && a.album == b.album &&
           a.genre == b.genre && a.icon == b.icon && a.year == b.year && a.length == b.length &&
           a.guitarDifficulty == b.guitarDifficulty && a.error == b.error && a.signature == b.signature &&
           a.video == b.video;
}

uint64_t folderSignature(const FolderFiles &files) {
    auto names = files.lowered;
    std::sort(names.begin(), names.end());
    uint64_t h = 1469598103934665603ull; // FNV-1a
    for (const auto &n : names) {
        for (unsigned char c : n)
            h = (h ^ c) * 1099511628211ull;
        h = (h ^ '\n') * 1099511628211ull;
    }
    return h;
}

std::vector<LibraryEntry> scanLibrary(const fs::path &root, const std::vector<LibraryEntry> &known,
                                      const ScanProgress &progress, const std::atomic<bool> *cancel) {
    std::unordered_map<std::string, const LibraryEntry *> byFolder;
    for (const auto &e : known)
        byFolder[e.folder.string()] = &e;
    auto folders = findSongs(root);
    std::vector<LibraryEntry> out;
    out.reserve(folders.size());
    for (const auto &files : folders) {
        if (cancel && *cancel)
            break;
        LibraryEntry e;
        e.folder = files.folder;
        e.signature = folderSignature(files);
        const auto hit = byFolder.find(e.folder.string());
        if (hit != byFolder.end() && hit->second->signature == e.signature)
            e = *hit->second;
        else {
            auto brief = peekSong(files);
            e.name = std::move(brief.name), e.artist = std::move(brief.artist), e.album = std::move(brief.album);
            e.genre = std::move(brief.genre), e.icon = std::move(brief.icon), e.error = std::move(brief.error);
            e.year = brief.year, e.length = brief.length, e.guitarDifficulty = brief.guitarDifficulty;
        }
        e.video = !files.find("video.webm").empty();
        out.push_back(std::move(e));
        if (progress)
            progress(out.size(), folders.size(), out.back().name);
    }
    return out;
}

namespace {
// Bumped whenever the fields change: a cache from another version is thrown
// away and the card read again, so every song gains the new fields.
constexpr const char *magic = "switch-hero library 2";
// One entry per line, fields split by tabs: tabs and line breaks inside a
// field would break that, so they become spaces (titles never need them).
std::string field(std::string s) {
    std::replace_if(s.begin(), s.end(), [](char c) { return c == '\t' || c == '\n' || c == '\r'; }, ' ');
    return s;
}
} // namespace

std::vector<LibraryEntry> loadLibraryCache(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    std::string line;
    if (!std::getline(in, line) || line != magic)
        return {};
    std::vector<LibraryEntry> out;
    while (std::getline(in, line)) {
        std::vector<std::string> parts;
        std::istringstream fields(line);
        for (std::string p; std::getline(fields, p, '\t');)
            parts.push_back(p);
        if (line.size() && line.back() == '\t')
            parts.push_back({}); // an empty last field
        if (parts.size() != 12 || parts[1].empty())
            return {}; // damaged: rescan rather than trust any of it
        LibraryEntry e;
        try {
            e.signature = std::stoull(parts[0], nullptr, 16);
            e.year = std::stoi(parts[6]), e.length = std::stoi(parts[7]), e.guitarDifficulty = std::stoi(parts[8]);
        } catch (const std::exception &) {
            return {};
        }
        e.folder = parts[1], e.name = parts[2], e.artist = parts[3], e.album = parts[4], e.genre = parts[5];
        e.icon = parts[9], e.error = parts[10];
        e.video = parts[11] == "1";
        out.push_back(std::move(e));
    }
    return out;
}

void saveLibraryCache(const fs::path &file, const std::vector<LibraryEntry> &entries) {
    // Written beside the old one and swapped in, so a crash or a pulled SD
    // card mid-write leaves the previous cache rather than half of one.
    fs::path temp = file;
    temp += ".part";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out)
            throw std::runtime_error("Cannot save the song list: " + file.string());
        out << magic << '\n';
        for (const auto &e : entries) {
            std::ostringstream sig;
            sig << std::hex << e.signature;
            out << sig.str() << '\t' << field(e.folder.string()) << '\t' << field(e.name) << '\t' << field(e.artist)
                << '\t' << field(e.album) << '\t' << field(e.genre) << '\t' << e.year << '\t' << e.length << '\t'
                << e.guitarDifficulty << '\t' << field(e.icon) << '\t' << field(e.error) << '\t'
                << (e.video ? '1' : '0') << '\n';
        }
        if (!out)
            throw std::runtime_error("Cannot save the song list: " + file.string());
    }
    std::error_code ec;
    fs::remove(file, ec); // rename cannot replace a file on every platform
    fs::rename(temp, file);
}

namespace {
// What an accented Latin letter is searched as, or null for a character that
// is not a letter (those are dropped like ASCII punctuation).
const char *plainLetter(uint32_t c) {
    static const char *const latin1[64] = {
        "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
        "d", "n", "o", "o", "o", "o", "o", nullptr, "o", "u", "u", "u", "u", "y", "th", "ss",
        "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
        "d", "n", "o", "o", "o", "o", "o", nullptr, "o", "u", "u", "u", "u", "y", "th", "y"};
    // Latin Extended-A, U+0100 to U+017F, one letter each but for two pairs.
    static const char extended[] = "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiii__jjkkkllllllllllnnnnnnnnn"
                                   "oooooo__rrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
    static_assert(sizeof extended == 129, "one letter per code point");
    static const char *const letters[26] = {"a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m",
                                            "n", "o", "p", "q", "r", "s", "t", "u", "v", "w", "x", "y", "z"};
    if (c >= 0xC0 && c <= 0xFF)
        return latin1[c - 0xC0];
    if (c == 0x132 || c == 0x133)
        return "ij";
    if (c == 0x152 || c == 0x153)
        return "oe";
    if (c >= 0x100 && c <= 0x17F)
        return letters[extended[c - 0x100] - 'a'];
    return nullptr;
}
// searchFold, appended to `out`.
void appendFold(std::string &out, const std::string &text) {
    bool tag = false;
    auto space = [&] {
        if (!out.empty() && out.back() != ' ')
            out += ' ';
    };
    for (size_t i = 0; i < text.size();) {
        const unsigned char ch = text[i];
        if (ch < 0x80) {
            ++i;
            if (ch == '<')
                tag = true;
            else if (ch == '>')
                tag = false;
            else if (tag)
                continue;
            else if (std::isalnum(ch))
                out += char(std::tolower(ch));
            else if (std::isspace(ch))
                space();
            continue; // other punctuation is dropped, so "AC/DC" reads as "acdc"
        }
        const int extra = ch >= 0xF0 ? 3 : ch >= 0xE0 ? 2 : ch >= 0xC0 ? 1 : 0;
        uint32_t c = extra == 3 ? ch & 0x07 : extra == 2 ? ch & 0x0F : ch & 0x1F;
        size_t j = i + 1;
        for (int k = 0; k < extra && j < text.size() && (static_cast<unsigned char>(text[j]) & 0xC0) == 0x80; ++k, ++j)
            c = (c << 6) | (static_cast<unsigned char>(text[j]) & 0x3F);
        const bool whole = extra > 0 && j - i == size_t(extra + 1);
        const size_t start = i;
        i = j;
        if (tag || !whole)
            continue; // inside a tag, or a stray byte
        if (c == 0xA0 || (c >= 0x2000 && c <= 0x200A))
            space(); // no-break and typographic spaces
        else if (const char *plain = plainLetter(c))
            out += plain;
        else if (c >= 0x100 && (c < 0x2000 || c > 0x206F))
            out.append(text, start, j - start); // other scripts are matched as written
        // Latin-1 symbols and typographic punctuation are dropped.
    }
}
} // namespace

std::string searchFold(const std::string &text) {
    std::string out;
    appendFold(out, text);
    if (!out.empty() && out.back() == ' ')
        out.pop_back();
    return out;
}

std::vector<size_t> searchLibrary(const std::vector<LibraryEntry> &entries, const std::string &query) {
    std::vector<std::string> words;
    std::istringstream in(searchFold(query));
    for (std::string w; in >> w;)
        words.push_back(std::move(w));
    std::vector<size_t> out;
    out.reserve(entries.size());
    std::string text; // reused, so a search over thousands of songs allocates little
    for (size_t i = 0; i < entries.size(); ++i) {
        if (!words.empty()) {
            const auto &e = entries[i];
            text.clear();
            appendFold(text, e.name);
            text += ' ';
            appendFold(text, e.artist);
            text += ' ';
            appendFold(text, e.album);
            if (!std::all_of(words.begin(), words.end(),
                             [&](const std::string &w) { return text.find(w) != std::string::npos; }))
                continue;
        }
        out.push_back(i);
    }
    return out;
}

ListOrder nextListOrder(ListOrder order) {
    static constexpr ListOrder cycle[] = {ListOrder::Title,  ListOrder::Artist, ListOrder::Year,       ListOrder::Genre,
                                          ListOrder::Source, ListOrder::Length, ListOrder::Difficulty, ListOrder::Stars};
    const auto at = std::find(std::begin(cycle), std::end(cycle), order);
    return at == std::end(cycle) || at + 1 == std::end(cycle) ? cycle[0] : at[1];
}

namespace {
// How a title or name files for sorting and grouping: tags, case, a leading
// "the", accents and punctuation all left out, so "The Who" files under W and
// "(Don't Fear) The Reaper" under D.
std::string fileKey(const std::string &text) { return searchFold(sortKey(text)); }
// A name as a header shows it: without colour tags or the space around it.
std::string plain(const std::string &text) {
    std::string out;
    bool tag = false;
    for (char c : text) {
        if (c == '<')
            tag = true;
        else if (c == '>')
            tag = false;
        else if (!tag)
            out += c;
    }
    return trim(out);
}
// A group named after the song's own text (an artist, genre or source),
// ranked after `named` and keyed by how the name files; empty names go last
// under `unknown`.
ListGroup named(const std::string &name, const char *unknown) {
    ListGroup g;
    g.key = fileKey(name);
    if (g.key.empty())
        g.rank = 1, g.label = unknown;
    else
        g.label = "{}", g.arg = plain(name);
    return g;
}
} // namespace

ListGroup listGroup(const LibraryEntry &e, ListOrder order, int stars) {
    ListGroup g;
    switch (order) {
    case ListOrder::Title: {
        // Letters, with titles that start with a digit or symbol first.
        const char letter = jumpLetter(fileKey(e.name));
        g.rank = letter == '#' ? 0 : 1, g.key = std::string(1, letter), g.label = "{}", g.arg = g.key;
        break;
    }
    case ListOrder::Artist: {
        g = named(e.artist, "Unknown artist");
        const char letter = jumpLetter(g.key);
        g.letter = g.rank ? '?' : letter;
        g.rank = g.rank ? 2 : letter == '#' ? 0 : 1;
        break;
    }
    case ListOrder::Stars:
        // Most stars first, songs never played last.
        if (stars < 0)
            g.rank = 6, g.label = "Not played";
        else
            g.rank = 5 - std::min(stars, 5), g.label = stars == 1 ? "1 star" : "{} stars", g.arg = std::to_string(stars);
        break;
    case ListOrder::Year:
        if (e.year <= 0)
            g.rank = 1, g.label = "Unknown year";
        else
            g.arg = std::to_string(e.year / 10 * 10), g.key = g.arg, g.label = "{}s";
        break;
    case ListOrder::Genre:
        g = named(e.genre, "Unknown genre");
        break;
    case ListOrder::Source: {
        // Ids with a known name group by it ("rb3dlc" and "rb3_dlc" are one
        // source); others by the id as written.
        const std::string name = sourceName(trim(e.icon));
        g = named(name.empty() ? e.icon : name, "Unknown source");
        break;
    }
    case ListOrder::Length:
        g.rank = e.length <= 0 ? 3 : e.length < 180 ? 0 : e.length <= 300 ? 1 : 2;
        g.label = g.rank == 0   ? "Under 3 minutes"
                  : g.rank == 1 ? "3-5 minutes"
                  : g.rank == 2 ? "Over 5 minutes"
                                : "Unknown length";
        break;
    case ListOrder::Difficulty:
        if (e.guitarDifficulty >= 0)
            g.rank = std::min(e.guitarDifficulty, 6), g.label = "Difficulty {} of 6", g.arg = std::to_string(g.rank);
        else if (e.guitarDifficulty == SongBrief::NoGuitar)
            g.rank = 7, g.label = "No guitar part";
        else
            g.rank = 8, g.label = "Not rated";
        break;
    }
    return g;
}

std::vector<size_t> sortLibrary(const std::vector<LibraryEntry> &entries, ListOrder order,
                                const std::vector<int> &stars) {
    // Every key is worked out once, not in each of the n log n comparisons.
    struct Keyed {
        int rank, within;
        std::string group, title;
        size_t index;
    };
    std::vector<Keyed> keyed;
    keyed.reserve(entries.size());
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto &e = entries[i];
        auto g = listGroup(e, order, i < stars.size() ? stars[i] : -1);
        const int within = order == ListOrder::Year ? e.year : order == ListOrder::Length ? e.length : 0;
        keyed.push_back({g.rank, within, std::move(g.key), fileKey(e.name), i});
    }
    std::sort(keyed.begin(), keyed.end(), [](const Keyed &a, const Keyed &b) {
        return std::tie(a.rank, a.group, a.within, a.title, a.index) <
               std::tie(b.rank, b.group, b.within, b.title, b.index);
    });
    std::vector<size_t> out;
    out.reserve(keyed.size());
    for (const auto &k : keyed)
        out.push_back(k.index);
    return out;
}

std::vector<ListRow> listRows(const std::vector<LibraryEntry> &entries, const std::vector<size_t> &shown,
                              ListOrder order, const std::vector<int> &stars) {
    std::vector<ListRow> rows;
    rows.reserve(shown.size() + shown.size() / 4);
    bool first = true;
    ListGroup last;
    for (size_t i : shown) {
        auto g = listGroup(entries[i], order, i < stars.size() ? stars[i] : -1);
        if (first || !(g == last)) {
            first = false;
            last = g;
            rows.push_back({i, true, std::move(g)});
        }
        rows.push_back({i, false, {}});
    }
    return rows;
}

size_t jumpTarget(const std::vector<ListRow> &rows, size_t at, bool right) {
    if (rows.empty())
        return 0;
    at = std::min(at, rows.size() - 1);
    auto headerOf = [&](size_t r) {
        while (r > 0 && !rows[r].header)
            --r;
        return r;
    };
    auto same = [&](size_t a, size_t b) {
        const ListGroup &x = rows[a].group, &y = rows[b].group;
        return x.letter ? x.letter == y.letter : x == y;
    };
    auto startOf = [&](size_t h) {
        while (h > 0 && same(headerOf(h - 1), h))
            h = headerOf(h - 1);
        return h;
    };
    const size_t here = startOf(headerOf(at));
    if (right) {
        for (size_t r = here + 1; r < rows.size(); ++r)
            if (rows[r].header && !same(r, here))
                return r;
        return 0;
    }
    if (at > here + 1)
        return here;
    return startOf(headerOf(here == 0 ? rows.size() - 1 : here - 1));
}
} // namespace fret
