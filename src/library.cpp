#include "library.hpp"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>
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
} // namespace fret
