#pragma once
// Display names for the song sources that song.ini's `icon` key names (the
// ids Clone Hero and YARG use, from YARG's open source list at
// https://github.com/YARC-Official/OpenSource). Only the names are kept; the
// game ships no source logos.
#include <algorithm>
#include <cctype>
#include <map>
#include <string>

namespace fret {
// The source's name, or an empty string for an id that is not in the list.
inline std::string sourceName(std::string id) {
    static const std::map<std::string, std::string> names = {
        {"bandhero", "Band Hero"},
        {"beatles", "The Beatles: Rock Band"},
        {"beatles_dlc", "The Beatles: Rock Band DLC"},
        {"bh", "Band Hero"},
        {"blitz", "Rock Band Blitz"},
        {"custom", "Custom"},
        {"gdrb", "Green Day: Rock Band"},
        {"gdrb_plus", "Green Day: Rock Band DLC"},
        {"gdrbdlc", "Green Day: Rock Band DLC"},
        {"gdrbp", "Green Day: Rock Band DLC"},
        {"gh", "Guitar Hero"},
        {"gh1", "Guitar Hero"},
        {"gh2", "Guitar Hero II"},
        {"gh2dlc", "Guitar Hero II DLC"},
        {"gh3", "Guitar Hero III: Legends of Rock"},
        {"gh3dlc", "Guitar Hero III DLC"},
        {"gh5", "Guitar Hero 5"},
        {"gh5dlc", "Guitar Hero 5 DLC"},
        {"gh80s", "Guitar Hero Encore: Rocks the 80s"},
        {"gha", "Guitar Hero: Aerosmith"},
        {"ghl", "Guitar Hero Live"},
        {"ghm", "Guitar Hero: Metallica"},
        {"ghot", "Guitar Hero: On Tour"},
        {"ghotd", "Guitar Hero On Tour: Decades"},
        {"ghsh", "Guitar Hero: Smash Hits"},
        {"ghvh", "Guitar Hero: Van Halen"},
        {"ghwor", "Guitar Hero: Warriors of Rock"},
        {"ghwordlc", "Guitar Hero: Warriors of Rock DLC"},
        {"ghwt", "Guitar Hero: World Tour"},
        {"ghwtdlc", "Guitar Hero: World Tour DLC"},
        {"greenday", "Green Day: Rock Band"},
        {"lego", "Lego Rock Band"},
        {"lrb", "Lego Rock Band"},
        {"rb1", "Rock Band 1"},
        {"rb1_dlc", "Rock Band 1 DLC"},
        {"rb1dlc", "Rock Band 1 DLC"},
        {"rb2", "Rock Band 2"},
        {"rb2_dlc", "Rock Band 2 DLC"},
        {"rb2_real", "Rock Band 2"},
        {"rb2dlc", "Rock Band 2 DLC"},
        {"rb3", "Rock Band 3"},
        {"rb3_dlc", "Rock Band 3 DLC"},
        {"rb3dlc", "Rock Band 3 DLC"},
        {"rb4", "Rock Band 4"},
        {"rb4_dlc", "Rock Band 4 DLC"},
        {"rb4dlc", "Rock Band 4 DLC"},
        {"rb_blitz", "Rock Band Blitz"},
        {"rbb", "Rock Band Blitz"},
        {"rbn", "Rock Band Network"},
        {"rbn1", "Rock Band Network 1.0"},
        {"rbn2", "Rock Band Network 2.0"},
        {"tbrb", "The Beatles: Rock Band"},
        {"tbrbdlc", "The Beatles: Rock Band DLC"},
        {"ugc", "Rock Band Network 1.0"},
        {"ugc1", "Rock Band Network 1.0"},
        {"ugc2", "Rock Band Network 2.0"},
        {"ugc_plus", "Rock Band Network 2.0"},
        {"yarg", "YARG"},
    };
    std::transform(id.begin(), id.end(), id.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    auto it = names.find(id);
    return it == names.end() ? std::string() : it->second;
}
} // namespace fret
