#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace fret {
// Menus must remain usable from handheld controls after changing guitar mode,
// including when no guitar is paired. Player one is isolated only while playing,
// and only when a guitar is actually connected: otherwise guitar mode would take
// every button away and leave no way to pause or quit.
inline constexpr bool exclusiveGuitarInput(bool wiiGuitar, bool playing, bool guitarConnected) {
    return wiiGuitar && playing && guitarConnected;
}
// `passThrough` names buttons that always come from the normal controller, so
// pause and back can never be lost to a silent guitar.
inline constexpr std::uint64_t controllerButtons(bool wiiGuitar, bool playing, bool guitarConnected,
                                                 std::uint64_t standard, std::uint64_t guitar,
                                                 std::uint64_t passThrough = 0) {
    return exclusiveGuitarInput(wiiGuitar, playing, guitarConnected) ? guitar | (standard & passThrough)
                                                                    : standard;
}
// Button indices in the game's normalized SDL/libnx input representation.
inline constexpr std::array<int, 5> wiiGuitarBindings = {9, 32, 10, 33, 0};
// The frets held, read through a layout of five buttons (green to orange).
inline std::uint8_t fretsHeld(std::uint64_t buttons, const std::array<int, 5> &bindings) {
    std::uint8_t frets = 0;
    for (int i = 0; i < 5; ++i)
        if (buttons & (std::uint64_t{1} << bindings[i]))
            frets |= 1u << i;
    return frets;
}
inline std::uint8_t wiiGuitarFrets(std::uint64_t buttons) { return fretsHeld(buttons, wiiGuitarBindings); }
// Everything a player can rebind: the five frets, star power and the open-note
// button (which also strums). The d-pad's up and down stay the strum bar,
// and Plus stays pause, so they are never offered.
struct Controls {
    std::array<int, 5> frets = wiiGuitarBindings;
    int star = 3; // X; the patched MissionControl sends the guitar's Minus as X
    int open = 1; // A
    static constexpr int Star = 5, Open = 6, Slots = 7;
    int &slot(int i) { return i < 5 ? frets[std::size_t(i)] : i == Star ? star : open; }
    int slot(int i) const { return i < 5 ? frets[std::size_t(i)] : i == Star ? star : open; }
    bool operator==(const Controls &o) const { return frets == o.frets && star == o.star && open == o.open; }
};
// Face buttons, stick clicks, shoulders, d-pad left/right and the triggers can
// go anywhere. Minus is only offered for star power: a guitar on stock
// MissionControl sends its own Minus there, and nothing else needs it in play.
inline constexpr bool controlAllowed(int button, int slot) {
    switch (button) {
    case 0: case 1: case 2: case 3: case 7: case 8: case 9: case 10: case 13: case 14: case 32: case 33:
        return true;
    case 4:
        return slot == Controls::Star;
    default:
        return false;
    }
}
// Every slot allowed and no button used twice.
inline bool controlsValid(const Controls &c) {
    for (int i = 0; i < Controls::Slots; ++i) {
        if (!controlAllowed(c.slot(i), i))
            return false;
        for (int j = 0; j < i; ++j)
            if (c.slot(i) == c.slot(j))
                return false;
    }
    return true;
}
// Puts `button` on `slot`. A slot that already had it takes the old button,
// so a layout never ends up with one button doing two things.
inline bool assignControl(Controls &c, int slot, int button) {
    if (!controlAllowed(button, slot))
        return false;
    const int old = c.slot(slot);
    for (int j = 0; j < Controls::Slots; ++j)
        if (j != slot && c.slot(j) == button) {
            if (!controlAllowed(old, j))
                return false; // Minus cannot move onto a fret
            c.slot(j) = old;
        }
    c.slot(slot) = button;
    return true;
}
// The frets one seat is holding. In Wii guitar mode every seat uses the guitar
// layout, since any seat may hold a guitar; otherwise the player's own
// bindings apply.
inline std::uint8_t seatFrets(bool wiiGuitar, std::uint64_t held, const std::array<int, 5> &bindings,
                              const std::array<int, 5> &guitar = wiiGuitarBindings) {
    return fretsHeld(held, wiiGuitar ? guitar : bindings);
}
// A strum, as in single player: the open-note button (A unless rebound), or
// either direction of the strum bar, which MissionControl sends as d-pad up
// and down.
inline constexpr std::uint64_t strumMask(int open = 1) {
    return (std::uint64_t{1} << open) | (std::uint64_t{1} << 11) | (std::uint64_t{1} << 12);
}
inline constexpr bool strummed(std::uint64_t newlyPressed, int open = 1) {
    return (newlyPressed & strumMask(open)) != 0;
}
// Lobby accept and back for one seat. A guitar seat also accepts with the green
// fret and backs with red, as the guitar menus do elsewhere. B is the orange
// fret, so in guitar mode it must not back out (that would drop the seat).
inline constexpr bool seatAccept(bool wiiGuitar, std::uint64_t newlyPressed, int green = wiiGuitarBindings[0]) {
    return (newlyPressed & (std::uint64_t{1} << 1)) || (wiiGuitar && (newlyPressed & (std::uint64_t{1} << green)));
}
inline constexpr bool seatBack(bool wiiGuitar, std::uint64_t newlyPressed, int red = wiiGuitarBindings[1]) {
    const std::uint64_t minus = std::uint64_t{1} << 4;
    const std::uint64_t back = wiiGuitar ? std::uint64_t{1} << red : std::uint64_t{1} << 0;
    return (newlyPressed & (minus | back)) != 0;
}
} // namespace fret
