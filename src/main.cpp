#include "audio.hpp"
#include "background.hpp"
#include "stage.hpp"
#include "career.hpp"
#include "duel.hpp"
#include "calibration.hpp"
#include "clock.hpp"
#include "downloader.hpp"
#include "ftp.hpp"
#include "game.hpp"
#include "guitar_input.hpp"
#include "lang.hpp"
#include "library.hpp"
#include "look.hpp"
#include "mic.hpp"
#include "platform.hpp"
#include "scores.hpp"
#include "video.hpp"
#include "vocal_lane.hpp"
#include "vocals.hpp"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <fstream>
#include <future>
#include <iostream>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <cstdio>
#include <sstream>
#include <vector>
#ifndef SWITCH_HERO_VERSION
#define SWITCH_HERO_VERSION "dev"
#endif
#ifdef __SWITCH__
#include <switch.h>
#endif

using namespace fret;
using namespace fret::look;
using fret::lang::tr;
namespace {
using look::Align;
using look::Face;
using look::Style;

Style stencil(float size, SDL_Color top = ink::chrome, SDL_Color bottom = ink::steel) {
    Style s;
    s.face = Face::Stencil, s.size = size, s.top = top, s.bottom = bottom;
    s.outline = {0, 0, 0, 220}, s.outlineWidth = std::max(2.0f, size / 22), s.shear = .1f;
    return s;
}
Style marker(float size, SDL_Color c = ink::marker, float angle = 0) {
    Style s;
    s.face = Face::Marker, s.size = size, s.top = s.bottom = c, s.angle = angle, s.wobble = 1.2f;
    return s;
}
// The largest size up to `size` at which `s` fits in `width`, for numbers that
// keep growing, like a score.
float fitSize(const std::string &s, const Style &style, float width) {
    const float w = measure(s, style.face, style.size, style.tracking) + style.outlineWidth * 2;
    return w > width ? style.size * width / w : style.size;
}
// A star power gauge's cue that a clap would deploy it: a pulsing glow, and a
// lit frame where there is room for one, around the gauge at (x, y, w, h) as
// ledMeter() draws it.
void clapCue(float x, float y, float w, float h, double ui, bool frame) {
    const float pulse = .5f + .5f * std::sin(float(ui) * 9);
    glow(x + w / 2, y + h / 2, w * 1.5f, h * 4 + 30, alpha(ink::power, .45f + .3f * pulse));
    if (!frame)
        return;
    const SDL_Color c = alpha(mix(ink::power, ink::white, .35f), .6f + .4f * pulse);
    rect(x - 9, y - 9, w + 18, 2, c), rect(x - 9, y + h + 7, w + 18, 2, c);
    rect(x - 9, y - 9, 2, h + 18, c), rect(x + w + 7, y - 9, 2, h + 18, c);
}
Style body(float size, SDL_Color c = ink::white) {
    Style s;
    s.face = Face::Body, s.size = size, s.top = s.bottom = c;
    return s;
}
// 1234567 -> "1,234,567" ("1.234.567" in Portuguese)
std::string grouped(int n) {
    std::string digits = std::to_string(std::abs(n)), out;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i && (digits.size() - i) % 3 == 0)
            out += lang::portuguese() ? '.' : ',';
        out += digits[i];
    }
    return (n < 0 ? "-" : "") + out;
}
std::string timeText(double t) {
    int sec = std::max(0, int(t));
    return std::to_string(sec / 60) + ":" + (sec % 60 < 10 ? "0" : "") + std::to_string(sec % 60);
}
uint64_t bit(int b) { return uint64_t(1) << b; }
// settings.cfg's names for the kinds of input, by MicInput.
const char *const micBoostKeys[MicInputs] = {"headset", "usb", "desktop"};
struct Settings {
    // Two layouts, so switching controller mode never loses the other one's
    // buttons. The pad starts on L, ZL, R, ZR, B; the guitar on the patched
    // MissionControl's transport. Both put star power on X and open notes on A.
    Controls pad{{SDL_CONTROLLER_BUTTON_LEFTSHOULDER, 32, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 33,
                  SDL_CONTROLLER_BUTTON_A},
                 3,
                 1};
    Controls guitar{};
    Controls &controls() { return wiiGuitar ? guitar : pad; }
    const Controls &controls() const { return wiiGuitar ? guitar : pad; }
    // A shorter lookahead puts fewer notes on the board at once; 1.8s packed
    // dense charts in far tighter than they could be read.
    double audioMs = 0, videoMs = 0, travel = 1.2;
    bool gamepad = true;
    bool wiiGuitar = false;
    bool noFail = false;
    bool lefty = false;
    bool timingOverlay = false; // frame timing read-out, for checking pacing on the console
    // Film grain is the most expensive third of look::grade() and the cheapest
    // to lose. Split-screen multiplies everything else on screen, so this is
    // the first switch to reach for when frames drop.
    bool filmGrain = true;
    bool stage = true; // the band, lights and crowd behind the highway
    int sortMode = 0;           // song list order: 0 title, 1 artist, 2 best stars
    int hitWindow = 1;          // 0 strict, 1 normal, 2 lenient
    // Volumes run 0 to 10.
    int musicVolume = 10, sfxVolume = 8;
    // The last part and difficulty played, so the next song opens on them, and
    // the folder of the last song, so the list opens where it was left.
    int part = 0, difficulty = 3;
    std::string lastSong;
    // A lang::Language, or -1 until the player picks one on first start.
    int language = -1;
    // Indexes into highwayThemes and look::palettes().
    int highway = 0, palette = 0;
    bool rumble = true;
    bool hitRatings = true; // the PERFECT / GREAT / GOOD pop-up over the strike line
    // A song's video.webm behind the highway. Off by default: decoding video
    // is the heaviest thing the game can ask of the console.
    bool backgroundVideo = false;
    bool lyrics = true; // the sung line over the far end of the highway, for songs that chart one
    // Vocals: how late the microphone hears the singer (calibrated like the
    // audio offset), how quiet a voice still counts (0 low to 2 high), how
    // loud the song's own singer stays while you sing (0 off, 1 quiet,
    // 2 full; only songs with a separate vocals stem), and which input.
    double micMs = 0;
    int micSensitivity = 1, originalVocals = 2;
    std::string micDevice;
    // The boost, in dB, for each kind of input (MicInput): a USB microphone
    // can be far quieter than a headset on the jack.
    std::array<int, MicInputs> micBoost{};
    float micGate() const {
        static constexpr float gates[3] = {-48, -55, -62};
        return gates[std::clamp(micSensitivity, 0, 2)];
    }
    void load(const fs::path &path) {
        std::ifstream f(path);
        std::string line;
        // Clamped as a double first: converting an out-of-range double to int
        // is undefined, and a damaged file must not be able to trigger that.
        auto whole = [](double v, int lo, int hi) { return int(std::clamp(v, double(lo), double(hi))); };
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back(); // a file edited on Windows
            std::istringstream in(line);
            std::string k;
            if (!(in >> k))
                continue;
            if (k == "last_song") {
                // A folder name, spaces and all: the rest of the line.
                std::getline(in >> std::ws, lastSong);
                continue;
            }
            if (k == "mic_device") {
                std::getline(in >> std::ws, micDevice);
#ifdef __SWITCH__
                if (micDevice != "usb" && micDevice != "headset")
                    micDevice.clear(); // automatic
#endif
                continue;
            }
            double v;
            if (!(in >> v) || !std::isfinite(v))
                continue;
            if (k == "language")
                language = whole(v, 0, lang::Count - 1);
            if (k == "highway")
                highway = whole(v, 0, 99); // clamped to the real lists after loading
            if (k == "palette")
                palette = whole(v, 0, 99);
            if (k == "lefty")
                lefty = v != 0;
            if (k == "timing_overlay")
                timingOverlay = v != 0;
            if (k == "hit_ratings")
                hitRatings = v != 0;
            if (k == "rumble")
                rumble = v != 0;
            if (k == "film_grain")
                filmGrain = v != 0;
            if (k == "background_video")
                backgroundVideo = v != 0;
            if (k == "lyrics")
                lyrics = v != 0;
            if (k == "stage")
                stage = v != 0;
            if (k == "sort_mode")
                sortMode = whole(v, 0, 2);
            if (k == "hit_window")
                hitWindow = whole(v, 0, 2);
            if (k == "music_volume")
                musicVolume = whole(v, 0, 10);
            if (k == "sfx_volume")
                sfxVolume = whole(v, 0, 10);
            if (k == "audio_ms")
                audioMs = std::clamp(v, -500.0, 500.0);
            if (k == "video_ms")
                videoMs = std::clamp(v, -500.0, 500.0);
            if (k == "travel")
                travel = std::clamp(v, 0.75, 3.0);
            if (k == "wii_guitar")
                wiiGuitar = v != 0;
            if (k == "gamepad")
                gamepad = v != 0;
            if (k == "no_fail")
                noFail = v != 0;
            if (k == "part")
                part = whole(v, 0, 8); // Guitar, Bass, Rhythm, Co-op, Keys, Vocals, Harmony 1-3
            if (k == "mic_ms")
                micMs = std::clamp(v, -500.0, 500.0);
            if (k == "mic_sensitivity")
                micSensitivity = whole(v, 0, 2);
            if (k == "original_vocals")
                originalVocals = whole(v, 0, 2);
            for (int i = 0; i < MicInputs; ++i)
                if (k == std::string("mic_boost_") + micBoostKeys[i])
                    micBoost[size_t(i)] = clampBoost(whole(v, 0, micBoostMax));
            if (k == "difficulty")
                difficulty = whole(v, 0, 3);
            // Checked as a whole below: a damaged layout goes back to its default.
            for (auto [prefix, c] : {std::pair{"", &pad}, std::pair{"guitar_", &guitar}}) {
                if (v < 0 || v > 33 || int(v) != v)
                    break;
                for (int i = 0; i < 5; ++i)
                    if (k == prefix + std::string("fret") + std::to_string(i))
                        c->frets[size_t(i)] = int(v);
                if (k == prefix + std::string("star"))
                    c->star = int(v);
                if (k == prefix + std::string("open"))
                    c->open = int(v);
            }
        }
        if (!controlsValid(pad))
            pad = Settings{}.pad;
        if (!controlsValid(guitar))
            guitar = Settings{}.guitar;
    }
    void save(const fs::path &path) {
        std::ofstream f(path);
        if (!f)
            throw std::runtime_error("Cannot save settings: " + path.string());
        f << "audio_ms " << audioMs << "\nvideo_ms " << videoMs << "\ntravel " << travel << "\ngamepad "
          << gamepad << "\nwii_guitar " << wiiGuitar << "\nno_fail " << noFail << "\npart " << part
          << "\ndifficulty " << difficulty << "\nlefty " << lefty << "\ntiming_overlay " << timingOverlay
          << "\nfilm_grain " << filmGrain << "\nstage " << stage
          << "\nsort_mode " << sortMode << "\nhit_window " << hitWindow << "\nmusic_volume " << musicVolume
          << "\nsfx_volume " << sfxVolume << "\nhighway " << highway << "\npalette " << palette << "\nrumble " << rumble
          << "\nhit_ratings " << hitRatings << "\nbackground_video " << backgroundVideo << "\nlyrics " << lyrics
          << "\nmic_ms " << micMs << "\nmic_sensitivity " << micSensitivity << "\noriginal_vocals " << originalVocals
          << '\n';
        if (!micDevice.empty())
            f << "mic_device " << micDevice << '\n';
        for (int i = 0; i < MicInputs; ++i)
            f << "mic_boost_" << micBoostKeys[i] << ' ' << micBoost[size_t(i)] << '\n';
        if (language >= 0)
            f << "language " << language << '\n';
        if (!lastSong.empty())
            f << "last_song " << lastSong << '\n';
        for (auto [prefix, c] : {std::pair{"", &pad}, std::pair{"guitar_", &guitar}}) {
            for (int i = 0; i < 5; ++i)
                f << prefix << "fret" << i << ' ' << c->frets[size_t(i)] << '\n';
            f << prefix << "star " << c->star << '\n' << prefix << "open " << c->open << '\n';
        }
    }
};
std::string bindingName(int n) {
#ifdef __SWITCH__
    if (n == 0)
        return "B";
    if (n == 1)
        return "A";
    if (n == 2)
        return "Y";
    if (n == 3)
        return "X";
    if (n == 9)
        return "L";
    if (n == 10)
        return "R";
    if (n == 32)
        return "ZL";
    if (n == 33)
        return "ZR";
#else
    if (n == 0)
        return "SOUTH";
    if (n == 1)
        return "EAST";
    if (n == 2)
        return "WEST";
    if (n == 3)
        return "NORTH";
    if (n == 9)
        return "LB";
    if (n == 10)
        return "RB";
    if (n == 32)
        return "LT";
    if (n == 33)
        return "RT";
#endif
    if (n == 4)
        return "MINUS";
    if (n == 7)
        return "LS";
    if (n == 8)
        return "RS";
    if (n == 11)
        return "UP";
    if (n == 12)
        return "DOWN";
    if (n == 13)
        return "LEFT";
    if (n == 14)
        return "RIGHT";
    return "BTN " + std::to_string(n);
}
class Controller {
  public:
    // Player one is index 0 everywhere. Two to four only exist docked.
    static constexpr size_t maxPlayers = 4;

  private:
    SDL_GameController *pad[maxPlayers] = {};
#ifdef __SWITCH__
    // Buttons are sampled on their own thread about once a millisecond, so a
    // press is timed when it arrives rather than rounded to the next frame
    // (up to 16.7 ms late). The controller's own report rate still applies.
    struct Snapshot {
        // Player one is index 0 and keeps the handheld pad, so single player is
        // untouched by multiplayer existing. Two to four are docked-only.
        uint64_t standard[maxPlayers] = {};
        bool standardOn[maxPlayers] = {};
        uint32_t standardStyle[maxPlayers] = {};
        uint64_t guitar = 0;
        bool guitarOn = false;
        uint32_t guitarStyle = 0;
        // Whammy sources: each pad's further-pushed stick, and the guitar's bar,
        // which the MissionControl patch sends as right stick X. Both 0 to 1.
        float standardStick[maxPlayers] = {}, guitarWhammy = 0;
    };
    PadState nx[maxPlayers]{}, nxGuitar{};
    std::thread poller;
    std::atomic<bool> stopping{false};
    std::mutex mutex;
    Snapshot snap;
    // Earliest press per player not yet handed to a frame. One shared stamp
    // would hand player one's press time to player two's judgement and put
    // every one of their notes off by however far apart the two presses were.
    double pressAt[maxPlayers];
    bool guitarInput = false, guitarConnected = false;
    static double seconds() { return double(SDL_GetPerformanceCounter()) / SDL_GetPerformanceFrequency(); }
    void poll() {
        // The buttons the game reads; stick directions are left out so a
        // drifting stick cannot stamp a press that never happened.
        const uint64_t watched = HidNpadButton_A | HidNpadButton_B | HidNpadButton_X | HidNpadButton_Y |
                                 HidNpadButton_L | HidNpadButton_R | HidNpadButton_ZL | HidNpadButton_ZR |
                                 HidNpadButton_Plus | HidNpadButton_Minus | HidNpadButton_Up | HidNpadButton_Down |
                                 HidNpadButton_Left | HidNpadButton_Right | HidNpadButton_StickL | HidNpadButton_StickR;
        // Off the main thread's core; the audio mixer prefers core 2, so try 1 first.
        // One step above the main thread, so background work sharing the core
        // (chart loads, scans) can never keep it from sampling the buttons,
        // even if lowering that work's own priority did not take.
        svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2B);
        u64 cores = 0;
        if (R_SUCCEEDED(svcGetInfo(&cores, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0)))
            for (int core : {1, 2})
                if (cores & BIT(core)) {
                    svcSetThreadCoreMask(threadGetCurHandle(), core, u32(BIT(core)));
                    break;
                }
        uint64_t previous[maxPlayers] = {};
        while (!stopping) {
            for (size_t p = 0; p < maxPlayers; ++p)
                padUpdate(&nx[p]);
            padUpdate(&nxGuitar);
            Snapshot s;
            for (size_t p = 0; p < maxPlayers; ++p) {
                s.standard[p] = padGetButtons(&nx[p]);
                s.standardOn[p] = padIsConnected(&nx[p]);
                s.standardStyle[p] = padGetStyleSet(&nx[p]);
            }
            s.guitar = padGetButtons(&nxGuitar);
            s.guitarOn = padIsConnected(&nxGuitar);
            s.guitarStyle = padGetStyleSet(&nxGuitar);
            auto deflection = [](HidAnalogStickState st) {
                return std::min(1.0f, std::hypot(float(st.x), float(st.y)) / JOYSTICK_MAX);
            };
            for (size_t p = 0; p < maxPlayers; ++p)
                s.standardStick[p] = std::max(deflection(padGetStickPos(&nx[p], 0)), deflection(padGetStickPos(&nx[p], 1)));
            s.guitarWhammy = std::clamp(float(padGetStickPos(&nxGuitar, 1).x) / JOYSTICK_MAX, 0.0f, 1.0f);
            // Each player is stamped from their own rising edge. The separate No1
            // guitar pad is player one's, so it is folded into that pad alone.
            bool rising[maxPlayers];
            for (size_t p = 0; p < maxPlayers; ++p) {
                const uint64_t down = (s.standard[p] | (p == 0 ? s.guitar : 0)) & watched;
                rising[p] = (down & ~previous[p]) != 0;
                previous[p] = down;
            }
            const double t = seconds();
            {
                std::lock_guard<std::mutex> lock(mutex);
                snap = s;
                for (size_t p = 0; p < maxPlayers; ++p)
                    if (rising[p] && pressAt[p] < 0)
                        pressAt[p] = t;
            }
            svcSleepThread(1'000'000);
        }
    }
    // Rumble. On the console each controller layout has its own vibration
    // handles; a pulse goes to whichever layouts are connected.
    HidVibrationDeviceHandle handheldMotors[2]{}, dualMotors[2]{}, proMotors[1]{};
    bool motors = false;
    void vibrate(float low, float high) {
        const uint32_t style = [&] {
            std::lock_guard<std::mutex> lock(mutex);
            return snap.standardStyle[0] | snap.guitarStyle; // rumble is player one's
        }();
        HidVibrationValue v[2];
        for (auto &x : v)
            x = {low, 160, high, 320};
        if (style & HidNpadStyleTag_NpadHandheld)
            hidSendVibrationValues(handheldMotors, v, 2);
        if (style & HidNpadStyleTag_NpadJoyDual)
            hidSendVibrationValues(dualMotors, v, 2);
        if (style & HidNpadStyleTag_NpadFullKey)
            hidSendVibrationValues(proMotors, v, 1);
    }
#endif
    double rumbleUntil = 0;

  public:
    Controller() {
#ifdef __SWITCH__
        for (size_t p = 0; p < maxPlayers; ++p)
            pressAt[p] = -1;
        padConfigureInput(maxPlayers, HidNpadStyleSet_NpadStandard);
        // Player one keeps the default pad, which is handheld *and* No1, so
        // single player still works undocked exactly as before. The rest are
        // explicit controller ids, which only report when docked pads exist.
        padInitializeDefault(&nx[0]);
        static constexpr HidNpadIdType ids[] = {HidNpadIdType_No2, HidNpadIdType_No3, HidNpadIdType_No4};
        for (size_t p = 1; p < maxPlayers; ++p)
            padInitialize(&nx[p], ids[p - 1]);
        padInitialize(&nxGuitar, HidNpadIdType_No1);
        motors = R_SUCCEEDED(hidInitializeVibrationDevices(handheldMotors, 2, HidNpadIdType_Handheld,
                                                           HidNpadStyleTag_NpadHandheld));
        motors = R_SUCCEEDED(hidInitializeVibrationDevices(dualMotors, 2, HidNpadIdType_No1,
                                                           HidNpadStyleTag_NpadJoyDual)) || motors;
        motors = R_SUCCEEDED(hidInitializeVibrationDevices(proMotors, 1, HidNpadIdType_No1,
                                                           HidNpadStyleTag_NpadFullKey)) || motors;
        poller = std::thread([this] { poll(); });
#else
        connect();
#endif
    }
    ~Controller() { close(); }
    // Released before SDL_Quit so no SDL object outlives the library.
    void close() {
#ifdef __SWITCH__
        stopping = true;
        if (poller.joinable())
            poller.join();
#endif
        for (size_t p = 0; p < maxPlayers; ++p) {
            if (pad[p])
                SDL_GameControllerClose(pad[p]);
            pad[p] = nullptr;
        }
    }
    void connect() {
#ifndef __SWITCH__
        // Desktop opens up to four pads in joystick order, so split-screen can
        // be developed and played without a console.
        bool live = true;
        for (size_t p = 0; p < maxPlayers; ++p)
            if (!pad[p] || !SDL_GameControllerGetAttached(pad[p]))
                live = false;
        if (live)
            return;
        for (size_t p = 0; p < maxPlayers; ++p) {
            if (pad[p] && !SDL_GameControllerGetAttached(pad[p])) {
                SDL_GameControllerClose(pad[p]);
                pad[p] = nullptr;
            }
        }
        size_t slot = 0;
        for (int i = 0; i < SDL_NumJoysticks() && slot < maxPlayers; ++i) {
            if (!SDL_IsGameController(i))
                continue;
            while (slot < maxPlayers && pad[slot])
                ++slot;
            if (slot >= maxPlayers)
                break;
            SDL_JoystickID want = SDL_JoystickGetDeviceInstanceID(i);
            bool already = false;
            for (size_t p = 0; p < maxPlayers; ++p)
                if (pad[p] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad[p])) == want)
                    already = true;
            if (!already)
                pad[slot] = SDL_GameControllerOpen(i);
        }
#endif
    }
    // A buzz of `strength` (0 to 1) for `seconds`; update() ends it.
    void rumble(float strength, double seconds) {
        const double t = double(SDL_GetPerformanceCounter()) / SDL_GetPerformanceFrequency();
        rumbleUntil = t + seconds;
#ifdef __SWITCH__
        if (motors)
            vibrate(strength * .6f, strength);
#else
        if (pad[0])
            SDL_GameControllerRumble(pad[0], Uint16(strength * .6f * 0xffff), Uint16(strength * 0xffff),
                                     Uint32(seconds * 1000));
#endif
    }
    // Stops a finished buzz. Call once a frame.
    void updateRumble() {
        if (rumbleUntil <= 0)
            return;
        const double t = double(SDL_GetPerformanceCounter()) / SDL_GetPerformanceFrequency();
        if (t < rumbleUntil)
            return;
        rumbleUntil = 0;
#ifdef __SWITCH__
        if (motors)
            vibrate(0, 0);
#endif
    }
    // Live view of both input sources for the controller test panel.
    struct Probe {
        bool standard = false, guitar = false;
        uint32_t standardStyle = 0, guitarStyle = 0;
        uint64_t standardRaw = 0, guitarRaw = 0;
        std::string name;
    };
    Probe probe() {
        Probe p;
#ifdef __SWITCH__
        Snapshot s;
        {
            std::lock_guard<std::mutex> lock(mutex);
            s = snap;
        }
        p.standard = s.standardOn[0], p.guitar = s.guitarOn;
        p.standardStyle = s.standardStyle[0], p.guitarStyle = s.guitarStyle;
        p.standardRaw = s.standard[0], p.guitarRaw = s.guitar;
        p.name = p.guitar ? "player one npad" : "no player-one controller";
#else
        connect();
        p.standard = pad[0] != nullptr;
        p.name = pad[0] ? SDL_GameControllerName(pad[0]) : tr("no controller");
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; ++b)
            if (pad[0] && SDL_GameControllerGetButton(pad[0], SDL_GameControllerButton(b)))
                p.standardRaw |= bit(b);
#endif
        return p;
    }
    bool connected(size_t player = 0) {
#ifdef __SWITCH__
        std::lock_guard<std::mutex> lock(mutex);
        if (player == 0 && guitarInput)
            return snap.guitarOn;
        return player < maxPlayers && snap.standardOn[player];
#else
        return player < maxPlayers && pad[player] && SDL_GameControllerGetAttached(pad[player]);
#endif
    }
    // How many players have a pad reporting right now. The lobby uses this to
    // say what it is waiting for rather than silently refusing to start.
    size_t attached() {
        size_t n = 0;
        for (size_t p = 0; p < maxPlayers; ++p)
            if (connected(p))
                ++n;
        return n;
    }
    // `pressedAt` receives when this frame's earliest new press arrived, on the
    // now() clock, or stays negative when the input layer cannot say.
    // `whammy` receives the whammy bar or stick position, 0 at rest to 1.
    uint64_t read(bool wiiGuitar, bool playing, double *pressedAt = nullptr, size_t player = 0,
                  float *whammy = nullptr) {
        uint64_t out = 0;
        if (player >= maxPlayers) {
            if (pressedAt)
                *pressedAt = -1;
            return 0;
        }
#ifdef __SWITCH__
        Snapshot s;
        {
            // Buttons and the press stamp are taken together, so a press can
            // never land in one frame's buttons and the next frame's stamp.
            std::lock_guard<std::mutex> lock(mutex);
            s = snap;
            if (pressedAt)
                *pressedAt = pressAt[player];
            pressAt[player] = -1;
        }
        // Player one's guitar is read through its own No1 pad so it can be
        // isolated from the handheld controls. A guitar on seats two to four is
        // simply that seat's pad, and its buttons arrive through `standard`.
        const bool guitarHere = wiiGuitar && player == 0;
        guitarConnected = s.guitarOn;
        if (player == 0)
            guitarInput = exclusiveGuitarInput(guitarHere, playing, guitarConnected);
        if (whammy)
            *whammy = player == 0 && guitarInput ? s.guitarWhammy : s.standardStick[player];
        // Plus and Minus always answer from the normal controller.
        auto h = controllerButtons(guitarHere, playing, guitarConnected, s.standard[player],
                                   player == 0 ? s.guitar : 0,
                                   HidNpadButton_Plus | HidNpadButton_Minus);
        const std::pair<uint64_t, int> map[] = {
            {HidNpadButton_B, 0},      {HidNpadButton_A, 1},      {HidNpadButton_Y, 2},
            {HidNpadButton_X, 3},      {HidNpadButton_Minus, 4},  {HidNpadButton_Plus, 6},
            {HidNpadButton_StickL, 7}, {HidNpadButton_StickR, 8}, {HidNpadButton_L, 9},
            {HidNpadButton_R, 10},     {HidNpadButton_Up, 11},    {HidNpadButton_Down, 12},
            {HidNpadButton_Left, 13},  {HidNpadButton_Right, 14}, {HidNpadButton_ZL, 32},
            {HidNpadButton_ZR, 33}};
        for (auto [mask, b] : map)
            if (h & mask)
                out |= bit(b);
#else
        (void)wiiGuitar;
        (void)playing;
        if (pressedAt)
            *pressedAt = -1; // desktop presses are stamped from SDL events instead
        connect();
        if (whammy) {
            *whammy = 0;
            if (auto *p = pad[player])
                for (auto [x, y] : {std::pair{SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY},
                                    std::pair{SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY}})
                    *whammy = std::max(*whammy, std::min(1.0f, std::hypot(float(SDL_GameControllerGetAxis(p, x)),
                                                                         float(SDL_GameControllerGetAxis(p, y))) /
                                                                  32767.0f));
        }
        if (auto *p = pad[player]) {
            for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; ++b)
                if (SDL_GameControllerGetButton(p, SDL_GameControllerButton(b)))
                    out |= bit(b);
            if (SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000)
                out |= bit(32);
            if (SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000)
                out |= bit(33);
        }
#endif
        return out;
    }
};
using Entry = LibraryEntry;
// A song read off the SD card away from the main thread: the parsed chart and
// the decoded cover, ready to install if the cursor is still on it.
struct Loaded {
    fs::path folder;
    std::unique_ptr<Song> song;
    std::string error;
    look::Image art;
};
// Where a song's preview starts: song.ini's preview_start_time, or 30% in,
// and never so late that less than ten seconds are left.
double previewPoint(const Song &song) {
    double at = song.duration * .3;
    if (auto it = song.metadata.find("preview_start_time"); it != song.metadata.end())
        try {
            if (const double ms = std::stod(it->second); ms > 0)
                at = ms / 1000;
        } catch (const std::exception &) {
        }
    return std::clamp(at, 0.0, std::max(0.0, song.duration - 10));
}
Loaded loadEntry(fs::path folder) {
    Loaded l;
    l.folder = std::move(folder);
    // The cover decodes on the other spare core while this thread parses the chart.
    auto art = std::async(std::launch::async, [folder = l.folder] {
        runInBackground();
        return look::decodeArtwork(folder);
    });
    try {
        l.song = std::make_unique<Song>(loadSong(l.folder));
    } catch (const std::exception &e) {
        // The list only peeked at metadata, so real problems surface here.
        l.error = e.what();
    }
    l.art = art.get();
    return l;
}
double longestSustain = 0;
std::string plainTitle(const std::string &s) {
    std::string result;
    bool tag = false;
    for (char c : s) {
        if (c == '<') tag = true;
        else if (c == '>') tag = false;
        else if (!tag) result += c;
    }
    return result;
}
double now() { return double(SDL_GetPerformanceCounter()) / SDL_GetPerformanceFrequency(); }
#ifdef __SWITCH__
// The system keyboard. Blocks until the player closes it; false on cancel.
bool askText(const char *guide, std::string &text) {
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0)))
        return false;
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetGuideText(&kbd, guide);
    swkbdConfigSetInitialText(&kbd, text.c_str());
    swkbdConfigSetStringLenMax(&kbd, 100);
    char out[512] = {};
    const Result rc = swkbdShow(&kbd, out, sizeof out);
    swkbdClose(&kbd);
    if (R_FAILED(rc))
        return false;
    text = out;
    return true;
}
#endif
// 1 right after an event, easing to 0 over `life` seconds; 0 before it happened.
float decay(double age, double life) {
    if (age < 0 || age > life)
        return 0;
    const float t = float(1 - age / life);
    return t * t;
}

// Highway looks the player can pick. Everything but the gems and fret buttons,
// which follow the note colour palette instead.
struct HighwayTheme {
    const char *name; // English; translated for display
    look::Board surface;
    SDL_Color surfaceNear, surfaceFar; // multiplied over the surface texture
    SDL_Color laneLine, beatLine;      // beat lines take their alpha from depth
    float beatWidth;
    SDL_Color railHot, railFar, haze, strike;
    int effects = 0; // HighwayEffect flags
};
enum HighwayEffect {
    Strings = 1,   // lane lines drawn as guitar strings
    Inlays = 2,    // pearl dots every four beats
    Sun = 4,       // a striped retro sun on the horizon
    Glow = 8,      // neon lane and beat lines
    Hazard = 16,   // rails painted in scrolling stripes of railHot and railFar
    Embers = 32,   // sparks drifting up the board
    Lightning = 64, // the odd bolt striking down the board
    Bold = 128      // beat lines strong enough to read on a busy surface
};
const std::array<HighwayTheme, 13> highwayThemes = {
    HighwayTheme{"GRIP TAPE", look::Board::GripTape, {255, 255, 255, 255}, {255, 255, 255, 255}, {120, 130, 150, 40},
                 {150, 160, 180, 255}, 1, {228, 230, 240, 255}, {62, 66, 78, 255}, {7, 8, 11, 255}, {255, 170, 70, 255}},
    // A guitar neck: rosewood, nickel frets on the beats, strings between the
    // lanes, pearl inlays and bone binding.
    HighwayTheme{"ROSEWOOD", look::Board::Rosewood, {255, 255, 255, 255}, {200, 190, 180, 255}, {210, 206, 196, 70},
                 {214, 216, 224, 255}, 3, {238, 228, 204, 255}, {92, 80, 64, 255}, {10, 6, 5, 255}, {255, 190, 110, 255},
                 Strings | Inlays},
    HighwayTheme{"SYNTHWAVE", look::Board::Synthwave, {255, 255, 255, 255}, {255, 200, 255, 255}, {255, 60, 210, 120},
                 {60, 225, 255, 255}, 2, {255, 70, 210, 255}, {70, 20, 90, 255}, {12, 4, 22, 255}, {255, 80, 210, 255},
                 Sun | Glow},
    // Tinted down from the texture's near-white, so the lines and gems still
    // stand out against it.
    HighwayTheme{"PASTEL DREAM", look::Board::Pastel, {226, 212, 238, 255}, {188, 172, 216, 255}, {150, 118, 196, 130},
                 {236, 128, 184, 255}, 2, {255, 214, 234, 255}, {150, 130, 176, 255}, {34, 26, 46, 255},
                 {255, 176, 214, 255}},
    HighwayTheme{"HELLFIRE", look::Board::Hellfire, {255, 255, 255, 255}, {170, 120, 110, 255}, {255, 90, 20, 70},
                 {255, 120, 30, 255}, 2, {255, 90, 10, 255}, {70, 10, 4, 255}, {20, 4, 2, 255}, {255, 110, 20, 255},
                 Glow | Embers},
    HighwayTheme{"DIAMOND PLATE", look::Board::DiamondPlate, {255, 255, 255, 255}, {170, 174, 186, 255},
                 {20, 20, 24, 110}, {30, 30, 34, 255}, 3, {255, 206, 0, 255}, {24, 24, 26, 255}, {8, 8, 10, 255},
                 {255, 206, 60, 255}, Hazard | Bold},
    HighwayTheme{"CARBON FIBER", look::Board::CarbonFiber, {255, 255, 255, 255}, {190, 190, 200, 255},
                 {220, 30, 40, 90}, {230, 36, 46, 255}, 2, {240, 36, 44, 255}, {60, 8, 10, 255}, {6, 6, 8, 255},
                 {255, 60, 60, 255}, Bold},
    HighwayTheme{"THUNDERSTORM", look::Board::Thunderstorm, {255, 255, 255, 255}, {170, 180, 210, 255},
                 {120, 190, 255, 90}, {140, 210, 255, 255}, 2, {170, 220, 255, 255}, {30, 40, 70, 255}, {6, 8, 16, 255},
                 {150, 210, 255, 255}, Glow | Lightning},
    HighwayTheme{"TOXIC WASTE", look::Board::ToxicWaste, {170, 190, 160, 255}, {120, 150, 110, 255},
                 {110, 255, 40, 90}, {150, 255, 60, 255}, 2, {230, 255, 0, 255}, {20, 20, 16, 255}, {4, 12, 4, 255},
                 {140, 255, 40, 255}, Glow | Hazard},
    HighwayTheme{"ZEBRA", look::Board::Zebra, {196, 196, 196, 255}, {140, 140, 140, 255}, {255, 40, 150, 110},
                 {255, 40, 150, 255}, 2, {255, 60, 170, 255}, {40, 10, 30, 255}, {6, 6, 6, 255}, {255, 80, 180, 255},
                 Bold},
    HighwayTheme{"CHECKERBOARD", look::Board::Checkerboard, {255, 255, 255, 255}, {160, 160, 160, 255},
                 {230, 20, 30, 110}, {230, 20, 30, 255}, 2, {240, 240, 236, 255}, {16, 16, 18, 255}, {6, 6, 7, 255},
                 {255, 60, 60, 255}, Hazard | Bold},
    HighwayTheme{"NEBULA", look::Board::Nebula, {255, 255, 255, 255}, {200, 190, 255, 255}, {170, 120, 255, 90},
                 {120, 200, 255, 255}, 2, {200, 150, 255, 255}, {40, 20, 70, 255}, {4, 3, 10, 255}, {180, 130, 255, 255},
                 Glow},
    HighwayTheme{"FROSTBITE", look::Board::Frostbite, {196, 210, 226, 255}, {130, 156, 186, 255}, {255, 255, 255, 110},
                 {220, 245, 255, 255}, 2, {236, 250, 255, 255}, {60, 100, 140, 255}, {4, 10, 20, 255},
                 {160, 230, 255, 255}, Glow},
};

// The highway: a strip of grip tape running off into the dark, chrome rails with
// a flame job at the near end, and bolted fret buttons on the player's edge.
// How much of the 1280x720 frame the board claims. Single player leaves room
// down both sides for its full HUD; a split-screen pane is a quarter or a half
// of the screen, so there the board has to take much more of its own frame or
// it reads as a narrow ribbon floating in the middle of nothing.
// (Named apart from look::Board, which picks the highway's surface.)
struct BoardShape {
    float top = 150, bottom = 600, edge = 664, nearWidth = 580, farWidth = 330;
};
// The same board stretched for split-screen. The taper is kept roughly in
// proportion (farWidth/nearWidth stays near .57) so notes in the distance
// spread the same way they do in single player.
constexpr BoardShape splitBoard{112, 636, 692, 830, 476};

void highway(const Song &song, const Session &session, const Settings &settings, double time, uint8_t held,
             double ui, const BoardShape &shape = BoardShape{}) {
    // farWidth sets how hard the board foreshortens. At 236 the far half of the
    // lookahead was crushed into the top ~29% of the highway, so any fast run
    // arrived as an unreadable blob; 330 spreads that to ~36% while keeping the
    // board tapered.
    const float top = shape.top, bottom = shape.bottom, edge = shape.edge, nearWidth = shape.nearWidth,
                farWidth = shape.farWidth;
    const float k = nearWidth / farWidth - 1;
    const bool power = session.powerActive;
    auto width = [&](float y) { return farWidth + (y - top) / (bottom - top) * (nearWidth - farWidth); };
    // Lefty flip mirrors the lanes here, so everything placed by lane follows.
    auto xx = [&](float lane, float y) {
        if (settings.lefty)
            lane = 5 - lane;
        return 640 + (lane / 5 - .5f) * width(y);
    };
    // Project onto the tilted plane that width() describes, so notes keep pace
    // with the surface: slow in the distance, faster as they approach.
    auto yy = [&](double noteTime) {
        float z = std::max(float((noteTime - time) / settings.travel), -.9f / k);
        return top + (bottom - top) * (1 - z) / (1 + k * z);
    };
    auto zAt = [&](float y) {
        float r = (y - top) / (bottom - top);
        return (1 - r) / (1 + r * k);
    };
    auto corners = [&](float y0, float y1) {
        return std::array<SDL_FPoint, 4>{SDL_FPoint{xx(0, y0), y0}, {xx(5, y0), y0}, {xx(5, y1), y1}, {xx(0, y1), y1}};
    };
    const HighwayTheme &theme = highwayThemes[size_t(std::clamp(settings.highway, 0, int(highwayThemes.size()) - 1))];
    // The sun rises above the board's far end; a split-screen board reaches
    // nearly to the top of its pane, which leaves it no sky to rise in.
    if ((theme.effects & Sun) && top >= BoardShape{}.top) {
        // Behind the board: the board's far end sits across the sun's lower half.
        glow(640, top - 30, 900, 320, alpha({255, 60, 190, 255}, .35f));
        // Set high enough that its striped lower part clears the horizon.
        const float r = 104, cy = top - 58;
        const int bands = 52;
        for (int b = 0; b < bands; ++b) {
            const float y0 = cy - r + 2 * r * b / bands, y1 = cy - r + 2 * r * (b + 1) / bands;
            if (y0 >= top)
                break; // behind the board from here
            // Every fourth band below the middle is cut out, the cuts widening
            // toward the horizon.
            const float below = (y0 - cy) / r;
            if (below > 0 && b % 4 == 3)
                continue;
            if (below > .5f && b % 4 == 2)
                continue;
            const float mid = (y0 + y1) / 2, half = std::sqrt(std::max(0.0f, r * r - (mid - cy) * (mid - cy)));
            rect(640 - half, y0, half * 2, std::min(y1, top) - y0,
                 mix({255, 220, 96, 255}, {255, 56, 170, 255}, float(b) / (bands - 1)));
        }
    }
    auto surfaceTint = [&](float y) {
        const SDL_Color c = mix(theme.surfaceFar, theme.surfaceNear, (y - top) / (edge - top));
        return power ? mix(c, SDL_Color{150, 200, 255, 255}, .6f) : c;
    };

    // The surface scrolls with the notes, so the whole board moves as one.
    const float period = float(settings.travel) * .4f;
    const int strips = 30;
    for (int i = 0; i < strips; ++i) {
        float y0 = top + (edge - top) * i / strips, y1 = top + (edge - top) * (i + 1) / strips;
        float v0 = float((time + zAt(y0) * settings.travel) / period), v1 = float((time + zAt(y1) * settings.travel) / period);
        float base = std::floor(v0);
        if (std::floor(v1) != base && v0 - v1 > .0001f) {
            // Split the strip where the texture wraps; SDL cannot repeat UVs.
            float cut = std::clamp((v0 - base) / (v0 - v1), 0.0f, 1.0f);
            float ym = y0 + (y1 - y0) * cut;
            board(theme.surface, corners(y0, ym), v0 - base, 0, surfaceTint(y0));
            board(theme.surface, corners(ym, y1), 1, v1 - base + 1, surfaceTint(ym));
        } else
            board(theme.surface, corners(y0, y1), v0 - base, v1 - base, surfaceTint(y0));
    }
    // Lane separators and beat lines stop short of the fret buttons.
    const float fretZone = bottom - 54;
    double firstBeat = std::max(0.0, std::floor(song.tickAt(time) / song.resolution));
    const bool glowing = theme.effects & Glow;
    const bool inlays = theme.effects & Inlays, strings = theme.effects & Strings;
    for (int i = 0; i < 48; ++i) {
        const double beat = firstBeat + i;
        float y = yy(song.seconds(Tick(beat * song.resolution)));
        if (y < top)
            break;
        // Pearl inlays sit between frets, every fourth one, as on a real neck.
        if (inlays && int(beat) % 4 == 2) {
            const float yi = yy(song.seconds(Tick((beat + .5) * song.resolution)));
            if (yi > top && yi < fretZone) {
                const float r = width(yi) * .022f, depth = (yi - top) / (bottom - top);
                disc(640, yi, r, r * (.55f + .3f * depth), {244, 240, 232, 255}, {196, 190, 180, 255}, 24);
            }
        }
        if (y > fretZone)
            continue;
        float fade = (y - top) / (fretZone - top);
        const float w = theme.beatWidth * (1 + fade);
        if (glowing)
            thickLine(xx(0, y), y, xx(5, y), y, w * 3, alpha(theme.beatLine, .04f + .1f * fade));
        thickLine(xx(0, y), y, xx(5, y), y, w, alpha(theme.beatLine, float(14 + 40 * fade) / 255 * (theme.effects & (Inlays | Bold) ? 4 : 1)));
        if (inlays) // a fret catches the light along its top edge
            thickLine(xx(0, y), y - w * .4f, xx(5, y), y - w * .4f, w * .35f, {255, 255, 255, Uint8(40 + 90 * fade)});
    }
    for (int lane = 1; lane < 5; ++lane) {
        if (glowing)
            thickLine(xx(float(lane), top), top, xx(float(lane), fretZone), fretZone, 6, alpha(theme.laneLine, .25f));
        thickLine(xx(float(lane), top), top, xx(float(lane), fretZone), fretZone, strings ? 2.0f : 1.5f,
                  theme.laneLine);
        if (strings) // wound strings: a bright core over the dark line
            thickLine(xx(float(lane), top), top, xx(float(lane), fretZone), fretZone, .8f, {255, 250, 240, 110});
    }
    // Side rails: chrome with a flame job on the near end, or the theme's own.
    for (int side = 0; side < 2; ++side) {
        float lane = side ? 5.0f : 0.0f, dir = xx(lane, top) > 640 ? 1.0f : -1.0f;
        SDL_Color hot = power ? ink::power : theme.railHot;
        SDL_Color far = theme.railFar;
        if (!power && session.activeSolo(time) >= 0) // solos light the rails blue, as in the originals
            hot = mix(hot, {70, 170, 255, 255}, .8f), far = mix(far, {20, 50, 110, 255}, .6f);
        if (theme.effects & Hazard) {
            // Painted warning stripes, scrolling with the board.
            const int segments = 48;
            for (int k = 0; k < segments; ++k) {
                const float ya = top + (edge - top) * k / segments, yb = top + (edge - top) * (k + 1) / segments;
                const float oa = 4 + 9 * (ya - top) / (edge - top), ob = 4 + 9 * (yb - top) / (edge - top);
                const double band = std::floor((time + zAt((ya + yb) / 2) * settings.travel) / (period * .25));
                const bool lit = (int64_t(band) % 2 + 2) % 2 == 0;
                const SDL_Color c = mix(lit ? hot : far, {0, 0, 0, 255}, .55f * (1 - (ya - top) / (edge - top)));
                quad({xx(lane, ya), ya}, {xx(lane, ya) + dir * oa, ya}, {xx(lane, yb) + dir * ob, yb}, {xx(lane, yb), yb}, c);
            }
        } else
            quad({xx(lane, top), top}, {xx(lane, top) + dir * 4, top}, {xx(lane, edge) + dir * 13, edge},
                 {xx(lane, edge), edge}, far, mix(far, {20, 20, 26, 255}, .6f), mix(hot, {30, 32, 40, 255}, .45f), hot);
    }
    // Darken the very front so the fret buttons read against the board.
    quad({xx(0, fretZone), fretZone}, {xx(5, fretZone), fretZone}, {xx(5, edge), edge}, {xx(0, edge), edge},
         {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 190}, {0, 0, 0, 190});

    const auto &notes = session.track->notes;
    // Reused every frame rather than allocated: the highway runs 60 times a
    // second and heap churn is the kind of cost that shows up as uneven frames.
    static std::vector<look::Fire> fires;
    fires.clear();
    // How recently each fret landed a hit, for the fret buttons' flash.
    std::array<float, 5> hitFlash{};
    auto begin = std::lower_bound(notes.begin(), notes.end(), time - longestSustain - .25,
                                  [](const Note &n, double t) { return n.time < t; });
    // Include long sustains even when their head is offscreen.
    for (auto it = begin; it != notes.end(); ++it) {
        const auto &n = *it;
        size_t idx = size_t(it - notes.begin());
        if (n.time > time + settings.travel)
            break;
        // Every note sits exactly where the projection puts it. Nudging far notes
        // apart for readability made them snap back into place mid-board.
        const float y = yy(n.time);
        const auto state = session.state[idx];
        if (state.skipped)
            continue; // before a practice loop: never drawn
        // Sustains: neon tubing that wavers while it is being held down.
        for (int l = 0; l < 6; ++l)
            if (n.mask & (1 << l)) {
                float tail = std::max(top, yy(n.end[l])), head = std::min(bottom, y);
                if (n.end[l] <= time || n.end[l] <= n.time || head <= tail)
                    continue;
                const bool holding = state.result == 1 && (state.held & (1 << l));
                // A whammied sustain bends harder; on a star phrase it glows
                // star-power blue while it fills the meter.
                const bool bending = holding && session.whammying(session.lastTime);
                const bool charging = bending && session.whammyable(idx);
                SDL_Color c = state.result < 0 ? SDL_Color{110, 112, 124, 255} : power ? ink::power : lanes[size_t(l)];
                if (charging)
                    c = mix(c, ink::power, .6f);
                float lane = l == 5 ? 2.5f : l + .5f;
                auto tube = [&](float scale, SDL_Color col) {
                    static std::vector<SDL_Vertex> v;
                    static std::vector<int> idxs;
                    v.clear(), idxs.clear();
                    const int steps = 18;
                    for (int j = 0; j <= steps; ++j) {
                        float ty = head + (tail - head) * j / steps;
                        float depth = (ty - top) / (bottom - top);
                        float sway = bending   ? std::sin(ty * .11f - float(ui) * 30) * 9 * depth
                                     : holding ? std::sin(ty * .07f - float(ui) * 16) * 4 * depth
                                               : 0;
                        float cx = xx(lane, ty) + sway, half = (2 + 6 * depth) * scale;
                        v.push_back({{cx - half, ty}, col, {0, 0}});
                        v.push_back({{cx + half, ty}, col, {0, 0}});
                        if (j < steps) {
                            int b = j * 2;
                            idxs.insert(idxs.end(), {b, b + 1, b + 2, b + 2, b + 1, b + 3});
                        }
                    }
                    look::mesh(nullptr, v, idxs);
                };
                tube(2.6f, alpha(c, state.result < 0 ? .12f : holding ? .4f : .28f));
                tube(1, alpha(c, state.result < 0 ? .45f : 1));
                if (state.result >= 0)
                    tube(.34f, {255, 255, 255, Uint8(holding ? 230 : 150)});
            }
        if (state.result < 0 && state.judgedAt >= 0 && time >= state.judgedAt && time - state.judgedAt < .25) {
            float fade = 1 - float((time - state.judgedAt) / .25);
            for (int l = 0; l < 6; ++l)
                if (n.mask & (1 << l)) {
                    float lane = l == 5 ? 2.5f : l + .5f;
                    look::glow(xx(lane, bottom), bottom, l == 5 ? width(bottom) : 150, 80, alpha(ink::blood, fade * .8f));
                }
        }
        if (state.result == 1 && state.judgedAt >= 0 && time >= state.judgedAt)
            for (int l = 0; l < 6; ++l) {
                if (!(n.mask & (1 << l)))
                    continue;
                // An open note lights the whole board, so it burns on every lane.
                const bool openNote = l == 5;
                const double age = time - state.judgedAt;
                const bool sustaining = (state.held & (1 << l)) && time < n.end[l] && n.end[l] > n.time;
                if (openNote && (age < .38 || sustaining)) {
                    float fade = sustaining ? .55f : 1 - float(age / .38);
                    look::glow(640, bottom - 6, width(bottom) * 1.1f, 120,
                               alpha(power ? ink::power : lanes[5], fade * .7f));
                }
                for (int slot = 0; slot < (openNote ? 5 : 1); ++slot) {
                    const int lane = openNote ? 5 : l;
                    const float x = xx((openNote ? slot : l) + .5f, bottom);
                    const auto seed = uint32_t(idx * 7 + slot + l);
                    const size_t fret = size_t(openNote ? slot : l);
                    hitFlash[fret] = std::max(hitFlash[fret], decay(age, .16));
                    if (age < .42)
                        fires.push_back({x, lane, age, false, seed, state.tier});
                    if (sustaining)
                        fires.push_back({x, lane, age, true, seed, 0});
                }
            }
        if (it < begin || state.result == 1 || y < top || y > edge)
            continue;
        // Gems are born centred on the far edge, so half of each one sits above
        // the haze. Fade them in over the first stretch of board instead.
        const float appear = std::clamp((y - top) / ((bottom - top) * .14f), 0.0f, 1.0f);
        if (n.mask == 32) {
            // Open notes: a lit bar across the whole board.
            float w = width(y) * .92f, h = 4 + 8 * (y - top) / (bottom - top);
            SDL_Color c = power ? ink::power : lanes[5];
            look::glow(640, y, w * 1.1f, h * 5, alpha(c, (state.result < 0 ? .2f : .55f) * appear));
            rect(640 - w / 2, y - h / 2, w, h, alpha(c, (state.result < 0 ? .35f : 1) * appear));
            rect(640 - w / 2, y - h / 2, w, h * .4f, {255, 255, 255, Uint8(120 * appear)});
            continue;
        }
        const bool hammer = n.kind != Kind::Strum;
        // Missing any note of a star phrase breaks it: the rest of its notes
        // turn back into ordinary gems, since the phrase can no longer pay out.
        const bool starNote = n.phrase >= 0 && !session.phraseFailed[size_t(n.phrase)];
        GemStyle style = starNote ? (hammer ? GemStarHopo : GemStar) : hammer ? GemHopo : GemNormal;
        for (int l = 0; l < 5; ++l)
            if (n.mask & (1 << l)) {
                // Contact shadow on the board. Without one the gems look pasted onto
                // the highway instead of standing on it; it costs one ellipse and it
                // is most of what makes them feel like objects.
                // Gems are stickers with their own printed shadow, so nothing
                // else is drawn under them.
                const float gw = width(y) / 5 * .82f;
                const float gx = xx(l + .5f, y);
                // The sprite is rendered for the near end's viewing angle; further
                // up the board the view is shallower, so the gem sits flatter.
                const float squash = .8f + .2f * std::clamp((y - top) / (bottom - top), 0.0f, 1.0f);
                gem(power ? PowerColor : size_t(l), style, gx, y, gw, Uint8((state.result < 0 ? 80 : 255) * appear), squash);
            }
    }
    // Haze over the far end, on top of the notes. Without it the board stops at a
    // hard line and gems snap into existence on it; with it they resolve out of
    // the dark, which is what sells the highway as receding rather than as a
    // texture that happens to be narrower at one end.
    {
        const float hazeTo = top + (bottom - top) * .34f;
        quad({xx(0, top), top}, {xx(5, top), top}, {xx(5, hazeTo), hazeTo}, {xx(0, hazeTo), hazeTo},
             theme.haze, theme.haze, alpha(theme.haze, 0), alpha(theme.haze, 0));
    }
    if (theme.effects & Embers) {
        // Sparks rising off the board, each on its own slow loop. All the glows
        // go first and all the cores after, so each is a single draw.
        constexpr int count = 26;
        std::array<SDL_FPoint, count> at;
        std::array<float, count> fade;
        for (int i = 0; i < count; ++i) {
            const double cycle = ui * (.25 + .2 * hash01(uint32_t(i) * 7919u)) + hash01(uint32_t(i) * 104729u);
            const float life = float(cycle - std::floor(cycle));
            const float y = bottom - life * (bottom - top) * .9f;
            const float lane = hash01(uint32_t(i) * 31u + uint32_t(int64_t(std::floor(cycle)) * 977)) * 5;
            at[size_t(i)] = {xx(lane, y) + std::sin(float(ui) * 2 + float(i)) * 6, y};
            fade[size_t(i)] = std::sin(life * 3.14159f);
        }
        for (int i = 0; i < count; ++i)
            glow(at[size_t(i)].x, at[size_t(i)].y, 18, 18, alpha({255, 130, 30, 255}, fade[size_t(i)] * .9f));
        for (int i = 0; i < count; ++i)
            rect(at[size_t(i)].x - 1, at[size_t(i)].y - 1, 2, 2, alpha({255, 230, 160, 255}, fade[size_t(i)]));
    }
    if (theme.effects & Lightning) {
        // Now and then a bolt forks down the board with a flash behind it.
        const double every = 3.1;
        const auto strike = uint32_t(int64_t(std::floor(ui / every)));
        const double age = ui - std::floor(ui / every) * every;
        if (hash01(strike * 2654435761u) > .35f && age < .24) {
            const float fade = 1 - float(age / .24);
            const auto c = corners(top, edge);
            quad(c[0], c[1], c[2], c[3], alpha({180, 210, 255, 255}, .16f * fade));
            float lane = .5f + hash01(strike * 97u) * 4, x0 = xx(lane, top), y0 = top;
            for (uint32_t k = 1; k <= 10; ++k) {
                const float y1 = top + (bottom - 60 - top) * float(k) / 10;
                lane = std::clamp(lane + (hash01(strike * 131u + k) - .5f) * 1.3f, .2f, 4.8f);
                const float x1 = xx(lane, y1);
                thickLine(x0, y0, x1, y1, 8, alpha({110, 170, 255, 255}, .35f * fade));
                thickLine(x0, y0, x1, y1, 2.4f, alpha({240, 248, 255, 255}, fade));
                x0 = x1, y0 = y1;
            }
        }
    }
    // The strike line breathes with the beat, so the tempo is in the board
    // itself and not only in your ears.
    {
        const double beats = song.tickAt(time) / song.resolution;
        const float pulse = std::pow(1 - float(beats - std::floor(beats)), 3.0f);
        glow(640, bottom, width(bottom) * 1.15f, 70,
             alpha(power ? ink::power : theme.strike, .08f + .16f * pulse));
    }
    // Fret buttons in three passes (spill glows, buttons, labels) rather than
    // one lane at a time, so each pass batches into as few draws as it can.
    // A held fret spills its colour back up the board, so the lane you are on
    // is lit rather than merely outlined.
    for (int l = 0; l < 5; ++l)
        if (held & (1 << l))
            glow(xx(l + .5f, bottom), bottom - 40, width(bottom) / 5 * 1.6f, 300,
                 alpha(power ? ink::power : lanes[size_t(l)], .16f));
    for (int l = 0; l < 5; ++l)
        receptor(size_t(l), xx(l + .5f, bottom), bottom, 106 * nearWidth / 580, held & (1 << l), power,
                 hitFlash[size_t(l)]);
    for (int l = 0; l < 5; ++l) {
        // Dark palettes (obsidian, black bumblebee lanes) would hide the label.
        const SDL_Color lc = lanes[size_t(l)];
        const float luma = .3f * lc.r + .59f * lc.g + .11f * lc.b;
        auto label = body(16, alpha(luma < 110 ? mix(lc, {255, 255, 255, 255}, .55f) : lc, .85f));
        label.align = Align::Center;
        text(xx(l + .5f, bottom), edge + 2, bindingName(settings.controls().frets[size_t(l)]),
             label);
    }
    // Fire sits above the fret buttons; sustain flames first so bursts flare over them.
    std::stable_sort(fires.begin(), fires.end(), [](const look::Fire &a, const look::Fire &b) { return a.sustain > b.sustain; });
    for (const auto &f : fires)
        fire(f, bottom - 8, time, power);
}
// Startup scan: the mixtape is still being burned.
void loadingScreen(const std::string &label, float progress, int count, double ui) {
    wall(ui, ink::crt);
    auto title = stencil(66, ink::chrome, {116, 122, 138, 255});
    title.align = Align::Center, title.glow = alpha(ink::crt, .5f), title.glowSpread = 1.2f;
    text(640, 96, "SWITCH", title);
    auto burning = stencil(66, {255, 196, 60, 255}, {206, 26, 20, 255});
    burning.align = Align::Center, burning.glow = alpha(ink::blood, .85f), burning.glowSpread = 1.25f;
    text(654, 152, "HERO", burning);
    burnedCd(640, 356, 104, ui);
    auto note = marker(28, {206, 208, 218, 255}, -2);
    note.align = Align::Center;
    text(640, 470, count > 0 ? tr(count == 1 ? "found {} song" : "found {} songs", count) : tr("reading your sd card"),
         note);
    auto name = body(19, ink::faint);
    name.align = Align::Center, name.maxWidth = 760;
    text(640, 516, label, name);
    const float w = 560, x = 640 - w / 2, y = 566;
    rect(x, y, w, 6, {34, 36, 46, 255});
    if (progress >= 0) {
        rect(x, y, w * std::clamp(progress, 0.0f, 1.0f), 6, ink::acid);
        glow(x + w * std::clamp(progress, 0.0f, 1.0f), y + 3, 34, 34, alpha(ink::acid, .9f));
    } else {
        // Nothing to measure yet: sweep a marker while the card is walked.
        const float sweep = float(.5 - .5 * std::cos(ui * 3));
        rect(x + (w - 90) * sweep, y, 90, 6, ink::acid);
    }
    grade(ui); // flushes
    SDL_RenderPresent(renderer);
}
void screenshot(const std::string &path) {
    look::flush();
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, W, H, 32, SDL_PIXELFORMAT_ARGB8888);
    if (surface) {
        if (SDL_RenderReadPixels(renderer, nullptr, surface->format->format, surface->pixels, surface->pitch) == 0)
            SDL_SaveBMP(surface, path.c_str());
        SDL_FreeSurface(surface);
    }
}

// Parts in the order loadSong sorts them, then the sung ones; Settings::part
// indexes this.
const std::array<const char *, 9> partNames = {"Guitar", "Bass", "Rhythm", "Co-op", "Keys",
                                               "Vocals", "Harmony 1", "Harmony 2", "Harmony 3"};
int partIndex(const std::string &instrument) {
    for (size_t i = 0; i < partNames.size(); ++i)
        if (instrument == partNames[i])
            return int(i);
    return 0;
}
// The VocalPartIndex a part name sings, or -1 for an instrument.
int vocalPart(const std::string &part) {
    for (int k = 0; k < VocalParts; ++k)
        if (part == vocalPartName(k))
            return k;
    return -1;
}
// The five-fret parts, then, unless `sung` is false, the sung ones.
std::vector<std::string> songParts(const Song &song, bool sung = true) {
    std::vector<std::string> parts;
    for (const auto &t : song.tracks)
        if (std::find(parts.begin(), parts.end(), t.instrument) == parts.end())
            parts.push_back(t.instrument);
    if (sung)
        for (int k = 0; k < VocalParts; ++k)
            if (!song.vocals[size_t(k)].empty())
                parts.push_back(vocalPartName(k));
    return parts;
}
// The track for one part and difficulty, or -1 when the chart has none.
int findTrack(const Song &song, const std::string &instrument, int difficulty) {
    for (size_t i = 0; i < song.tracks.size(); ++i)
        if (song.tracks[i].instrument == instrument && song.tracks[i].difficulty == difficulty)
            return int(i);
    return -1;
}
// Whether a part can be played at a difficulty. A sung part has one chart
// for every difficulty: the difficulty sets how it is judged.
bool charted(const Song &song, const std::string &part, int difficulty) {
    if (const int k = vocalPart(part); k >= 0)
        return !song.vocals[size_t(k)].empty() && difficulty >= 0 && difficulty < 4;
    return findTrack(song, part, difficulty) >= 0;
}
// The charted difficulty nearest `want`, taking the easier one on a tie.
int nearestDifficulty(const Song &song, const std::string &instrument, int want) {
    for (int step = 0; step < 4; ++step)
        for (int d : {want - step, want + step})
            if (d >= 0 && d < 4 && charted(song, instrument, d))
                return d;
    return want;
}
// The one-letter difficulty tags, easy to expert, in the current language.
const char *const *difficultyLetters() {
    static const char *const english[] = {"E", "M", "H", "X"}, *const portuguese[] = {"F", "M", "D", "X"};
    return lang::portuguese() ? portuguese : english;
}
// Guitar frets as hint glyphs ("#0" green to "#4" orange). They draw as a
// fret-coloured button rather than a word, which is how a guitar player reads them.
std::string fretGlyph(int lane) { return "#" + std::to_string(lane); }
void hintButton(float x, float y, const std::string &glyph, const std::string &label) {
    if (glyph.size() == 2 && glyph[0] == '#')
        fretButton(x, y, size_t(glyph[1] - '0'), label);
    else
        button(x, y, glyph, label);
}
// The glyphs for the menu actions in the current controller mode.
std::string acceptGlyph(bool guitar) { return guitar ? fretGlyph(0) : "A"; }
std::string backGlyph(bool guitar) { return guitar ? fretGlyph(1) : "B"; }
std::string altGlyph(bool guitar) { return guitar ? fretGlyph(2) : "Y"; }
// A saved best as a compact line: stars, score and a full combo tag.
void bestLine(float x, float y, const Record &r, SDL_Color ink, float size = 15) {
    for (int i = 0; i < 5; ++i)
        star(x + 7 + i * 16, y + size * .55f, 6.5f, 0, i < r.stars ? SDL_Color{255, 196, 40, 255} : SDL_Color{70, 70, 80, 255},
             {18, 18, 22, 255});
    const std::string label = tr("BEST {}", grouped(r.score));
    text(x + 88, y, label, body(size, ink));
    if (r.fullCombo)
        text(x + 88 + measure(label, Face::Body, size) + 12, y - 2, "FC", marker(size + 3, ::fret::look::ink::acid, -4));
}
// Controller hints along the bottom edge, spaced by their widths.
void hints(const std::vector<std::pair<std::string, std::string>> &items, float x = 58, float y = 676) {
    for (const auto &[glyph, label] : items) {
        hintButton(x, y, glyph, label);
        x += 34 + measure(label, Face::Body, 17) + 36;
    }
}
// A list that can hold more rows than its space: only the rows that fit are
// drawn, in a window that follows the cursor. When everything fits it changes
// nothing. One lives as long as its screen, so the window stays put while the
// cursor moves inside it.
struct ScrollList {
    int top = 0, first = 0, last = 0, count = 0; // rows [first, last) of count show
    // Rows `spacing` apart from `from`, each reaching `extent` below its own
    // position, all ending above `limit`: how many of them fit.
    static int fit(float from, float spacing, float extent, float limit) {
        return std::max(1, int((limit - extent - from) / spacing) + 1);
    }
    // Moves the window as little as it can to keep the cursor in it, and the
    // row beyond the cursor too when the window has room for it. A cursor that
    // wraps from one end to the other takes the window with it.
    void follow(int cursor, int rows, int fits) {
        count = rows;
        if (rows <= fits) {
            top = first = 0, last = rows;
            return;
        }
        const int margin = fits >= 4 ? 1 : 0;
        top = std::clamp(top, cursor + margin + 1 - fits, cursor - margin);
        top = std::clamp(top, 0, rows - fits);
        first = top, last = top + fits;
    }
};
// Where a list runs on past its window: a shadow over the edge and a small
// chevron with how many rows are hidden, above (top) and below (bottom).
void scrollMarks(const ScrollList &list, float x, float w, float top, float bottom, double ui) {
    const float cx = x + w / 2, bob = 2 * std::sin(float(ui) * 4);
    char more[16];
    auto mark = [&](float edge, float dir, int hidden) {
        // The shadow deepens towards the edge, as if the rows ran under it.
        const float inner = edge + dir * 30;
        const SDL_Color dark{0, 0, 0, 170}, clear{0, 0, 0, 0};
        if (dir > 0)
            quad({x, edge}, {x + w, edge}, {x + w, inner}, {x, inner}, dark, dark, clear, clear);
        else
            quad({x, inner}, {x + w, inner}, {x + w, edge}, {x, edge}, clear, clear, dark, dark);
        const float tip = edge + dir * (3 - bob), base = tip + dir * 11;
        glow(cx, tip + dir * 5, 60, 30, alpha(ink::acid, .4f));
        thickLine(cx - 14, base, cx, tip, 4, ink::acid);
        thickLine(cx, tip, cx + 14, base, 4, ink::acid);
        std::snprintf(more, sizeof more, "+%d", hidden);
        text(cx + 22, std::min(tip, base) - 4, more, body(17, ink::acid));
    };
    if (list.first > 0)
        mark(top, 1, list.first);
    if (list.last < list.count)
        mark(bottom, -1, list.count - list.last);
}
// A vertical menu. The selected item is written in Sharpie on a strip of
// tape; the rest are stamped in chrome, dimmed when they cannot be picked.
void menu(float cx, float y, float spacing, const std::vector<std::string> &items, int selected, double ui,
          float width = 440, float size = 34, const std::vector<bool> &enabled = {},
          const std::vector<int> &groups = {}, float groupGap = 0) {
    for (int i = 0; i < int(items.size()); ++i) {
        // `groups` lists the rows that open a new group, set apart by groupGap.
        float cy = y + i * spacing;
        for (int g : groups)
            if (i >= g)
                cy += groupGap;
        const bool on = i == selected, live = enabled.empty() || enabled[size_t(i)];
        if (on) {
            const float angle = (hash01(uint32_t(i) * 131) - .5f) * 3;
            glow(cx, cy, width * 1.25f, spacing * 1.8f, alpha(ink::acid, .2f));
            tape(cx, cy, width, spacing * .86f, angle);
            auto s = marker(size, live ? ink::marker : SDL_Color{110, 110, 118, 255}, angle);
            s.align = Align::Center, s.maxWidth = width - 70;
            text(cx, cy - size * .62f, items[size_t(i)], s);
            const float bob = 4 * std::sin(float(ui) * 6);
            text(cx - width / 2 - 34 + bob, cy - size * .7f, ">", marker(size * 1.2f, ink::acid, angle));
        } else {
            auto s = stencil(size * .8f, live ? ink::chrome : ink::faint, live ? ink::steel : ink::faint);
            s.align = Align::Center, s.maxWidth = width - 40;
            text(cx, cy - size * .5f, items[size_t(i)], s);
        }
    }
}

// The options screens: a short list of categories, each opening its own page,
// so every setting sits under a name that says what it is for.
enum class Opt { Mode, NoFail, HitWindow, Speed, Lefty, TimingOverlay, FilmGrain, Music, Effects, CalibrateAudio, AudioOffset, CalibrateVideo, VideoOffset, Fret, Test, Reset, Language, Highway, Palette, Rumble, HitRatings, BackgroundVideo, Lyrics, Stage, MicCheck, MicCalibrate, MicDelay, MicSensitivity, OriginalVocals, Microphone, MicBoost };
struct OptionRow {
    Opt id;
    int fret = 0;
    std::string label, value, help;
    bool adjust = false; // left/right changes it
    std::string glyph;   // the button to press, drawn before the value
    std::string note;    // small print after the label
};
const std::array<std::pair<const char *, const char *>, 7> optionPages = {
    std::pair{"GAMEPLAY", "controller mode, no fail, note speed, lefty"},
    {"AUDIO", "music and sound effect volume"},
    {"AUDIO / VIDEO SYNC", "calibrate if notes feel early or late"},
    {"CONTROLS", "fret buttons and controller test"},
    {"CUSTOMIZE", "highway and note colors"},
    {"VOCALS", "microphone check, mic delay and karaoke"},
    {"LANGUAGE", "English or Portuguese"}};
constexpr int CustomizePage = 4, VocalsPage = 5, LanguagePage = 6;
// The original vocals while you sing: off, quiet or full (Settings::originalVocals).
float originalVocalsGain(int setting) {
    static constexpr float gains[3] = {0, .25f, 1};
    return gains[std::clamp(setting, 0, 2)];
}
std::vector<OptionRow> optionRows(int page, const Settings &s, bool confirmReset) {
    const std::string a = acceptGlyph(s.wiiGuitar);
    auto ms = [](double v) { return (v > 0 ? "+" : "") + std::to_string(int(v)) + " ms"; };
    std::vector<OptionRow> rows;
    if (page == 0) {
        rows.push_back({Opt::Mode, 0, tr("Controller mode"),
                        tr(s.wiiGuitar ? "WII GUITAR" : s.gamepad ? "PRESS-TO-HIT" : "STRUM"),
                        tr(s.wiiGuitar ? "Wii guitar over Bluetooth (needs the MissionControl patch). Fixed frets, strum bar strums."
                           : s.gamepad ? "Press each fret as its note arrives. Best on Joy-Cons and the Pro Controller."
                                       : "Hold the frets and strum with the D-pad. Hammer-ons and taps need no strum."),
                        true});
        rows.push_back({Opt::NoFail, 0, tr("No fail"), tr(s.noFail ? "ON" : "OFF"),
                        tr(s.noFail ? "The rock meter can never fail you. Good for learning a song."
                                    : "Miss too much and the crowd boos you off stage."),
                        true});
        static const char *const windows[] = {"STRICT", "NORMAL", "LENIENT"};
        const int expertMs = int(std::round(Session::windowFor(3, s.hitWindow) * 1000));
        const int easyMs = int(std::round(Session::windowFor(0, s.hitWindow) * 1000));
        rows.push_back({Opt::HitWindow, 0, tr("Hit window"), tr(windows[s.hitWindow]),
                        tr("How far off a note can be and still count: +-{} ms on Expert, +-{} ms on Easy.", expertMs,
                           easyMs),
                        true});
        char speed[16];
        std::snprintf(speed, sizeof speed, "%.2fx", 1.2 / s.travel);
        rows.push_back({Opt::Speed, 0, tr("Note speed"), speed,
                        tr("Faster notes spread out a busy chart. Each note is on screen for {} ms.",
                           int(s.travel * 1000)),
                        true});
        rows.push_back({Opt::Lefty, 0, tr("Lefty flip"), tr(s.lefty ? "ON" : "OFF"),
                        tr("Mirrors the highway so green is on the right, for left-handed players."), true});
        rows.push_back({Opt::HitRatings, 0, tr("Hit ratings"), tr(s.hitRatings ? "ON" : "OFF"),
                        tr("PERFECT, GREAT or GOOD over the strike line after each hit, with an early/late marker."),
                        true});
        rows.push_back({Opt::Rumble, 0, tr("Rumble"), tr(s.rumble ? "ON" : "OFF"),
                        tr("A buzz when you miss, a pulse when star power kicks in, a double tap after a solo."), true});
    } else if (page == 1) {
        auto meter = [](int v) { return std::string(size_t(v), '|') + std::string(size_t(10 - v), '.'); };
        rows.push_back({Opt::Music, 0, tr("Music volume"), meter(s.musicVolume) + "  " + std::to_string(s.musicVolume * 10) + "%",
                        tr("The song and its previews on the song list."), true});
        rows.push_back({Opt::Effects, 0, tr("Sound effects volume"),
                        meter(s.sfxVolume) + "  " + std::to_string(s.sfxVolume * 10) + "%",
                        tr("Menu sounds, the count-in, misses and star power."), true});
    } else if (page == 2) {
        rows.push_back({Opt::CalibrateAudio, 0, tr("Calibrate audio"), tr("TO START"),
                        tr("Do this first. Tap along to a click track by ear to measure your audio delay."), false, a});
        rows.push_back({Opt::AudioOffset, 0, tr("Audio / input offset"), ms(s.audioMs),
                        tr("Fine-tune by hand in 5 ms steps. Positive judges notes later."), true});
        rows.push_back({Opt::CalibrateVideo, 0, tr("Calibrate video"), tr("TO START"),
                        tr("Tap as silent notes cross the line to line the highway up with the music."), false, a});
        rows.push_back({Opt::VideoOffset, 0, tr("Visual offset"), ms(s.videoMs),
                        tr("Fine-tune by hand in 5 ms steps. Positive draws notes later."), true});
        rows.push_back({Opt::TimingOverlay, 0, tr("Timing overlay"), tr(s.timingOverlay ? "ON" : "OFF"),
                        tr("Shows frame times and audio clock drift in the corner. For checking smoothness."), true});
        rows.push_back({Opt::FilmGrain, 0, tr("Film grain"), tr(s.filmGrain ? "ON" : "OFF"),
                        tr("The moving speckle over the picture. Turn it off first if frames drop."), true});
    } else if (page == CustomizePage) {
        auto of = [](int i, size_t n) { return std::to_string(i + 1) + " / " + std::to_string(n); };
        rows.push_back({Opt::Stage, 0, tr("Stage"), tr(s.stage ? "ON" : "OFF"),
                        tr("The band, lights and crowd behind the highway. Off shows the plain wall."), true});
        rows.push_back({Opt::Highway, 0, tr("Highway"), tr(highwayThemes[size_t(s.highway)].name),
                        tr("The board the notes run down. Frets, rails and the far end change with it."), true, "",
                        of(s.highway, highwayThemes.size())});
        rows.push_back({Opt::Palette, 0, tr("Note colors"), tr(look::palettes()[size_t(s.palette)].name),
                        tr("Gems, fret buttons, sustains and flames. Star power stays blue."), true, "",
                        of(s.palette, look::palettes().size())});
        if (BackgroundVideo::supported())
            rows.push_back({Opt::BackgroundVideo, 0, tr("Background video"), tr(s.backgroundVideo ? "ON" : "OFF"),
                            tr("Plays the song's video.webm behind the highway, if its folder has one."), true});
        else
            rows.push_back({Opt::BackgroundVideo, 0, tr("Background video"), tr("OFF"),
                            tr("This build has no video support."), false});
        rows.push_back({Opt::Lyrics, 0, tr("Lyrics"), tr(s.lyrics ? "ON" : "OFF"),
                        tr("Shows the words over the highway as they are sung, for songs that have them."), true});
    } else if (page == VocalsPage) {
        rows.push_back({Opt::MicCheck, 0, tr("Mic check"), tr("TO OPEN"),
                        tr("The mic's level and the note it hears, and Auto-level to set the boost. Try it first."),
                        false, a});
        auto boost = [](int db) { return "+" + std::to_string(db) + " dB"; };
        const char *const boostHelp = "Makes a quiet mic louder before anything listens to it. Auto-level on the "
                                      "mic check sets it for you.";
#ifdef __SWITCH__
        // The console chooses between a USB microphone and the headset jack,
        // each with its own boost.
        rows.push_back({Opt::Microphone, 0, tr("Microphone"),
                        tr(s.micDevice == "usb" ? "USB MIC" : s.micDevice == "headset" ? "HEADSET JACK" : "AUTO"),
                        tr(s.micDevice == "usb"       ? "Only a USB microphone. Without one, a song with vocals will not start."
                           : s.micDevice == "headset" ? "Only a headset on the headphone jack, even with a USB microphone in."
                                                      : "A USB microphone when one is plugged in, otherwise a headset on the "
                                                        "headphone jack."),
                        true});
        rows.push_back({Opt::MicBoost, int(MicInput::Usb), tr("USB mic boost"),
                        boost(s.micBoost[size_t(MicInput::Usb)]), tr(boostHelp), true});
        rows.push_back({Opt::MicBoost, int(MicInput::Headset), tr("Headset boost"),
                        boost(s.micBoost[size_t(MicInput::Headset)]), tr(boostHelp), true});
#else
        rows.push_back({Opt::Microphone, 0, tr("Microphone"), s.micDevice.empty() ? std::string(tr("DEFAULT")) : s.micDevice,
                        tr("The input to sing into."), true});
        rows.push_back({Opt::MicBoost, int(MicInput::Desktop), tr("Mic boost"),
                        boost(s.micBoost[size_t(MicInput::Desktop)]), tr(boostHelp), true});
#endif
        static const char *const sensitivity[] = {"LOW", "NORMAL", "HIGH"};
        rows.push_back({Opt::MicSensitivity, 0, tr("Mic sensitivity"), tr(sensitivity[s.micSensitivity]),
                        tr("How quiet a voice still counts. Lower it if background noise scores."), true});
        rows.push_back({Opt::MicCalibrate, 0, tr("Calibrate mic"), tr("TO START"),
                        tr("Calibrate audio first. Then clap or tap the mic on every click to measure its delay."),
                        false, a});
        rows.push_back({Opt::MicDelay, 0, tr("Mic delay"), ms(s.micMs),
                        tr("Fine-tune by hand in 5 ms steps. Positive makes up for a mic that hears you late."), true});
        static const char *const original[] = {"OFF", "QUIET", "FULL"};
        rows.push_back({Opt::OriginalVocals, 0, tr("Original vocals"), tr(original[s.originalVocals]),
                        tr("The original singer while you sing. Works only on songs with a separate vocals track (vocals.ogg)."),
                        true});
    } else if (page == LanguagePage) {
        // Each language is shown in its own name, so a player who cannot read
        // the current one still recognises theirs.
        rows.push_back({Opt::Language, 0, tr("Language"),
                        lang::nativeName(lang::Language(std::max(0, s.language))),
                        tr("Menus and messages. Song titles stay as they are."), true});
    } else {
        // Pad and guitar keep separate layouts; this page edits the one the
        // controller mode uses.
        static const char *const names[] = {"Green fret", "Red fret", "Yellow fret", "Blue fret", "Orange fret",
                                            "Star power", "Open notes"};
        const Controls &c = s.controls();
        for (int i = 0; i < Controls::Slots; ++i)
            rows.push_back({Opt::Fret, i, tr(names[i]), bindingName(c.slot(i)),
                            tr(s.wiiGuitar ? "Press green, then the guitar button to use. Fixes swapped frets."
                                           : "Press A, then the button or trigger to use.")});
        rows.push_back({Opt::Test, 0, tr("Controller test"), tr("TO OPEN"),
                        tr("Shows every button the game sees. Use it when a fret or guitar is not responding."), false, a});
        rows.push_back({Opt::Reset, 0, tr("Reset all options"), confirmReset ? tr("AGAIN TO CONFIRM") : "",
                        tr("Puts every option, offset and button back to its default."), false, confirmReset ? a : ""});
    }
    return rows;
}
// The console's (or desktop's) language, preselected on the first-start picker.
lang::Language systemLanguage() {
    lang::Language result = lang::Language::English;
#ifdef __SWITCH__
    if (R_SUCCEEDED(setInitialize())) {
        u64 code = 0;
        SetLanguage language;
        if (R_SUCCEEDED(setGetSystemLanguage(&code)) && R_SUCCEEDED(setMakeLanguage(code, &language)) &&
            (language == SetLanguage_PT || language == SetLanguage_PTBR))
            result = lang::Language::Portuguese;
        setExit();
    }
#else
    if (SDL_Locale *locales = SDL_GetPreferredLocales()) {
        if (locales[0].language && std::string(locales[0].language) == "pt")
            result = lang::Language::Portuguese;
        SDL_free(locales);
    }
#endif
    return result;
}
} // namespace
int main(int argc, char **argv) {
    try {
#ifdef __SWITCH__
        // The fonts live in the NRO's RomFS, which has to be mounted first.
        if (R_FAILED(romfsInit()))
            std::cerr << "Switch Hero: RomFS unavailable; falling back to sdmc fonts\n";
        const std::string home = "sdmc:/switch/switch-hero";
        fs::path root = home + "/songs", config = home + "/settings.cfg", scoresPath = home + "/scores.cfg", careerPath = home + "/career.cfg",
                 bandPath = home + "/band.cfg", libraryPath = home + "/library.cache", weightsPath = home + "/weights.cache";
#else
        fs::path root = "songs", config = "settings.cfg", scoresPath = "scores.cfg", careerPath = "career.cfg", bandPath = "band.cfg", libraryPath = "library.cache",
                 weightsPath = "weights.cache";
#endif
        bool inspect = false, smoke = false, smokeGuitar = false, smokeVideo = false, timing = false, checkGemsOnly = false;
        std::string bakeGemsTo;
        std::string shot = "switch-hero.bmp";
        for (int i = 1; i < argc; ++i) {
            std::string a = argv[i];
            if (a == "--inspect")
                inspect = true;
            else if (a == "--smoke")
                smoke = true;
            else if (a == "--smoke-wii-guitar")
                smoke = smokeGuitar = true;
            else if (a == "--smoke-video")
                smoke = smokeVideo = true; // the smoke test with background video on
            else if (a == "--timing")
                timing = true;
            else if (a == "--screenshot" && i + 1 < argc)
                shot = argv[++i];
            else if (a == "--songs" && i + 1 < argc)
                root = argv[++i];
            else if (a == "--bake-gems" && i + 1 < argc)
                bakeGemsTo = argv[++i];
            else if (a == "--check-gems")
                checkGemsOnly = true;
            else if (a == "--help") {
                std::cout << "switch-hero [--songs FOLDER] [--inspect] [--smoke | --smoke-wii-guitar | --smoke-video] [--timing] [--screenshot FILE.bmp]\n"
                             "            [--bake-gems FILE] [--check-gems]\n";
                return 0;
            } else
                throw std::runtime_error("Unknown argument: " + a);
        }
        // Gem sprites ship pre-rendered in assets/gems.bin (see look.cpp).
        if (!bakeGemsTo.empty()) {
            look::bakeGems(bakeGemsTo);
            std::cout << "Baked gems into " << bakeGemsTo << '\n';
            return 0;
        }
        if (checkGemsOnly) {
            std::string problem;
            if (!look::checkGems(problem)) {
                std::cerr << problem << '\n';
                return 1;
            }
            std::cout << "assets/gems.bin matches the renderer\n";
            return 0;
        }
        std::vector<Entry> entries;
        if (inspect) {
            for (auto &f : scanSongs(root)) {
                Entry e;
                e.folder = f;
                try {
                    auto song = loadSong(f);
                    e.name = song.name;
                    e.artist = song.artist;
                    std::cout << song.name << " | " << song.artist << " | " << song.chart.filename()
                              << " | offset=" << song.offset << "s | stems=" << song.audio.size() << '\n';
                    for (auto &t : song.tracks)
                        std::cout << "  " << t.instrument << " " << difficultyName(t.difficulty) << ": "
                                  << t.notes.size() << " note groups\n";
                    for (int k = 0; k < VocalParts; ++k)
                        if (!song.vocals[size_t(k)].empty())
                            std::cout << "  " << vocalPartName(k) << ": " << song.vocals[size_t(k)].notes.size()
                                      << " notes, " << song.vocals[size_t(k)].phrases.size() << " phrases\n";
                    for (auto &w : song.warnings)
                        std::cout << "  WARNING: " << w << '\n';
                } catch (const std::exception &ex) {
                    e.name = f.filename().string();
                    e.error = ex.what();
                    std::cerr << "ERROR " << f << ": " << e.error << '\n';
                }
                entries.push_back(e);
            }
            if (entries.empty()) {
                std::cerr << "No song folders found\n";
                return 1;
            }
            return std::any_of(entries.begin(), entries.end(),
                               [](const Entry &e) { return !e.error.empty(); })
                       ? 1
                       : 0;
        }
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_TIMER))
            throw std::runtime_error(SDL_GetError());
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
        SDL_Window *window =
            SDL_CreateWindow("Switch Hero - Controller rhythm game", SDL_WINDOWPOS_CENTERED,
                             SDL_WINDOWPOS_CENTERED, W, H, SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
        if (!window)
            throw std::runtime_error(SDL_GetError());
        look::renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
        if (!renderer)
            look::renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
        if (!renderer)
            throw std::runtime_error(SDL_GetError());
        SDL_RenderSetLogicalSize(renderer, W, H);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        look::init(renderer);
        Settings settings;
        settings.load(config);
        // Until the player picks a language on first start, follow the system.
        lang::set(settings.language >= 0 ? lang::Language(settings.language) : systemLanguage());
        settings.highway = std::clamp(settings.highway, 0, int(highwayThemes.size()) - 1);
        settings.palette = std::clamp(settings.palette, 0, int(look::palettes().size()) - 1);
        look::setPalette(size_t(settings.palette));
        look::setGrain(settings.filmGrain);
        // A big library takes a while to walk, so show progress instead of a
        // black screen. Metadata only: charts are parsed when a song is picked.
        // The song list is cached on the card (see library.hpp). The smoke
        // tests neither read nor write it.
        auto saveLibrary = [&]() {
            if (smoke)
                return;
            try {
                saveLibraryCache(libraryPath, entries);
            } catch (const std::exception &e) {
                SDL_Log("Switch Hero: %s", e.what());
            }
        };
        // Bumped whenever the list changes under the player (a scan, a
        // deletion), so a background check that started before it is stale.
        int libraryVersion = 0;
        // Walks the card while this thread shows the progress: the walk runs on
        // a spare core, and drawing never holds it up. Folders unchanged since
        // `known` reuse their title instead of opening song.ini again.
        auto scanLibrary = [&](const std::vector<Entry> &known) {
            struct Progress {
                std::mutex mutex;
                std::string latest;
                size_t done = 0, total = 0;
            } progress;
            auto walk = std::async(std::launch::async, [&] {
                runInBackground();
                return fret::scanLibrary(root, known, [&](size_t done, size_t total, const std::string &title) {
                    std::lock_guard<std::mutex> lock(progress.mutex);
                    progress.done = done, progress.total = total, progress.latest = title;
                });
            });
            auto draw = [&] {
                // Copied out first: the walk must never wait while a frame presents.
                std::string latest;
                size_t done, total;
                {
                    std::lock_guard<std::mutex> lock(progress.mutex);
                    latest = progress.latest, done = progress.done, total = progress.total;
                }
                if (!total)
                    loadingScreen(tr("looking for songs"), -1, 0, now());
                else
                    loadingScreen(plainTitle(latest), float(done) / float(total), int(done), now());
            };
            do {
                SDL_PumpEvents();
                draw();
            } while (walk.wait_for(std::chrono::milliseconds(16)) != std::future_status::ready);
            entries = walk.get(); // rethrows anything the walk threw
            draw(); // the full bar, once
            ++libraryVersion;
            saveLibrary();
        };
        // Start from the cached list when there is one, and check the card
        // behind the menus; only a first start (or a lost cache) waits on a scan.
        std::vector<Entry> cached = smoke ? std::vector<Entry>{} : loadLibraryCache(libraryPath);
        {
            // A cache written for another songs folder (--songs) does not apply.
            const std::string base = root.lexically_normal().string();
            cached.erase(std::remove_if(cached.begin(), cached.end(),
                                        [&](const Entry &e) {
                                            return e.folder.lexically_normal().string().rfind(base, 0) != 0;
                                        }),
                         cached.end());
        }
        std::atomic<bool> stopRefresh{false};
        std::future<std::vector<Entry>> refresh;
        int refreshVersion = 0;
        if (cached.empty())
            scanLibrary({});
        else {
            entries = cached;
            refreshVersion = libraryVersion;
            refresh = std::async(std::launch::async, [&root, cached, &stopRefresh] {
                runInBackground();
                return fret::scanLibrary(root, cached, {}, &stopRefresh);
            });
        }
        Scores scores;
        scores.load(scoresPath);
        // Career mode: progress, cash and the shop. See career.hpp.
        career::Career career;
        career.load(careerPath);
        bool careerRun = false;     // the song playing was started from the career
        size_t careerTier = 0, careerSong = 0, shopRow = 0;
        int careerSetup = -1;       // >= 0 while a new career picks its difficulty
        unsigned careerSeed = unsigned(SDL_GetTicks());
        std::string careerBand, careerNews, careerCash;
        double careerNewsAt = -1e9;
        bool careerHadEncore = false, careerHadNext = false;
        // A rival duel in progress (career only). See duel.hpp.
        std::unique_ptr<duel::Duel> duelState;
        int duelRival = -1;
        bool duelRun = false;
        uint8_t duelLastFrets = 0;
        int duelOutcome = 0; // 1 won, -1 lost, 0 still playing
        // `career` holds the band career (band.cfg) instead of the solo one while this is set.
        bool bandCareer = false;
        // What a multiplayer run is: the old split-screen versus, a band career
        // gig, a band against a rival, or players battling each other.
        enum class MultiMode { Versus, Band, BandDuel, Battle };
        MultiMode multiMode = MultiMode::Versus;
        bool battleRun = false;  // started from the Battle menu: nothing is paid or unlocked
        size_t battleRow = 0;
        int battleBand = 0;      // Battle menu: 0 alone against the rival, 1 as a band
        // Attacks in multiplayer, per board: the one it is under, the ones in hand.
        std::array<duel::Effect, Controller::maxPlayers> seatFx{};
        std::array<int, Controller::maxPlayers> seatArmed{};
        std::array<duel::Attack, Controller::maxPlayers> seatThrown{};
        std::array<double, Controller::maxPlayers> seatThrownAt{}, seatStruckAt{};
        std::array<uint8_t, Controller::maxPlayers> seatLastFrets{};
        std::array<int, Controller::maxPlayers> seatStars{};
        std::array<int, Controller::maxPlayers> seatFrom{}; // Battle: who threw the attack a board is under
        double lastRivalStrike = -1e9;
        size_t rivalTarget = 0; // the board the rival's last attack went to
        int bandStarsNow = 0, battleWinner = -1, singerStars = 0;
        auto attackMode = [&]() { return multiMode == MultiMode::BandDuel || multiMode == MultiMode::Battle; };
        auto careerFile = [&]() { return bandCareer ? bandPath : careerPath; };
        // Puts the solo or the band career in `career`.
        auto useCareer = [&](bool band) {
            if (band != bandCareer || !career.active) {
                bandCareer = band;
                career.load(careerFile());
                career.bandMode = band;
            }
        };
        // What the band wears on stage: the equipped shop items, or one being previewed.
        auto dress = [&](stage::Cues &c, const career::Item *preview) {
            auto colour = [&](const std::string &id, unsigned fallback) {
                const career::Item *i = career::findItem(id);
                return i ? i->color : fallback;
            };
            c.guitarColor = colour(career.guitar, 0x1f9e99), c.jacketColor = colour(career.jacket, 0x1a1a1c);
            c.pyro = career.pyro && career.owns("stage-pyro");
            if (preview && preview->kind == career::Item::Guitar)
                c.guitarColor = preview->color;
            else if (preview && preview->kind == career::Item::Jacket)
                c.jacketColor = preview->color;
            else if (preview)
                c.pyro = true, c.power = true;
        };
        auto saveCareer = [&]() {
            try {
                career.save(careerFile());
            } catch (const std::exception &e) {
                SDL_Log("Switch Hero: %s", e.what());
            }
        };
        // How the last finished run compared with the stored best.
        bool newBest = false;
        int previousBest = -1;
        // A run that was consistently early or late suggests an offset fix on the
        // results screen, where the player notices it, rather than sending them
        // back to calibration. 0 when there is nothing worth fixing.
        int offsetTip = 0;
        // The results screen's section breakdown, worked out once per run.
        std::vector<SectionStat> resultSections;
        bool showSections = false;
        bool offsetTipApplied = false;
        SDL_Joystick *virtualPad = nullptr;
        if (smoke) {
            settings = Settings{};
            settings.language = int(lang::Language::English);
            look::setPalette(0);
            lang::set(lang::Language::English);
            int index = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 15, 0);
            if (index < 0)
                throw std::runtime_error(SDL_GetError());
            virtualPad = SDL_JoystickOpen(index);
            if (!virtualPad)
                throw std::runtime_error(SDL_GetError());
            char guid[33];
            SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(virtualPad), guid, sizeof(guid));
            std::string mapping =
                std::string(guid) +
                ",Switch Hero test "
                "controller,a:b0,b:b1,x:b2,y:b3,back:b4,start:b6,leftshoulder:b9,rightshoulder:b10,dpup:b11,"
                "dpdown:b12,dpleft:b13,dpright:b14,lefttrigger:a4,righttrigger:a5,";
            if (SDL_GameControllerAddMapping(mapping.c_str()) < 0)
                throw std::runtime_error(SDL_GetError());
            SDL_JoystickSetVirtualAxis(virtualPad, 4, -32768);
            SDL_JoystickSetVirtualAxis(virtualPad, 5, -32768);
        }
        Controller controller;
        if (smokeGuitar)
            settings.wiiGuitar = true;
        if (smokeVideo)
            settings.backgroundVideo = true;
        Audio audio;
        audio.start(); // interface sounds work from the song list onward
        enum class Screen { Language, Main, Library, Select, Playing, Paused, Countdown, Results, Settings, Calibrate, Download, Sections, Lobby, Career, Shop, Battle, MicCheck };
        // The first start asks for a language before anything else.
        Screen screen = settings.language < 0 ? Screen::Language : Screen::Main;
        int languageRow = int(lang::current());
        std::string callout;
        double calloutAt = -1;
        Screen previousScreen = Screen::Library;
        double screenChangedAt = -1, scorePopAt = -1, multiplierPopAt = -1, powerFlashAt = -1;
        double shownScore = 0;
        int shownMultiplier = 1;
        int shownMisses = 0, shownCount = -1;
        double lastMissSound = -1e9;
        uint64_t escapeStart = 0;
        bool diagnostics = false;
        int milestone = 0;
        bool wasPower = false;
        std::unique_ptr<Song> song;
        std::unique_ptr<Session> session;
        // Vocals. In single player `vocal` is the singer's run and `session`
        // is null; singPart is the VocalPartIndex being sung, or -1 when the
        // run is an instrument's. The microphone stays open only while a song
        // that is being sung is on screen (and on the mic check), see below.
        std::unique_ptr<VocalSession> vocal;
        int singPart = -1, singDifficulty = 3;
        Microphone mic;
        std::vector<PitchFrame> micFrames;
        micFrames.reserve(512);
        bool micTried = false;
        PitchTrail singerTrail;
        VocalLane vocalLane;
        int shownRated = -1;
        // The mic check screen: the last second or so of pitch, the loudest
        // recent level, and when a note and a clap were last heard.
        PitchTrail micTrail;
        float micPeak = -99, micLevel = -99, micPitch = -1;
        double micHeardAt = -1e9, micOnsetAt = -1e9;
        // Auto-level on the mic check: 0 off, 1 listening to the room, 2 to the
        // singer, 3 done (the result shows until something else is pressed).
        int levelStep = 0;
        double levelStepAt = 0;
        std::vector<float> levelQuiet, levelSung;
        levelQuiet.reserve(512), levelSung.reserve(512);
        AutoLevel levelResult;
        // Why the mic is not listening, translated, with the console's code.
        auto micProblem = [&]() {
            const std::string code = mic.errorCode();
            return tr("No microphone: {}", tr(mic.error())) + (code.empty() ? "" : " (" + code + ")");
        };
        // Multiplayer's microphone seat: the part it sings (-1 when nobody
        // sings) and how hard. It needs no controller: any player sets it up.
        int micSeat = -1, micSeatDiff = 3;
        // Split-screen multiplayer. `multi` is null in single player, and every
        // multiplayer branch below is guarded on it, so the single-player path
        // stays exactly the code it was.
        std::unique_ptr<MultiSession> multi;
        // The song's video.webm behind the highway, when the option is on.
        BackgroundVideo video;
        auto openVideo = [&]() {
            if (settings.backgroundVideo && song && !song->video.empty())
                video.open(song->video); // the same file again only seeks
            else
                video.close();
        };
        // Draws the video frame for the moment the highway shows, full screen
        // and cropped to fill it, dimmed so the notes stay the brightest thing
        // on screen. Nothing is drawn while there is no frame: the room shows.
        auto backdrop = [&](double chartTime) {
            if (!song || !video.active())
                return;
            SDL_Texture *t = video.frame(renderer, videoClock(chartTime, song->offset, song->videoStart));
            if (!t || video.width() <= 0 || video.height() <= 0)
                return;
            const float scale = std::max(float(W) / video.width(), float(H) / video.height());
            const float w = video.width() * scale, h = video.height() * scale;
            const SDL_FRect dst{(W - w) / 2, (H - h) / 2, w, h};
            look::flush();
            SDL_RenderCopyF(renderer, t, nullptr, &dst);
            look::rect(0, 0, W, H, {0, 0, 0, 150});
        };
        // Lobby: who has joined, and what each of them picked.
        struct Seat {
            bool joined = false;
            int partRow = 0, diffRow = 3;
            size_t track = 0;
            // Each player's own look, kept between songs, and which lobby row
            // (part, difficulty, highway, note colours, hand) their pad is changing.
            int highway = -1, palette = -1, field = 1;
            // Lefty mirrors only this player's board; -1 until first set.
            int lefty = -1;
        };
        constexpr int seatFields = 5;
        std::array<Seat, Controller::maxPlayers> seats;
        int lobbyRow = 0; // 0..3 seat being configured by its own pad
        std::vector<std::string> lobbyParts;
        // Set when the song list was entered from the Multiplayer menu entry, so
        // picking a song goes to the lobby instead of straight into play.
        bool multiplayer = false;
        // Which seat each MultiSession player came from, so a player's board and
        // their pad stay together when seat 2 joins and seat 1 does not.
        std::vector<size_t> lobbySeats;
        // Previous frame's buttons per pad, for edge detection in the lobby and
        // during multiplayer play. Player one's single-player path keeps using
        // `previousButtons`, which is untouched.
        std::array<uint64_t, Controller::maxPlayers> previousSeatButtons{};
        // This frame's held frets per player, so the render can light the fret
        // buttons each of them is holding.
        std::array<uint8_t, Controller::maxPlayers> seatFretsNow{};
        // Celebrations are per player: a streak is one player's, and shouting
        // it across all four boards would tell the other three nothing.
        std::array<std::string, Controller::maxPlayers> seatCallout{};
        std::array<double, Controller::maxPlayers> seatCalloutAt{};
        std::array<int, Controller::maxPlayers> seatMilestone{};
        std::array<int, Controller::maxPlayers> seatShownMisses{};
        std::array<bool, Controller::maxPlayers> seatWasPower{};
        size_t selected = 0, trackIndex = 0;
        // Song list order, and the groups left/right jump between: first letters
        // of the title or artist, or star counts when sorted by best stars.
        static const char *const sortNames[] = {"TITLE", "ARTIST", "STARS"};
        auto groupOf = [&](const Entry &e) -> std::string {
            if (settings.sortMode == 2) {
                const int stars = scores.bestStars(e.folder.filename().string());
                return stars < 0 ? "NEW" : std::to_string(stars) + "*";
            }
            return std::string(1, jumpLetter(sortKey(settings.sortMode == 1 ? e.artist : e.name)));
        };
        auto sortEntries = [&]() {
            const fs::path keep = selected < entries.size() ? entries[selected].folder : fs::path();
            struct Keyed {
                std::string primary, title;
                int stars;
                Entry entry;
            };
            std::vector<Keyed> keyed;
            keyed.reserve(entries.size());
            for (auto &e : entries)
                keyed.push_back({sortKey(settings.sortMode == 1 ? e.artist : e.name), sortKey(e.name),
                                 settings.sortMode == 2 ? scores.bestStars(e.folder.filename().string()) : 0, std::move(e)});
            std::stable_sort(keyed.begin(), keyed.end(), [&](const Keyed &a, const Keyed &b) {
                if (a.stars != b.stars)
                    return a.stars > b.stars; // most stars first, unplayed last
                if (a.primary != b.primary)
                    return a.primary < b.primary;
                return a.title < b.title;
            });
            entries.clear();
            for (auto &k : keyed)
                entries.push_back(std::move(k.entry));
            for (size_t i = 0; i < entries.size(); ++i)
                if (entries[i].folder == keep)
                    selected = i;
        };
        std::string jumpLabel;
        double jumpShownAt = -1;
        sortEntries();
        // Open the list on the song played last.
        for (size_t i = 0; i < entries.size(); ++i)
            if (!settings.lastSong.empty() && entries[i].folder.filename().string() == settings.lastSong)
                selected = i;
        int settingRow = 0, remapping = -1;
        // Menu cursors. optionsPage is -1 on the category list.
        int mainRow = 0, pauseRow = 0, resultRow = 0, optionsPage = -1, optionsTop = 0;
        bool confirmReset = false;
        // Deleting a song from the list asks first; row 0 keeps it.
        bool confirmDelete = false;
        int deleteRow = 0;
        // Resuming from pause counts 3-2-1 first, from here.
        double countdownAt = -1;
        // How long the results screen ignores buttons after a song ends.
        constexpr double resultsLockout = 1.0;
        int countdownShown = 0;
        // Where the options and download screens hand back to.
        Screen optionsReturn = Screen::Main, downloadReturn = Screen::Main, micCheckReturn = Screen::Settings;
        // The windows of the lists that can outgrow their plates: the options
        // categories, an options page, and the instruments of a song.
        ScrollList optionsScroll, pageScroll, partScroll;
        // Song setup, as Guitar Hero asks it: which part, then how hard.
        std::vector<std::string> parts;
        int selectStep = 1, partRow = 0, diffRow = 3;
        uint64_t previousButtons = 0;
        // Holding a direction (or the strum bar) in a menu repeats it: once
        // after a pause, then faster the longer it is held. When each held
        // direction started, and when it next repeats; since < 0 when released.
        struct Repeat {
            double since = -1, next = 0;
        };
        std::array<Repeat, 4> repeats{};
        std::array<bool, SDL_NUM_SCANCODES> previousKeys{};
        bool running = true;
        std::string message;
        // The last message that reported success rather than a problem. It
        // draws green while it is still the message shown; anything else is red.
        std::string goodNews;
        auto messageInk = [&] { return message == goodNews ? ink::acid : ink::blood; };
        int smokeFrames = 0;
        double frozen = 0;
        SmoothClock clock;
        // The song clock is read once per frame so judgement and drawing agree.
        bool clockRead = false;
        double frameTime = 0;
        uint32_t clockTicks = 0, previousClockTicks = 0;
        // When this frame's presses really happened. Only SDL events carry a
        // timestamp; polled libnx input is judged at the frame.
        uint32_t pressedAt = 0;
        bool pressStamped = false;
        // The Switch input thread stamps presses on the now() clock instead.
        double pressedAtSeconds = -1, clockSeconds = 0, previousClockSeconds = 0;
        auto readClock = [&](double audioTime) {
            if (!clockRead) {
                frameTime = clock.sync(audioTime, now());
                previousClockTicks = clockTicks;
                clockTicks = SDL_GetTicks();
                previousClockSeconds = clockSeconds;
                clockSeconds = now();
                clockRead = true;
            }
            return frameTime;
        };
        auto songTime = [&]() { return readClock(audio.position() - song->offset - settings.audioMs / 1000); };
        auto restartClock = [&]() {
            clock.reset();
            clockRead = false;
        };
        // A stamp from before the previous clock read belongs to an earlier
        // frame; clamp the age so a stalled event queue cannot throw a press far
        // into the past.
        // When a microphone frame was sung, on the song clock: its capture time
        // carried over from this frame's clock read, less the mic delay (which,
        // like the audio offset, is measured on this same clock).
        auto micTime = [&](double captured, double songNow, bool delay = true) {
            return songNow - std::max(0.0, clockSeconds - captured) - (delay ? settings.micMs / 1000 : 0);
        };
        auto pressTime = [&](double time) {
            if (pressedAtSeconds >= 0 && pressedAtSeconds >= previousClockSeconds)
                return time - std::min(.05, std::max(0.0, clockSeconds - pressedAtSeconds));
            if (pressStamped && !SDL_TICKS_PASSED(previousClockTicks, pressedAt))
                return time - std::min(.05, (clockTicks - pressedAt) / 1000.0);
            return time;
        };
        // The same conversion for a multiplayer seat, whose stamp comes back
        // from its own pad rather than the shared one. The stamp is an absolute
        // now() reading; what Session wants is when the press happened on the
        // song clock. Handing it the raw stamp made every press judge at the
        // frame instead - up to a frame late, and throwing away the whole point
        // of sampling the pads every millisecond.
        //
        // Calibration is deliberately shared: the audio and video offsets are
        // properties of the console and the television, not of a controller, so
        // player one's calibration is the right answer for all four.
        auto seatPressTime = [&](double time, double stamp) {
            if (stamp >= 0 && stamp >= previousClockSeconds)
                return time - std::min(.05, std::max(0.0, clockSeconds - stamp));
            return time;
        };
        // Offset calibration. Audio: tap along to clicks with nothing on screen
        // to follow. Video: the clicks go silent and notes scroll down a highway;
        // tap as they cross the line.
        TapCalibration calibration;
        bool calibratingVideo = false, calibratingMic = false;
        uint8_t calibrationFrets = 0;
        Song calibrationSong;
        calibrationSong.tempos = {{0, 120, 0}};
        Track calibrationTrack;
        for (int beat = 0; beat < 600; ++beat) {
            Note n;
            n.tick = beat * calibrationSong.resolution;
            n.time = beat * .5;
            n.mask = uint8_t(1 << (beat % 4 == 0 ? 2 : beat % 2 ? 1 : 3));
            n.end.fill(n.time);
            calibrationTrack.notes.push_back(n);
        }
        std::unique_ptr<Session> calibrationSession;
        // The Customize page's live preview: a short chart played by itself on
        // a highway drawn into a texture, so a theme or palette is seen moving.
        Song previewSong;
        previewSong.tempos = {{0, 120, 0}};
        Track previewTrack;
        {
            struct Step {
                double beat;
                uint8_t mask;
                double hold = 0; // beats
                Kind kind = Kind::Strum;
                bool star = false;
            };
            // A run up the neck, hammer-ons back down, a star phrase with a
            // sustained chord, an open note, and a closing chord.
            const Step steps[] = {{0, 1},         {.5, 2},   {1, 4},    {1.5, 8},    {2, 16},
                                  {2.5, 8, 0, Kind::Hopo}, {3, 4, 0, Kind::Hopo},   {3.5, 2, 0, Kind::Hopo},
                                  {4, 5, 1.2, Kind::Strum, true}, {5.5, 10, 0, Kind::Strum, true},
                                  {6.5, 32},      {7, 24, .8}};
            const int res = previewSong.resolution;
            for (const auto &st : steps) {
                Note n;
                n.tick = Tick(st.beat * res), n.time = st.beat * .5, n.mask = st.mask, n.kind = st.kind;
                n.phrase = st.star ? 0 : -1;
                for (int l = 0; l < 6; ++l) {
                    const bool held = (st.mask & (1 << l)) && st.hold > 0;
                    n.end[size_t(l)] = n.time + (held ? st.hold * .5 : 0);
                    n.endTick[size_t(l)] = n.tick + (held ? Tick(st.hold * res) : 0);
                }
                previewTrack.notes.push_back(n);
            }
            previewTrack.phrases = {{Tick(4 * res), Tick(6 * res)}};
        }
        std::unique_ptr<Session> previewSession;
        double previewClock = 1e9;
        SDL_Texture *previewTarget = nullptr;
        auto startCalibration = [&](bool video, bool mic = false) {
            calibratingVideo = video, calibratingMic = mic;
            calibration = TapCalibration{};
            calibration.period = .5; // 120 BPM
            calibrationFrets = 0;
            calibrationSession = std::make_unique<Session>(calibrationSong, calibrationTrack);
            look::prepareGems();
            try {
                audio.loadClicks(120);
                audio.silence(video);
                restartClock();
                message.clear();
                screen = Screen::Calibrate;
            } catch (const std::exception &e) {
                audio.stop();
                message = e.what();
            }
        };
        // Audio is measured on the raw song clock, so its result is the offset
        // itself. Video is measured with the audio offset applied, so its result
        // corrects the current visual offset. The mic is measured on the song
        // clock as a song runs it (audio offset applied, mic delay not), so its
        // result is the mic delay itself.
        auto calibrationTime = [&]() {
            return readClock(audio.position() - (calibratingVideo || calibratingMic ? settings.audioMs / 1000 : 0));
        };
        auto calibrationResult = [&]() {
            const double ms = std::round(calibration.median() * 1000);
            return std::clamp(calibratingVideo ? settings.videoMs - ms : ms, -500.0, 500.0);
        };
        // Chart downloads from Chorus Encore. Created on first use, which is also
        // when networking starts.
        std::unique_ptr<Downloader> downloader;
        Downloader::View downloads;
        // FTP mode (Plus on the download screen): a server sharing the songs
        // folder only. Declared after the downloader, whose network it uses,
        // so it is stopped before that network goes down.
        std::unique_ptr<FtpServer> ftp;
        FtpServer::Status ftpStatus; // read once a frame
        bool ftpCardChanged = false; // files changed over FTP: check the library again
        auto ftpRunning = [&]() { return ftp && ftpStatus.running; };
        auto setFtp = [&](bool on) {
#ifdef __SWITCH__
            // A long copy must not be cut off by the console going to sleep.
            appletSetMediaPlaybackState(on);
#endif
            if (!on) {
                if (ftp) {
                    ftp->stop();
                    ftpStatus = ftp->status();
                    ftpCardChanged = ftpCardChanged || ftpStatus.changes > 0;
                }
                return;
            }
            try {
                if (!downloader)
                    throw std::runtime_error("Networking is not available");
                downloader->startNetwork();
                if (!ftp)
                    ftp = std::make_unique<FtpServer>(root);
                ftp->start();
                ftpStatus = ftp->status();
                message.clear();
            } catch (const std::exception &e) {
#ifdef __SWITCH__
                appletSetMediaPlaybackState(false);
#endif
                message = e.what();
            }
        };
        std::string query;
        bool typing = false; // desktop only; the Switch uses the system keyboard
        size_t downloadRow = 0;
        // The chart being listened to on the download screen (its md5), and why
        // the last one would not play.
        std::string listenMd5, listenError;
        int downloadsSeen = 0;
        // Cover of the highlighted chart: requested once the cursor rests on it,
        // decoded off the main thread, then uploaded here.
        std::string artUrl;
        double artUrlAt = 0;
        bool artRequested = false, artSettled = false;
        SDL_Texture *downloadArt = nullptr;
        std::future<look::Image> artDecoding;
        std::vector<std::future<look::Image>> staleArt;
        std::vector<bool> owned; // which results are already in the library
        size_t ownedFor = 0;
        int ownedAt = -1;
        auto openSearch = [&]() {
#ifdef __SWITCH__
            if (askText(tr("Song, artist or charter"), query)) {
                downloader->search(query);
                downloadRow = 0;
            }
#else
            typing = true;
            SDL_StartTextInput();
#endif
        };
        SDL_Texture *albumArt = nullptr;
        // Covers that are done with. Destroying a texture that this frame's
        // queued draws still use makes the renderer stop and flush, which cost a
        // whole frame per cursor step; they go after the frame is presented.
        std::vector<SDL_Texture *> retired;
        auto retire = [&](SDL_Texture *&t) {
            if (t)
                retired.push_back(t);
            t = nullptr;
        };
        // Song preview on the song list: which song is playing, since when, and
        // when the cursor last moved (a preview waits for it to settle).
        std::string previewFolder;
        bool previewActive = false;
        // Stems for the next preview, opened and seeked off the main thread.
        std::future<std::shared_ptr<Audio::Prepared>> previewLoading;
        std::string previewLoadingFolder;
        std::vector<std::future<std::shared_ptr<Audio::Prepared>>> stalePreviews;
        double previewStartedAt = 0, selectionChangedAt = 0;
        // Charts load in the background. Moving the cursor only asks for the
        // song; once it rests for a moment a loader thread parses the chart and
        // decodes the cover, and the result is installed if it is still wanted.
        // Parsing on every step used to hitch the list on each move.
        std::future<Loaded> loading;
        std::vector<std::future<Loaded>> staleLoads; // superseded; dropped once done
        bool loadPending = false, messageFromLoad = false;
        auto install = [&](Loaded &&l) {
            retire(albumArt);
            albumArt = look::uploadArtwork(l.art);
            if (l.song) {
                song = std::move(l.song);
                longestSustain = 0;
                for (const auto &track : song->tracks)
                    for (const auto &note : track.notes)
                        for (double end : note.end)
                            longestSustain = std::max(longestSustain, end - note.time);
            } else {
                message = l.error, messageFromLoad = true;
                if (selected < entries.size())
                    entries[selected].error = l.error;
            }
        };
        // The cursor moved: drop the old song and queue the new one.
        auto selectEntry = [&]() {
            selectionChangedAt = now();
            song.reset();
            trackIndex = 0;
            retire(albumArt);
            if (messageFromLoad)
                message.clear(), messageFromLoad = false;
            if (loading.valid())
                staleLoads.push_back(std::move(loading));
            loadPending = !entries.empty();
        };
        // Loads the selected song right now, for the places that need it at once.
        auto loadSelected = [&]() {
            selectEntry();
            loadPending = false;
            if (!entries.empty())
                install(loadEntry(entries[selected].folder));
        };
        auto loadInFlight = [&]() { return loadPending || loading.valid(); };
        // Finishes whatever load the selection is waiting on, blocking if it must.
        auto finishLoad = [&]() {
            if (loadPending)
                loadSelected();
            else if (loading.valid()) {
                auto l = loading.get();
                if (selected < entries.size() && entries[selected].folder == l.folder && !song)
                    install(std::move(l));
            }
        };
        // Automatic practice chunks are named "Part N" by the core; translate those.
        auto sectionName = [](const std::string &name) {
            return name.rfind("Part ", 0) == 0 ? tr("Part {}", name.substr(5)) : name;
        };
        // Practice mode: a chosen run of sections, looped. `runStart` is where
        // the count-in counts down to: 0 for a whole song, the section otherwise.
        bool practiceMode = false;
        std::vector<Section> practiceList;
        size_t practiceFirst = 0, practiceLast = 0;
        int practiceStep = 0; // 0 choosing the first section, 1 the last
        size_t sectionRow = 0;
        double practiceFrom = 0, practiceTo = 0, runStart = 0;
        int practiceLoops = 0, lastLoopPct = -1;
        std::map<std::string, std::pair<size_t, size_t>> practiceMemory; // by song folder, this session
        constexpr double practicePreroll = 2.0, practiceLead = .6;
        // Where the audio restarts for a loop, and the silence before it.
        auto practiceAudio = [&](double &lead) {
            double at = practiceFrom - practicePreroll + song->offset;
            lead = practiceLead;
            if (at < 0)
                lead -= at, at = 0;
            return at;
        };
        // The solo call-out's second line ("+2,300"), and the last solo shown.
        std::string calloutSub;
        double shownSoloAt = -1e9, lastMissRumble = -1e9;
        // The final boss's song: Shout at the Devil when the library has it,
        // otherwise the heaviest chart the library has.
        auto bossSong = [&](const std::vector<career::Tier> &tiers) {
            for (const auto &e : entries) {
                std::string n = e.name;
                for (auto &ch : n)
                    ch = char(std::tolower(static_cast<unsigned char>(ch)));
                if (e.error.empty() && n.find("shout at the devil") != std::string::npos)
                    return career::Gig{e.folder.filename().string(), e.name, e.artist, -1};
            }
            career::Gig heaviest;
            for (const auto &t : tiers)
                for (const auto &g : t.songs)
                    if (heaviest.folder.empty() || g.rating > heaviest.rating)
                        heaviest = g;
            return heaviest;
        };
        // Setlists for a new (or rebuilt) career; a band career saves its boss's
        // song for the Inferno instead of a venue.
        // Weighing the setlists reads charts from the card (a few hundred on a
        // big library the first time; weights.cache keeps them after that):
        // tiersJob() gathers what that needs on the main thread and returns the
        // slow part, which touches nothing shared but `setlistCount`, so it can
        // run on a loader thread behind a loading notice that counts the charts.
        struct SetlistCount {
            std::atomic<size_t> read{0}, total{0};
        };
        std::shared_ptr<SetlistCount> setlistCount;
        auto tiersJob = [&](int difficulty) {
            std::vector<career::SetlistSong> pool;
            // Band careers and Expert careers end in the Inferno, against Lived.
            const bool inferno = bandCareer || difficulty == 3;
            career::Gig boss;
            if (inferno)
                boss = bossSong({});
            for (const auto &e : entries)
                if (e.error.empty() && (boss.folder.empty() || e.folder.filename().string() != boss.folder))
                    pool.push_back({e.folder, e.name, e.artist});
            auto count = setlistCount = std::make_shared<SetlistCount>();
            const fs::path cachePath = smoke ? fs::path() : weightsPath;
            return [pool = std::move(pool), boss, inferno, difficulty, count, cachePath]() mutable {
                career::WeightCache weights = cachePath.empty() ? career::WeightCache{} : career::loadWeightCache(cachePath);
                const auto before = weights;
                auto tiers = career::buildSetlists(pool, difficulty, &weights, [&](size_t read, size_t total) {
                    count->total = total, count->read = read;
                });
                if (!cachePath.empty() && weights != before) {
                    try {
                        career::saveWeightCache(cachePath, weights);
                    } catch (const std::exception &e) {
                        SDL_Log("Switch Hero: %s", e.what());
                    }
                }
                if (inferno && !tiers.empty()) {
                    // Without the boss's own song, the heaviest chart dealt.
                    if (boss.folder.empty())
                        for (const auto &t : tiers)
                            for (const auto &g : t.songs)
                                if (boss.folder.empty() || g.rating > boss.rating)
                                    boss = g;
                    career::addFinalBoss(tiers, boss);
                }
                return tiers;
            };
        };
        auto buildTiers = [&](int difficulty) { return tiersJob(difficulty)(); };
        std::future<std::vector<career::Tier>> tiersBuilding;
        bool tiersForNew = false; // a new career, or an old one's setlists dealt again
        // A song start in flight: the chart (for a career gig or a rival) and
        // the stems are opened on a loader thread, so picking a song never
        // freezes the screen while the card is read. Input waits meanwhile.
        struct Launch {
            std::unique_ptr<Song> song;
            std::shared_ptr<Audio::Prepared> audio;
            std::string error;
        };
        enum class LaunchKind { None, Solo, Multi, Gig, Rival };
        std::future<Launch> launching;
        LaunchKind launchKind = LaunchKind::None;
        std::shared_ptr<Audio::Prepared> readyAudio; // what start() and startMulti() take over
        bool launchDuel = false, launchTogether = false;
        int launchRival = -1;
        double busySince = 0;
        auto busy = [&]() { return launchKind != LaunchKind::None || tiersBuilding.valid(); };
        // A rival is open in the Battle menu once a career has reached them.
        career::Career soloSave, bandSave;
        auto rivalReached = [&](const career::Career &c, int r) {
            if (c.beaten.count(r))
                return true;
            for (size_t t = 0; t < c.tiers.size(); ++t)
                if (c.tiers[t].rival == r && c.duelOpen(scores, t))
                    return true;
            return false;
        };
        auto rivalSong = [&](const career::Career &c, int r) {
            for (const auto &t : c.tiers)
                if (t.rival == r)
                    return t.duel;
            return career::Gig{};
        };
        auto openBattle = [&]() {
            // Read both careers as they are on the card, whichever one `career` holds.
            if (bandCareer)
                bandSave = career, soloSave.load(careerPath);
            else
                soloSave = career, bandSave.load(bandPath);
            bandSave.bandMode = true;
            battleRow = std::min<size_t>(battleRow, duel::rivals().size());
            screen = Screen::Battle;
        };
        // The Battle menu lists rivals in the order a career meets them, Lived last.
        auto battleRival = [&](size_t row) {
            static const int order[7] = {0, 1, 2, 4, 5, 6, duel::finalBoss};
            return row < 7 ? order[row] : -1;
        };
        auto battleOpen = [&](int r) {
            const bool band = duel::rivals()[size_t(r)].bandOnly;
            return rivalReached(bandSave, r) || (!band && rivalReached(soloSave, r));
        };
        // Fresh run state shared by a whole song and each practice loop.
        auto newRun = [&]() {
            if (singPart >= 0) {
                callout.clear(), calloutSub.clear(), calloutAt = -1, milestone = 0, wasPower = false;
                shownMisses = 0, shownCount = -1, shownScore = 0, shownMultiplier = 1, shownSoloAt = -1e9;
                session.reset();
                duelState.reset(), duelOutcome = 0;
                vocal = std::make_unique<VocalSession>(*song, song->vocals[size_t(singPart)], singDifficulty);
                vocal->noFail = settings.noFail || practiceMode;
                vocal->gate = settings.micGate();
                if (practiceMode)
                    vocal->startAt(practiceFrom);
                singerTrail.clear(), shownRated = -1;
                return;
            }
            vocal.reset();
            session = std::make_unique<Session>(*song, song->tracks[trackIndex]);
            session->gamepadMode = settings.gamepad && !settings.wiiGuitar;
            session->noFail = (settings.noFail || practiceMode) && !duelRun;
            duelState.reset();
            duelOutcome = 0;
#ifndef __SWITCH__
            if (const char *d = std::getenv("SWITCH_HERO_DUEL"))
                duelRun = true, duelRival = std::atoi(d) % 7, session->noFail = true;
#endif
            if (duelRun)
                duelState = std::make_unique<duel::Duel>(*session->track, duelRival, uint32_t(SDL_GetTicks()));
#ifndef __SWITCH__
            if (const char *fx = std::getenv("SWITCH_HERO_DUEL_FX"); fx && duelState) {
                const std::string f = fx;
                auto &e = duelState->onPlayer;
                e.kind = f == "lefty" ? duel::Attack::Lefty : f == "speed" ? duel::Attack::Speed
                       : f == "blackout" ? duel::Attack::Blackout : duel::Attack::String;
                e.from = 0, e.until = 1e9, e.lane = 1, e.presses = 4;
                duelState->armed = 1;
            }
#endif
            session->window = Session::windowFor(session->track->difficulty, settings.hitWindow);
            if (practiceMode)
                session->startAt(practiceFrom);
            callout.clear(), calloutSub.clear(), calloutAt = -1, milestone = 0, wasPower = false;
            shownMisses = 0, shownCount = -1, shownScore = 0, shownMultiplier = 1, shownSoloAt = -1e9;
        };
        auto start = [&]() {
            if (!song)
                return;
            if (singPart >= 0 && song->vocals[size_t(singPart)].empty())
                singPart = -1;
            if (singPart >= 0) {
                // Without a microphone there is nothing to sing into: say so
                // rather than start a song that can only be failed.
                mic.setGate(settings.micGate());
                if (!mic.open(settings.micDevice)) {
                    audio.playSfx(Sfx::Back);
                    message = micProblem();
                    screen = Screen::Select, selectStep = 1;
                    return;
                }
                vocalLane.setup(*song, singPart >= Harmony1);
            }
            try {
                look::prepareGems();
                if (practiceMode) {
                    double lead;
                    const double at = practiceAudio(lead);
                    audio.loadAt(*song, at, lead, std::move(readyAudio));
                    runStart = practiceFrom;
                    practiceLoops = 0, lastLoopPct = -1;
                } else {
                    audio.load(*song, std::move(readyAudio));
                    runStart = 0;
                }
                multi.reset(); // single player owns the screen again
                newRun();
                // Karaoke: the song's own singer, turned down while you sing.
                audio.setVocalsGain(singPart >= 0 ? originalVocalsGain(settings.originalVocals) : 1);
                openVideo();
                previewActive = false, previewFolder.clear(); // load() replaced the preview
                settings.lastSong = song->folder.filename().string();
                audio.pause(false);
                restartClock();
                newBest = false, previousBest = -1;
                screen = Screen::Playing;
                message.clear();
            } catch (const std::exception &e) {
                audio.stop();
                message = e.what();
                screen = Screen::Library;
            }
        };
        auto openLobby = [&]() {
            if (!song)
                return;
            lobbyParts = songParts(*song, false); // the singer has a seat of their own, the mic
            micSeat = -1, micSeatDiff = careerRun ? career.difficulty : settings.difficulty;
            for (auto &s : seats) {
                // A fresh seat for this song, keeping the player's highway and colours.
                const int highway = s.highway < 0 ? settings.highway : s.highway;
                const int palette = s.palette < 0 ? settings.palette : s.palette;
                const int lefty = s.lefty;
                s = Seat{};
                s.highway = highway, s.palette = palette, s.lefty = lefty;
            }
            // Player one starts with their solo lefty setting; everyone else
            // starts right-handed. Each seat keeps its pick between songs.
            for (size_t i = 0; i < seats.size(); ++i)
                if (seats[i].lefty < 0)
                    seats[i].lefty = i == 0 && settings.lefty ? 1 : 0;
            // Player one is already here: they are the one who picked the song.
            seats[0].joined = true;
            for (auto &s : seats) {
                for (size_t i = 0; i < lobbyParts.size(); ++i)
                    if (partIndex(lobbyParts[i]) == settings.part)
                        s.partRow = int(i);
                s.diffRow = nearestDifficulty(*song, lobbyParts.empty() ? std::string() : lobbyParts[size_t(s.partRow)],
                                              careerRun ? career.difficulty : settings.difficulty);
            }
            lobbyRow = 0;
            message.clear();
            screen = Screen::Lobby;
        };
        // Multiplayer attacks: a band throws at the rival, battlers at each other.
        auto throwAttack = [&](size_t i, double time) {
            --seatArmed[i];
            if (multiMode == MultiMode::BandDuel && duelState) {
                duelState->armed = 1;
                seatThrown[i] = duelState->fire(time), seatThrownAt[i] = time;
                // An attack also pulls any bandmate who dropped out back in.
                for (size_t k = 0; k < multi->members(); ++k)
                    if (multi->isOut(k))
                        multi->out[k] = 0, multi->meterOf(k) = MultiSession::reviveMeter, multi->savedAt = time;
                audio.playSfx(Sfx::StarPower);
                return;
            }
            // Battle: it lands on the leader among the others still standing.
            int target = -1;
            for (size_t k = 0; k < multi->size(); ++k)
                if (k != i && !multi->isOut(k) && (target < 0 || (*multi)[k].score > (*multi)[size_t(target)].score))
                    target = int(k);
            if (target < 0)
                return;
            duel::Effect e;
            e.kind = duel::pickAttack(uint64_t(time * 1000) * 4 + i);
            e.from = time, e.until = time + duel::Duel::attackLife;
            if (e.kind == duel::Attack::String)
                e.lane = int(uint64_t(time * 977) % 3), e.presses = duel::Duel::stringPresses,
                e.until = time + duel::Duel::attackLife * 1.5;
            seatFx[size_t(target)] = e, seatFrom[size_t(target)] = int(i), seatStruckAt[size_t(target)] = time;
            auto &victim = (*multi)[size_t(target)];
            victim.meter = std::max(0.0, victim.meter - duel::Duel::attackDamage * .75);
            seatThrown[i] = e.kind, seatThrownAt[i] = time;
            audio.playSfx(Sfx::StarPower);
        };
        // Where a multiplayer run goes back to.
        auto multiHome = [&]() { return careerRun ? Screen::Career : battleRun ? Screen::Battle : Screen::Library; };
        // The end of a band or battle run: stars, the winner, and what the career makes of it.
        auto finishMulti = [&](bool failed) {
            std::vector<int> stars;
            for (size_t i = 0; i < multi->size(); ++i) {
                seatStars[i] = failed ? 0 : starsFor((*multi)[i].accuracy(), false);
                stars.push_back(seatStars[i]);
            }
            // The singer's stars count towards the band's like anyone's.
            singerStars = (failed || multi->singers.empty()) ? 0 : starsFor(multi->singers.front().accuracy(), false);
            if (!multi->singers.empty())
                stars.push_back(singerStars);
            bandStarsNow = failed ? 0 : career::bandAverage(stars);
            if (multiMode == MultiMode::Battle) {
                // The last one standing, or the fullest meter, then the best score.
                battleWinner = 0;
                for (size_t i = 1; i < multi->size(); ++i) {
                    const auto &a = (*multi)[i], &b = (*multi)[size_t(battleWinner)];
                    const bool aIn = !multi->isOut(i), bIn = !multi->isOut(size_t(battleWinner));
                    if (std::make_tuple(aIn, a.meter, a.score) > std::make_tuple(bIn, b.meter, b.score))
                        battleWinner = int(i);
                }
                return;
            }
            const bool isDuel = multiMode == MultiMode::BandDuel && duelState;
            if (isDuel)
                duelOutcome = !failed && (duelState->rivalOut() || multi->bandMeter() >= duelState->rivalMeter) ? 1 : -1;
            if (!careerRun || careerTier >= career.tiers.size())
                return;
            const auto &tier = career.tiers[careerTier];
            careerCash.clear(), careerNewsAt = now();
            if (isDuel) {
                const auto &rv = duel::rivals()[size_t(duelRival)];
                if (duelOutcome > 0) {
                    if (!career.beaten.count(duelRival)) {
                        career.beaten.insert(duelRival);
                        const int prize = career::Career::duelPrize(duelRival);
                        career.cash += prize;
                        careerCash = tr("+${} prize", grouped(prize));
                    }
                    if (duelRival == duel::finalBoss)
                        careerNews = tr("{} sent {} back downstairs. Legends forever!", career.band, rv.name);
                    else if (careerTier + 1 < career.tiers.size())
                        careerNews = tr("You beat {}! NEW VENUE: {}", rv.name,
                                        tr(career::venues()[size_t(career.tiers[careerTier + 1].venue)].name));
                    else
                        careerNews = tr("You beat {}! {} rules the world", rv.name, career.band);
                } else
                    careerNews = tr("{} wins this one. Throw more attacks!", rv.name);
            } else if (failed || tier.songs.empty()) {
                careerNews = tr("The crowd booed the band off. Everyone has to play!");
            } else {
                const auto &gig = tier.songs[std::min(careerSong, tier.songs.size() - 1)];
                career.recordBand(gig, bandStarsNow);
                const int earned = career.award(gig, careerTier, bandStarsNow);
                careerCash = earned ? tr("+${} cash", grouped(earned)) : std::string();
                if (!careerHadNext && career.tierOpen(scores, careerTier + 1))
                    careerNews = tr("NEW VENUE: {}", tr(career::venues()[size_t(career.tiers[careerTier + 1].venue)].name));
                else if (!careerHadEncore && career.encoreOpen(scores, careerTier))
                    careerNews = tr("ENCORE! The crowd wants one more");
                else
                    careerNews = tr("Gig done at {}", tr(career::venues()[size_t(tier.venue)].name));
            }
            saveCareer();
        };
        auto startMulti = [&]() {
            if (!song)
                return;
            std::vector<const Track *> tracks;
            std::vector<size_t> whose; // seat index behind each track, in order
            for (size_t p = 0; p < seats.size(); ++p) {
                if (!seats[p].joined)
                    continue;
                const std::string part =
                    lobbyParts.empty() ? std::string() : lobbyParts[size_t(seats[p].partRow)];
                const int index = findTrack(*song, part, seats[p].diffRow);
                if (index < 0) {
                    message = tr("Player {} has no chart for that difficulty", p + 1);
                    audio.playSfx(Sfx::Back);
                    return;
                }
                seats[p].track = size_t(index);
                tracks.push_back(&song->tracks[size_t(index)]);
                whose.push_back(p);
            }
            const int sung = multiMode == MultiMode::Battle || micSeat < 0 || song->vocals[size_t(micSeat)].empty() ? -1 : micSeat;
            if (tracks.size() + (sung >= 0 ? 1 : 0) < 2) {
                message = tr("Multiplayer needs at least two players");
                audio.playSfx(Sfx::Back);
                return;
            }
            if (sung >= 0) {
                mic.setGate(settings.micGate());
                if (!mic.open(settings.micDevice)) {
                    message = micProblem();
                    audio.playSfx(Sfx::Back);
                    return;
                }
                vocalLane.setup(*song, sung >= Harmony1);
                singerTrail.clear(), shownRated = -1;
            }
            try {
                // Every player's gems, fret buttons and highway surface are made
                // now: fret buttons cannot be baked while a pane is being drawn,
                // and painting a surface there would stall that frame.
                for (size_t p : whose) {
                    look::preparePalette(size_t(seats[p].palette));
                    look::prepareBoard(highwayThemes[size_t(seats[p].highway)].surface);
                }
                look::preparePalette(size_t(settings.palette));
                audio.load(*song, std::move(readyAudio));
                multi = std::make_unique<MultiSession>(*song, tracks, settings.hitWindow);
                if (sung >= 0) {
                    multi->addSinger(*song, sung, micSeatDiff);
                    multi->singers.back().gate = settings.micGate();
                }
                audio.setVocalsGain(sung >= 0 ? originalVocalsGain(settings.originalVocals) : 1);
                vocal.reset();
                lobbySeats = whose;
                openVideo();
                // Band rules, attacks and the rival, for the modes that have them.
                multi->band = multiMode == MultiMode::Band || multiMode == MultiMode::BandDuel;
                seatFx.fill(duel::Effect{}), seatArmed.fill(0), seatThrown.fill(duel::Attack::None);
                seatThrownAt.fill(-1e9), seatStruckAt.fill(-1e9), seatLastFrets.fill(0), seatStars.fill(0), seatFrom.fill(-1);
                lastRivalStrike = -1e9, bandStarsNow = 0, battleWinner = -1, duelOutcome = 0;
                duelState.reset();
                if (multiMode == MultiMode::BandDuel)
                    duelState = std::make_unique<duel::Duel>(*tracks.front(), duelRival, uint32_t(SDL_GetTicks()));
                stage::reset();
                for (auto &p : multi->players)
                    p.gamepadMode = settings.gamepad && !settings.wiiGuitar;
                // The rock meter still moves and still reads red on a player's own
                // board, but nobody is ejected: see MultiSession's comment.
                session.reset();
                previewActive = false, previewFolder.clear();
                settings.lastSong = song->folder.filename().string();
                audio.pause(false);
                restartClock();
                callout.clear(), calloutAt = -1, milestone = 0, wasPower = false;
                newBest = false, previousBest = -1;
                shownMisses = 0, shownCount = -1, shownScore = 0, shownMultiplier = 1;
                // One shared stream for everyone, so the guitar is never ducked:
                // muting it because one of four players is struggling would
                // punish the other three for their mistake.
                audio.muteGuitar(false);
                // Count everyone in, as resuming does. Four players cannot all
                // be watching the moment the song is picked, and the first notes
                // arrive too soon for whoever looked away.
                audio.pause(true);
                countdownAt = now(), countdownShown = 0;
                pauseRow = 0;
                seatCallout.fill(std::string());
                seatCalloutAt.fill(-1);
                seatMilestone.fill(0);
                seatShownMisses.fill(0);
                seatWasPower.fill(false);
                screen = Screen::Countdown;
                message.clear();
            } catch (const std::exception &e) {
                audio.stop();
                multi.reset();
                message = e.what();
                screen = Screen::Library;
            }
        };
        // Starts a song without stalling the frame: `folder` is a chart still to
        // load (a career gig, a rival's song); otherwise the song in hand starts.
        auto launch = [&](LaunchKind kind, fs::path folder = {}, bool withAudio = true) {
            if (busy() || (folder.empty() && !song))
                return;
            double at = 0;
            if (kind == LaunchKind::Solo && practiceMode) {
                double lead;
                at = practiceAudio(lead);
            }
            std::vector<fs::path> stems;
            double length = 0;
            if (folder.empty())
                stems = song->audio, length = song->duration + song->offset;
            launchKind = kind, busySince = now();
            launching = std::async(std::launch::async, [folder = std::move(folder), stems = std::move(stems), length, at,
                                                        withAudio]() mutable {
                runInBackground();
                Launch l;
                try {
                    if (!folder.empty()) {
                        l.song = std::make_unique<Song>(loadSong(folder));
                        stems = l.song->audio, length = l.song->duration + l.song->offset;
                    }
                    if (withAudio)
                        l.audio = Audio::prepare(std::move(stems), length, at);
                } catch (const std::exception &e) {
                    l.error = e.what();
                }
                return l;
            });
        };
        // The difficulty rows run easy to expert, top to bottom.
        auto selectedPart = [&]() { return parts.empty() ? std::string() : parts[size_t(partRow)]; };
        auto openSelect = [&](bool askPart) {
            if (!song)
                return;
            parts = songParts(*song);
            partRow = 0;
            for (size_t i = 0; i < parts.size(); ++i)
                if (partIndex(parts[i]) == settings.part)
                    partRow = int(i);
            diffRow = nearestDifficulty(*song, selectedPart(), settings.difficulty);
            // A song with one part goes straight to its difficulties.
            selectStep = askPart && parts.size() > 1 ? 0 : 1;
            message.clear();
            screen = Screen::Select;
        };
        // Practice: the next loop starts at once from the open streams.
        auto restartLoop = [&]() {
            double lead;
            const double at = practiceAudio(lead);
            audio.rewind(at, lead);
            newRun();
            audio.pause(false);
            restartClock();
            screen = Screen::Playing;
        };
        auto openSections = [&]() {
            practiceList = practiceSections(*song);
            const auto remembered = practiceMemory.find(song->folder.string());
            if (remembered != practiceMemory.end() && remembered->second.second < practiceList.size())
                practiceFirst = remembered->second.first, practiceLast = remembered->second.second;
            else
                practiceFirst = practiceLast = 0;
            sectionRow = practiceFirst, practiceStep = 0;
            message.clear();
            screen = Screen::Sections;
        };
        // The title menu opens straight away; the selected chart loads in the
        // background like any cursor move, so a big chart or a slow cover never
        // holds the game on the finished loading screen. The smoke test plays
        // at once, so it loads up front.
        if (smoke)
            loadSelected();
        else
            selectEntry();
        if (smoke) {
            if (!song)
                throw std::runtime_error("Smoke test needs a valid song");
            start();
            if (screen != Screen::Playing)
                throw std::runtime_error(message);
        }
        while (running) {
#ifdef __SWITCH__
            if (!appletMainLoop())
                break;
#endif
            clockRead = false;
            pressStamped = false;
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                const bool pressEvent =
                    event.type == SDL_CONTROLLERBUTTONDOWN || (event.type == SDL_KEYDOWN && !event.key.repeat) ||
                    (event.type == SDL_CONTROLLERAXISMOTION && event.caxis.value > 16000 &&
                     (event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ||
                      event.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT));
                if (pressEvent && (!pressStamped || SDL_TICKS_PASSED(pressedAt, event.common.timestamp)))
                    pressedAt = event.common.timestamp, pressStamped = true;
                if (typing && event.type == SDL_TEXTINPUT && query.size() < 100)
                    query += event.text.text;
                if (typing && event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_BACKSPACE)
                    while (!query.empty()) {
                        // Drop one whole UTF-8 character.
                        const bool lead = (static_cast<unsigned char>(query.back()) & 0xC0) != 0x80;
                        query.pop_back();
                        if (lead)
                            break;
                    }
                if (event.type == SDL_QUIT)
                    running = false;
                if (event.type == SDL_RENDER_TARGETS_RESET || event.type == SDL_RENDER_DEVICE_RESET) {
                    look::rebuild();
                    SDL_DestroyTexture(previewTarget); // made again on the next preview frame
                    previewTarget = nullptr;
                }
                if (!smoke && event.type == SDL_WINDOWEVENT &&
                    event.window.event == SDL_WINDOWEVENT_FOCUS_LOST && screen == Screen::Playing) {
                    frozen = audio.position() - song->offset;
                    audio.pause(true);
                    screen = Screen::Paused;
                }
                if (event.type == SDL_CONTROLLERDEVICEREMOVED && screen == Screen::Playing) {
                    frozen = audio.position() - song->offset;
                    audio.pause(true);
                    screen = Screen::Paused;
                    message = tr("Controller disconnected");
                }
            }
            if (virtualPad && session && screen == Screen::Playing) {
                for (int b = 0; b < 15; ++b)
                    SDL_JoystickSetVirtualButton(virtualPad, b, 0);
                SDL_JoystickSetVirtualAxis(virtualPad, 4, -32768);
                SDL_JoystickSetVirtualAxis(virtualPad, 5, -32768);
                if (session->next < session->track->notes.size()) {
                    const auto &note = session->track->notes[session->next];
                    double t = audio.position() - song->offset;
                    if (t >= note.time - .015 && t <= note.time + .08) {
                        if (smokeGuitar)
                            SDL_JoystickSetVirtualButton(virtualPad, 11, 1);
                        else if (note.mask == 32)
                            SDL_JoystickSetVirtualButton(virtualPad, settings.controls().open, 1);
                        for (int l = 0; l < 5; ++l)
                            if (note.mask & (1 << l)) {
                                int b = settings.controls().frets[size_t(l)];
                                if (b >= 32)
                                    SDL_JoystickSetVirtualAxis(virtualPad, b - 28, 32767);
                                else
                                    SDL_JoystickSetVirtualButton(virtualPad, b, 1);
                            }
                    }
                }
                SDL_JoystickUpdate();
            }
            controller.updateRumble();
            const bool wasConnected = controller.connected();
            float whammyInput = 0;
            uint64_t buttons = controller.read(settings.wiiGuitar, screen == Screen::Playing || screen == Screen::Calibrate,
                                               &pressedAtSeconds, 0, &whammyInput),
                     pressed = buttons & ~previousButtons;
            if (wasConnected && !controller.connected() && screen == Screen::Playing) {
                frozen = audio.position() - song->offset;
                audio.pause(true);
                screen = Screen::Paused;
                message = tr("Controller disconnected");
            }
            const auto *keys = SDL_GetKeyboardState(nullptr);
            auto key = [&](SDL_Scancode k) { return !busy() && keys[k] && !previousKeys[k]; };
            auto press = [&](int b) { return bool(pressed & bit(b)); };
            bool up = press(11) || key(SDL_SCANCODE_UP), down = press(12) || key(SDL_SCANCODE_DOWN),
                 left = press(13) || key(SDL_SCANCODE_LEFT), right = press(14) || key(SDL_SCANCODE_RIGHT);
            {
                // Not where up and down strum (a song, the count-in, calibration),
                // and not on the delete prompt, where holding would flip the answer.
                const bool menu = screen != Screen::Playing && screen != Screen::Countdown &&
                                  screen != Screen::Calibrate && !confirmDelete && remapping < 0 && !typing;
                const std::array<std::pair<int, SDL_Scancode>, 4> held = {
                    std::pair{11, SDL_SCANCODE_UP}, {12, SDL_SCANCODE_DOWN}, {13, SDL_SCANCODE_LEFT}, {14, SDL_SCANCODE_RIGHT}};
                bool *fire[4] = {&up, &down, &left, &right};
                const double t = now();
                for (size_t i = 0; i < 4; ++i) {
                    auto &r = repeats[i];
                    if (!menu || !((buttons & bit(held[i].first)) || keys[held[i].second])) {
                        r.since = -1;
                        continue;
                    }
                    if (r.since < 0) {
                        // The press itself already counted; the first repeat waits.
                        r.since = t, r.next = t + .35;
                    } else if (t >= r.next) {
                        *fire[i] = true;
                        r.next = t + (t - r.since > 1.6 ? .045 : .09);
                    }
                }
            }
            bool accept = press(1) || key(SDL_SCANCODE_RETURN), back = press(4) || key(SDL_SCANCODE_ESCAPE),
                 pause = press(6) || key(SDL_SCANCODE_P);
            // Guitar frets act as menu shortcuts only outside gameplay.
            // Holding Minus for two seconds always gets back to the song list on
            // normal controls, whatever the controller mode is set to.
            if (buttons & bit(4)) {
                if (!escapeStart)
                    escapeStart = SDL_GetTicks64();
                else if (SDL_GetTicks64() - escapeStart > 2000 && screen != Screen::Library &&
                         screen != Screen::Main && screen != Screen::Language) {
                    escapeStart = 0;
                    settings.wiiGuitar = false;
                    audio.stop();
                    audio.playSfx(Sfx::Back);
                    remapping = -1;
                    message = goodNews = tr("Controller mode reset to press-to-hit");
                    screen = Screen::Library;
                }
            } else
                escapeStart = 0;
            // While calibration is taking taps the guitar is an instrument, not a menu.
            bool guitarMenu = settings.wiiGuitar && screen != Screen::Playing &&
                              !(screen == Screen::Calibrate && !calibration.done());
            // The guitar's menu shortcuts follow its fret layout, so a guitar
            // whose buttons arrive elsewhere still gets green confirm, red back.
            const Controls &ctl = settings.controls();
            const int greenFret = settings.guitar.frets[0], redFret = settings.guitar.frets[1],
                      yellowFret = settings.guitar.frets[2], blueFret = settings.guitar.frets[3];
            accept = accept || (guitarMenu && press(greenFret));
            back = back || (guitarMenu && press(redFret));
            // B backs out of menus, as everywhere else on the Switch (button 0 is
            // the B position on both backends). Not where B is a fret: during
            // play and the resume count-in, while calibration takes taps, while
            // rebinding a fret (B may be the button being bound), in the
            // controller test (B is pressed to test it), or in Wii guitar mode,
            // where it is the orange fret. Minus still works everywhere.
            const bool bBacks = !settings.wiiGuitar && screen != Screen::Playing && screen != Screen::Countdown &&
                                !(screen == Screen::Calibrate && !calibration.done() && !calibratingMic) && remapping < 0 &&
                                !diagnostics;
            back = back || (bBacks && press(0));
            bool secondary = press(2) || (guitarMenu && press(yellowFret));
            // Nothing is pressed while a song or the setlists load: the screen
            // keeps drawing, but the choice just made cannot be changed under it.
            const bool inputHeld = busy();
            if (inputHeld)
                up = down = left = right = accept = back = pause = secondary = false, pressed = 0;
            uint8_t frets = fretsHeld(buttons, ctl.frets);
            SDL_Scancode fretKeys[] = {SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D, SDL_SCANCODE_F,
                                       SDL_SCANCODE_G};
            for (int i = 0; i < 5; ++i)
                if (keys[fretKeys[i]])
                    frets |= uint8_t(1 << i);
            auto openDownloads = [&]() {
                audio.playSfx(Sfx::Select, .7f);
                try {
                    if (!downloader) {
                        downloader = std::make_unique<Downloader>(root);
                        downloader->search(""); // newest charts until the player searches
                    }
                    downloadsSeen = downloader->view().downloads;
                    downloadReturn = screen;
                    message.clear();
                    screen = Screen::Download;
                } catch (const std::exception &e) {
                    message = e.what();
                }
            };
            auto openOptions = [&]() {
                audio.playSfx(Sfx::Select, .7f);
                optionsReturn = screen;
                optionsPage = -1, confirmReset = false;
                message.clear();
                screen = Screen::Settings;
            };
            // The microphone listens while a sung song is on screen, on the mic
            // check and while it is calibrated, and is closed otherwise, so the
            // console's input is held only while it is needed.
            {
                const bool singing = (vocal || (multi && !multi->singers.empty())) &&
                                     (screen == Screen::Playing || screen == Screen::Paused || screen == Screen::Countdown);
                const bool wantMic = singing || screen == Screen::MicCheck || (screen == Screen::Calibrate && calibratingMic);
                if (!wantMic) {
                    if (mic.active())
                        mic.close();
                    micTried = false;
                } else if (!mic.active() && !micTried) {
                    micTried = true;
                    mic.setGate(settings.micGate());
                    if (!mic.open(settings.micDevice))
                        message = micProblem();
                }
                mic.setGate(settings.micGate());
                mic.setBoost(settings.micBoost[size_t(mic.kind())]);
                micFrames.clear();
                mic.drain(micFrames);
                // A microphone that stops mid-song (unplugged) says so.
                if (mic.active() && !mic.error().empty() && message.empty())
                    message = micProblem();
            }
            if (screen == Screen::Language) {
                // Moving the cursor switches the language at once, so each
                // choice previews itself. There is nothing to back out to.
                if (up || down) {
                    languageRow = (languageRow + lang::Count + (down ? 1 : -1)) % lang::Count;
                    lang::set(lang::Language(languageRow));
                    audio.playSfx(Sfx::Move);
                }
                if (accept) {
                    settings.language = languageRow;
                    try {
                        settings.save(config);
                    } catch (const std::exception &e) {
                        SDL_Log("Switch Hero: %s", e.what());
                    }
                    audio.playSfx(Sfx::Select, .7f);
                    screen = Screen::Main;
                }
            } else if (screen == Screen::Main) {
                // Career, band career, quickplay, practice, multiplayer, battle, download, options, quit.
                constexpr int quitRow = 8;
                if (up || down) {
                    mainRow = (mainRow + quitRow + 1 + (down ? 1 : -1)) % (quitRow + 1);
                    audio.playSfx(Sfx::Move);
                }
                // Back walks to Quit rather than quitting, so mashing back never exits.
                if (back && mainRow != quitRow) {
                    mainRow = quitRow;
                    audio.playSfx(Sfx::Move);
                } else if (accept || (back && mainRow == quitRow)) {
                    careerRun = false, duelRun = false, battleRun = false, multiMode = MultiMode::Versus;
                    if (mainRow <= 1) {
                        audio.playSfx(Sfx::Select, .7f);
                        message.clear();
                        practiceMode = false, multiplayer = false;
                        useCareer(mainRow == 1);
                        if (!career.active) {
                            careerSetup = 1, careerBand = career::bandName(careerSeed);
                        } else {
                            careerSetup = -1;
                            if (career.stale) {
                                // Setlists from before they were weighed by their charts: deal them
                                // again as a ladder, keeping the band, cash, shop and beaten rivals.
                                tiersForNew = false, busySince = now();
                                tiersBuilding = std::async(std::launch::async, [job = tiersJob(career.difficulty)]() mutable {
                                    runInBackground();
                                    return job();
                                });
                            }
                            // Open on the furthest venue reached.
                            careerTier = 0;
                            for (size_t t = 0; t < career.tiers.size(); ++t)
                                if (career.tierOpen(scores, t))
                                    careerTier = t;
                            careerSong = 0;
                        }
                        screen = Screen::Career;
                    } else if (mainRow <= 3) {
                        // Practice picks a song the same way, then its sections.
                        practiceMode = mainRow == 3;
                        multiplayer = false;
                        audio.playSfx(Sfx::Select, .7f);
                        message.clear();
                        screen = Screen::Library;
                    } else if (mainRow == 4) {
                        // Multiplayer is docked-only: four boards on the handheld
                        // screen are unreadable, and players two to four have no
                        // way to hold a Joy-Con that is attached to the console.
                        if (!platform::docked()) {
                            audio.playSfx(Sfx::Back);
                            message = tr("Multiplayer needs the console in its dock");
                        } else {
                            audio.playSfx(Sfx::Select, .7f);
                            message.clear();
                            practiceMode = false;
                            multiplayer = true;
                            screen = Screen::Library;
                        }
                    } else if (mainRow == 5) {
                        audio.playSfx(Sfx::Select, .7f);
                        message.clear();
                        practiceMode = false, multiplayer = false;
                        openBattle();
                    } else if (mainRow == 6)
                        openDownloads();
                    else if (mainRow == 7)
                        openOptions();
                    else
                        running = false;
                }
            } else if (screen == Screen::Career && careerSetup >= 0) {
                // A new career: name the band, pick the difficulty, build the setlists.
                if (up || down) {
                    careerSetup = std::clamp(careerSetup + (down ? 1 : -1), 0, 3);
                    audio.playSfx(Sfx::Move);
                }
                if (secondary) {
                    careerBand = career::bandName(++careerSeed);
                    audio.playSfx(Sfx::Toggle);
                }
#ifdef __SWITCH__
                if (press(3)) {
                    std::string typed = careerBand;
                    if (askText(tr("Band name"), typed) && !typed.empty())
                        careerBand = typed.substr(0, 40);
                }
#endif
                if (back) {
                    audio.playSfx(Sfx::Back);
                    careerSetup = -1;
                    screen = Screen::Main;
                } else if (accept) {
                    audio.playSfx(Sfx::Select, .7f);
                    tiersForNew = true, busySince = now();
                    tiersBuilding = std::async(std::launch::async, [job = tiersJob(careerSetup)]() mutable {
                        runInBackground();
                        return job();
                    });
                }
            } else if (screen == Screen::Career) {
                const size_t tiers = career.tiers.size();
                careerTier = std::min(careerTier, tiers ? tiers - 1 : 0);
                const size_t songsHere =
                    tiers ? career.tiers[careerTier].songs.size() + (career.tiers[careerTier].rival >= 0 ? 1 : 0) : 0;
                if ((left || right) && tiers) {
                    const size_t next = left ? (careerTier ? careerTier - 1 : 0) : std::min(tiers - 1, careerTier + 1);
                    if (next != careerTier) {
                        careerTier = next, careerSong = 0;
                        audio.playSfx(Sfx::Move);
                    }
                }
                if ((up || down) && songsHere) {
                    careerSong = (careerSong + songsHere + (down ? 1 : size_t(-1))) % songsHere;
                    audio.playSfx(Sfx::Move);
                }
                if (secondary) {
                    audio.playSfx(Sfx::Select, .7f);
                    shopRow = 0;
                    screen = Screen::Shop;
                } else if (press(3) || key(SDL_SCANCODE_R)) {
                    // A new career: same cash and shop, new band and setlists.
                    audio.playSfx(Sfx::Select, .7f);
                    careerSetup = career.difficulty, careerBand = career.band;
                } else if (back) {
                    audio.playSfx(Sfx::Back);
                    screen = Screen::Main;
                } else if (accept && songsHere) {
                    const auto &tier = career.tiers[careerTier];
                    const bool isDuel = tier.rival >= 0 && careerSong == tier.songs.size();
                    const bool encore = !isDuel && careerSong + 1 == tier.songs.size() && tier.songs.size() > 1;
                    if (bandCareer && !platform::docked()) {
                        audio.playSfx(Sfx::Back);
                        message = tr("Multiplayer needs the console in its dock");
                    } else if (isDuel && !career.duelOpen(scores, careerTier)) {
                        audio.playSfx(Sfx::Back);
                        message = tr("{} is waiting: play the encore first", duel::rivals()[size_t(tier.rival)].name);
                    } else if (!career.tierOpen(scores, careerTier)) {
                        audio.playSfx(Sfx::Back);
                        message = tr("Locked: play the encore of the venue before this one");
                    } else if (encore && !career.encoreOpen(scores, careerTier)) {
                        audio.playSfx(Sfx::Back);
                        message = tr("The crowd wants more first: clear three songs to unlock the encore");
                    } else {
                        // The chart and its stems load behind the screen; the gig
                        // starts where the launch lands (see finishLaunch).
                        const auto &gig = isDuel ? tier.duel : tier.songs[careerSong];
                        message.clear();
                        audio.playSfx(Sfx::Select);
                        launchDuel = isDuel, launchRival = isDuel ? tier.rival : -1;
                        launch(LaunchKind::Gig, root / gig.folder, !bandCareer);
                    }
                }
            } else if (screen == Screen::Battle) {
                // The rivals a career has reached, alone or as a band, and player against player.
                const size_t rows = duel::rivals().size() + 1;
                if (up || down) {
                    battleRow = (battleRow + rows + (down ? 1 : size_t(-1))) % rows;
                    audio.playSfx(Sfx::Move);
                }
                if ((left || right) && battleRow < duel::rivals().size() && !duel::rivals()[size_t(battleRival(battleRow))].bandOnly) {
                    battleBand = 1 - battleBand;
                    audio.playSfx(Sfx::Toggle);
                }
                if (back) {
                    audio.playSfx(Sfx::Back);
                    message.clear();
                    screen = Screen::Main;
                } else if (accept) {
                    const bool pvp = battleRow == duel::rivals().size();
                    const int r = pvp ? -1 : battleRival(battleRow);
                    const bool together = pvp || battleBand == 1 || duel::rivals()[size_t(r)].bandOnly;
                    careerRun = false, practiceMode = false;
                    if (together && !platform::docked()) {
                        audio.playSfx(Sfx::Back);
                        message = tr("Multiplayer needs the console in its dock");
                    } else if (pvp) {
                        audio.playSfx(Sfx::Select, .7f);
                        message.clear();
                        multiplayer = true, multiMode = MultiMode::Battle, battleRun = true, duelRun = false;
                        screen = Screen::Library;
                    } else if (!battleOpen(r)) {
                        audio.playSfx(Sfx::Back);
                        message = tr(duel::rivals()[size_t(r)].bandOnly ? "Reach the Inferno in the band career first"
                                                                         : "Reach this rival in a career first");
                    } else {
                        career::Gig gig = rivalSong(rivalReached(bandSave, r) ? bandSave : soloSave, r);
                        if (gig.folder.empty())
                            gig = rivalSong(bandSave, r).folder.empty() ? rivalSong(soloSave, r) : rivalSong(bandSave, r);
                        message.clear();
                        audio.playSfx(Sfx::Select);
                        launchRival = r, launchTogether = together;
                        launch(LaunchKind::Rival, root / gig.folder, !together);
                    }
                }
            } else if (screen == Screen::Shop) {
                const auto &items = career::shop();
                if (up || down) {
                    shopRow = (shopRow + items.size() + (down ? 1 : size_t(-1))) % items.size();
                    audio.playSfx(Sfx::Move);
                }
                if (back) {
                    audio.playSfx(Sfx::Back);
                    screen = Screen::Career;
                } else if (accept) {
                    const auto &item = items[shopRow];
                    if (!career.owns(item.id)) {
                        if (career.cash >= item.price) {
                            career.cash -= item.price;
                            career.owned.insert(item.id);
                            audio.playSfx(Sfx::Win, .5f);
                        } else {
                            audio.playSfx(Sfx::Back);
                            message = tr("Not enough cash yet: play more gigs");
                        }
                    }
                    if (career.owns(item.id)) {
                        if (item.kind == career::Item::Guitar)
                            career.guitar = item.id;
                        else if (item.kind == career::Item::Jacket)
                            career.jacket = item.id;
                        else
                            career.pyro = !career.pyro;
                        audio.playSfx(Sfx::Toggle);
                    }
                    saveCareer();
                }
            } else if (screen == Screen::Sections) {
                // Choose where the loop starts, then where it ends.
                const size_t n = practiceList.size();
                const size_t lowest = practiceStep == 1 ? practiceFirst : 0;
                if (n && up && sectionRow > lowest) {
                    --sectionRow;
                    audio.playSfx(Sfx::Move);
                }
                if (n && down && sectionRow + 1 < n) {
                    ++sectionRow;
                    audio.playSfx(Sfx::Move);
                }
                if (accept && n) {
                    if (practiceStep == 0) {
                        practiceFirst = practiceLast = sectionRow;
                        practiceStep = 1;
                        audio.playSfx(Sfx::Select, .7f);
                    } else {
                        practiceLast = sectionRow;
                        practiceMemory[song->folder.string()] = {practiceFirst, practiceLast};
                        practiceFrom = practiceList[practiceFirst].time;
                        practiceTo = practiceLast + 1 < n ? practiceList[practiceLast + 1].time : song->duration;
                        audio.playSfx(Sfx::Select);
                        launch(LaunchKind::Solo);
                    }
                } else if (back) {
                    audio.playSfx(Sfx::Back);
                    if (practiceStep == 1)
                        practiceStep = 0, sectionRow = practiceFirst;
                    else
                        screen = Screen::Select, selectStep = 1;
                }
            } else if (screen == Screen::Lobby) {
                // Off, then each part the song has for a voice. Player versus
                // player has no mic: its attacks are thrown with a button.
                auto cycleMic = [&]() {
                    if (multiMode == MultiMode::Battle || (!hasVocals(*song) && !hasHarmonies(*song)))
                        return;
                    for (int step = 1; step <= VocalParts + 1; ++step) {
                        const int next = (micSeat + 1 + step) % (VocalParts + 1) - 1;
                        if (next < 0 || !song->vocals[size_t(next)].empty()) {
                            micSeat = next;
                            break;
                        }
                    }
                    audio.playSfx(Sfx::Toggle, .8f);
                };
                // Every seat is driven by its own pad, so four people configure
                // themselves at once instead of passing one controller around.
                for (size_t p = 0; p < seats.size(); ++p) {
                    double ignoredStamp = -1;
                    const uint64_t held = controller.read(settings.wiiGuitar, false, &ignoredStamp, p);
                    const uint64_t hit = held & ~previousSeatButtons[p];
                    previousSeatButtons[p] = held;
                    auto seatPress = [&](int b) { return bool(hit & bit(b)); };
                    // Player one also answers to the keyboard, for desktop work.
                    const bool pUp = seatPress(11) || (p == 0 && key(SDL_SCANCODE_UP)),
                               pDown = seatPress(12) || (p == 0 && key(SDL_SCANCODE_DOWN)),
                               pLeft = seatPress(13) || (p == 0 && key(SDL_SCANCODE_LEFT)),
                               pRight = seatPress(14) || (p == 0 && key(SDL_SCANCODE_RIGHT)),
                               pAccept = seatAccept(settings.wiiGuitar, hit, greenFret) ||
                                         (p == 0 && key(SDL_SCANCODE_RETURN)),
                               pBack = seatBack(settings.wiiGuitar, hit, redFret) || (p == 0 && key(SDL_SCANCODE_ESCAPE));
                    auto &seat = seats[p];
                    if (!seat.joined) {
                        // Player one cannot leave: backing out of the lobby is
                        // theirs, and an empty lobby has nothing to go back to.
                        if (pAccept && controller.connected(p)) {
                            seat.joined = true;
                            audio.playSfx(Sfx::Select, .7f);
                        }
                        continue;
                    }
                    // The microphone seat has no pad of its own, since a singer may
                    // not hold one: any player picks what it sings (Y) and how hard (X).
                    if (seatPress(2))
                        cycleMic();
                    if (seatPress(3) && micSeat >= 0) {
                        micSeatDiff = (micSeatDiff + 1) % 4;
                        audio.playSfx(Sfx::Toggle, .8f);
                    }
                    // Up/down (or the strum bar) picks a row, left/right changes it.
                    if (pUp || pDown) {
                        seat.field = (seat.field + seatFields + (pDown ? 1 : -1)) % seatFields;
                        audio.playSfx(Sfx::Move);
                    }
                    if (pLeft || pRight) {
                        const int d = pRight ? 1 : -1;
                        if (seat.field == 0 && !lobbyParts.empty()) {
                            const int n = int(lobbyParts.size());
                            seat.partRow = (seat.partRow + n + d) % n;
                            seat.diffRow = nearestDifficulty(*song, lobbyParts[size_t(seat.partRow)], seat.diffRow);
                        } else if (seat.field == 1) {
                            const std::string part = lobbyParts.empty() ? std::string() : lobbyParts[size_t(seat.partRow)];
                            // Step to the next difficulty that this song actually
                            // charts, so a seat can never sit on an empty one.
                            for (int step = 1; step <= 4; ++step) {
                                const int want = (seat.diffRow + 4 + d * step) % 4;
                                if (findTrack(*song, part, want) >= 0) {
                                    seat.diffRow = want;
                                    break;
                                }
                            }
                        } else if (seat.field == 2) {
                            const int n = int(highwayThemes.size());
                            seat.highway = (seat.highway + n + d) % n;
                        } else if (seat.field == 4) {
                            seat.lefty = seat.lefty ? 0 : 1;
                        } else {
                            const int n = int(look::palettes().size());
                            seat.palette = (seat.palette + n + d) % n;
                        }
                        audio.playSfx(Sfx::Move);
                    }
                    if (pBack) {
                        if (p == 0) {
                            audio.playSfx(Sfx::Back);
                            multi.reset();
                            screen = careerRun || battleRun ? multiHome() : Screen::Library;
                        } else {
                            seat.joined = false;
                            audio.playSfx(Sfx::Back);
                        }
                    }
                    // Plus, from any joined seat, starts the song.
                    if (seatPress(6))
                        launch(LaunchKind::Multi);
                }
                if (key(SDL_SCANCODE_M))
                    cycleMic();
                if (key(SDL_SCANCODE_N) && micSeat >= 0)
                    micSeatDiff = (micSeatDiff + 1) % 4;
                if (screen == Screen::Lobby && (pause || key(SDL_SCANCODE_SPACE)))
                    launch(LaunchKind::Multi);
            } else if (screen == Screen::Library && confirmDelete) {
                if (up || down || left || right) {
                    deleteRow = 1 - deleteRow;
                    audio.playSfx(Sfx::Move);
                }
                if (back || (accept && deleteRow == 0)) {
                    confirmDelete = false;
                    audio.playSfx(Sfx::Back);
                } else if (accept && selected < entries.size()) {
                    confirmDelete = false;
                    const auto doomed = entries[selected];
                    // Close everything reading from the folder before removing it:
                    // the Switch will not delete files that are still open.
                    audio.stop();
                    previewActive = false, previewFolder.clear();
                    song.reset();
                    // Background loads may still have the folder's files open.
                    if (loading.valid())
                        loading.wait();
                    if (previewLoading.valid())
                        previewLoading.wait();
                    for (auto &f : staleLoads)
                        f.wait();
                    for (auto &f : stalePreviews)
                        f.wait();
                    loading = {}, previewLoading = {};
                    staleLoads.clear(), stalePreviews.clear();
                    loadPending = false;
                    try {
                        deleteSong(root, doomed.folder);
                        const std::string name = doomed.folder.filename().string();
                        scores.forget(name);
                        try {
                            scores.save(scoresPath);
                        } catch (const std::exception &) {
                        }
                        if (settings.lastSong == name)
                            settings.lastSong.clear();
                        entries.erase(entries.begin() + std::ptrdiff_t(selected));
                        ++libraryVersion;
                        saveLibrary();
                        selected = entries.empty() ? 0 : std::min(selected, entries.size() - 1);
                        ownedAt = -1; // the download list rechecks what is in the library
                        loadSelected();
                        message = goodNews = tr("Deleted {}", plainTitle(doomed.name));
                        audio.playSfx(Sfx::Select, .7f);
                    } catch (const std::exception &e) {
                        loadSelected();
                        message = e.what();
                        audio.playSfx(Sfx::Back);
                    }
                }
            } else if (screen == Screen::Library) {
                // In Wii guitar mode X is the guitar's Minus (the patch maps it
                // there for star power), so only the blue fret deletes.
                if (!entries.empty() && ((!settings.wiiGuitar && press(3)) || (guitarMenu && press(blueFret)) ||
                                         key(SDL_SCANCODE_DELETE) ||
                                         key(SDL_SCANCODE_X))) {
                    confirmDelete = true, deleteRow = 0;
                    audio.playSfx(Sfx::Toggle);
                } else if (back) {
                    audio.playSfx(Sfx::Back);
                    message.clear();
                    // Leaving the list drops out of multiplayer too, so coming
                    // back in through Quickplay is single player again.
                    multiplayer = false;
                    multi.reset();
                    screen = Screen::Main;
                } else if (!entries.empty()) {
                    if (up || down) {
                        const size_t n = entries.size();
                        selected = (selected + n + (down ? 1 : n - 1)) % n;
                        selectEntry();
                        audio.playSfx(Sfx::Move);
                    }
                    // Left/right jump between letter groups (or star groups): right
                    // to the start of the next one, left back to the start of this
                    // one, or of the previous one when already there.
                    if (left || right) {
                        const size_t n = entries.size();
                        auto startOf = [&](size_t i) {
                            const std::string g = groupOf(entries[i]);
                            while (i > 0 && groupOf(entries[i - 1]) == g)
                                --i;
                            return i;
                        };
                        size_t target = selected;
                        if (right) {
                            const std::string g = groupOf(entries[selected]);
                            target = selected;
                            while (target < n && groupOf(entries[target]) == g)
                                ++target;
                            if (target == n)
                                target = 0;
                        } else {
                            target = startOf(selected);
                            if (target == selected)
                                target = startOf(selected == 0 ? n - 1 : selected - 1);
                        }
                        if (target != selected) {
                            selected = target;
                            selectEntry();
                        }
                        jumpLabel = tr(groupOf(entries[selected])), jumpShownAt = now();
                        audio.playSfx(Sfx::Move);
                    }
                    if (press(settings.wiiGuitar ? settings.guitar.frets[4] : 33) || key(SDL_SCANCODE_Z)) {
                        settings.sortMode = (settings.sortMode + 1) % 3;
                        sortEntries(); // the same song stays selected
                        jumpLabel = tr(sortNames[settings.sortMode]), jumpShownAt = now();
                        audio.playSfx(Sfx::Toggle);
                    }
                    if (accept) {
                        finishLoad(); // pressing A never waits on the rest delay
                        if (song) {
                            audio.playSfx(Sfx::Select);
                            if (multiplayer)
                                openLobby();
                            else
                                openSelect(true);
                        } else
                            audio.playSfx(Sfx::Back);
                    }
                }
                if (screen == Screen::Library && (secondary || key(SDL_SCANCODE_TAB)))
                    openOptions();
                if (screen == Screen::Library && (press(6) || key(SDL_SCANCODE_O)))
                    openDownloads();
            } else if (screen == Screen::Select) {
                if ((!settings.wiiGuitar && press(3)) || (guitarMenu && press(blueFret)) || key(SDL_SCANCODE_N)) {
                    settings.noFail = !settings.noFail;
                    audio.playSfx(Sfx::Toggle);
                }
                if (selectStep == 0) {
                    if (up || down) {
                        const int n = int(parts.size());
                        partRow = (partRow + n + (down ? 1 : -1)) % n;
                        audio.playSfx(Sfx::Move);
                    }
                    if (accept) {
                        diffRow = nearestDifficulty(*song, selectedPart(), settings.difficulty);
                        selectStep = 1;
                        audio.playSfx(Sfx::Select, .7f);
                    } else if (back) {
                        audio.playSfx(Sfx::Back);
                        screen = Screen::Library;
                    }
                } else {
                    // Uncharted difficulties are shown but skipped over.
                    if (up || down) {
                        for (int d = diffRow + (down ? 1 : -1); d >= 0 && d < 4; d += down ? 1 : -1)
                            if (charted(*song, selectedPart(), d)) {
                                diffRow = d;
                                audio.playSfx(Sfx::Move);
                                break;
                            }
                    }
                    const int sung = vocalPart(selectedPart());
                    if (sung >= 0 && (secondary || key(SDL_SCANCODE_TAB))) {
                        // A singer can check the mic before the song starts.
                        audio.playSfx(Sfx::Select, .7f);
                        micCheckReturn = Screen::Select;
                        micTrail.clear(), micPeak = -99, micHeardAt = micOnsetAt = -1e9, levelStep = 0;
                        screen = Screen::MicCheck;
                    } else if (accept) {
                        const int t = sung >= 0 ? 0 : findTrack(*song, selectedPart(), diffRow);
                        if (charted(*song, selectedPart(), diffRow) && t >= 0) {
                            trackIndex = size_t(t);
                            singPart = sung, singDifficulty = diffRow;
                            settings.part = partIndex(selectedPart());
                            settings.difficulty = diffRow;
                            try {
                                settings.save(config);
                            } catch (const std::exception &e) {
                                SDL_Log("Switch Hero: %s", e.what());
                            }
                            audio.playSfx(Sfx::Select);
                            if (practiceMode)
                                openSections();
                            else
                                launch(LaunchKind::Solo);
                        }
                    } else if (back) {
                        audio.playSfx(Sfx::Back);
                        if (parts.size() > 1)
                            selectStep = 0;
                        else
                            screen = Screen::Library;
                    }
                }
            } else if (screen == Screen::Download && ftpRunning()) {
                // FTP mode owns the screen; Plus (or Back) stops it.
                if (pause || back) {
                    setFtp(false);
                    audio.playSfx(Sfx::Back);
                }
            } else if (screen == Screen::Download) {
                downloads = downloader->view();
                if (downloads.results.size() != ownedFor || downloads.downloads != ownedAt) {
                    // Checking the SD card per row per frame is slow; do it when the list changes.
                    owned.clear();
                    for (const auto &c : downloads.results)
                        owned.push_back(downloader->inLibrary(c));
                    ownedFor = downloads.results.size(), ownedAt = downloads.downloads;
                }
                const size_t count = downloads.results.size();
                downloadRow = count ? std::min(downloadRow, count - 1) : 0;
                {
                    const std::string url = count ? enchor::albumArtUrl(downloads.results[downloadRow]) : std::string();
                    if (url != artUrl) {
                        retire(downloadArt);
                        if (artDecoding.valid())
                            staleArt.push_back(std::move(artDecoding));
                        artUrl = url, artUrlAt = now();
                        artRequested = false, artSettled = url.empty();
                    }
                    // Wait for the cursor to rest, so scrolling past covers never fetches them.
                    if (!artRequested && !artUrl.empty() && now() - artUrlAt > .25) {
                        downloader->wantArt(artUrl);
                        artRequested = true;
                    }
                    if (artRequested && !artSettled && !artDecoding.valid())
                        if (auto bytes = downloader->art(artUrl)) {
                            if (bytes->empty())
                                artSettled = true; // no cover; the panel shows a disc instead
                            else
                                artDecoding = std::async(std::launch::async,
                                                         [bytes] {
                                                             runInBackground();
                                                             return look::decodeImage(*bytes);
                                                         });
                        }
                    if (artDecoding.valid() &&
                        artDecoding.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                        downloadArt = look::uploadArtwork(artDecoding.get());
                        artSettled = true;
                    }
                    staleArt.erase(std::remove_if(staleArt.begin(), staleArt.end(),
                                                  [](auto &f) {
                                                      return f.wait_for(std::chrono::seconds(0)) ==
                                                             std::future_status::ready;
                                                  }),
                                   staleArt.end());
                }
                if (typing) {
                    if (key(SDL_SCANCODE_RETURN) || key(SDL_SCANCODE_KP_ENTER)) {
                        typing = false;
                        downloader->search(query);
                        downloadRow = 0;
                        audio.playSfx(Sfx::Select, .7f);
                    } else if (key(SDL_SCANCODE_ESCAPE))
                        typing = false;
                } else {
                    if (count && (up || down)) {
                        downloadRow = (downloadRow + count + (down ? 1 : -1)) % count;
                        audio.playSfx(Sfx::Move);
                    }
                    // ZR (orange on a guitar) fetches the chart to listen to before
                    // downloading it, or stops listening.
                    if (count && ((!settings.wiiGuitar && press(33)) || (guitarMenu && press(settings.guitar.frets[4])) ||
                                  key(SDL_SCANCODE_V))) {
                        const auto &chart = downloads.results[downloadRow];
                        listenError.clear();
                        if (listenMd5 == chart.md5) {
                            listenMd5.clear();
                            downloader->stopPreview();
                            audio.playSfx(Sfx::Back);
                        } else if (owned[downloadRow])
                            audio.playSfx(Sfx::Back); // already in the list, where it previews anyway
                        else {
                            listenMd5 = chart.md5;
                            downloader->preview(chart);
                            audio.playSfx(Sfx::Select, .7f);
                        }
                    }
                    // Fetch the next page before the player reaches the end of this one.
                    if (count && downloadRow + 4 >= count && downloads.more())
                        downloader->nextPage();
                    // A queues a chart, or takes it back off the queue; the one
                    // downloading now keeps going.
                    if (accept && count) {
                        const auto &chart = downloads.results[downloadRow];
                        const bool queued = std::find(downloads.queued.begin(), downloads.queued.end(), chart.md5) !=
                                            downloads.queued.end();
                        if (owned[downloadRow] || chart.md5 == downloads.current)
                            audio.playSfx(Sfx::Back);
                        else if (queued) {
                            downloader->unqueue(chart.md5);
                            audio.playSfx(Sfx::Toggle);
                        } else {
                            // Downloading what is being heard: the preview's folder
                            // moves into the list, so let go of its files first.
                            if (listenMd5 == chart.md5) {
                                if (previewActive)
                                    audio.stop();
                                previewActive = false;
                                listenMd5.clear();
                            }
                            downloader->download(chart);
                            audio.playSfx(Sfx::Select);
                        }
                    }
                    if (((!settings.wiiGuitar && press(3)) || (guitarMenu && press(blueFret)) || key(SDL_SCANCODE_X)) &&
                        (!downloads.current.empty() || !downloads.queued.empty())) {
                        downloader->cancelAll();
                        audio.playSfx(Sfx::Back);
                    }
                    if (secondary || key(SDL_SCANCODE_SLASH)) {
                        audio.playSfx(Sfx::Select, .7f);
                        openSearch();
                    }
                    if (pause) {
                        audio.playSfx(Sfx::Select, .7f);
                        setFtp(true);
                    }
                    if (back) {
                        // Back always leaves; a queue keeps downloading behind the
                        // menus, and its songs join the list as they finish.
                        audio.playSfx(Sfx::Back);
                        screen = downloadReturn;
                        retire(downloadArt);
                        artUrl.clear();
                        if (!listenMd5.empty()) {
                            listenMd5.clear();
                            downloader->stopPreview();
                        }
                        if (downloads.current.empty() && downloads.queued.empty()) {
                            // Pick up what was downloaded, and land on the newest one.
                            if (downloads.downloads != downloadsSeen) {
                                downloadsSeen = downloads.downloads;
                                scanLibrary(entries);
                                sortEntries();
                                for (size_t i = 0; i < entries.size(); ++i)
                                    if (entries[i].folder.filename() == downloads.lastFolder)
                                        selected = i;
                                selected = entries.empty() ? 0 : std::min(selected, entries.size() - 1);
                                loadSelected();
                                screen = Screen::Library;
                            }
                        }
                    }
                }
            } else if (screen == Screen::Settings) {
                auto leaveOptions = [&]() {
                    try {
                        settings.save(config);
                        message.clear();
                    } catch (const std::exception &e) {
                        message = e.what();
                    }
                    audio.playSfx(Sfx::Back);
                    screen = optionsReturn;
                };
                if (remapping >= 0) {
                    // The first allowed button pressed takes the slot; one that
                    // already had a job swaps with it. Minus is a button to bind
                    // only for star power, and cancels otherwise; Plus always cancels.
                    int got = -1;
                    for (int b = 0; b <= 33 && got < 0; ++b)
                        if (press(b) && controlAllowed(b, remapping))
                            got = b;
                    if (got >= 0) {
                        Controls &c = settings.controls();
                        const Controls before = c;
                        if (assignControl(c, remapping, got)) {
                            message.clear();
                            for (int j = 0; j < Controls::Slots; ++j)
                                if (j != remapping && c.slot(j) != before.slot(j))
                                    message = tr("Swapped: {} is now on {}", bindingName(c.slot(j)),
                                                 optionRows(optionsPage, settings, false)[size_t(j)].label);
                            if (!message.empty())
                                goodNews = message;
                            audio.playSfx(Sfx::Toggle, .8f);
                        } else
                            message = tr("That button cannot go there");
                        remapping = -1;
                    } else if (back || pause)
                        remapping = -1;
                } else if (diagnostics) {
                    if (back || accept) {
                        diagnostics = false; // the panel closes first
                        audio.playSfx(Sfx::Back);
                    }
                } else if (optionsPage < 0) {
                    const int count = int(optionPages.size()) + 1; // the pages, then Back
                    if (up || down) {
                        optionsTop = (optionsTop + count + (down ? 1 : -1)) % count;
                        audio.playSfx(Sfx::Move);
                    }
                    if (back || (accept && optionsTop == count - 1))
                        leaveOptions();
                    else if (accept) {
                        optionsPage = optionsTop, settingRow = 0, confirmReset = false;
                        message.clear();
                        audio.playSfx(Sfx::Select, .7f);
                    }
                } else {
                    const auto rows = optionRows(optionsPage, settings, confirmReset);
                    const int count = int(rows.size());
                    settingRow = std::clamp(settingRow, 0, count - 1);
                    if (up || down) {
                        settingRow = (settingRow + count + (down ? 1 : -1)) % count;
                        confirmReset = false;
                        message.clear();
                        audio.playSfx(Sfx::Move);
                    }
                    const auto &row = rows[size_t(settingRow)];
                    const int delta = right ? 1 : left ? -1 : 0;
                    if (delta && row.adjust)
                        audio.playSfx(Sfx::Toggle, .8f);
                    switch (row.id) {
                    case Opt::Mode:
                        if (delta || accept) {
                            int mode = settings.wiiGuitar ? 2 : settings.gamepad ? 0 : 1;
                            mode = (mode + (delta < 0 ? 2 : 1)) % 3;
                            settings.wiiGuitar = mode == 2;
                            settings.gamepad = mode == 0;
                            if (accept)
                                audio.playSfx(Sfx::Toggle, .8f);
                        }
                        break;
                    case Opt::NoFail:
                        if (delta || accept) {
                            settings.noFail = !settings.noFail;
                            if (accept)
                                audio.playSfx(Sfx::Toggle, .8f);
                        }
                        break;
                    case Opt::HitWindow:
                        if (accept) {
                            settings.hitWindow = (settings.hitWindow + 1) % 3;
                            audio.playSfx(Sfx::Toggle, .8f);
                        } else if (delta)
                            settings.hitWindow = std::clamp(settings.hitWindow + delta, 0, 2);
                        break;
                    case Opt::Speed:
                        // Right is faster, which is a shorter trip down the board.
                        settings.travel = std::clamp(settings.travel - delta * 0.05, 0.75, 3.0);
                        break;
                    case Opt::HitRatings:
                        if (delta || accept) {
                            settings.hitRatings = !settings.hitRatings;
                            if (accept)
                                audio.playSfx(Sfx::Toggle, .8f);
                        }
                        break;
                    case Opt::Rumble:
                        if (delta || accept) {
                            settings.rumble = !settings.rumble;
                            if (settings.rumble)
                                controller.rumble(.7f, .25); // so the player feels what they turned on
                            if (accept)
                                audio.playSfx(Sfx::Toggle, .8f);
                        }
                        break;
                    case Opt::Lefty:
                        if (delta || accept) {
                            settings.lefty = !settings.lefty;
                            if (accept)
                                audio.playSfx(Sfx::Toggle, .8f);
                        }
                        break;
                    case Opt::Music:
                        settings.musicVolume = std::clamp(settings.musicVolume + delta, 0, 10);
                        break;
                    case Opt::Effects:
                        settings.sfxVolume = std::clamp(settings.sfxVolume + delta, 0, 10);
                        break;
                    case Opt::AudioOffset:
                        settings.audioMs = std::clamp(settings.audioMs + delta * 5, -500.0, 500.0);
                        break;
                    case Opt::VideoOffset:
                        settings.videoMs = std::clamp(settings.videoMs + delta * 5, -500.0, 500.0);
                        break;
                    case Opt::TimingOverlay:
                        if (delta || accept) {
                            settings.timingOverlay = !settings.timingOverlay;
                            if (accept)
                                audio.playSfx(Sfx::Toggle, .8f);
                        }
                        break;
                    case Opt::Stage:
                        if (delta || accept) {
                            settings.stage = !settings.stage;
                            if (accept)
                                audio.playSfx(Sfx::Toggle, .8f);
                        }
                        break;
                    case Opt::Lyrics:
                        if (delta || accept) {
                            settings.lyrics = !settings.lyrics;
                            if (accept)
                                audio.playSfx(Sfx::Toggle, .8f);
                        }
                        break;
                    case Opt::BackgroundVideo:
                        if ((delta || accept) && BackgroundVideo::supported()) {
                            settings.backgroundVideo = !settings.backgroundVideo;
                            if (accept)
                                audio.playSfx(Sfx::Toggle, .8f);
                        }
                        break;
                    case Opt::FilmGrain:
                        if (delta || accept) {
                            settings.filmGrain = !settings.filmGrain;
                            look::setGrain(settings.filmGrain);
                            if (accept)
                                audio.playSfx(Sfx::Toggle, .8f);
                        }
                        break;
                    case Opt::CalibrateAudio:
                    case Opt::CalibrateVideo:
                        if (accept) {
                            audio.playSfx(Sfx::Select);
                            startCalibration(row.id == Opt::CalibrateVideo);
                        }
                        break;
                    case Opt::Fret:
                        if (accept) {
                            audio.playSfx(Sfx::Select, .7f);
                            remapping = row.fret;
                        }
                        break;
                    case Opt::Highway:
                        if (delta || accept) {
                            const int n = int(highwayThemes.size());
                            settings.highway = (settings.highway + (delta < 0 ? n - 1 : 1)) % n;
                            if (accept)
                                audio.playSfx(Sfx::Toggle, .8f);
                        }
                        break;
                    case Opt::Palette:
                        if (delta || accept) {
                            const int n = int(look::palettes().size());
                            settings.palette = (settings.palette + (delta < 0 ? n - 1 : 1)) % n;
                            look::setPalette(size_t(settings.palette));
                            if (accept)
                                audio.playSfx(Sfx::Toggle, .8f);
                        }
                        break;
                    case Opt::Language:
                        if (delta || accept) {
                            settings.language =
                                (std::max(0, settings.language) + (delta < 0 ? lang::Count - 1 : 1)) % lang::Count;
                            lang::set(lang::Language(settings.language));
                            if (accept)
                                audio.playSfx(Sfx::Toggle, .8f);
                        }
                        break;
                    case Opt::MicCheck:
                        if (accept) {
                            audio.playSfx(Sfx::Select, .7f);
                            micCheckReturn = Screen::Settings;
                            micTrail.clear(), micPeak = -99, micHeardAt = micOnsetAt = -1e9, levelStep = 0;
                            screen = Screen::MicCheck;
                        }
                        break;
                    case Opt::MicCalibrate:
                        if (accept) {
                            audio.playSfx(Sfx::Select);
                            startCalibration(false, true);
                        }
                        break;
                    case Opt::MicDelay:
                        settings.micMs = std::clamp(settings.micMs + delta * 5, -500.0, 500.0);
                        break;
                    case Opt::MicSensitivity:
                        if (accept)
                            settings.micSensitivity = (settings.micSensitivity + 1) % 3;
                        else if (delta)
                            settings.micSensitivity = std::clamp(settings.micSensitivity + delta, 0, 2);
                        break;
                    case Opt::OriginalVocals:
                        if (accept)
                            settings.originalVocals = (settings.originalVocals + 2) % 3;
                        else if (delta)
                            settings.originalVocals = std::clamp(settings.originalVocals + delta, 0, 2);
                        break;
                    case Opt::Microphone:
                        if (delta || accept) {
                            const auto inputs = Microphone::devices();
                            size_t at = 0;
                            for (size_t i = 0; i < inputs.size(); ++i)
                                if (inputs[i] == settings.micDevice)
                                    at = i;
                            at = (at + inputs.size() + (delta < 0 ? size_t(-1) : 1)) % inputs.size();
                            settings.micDevice = inputs[at];
                        }
                        break;
                    case Opt::MicBoost: {
                        int &db = settings.micBoost[size_t(row.fret)];
                        db = clampBoost(db + delta * micBoostStep);
                        break;
                    }
                    case Opt::Test:
                        if (accept) {
                            diagnostics = true;
                            audio.playSfx(Sfx::Toggle);
                        }
                        break;
                    case Opt::Reset:
                        if (accept && !confirmReset) {
                            confirmReset = true;
                            audio.playSfx(Sfx::Toggle);
                        } else if (accept) {
                            // Keep what the game remembers rather than what the player
                            // set: last part, difficulty and song, and the list order.
                            const Settings kept = settings;
                            settings = Settings{};
                            settings.part = kept.part, settings.difficulty = kept.difficulty;
                            settings.lastSong = kept.lastSong, settings.sortMode = kept.sortMode;
                            settings.language = kept.language;
                            look::setPalette(size_t(settings.palette));
                            look::setGrain(settings.filmGrain);
                            confirmReset = false;
                            message = goodNews = tr("Options reset to defaults");
                            audio.playSfx(Sfx::Select);
                        }
                        break;
                    }
                    if (back) {
                        optionsPage = -1, confirmReset = false;
                        message.clear();
                        audio.playSfx(Sfx::Back);
                    }
                }
            } else if (screen == Screen::Playing && multi) {
                const double time = songTime();
                // Undocking mid-song cannot be allowed to leave three players
                // holding pads they can no longer see a board for.
                if (!platform::docked()) {
                    frozen = time;
                    audio.pause(true);
                    audio.playSfx(Sfx::Back);
                    message = tr("Dock the console to carry on");
                    screen = Screen::Paused;
                } else if (pause) {
                    frozen = time;
                    audio.pause(true);
                    audio.playSfx(Sfx::Back);
                    screen = Screen::Paused;
                } else {
                    const bool attacking = multiMode == MultiMode::BandDuel || multiMode == MultiMode::Battle;
                    // The rival plays its own chart and throws at one board at a time.
                    if (duelState) {
                        duelState->update(time, 0);
                        if (duelState->receivedAt > lastRivalStrike) {
                            lastRivalStrike = duelState->receivedAt;
                            const size_t n = multi->size();
                            for (size_t k = 1; k <= n; ++k) {
                                const size_t c = (rivalTarget + k) % n;
                                if (!multi->isOut(c)) {
                                    rivalTarget = c;
                                    seatFx[c] = duelState->onPlayer, seatStruckAt[c] = time, seatFrom[c] = -1;
                                    break;
                                }
                            }
                        }
                    }
                    for (size_t i = 0; i < multi->size(); ++i) {
                        const size_t seat = i < lobbySeats.size() ? lobbySeats[i] : i;
                        double seatStamp = -1;
                        float seatWhammy = 0;
                        const uint64_t held =
                            controller.read(settings.wiiGuitar, true, &seatStamp, seat, &seatWhammy);
                        // The frame's general read already took player one's
                        // press stamp, so theirs comes from there.
                        if (seat == 0)
                            seatStamp = pressedAtSeconds;
                        const uint64_t hit = held & ~previousSeatButtons[seat];
                        previousSeatButtons[seat] = held;
                        // Any seat may hold a guitar, so guitar mode gives every
                        // seat the guitar fret layout and the strum bar.
                        uint8_t playerFrets =
                            seatFrets(settings.wiiGuitar, held, settings.pad.frets, settings.guitar.frets);
                        if ((hit & bit(ctl.star)) && !attacking)
                            (*multi)[i].activate();
                        else if ((hit & bit(ctl.star)) && seatArmed[i] > 0 && !multi->isOut(i))
                            throwAttack(i, time);
                        // A broken string kills a fret until it is mashed back on.
                        if (auto &fx = seatFx[i]; fx.kind == duel::Attack::String && time < fx.until) {
                            if ((playerFrets & ~seatLastFrets[i]) & (1 << fx.lane))
                                if (--fx.presses <= 0)
                                    fx.until = time;
                            seatLastFrets[i] = playerFrets;
                            playerFrets = uint8_t(playerFrets & ~(1 << fx.lane));
                        } else
                            seatLastFrets[i] = playerFrets;
                        // Kept for the render: the highway lights the fret a
                        // player is holding from this, so without it their
                        // buttons only lit when a note was actually judged.
                        seatFretsNow[i] = playerFrets;
                        auto &p = (*multi)[i];
                        p.whammy(seatWhammy, time);
                        p.update(time, playerFrets, strummed(hit, ctl.open), bool(hit & bit(ctl.open)),
                                 seatPressTime(time, seatStamp));
                        if (attacking)
                            while (p.power >= .25) { // each star phrase arms an attack instead
                                p.power -= .25;
                                seatArmed[i] = std::min(2, seatArmed[i] + 1);
                            }
                        // One screech per fumble, and the rate limit is shared:
                        // four players dropping notes at once would otherwise
                        // machine-gun the sound.
                        if (p.misses > seatShownMisses[i]) {
                            if (now() - lastMissSound > .4) {
                                audio.playSfx(Sfx::Miss, .75f);
                                lastMissSound = now();
                            }
                            seatShownMisses[i] = p.misses;
                        }
                        // Shout out long streaks and star power, per player.
                        if (p.combo / 50 > seatMilestone[i]) {
                            seatMilestone[i] = p.combo / 50;
                            seatCallout[i] = tr("{} NOTE STREAK!", seatMilestone[i] * 50);
                            seatCalloutAt[i] = now();
                            audio.playSfx(Sfx::Streak);
                        } else if (p.combo < seatMilestone[i] * 50)
                            seatMilestone[i] = p.combo / 50;
                        if (p.powerActive && !seatWasPower[i]) {
                            seatCallout[i] = "STAR POWER!";
                            seatCalloutAt[i] = now();
                            audio.playSfx(Sfx::StarPower);
                        }
                        seatWasPower[i] = p.powerActive;
                    }
                    // The singer: frames from the mic, and overdrive, which (with no
                    // pad to throw attacks with) always works as star power.
                    for (size_t k = 0; k < multi->singers.size(); ++k) {
                        auto &sg = multi->singers[k];
                        mic.align(time);
                        for (const auto &f : micFrames) {
                            const double at = micTime(f.time, time);
                            sg.sing({at, f.pitch, f.level, float(PitchDetector::hop), f.onset, f.onsetLevel, f.onsetRise});
                            singerTrail.add(at, f.pitch);
                        }
                        sg.update(time);
                        if (sg.powerActive && !wasPower) {
                            callout = "STAR POWER!", calloutAt = now();
                            audio.playSfx(Sfx::StarPower);
                        }
                        wasPower = sg.powerActive;
                        if (sg.lastRated != shownRated) {
                            shownRated = sg.lastRated;
                            if (sg.phrases[size_t(shownRated)].rating == int(VocalRating::Awful) && now() - lastMissSound > .4) {
                                audio.playSfx(Sfx::Miss, .5f);
                                lastMissSound = now();
                            }
                        }
                    }
                    if (time < 0) {
                        // Count the song in with drumstick clicks, as single
                        // player does over its lead-in.
                        const int count = int(std::ceil(-time));
                        if (count != shownCount) {
                            shownCount = count;
                            audio.playSfx(Sfx::Count, .8f);
                        }
                    }
                    if (multiMode != MultiMode::Versus)
                        multi->outRules(time, multiMode == MultiMode::Band);
                    const bool failedBand = multi->band && multi->bandFailed;
                    const bool decided = (duelState && duelState->rivalOut()) ||
                                         (multiMode == MultiMode::Battle && multi->standing() <= 1);
                    if (auto e = audio.error(); !e.empty()) {
                        audio.pause(true);
                        screen = Screen::Paused;
                        message = e;
                    } else if (failedBand) {
                        audio.pause(true);
                        audio.playSfx(Sfx::Fail);
                        frozen = time;
                        screen = Screen::Results;
                        finishMulti(true);
                    } else if (audio.position() > audio.duration() + 0.3 || decided) {
                        audio.pause(true);
                        audio.playSfx(Sfx::Win);
                        frozen = time;
                        screen = Screen::Results;
                        if (multiMode != MultiMode::Versus)
                            finishMulti(false);
                        // Multiplayer never writes a high score: scores.cfg is
                        // keyed by song, part and difficulty with no room for a
                        // player, and four runs would fight over one record.
                        newBest = false, previousBest = -1;
                    }
                }
            } else if (multi && (screen == Screen::Results || screen == Screen::Paused)) {
                // Multiplayer has no per-run menu: there is no single player's
                // difficulty to change and no high score to chase. A plays the
                // same line-up again, B goes back to the list.
                if (screen == Screen::Results && now() - screenChangedAt >= resultsLockout) {
                    if (accept) {
                        audio.playSfx(Sfx::Select);
                        launch(LaunchKind::Multi);
                    } else if (back) {
                        audio.stop();
                        audio.playSfx(Sfx::Back);
                        multi.reset(), duelState.reset();
                        screen = multiHome();
                    }
                } else if (screen == Screen::Paused) {
                    // The same menu single player has, less the difficulty row:
                    // there are up to four difficulties in play and no one of
                    // them to change.
                    if (up || down) {
                        pauseRow = (pauseRow + 3 + (down ? 1 : -1)) % 3;
                        audio.playSfx(Sfx::Move);
                    }
                    const bool resume = pause || back || (accept && pauseRow == 0);
                    if (resume && platform::docked()) {
                        // Undocking is one of the things that pauses a song;
                        // refuse to resume until the console is back in its dock.
                        message.clear();
                        countdownAt = now(), countdownShown = 0;
                        screen = Screen::Countdown;
                    } else if (accept && pauseRow == 1) {
                        audio.playSfx(Sfx::Select);
                        launch(LaunchKind::Multi);
                    } else if (accept && pauseRow == 2) {
                        audio.stop();
                        audio.playSfx(Sfx::Back);
                        multi.reset(), duelState.reset();
                        message.clear();
                        screen = multiHome();
                    }
                }
            } else if (screen == Screen::Playing && vocal) {
                const double time = songTime();
                if (pause || (back && !(ctl.star == 4 && press(4)))) {
                    frozen = time;
                    audio.pause(true);
                    audio.playSfx(Sfx::Back);
                    screen = Screen::Paused;
                } else {
                    // A file feeding the mic (desktop tests) keeps in step with the song.
                    mic.align(time);
                    // Overdrive also answers the star power button, for a singer holding a pad.
                    if (press(ctl.star) || key(SDL_SCANCODE_LSHIFT))
                        vocal->activate();
                    for (const auto &f : micFrames) {
                        const double at = micTime(f.time, time);
                        vocal->sing({at, f.pitch, f.level, float(PitchDetector::hop), f.onset, f.onsetLevel, f.onsetRise});
                        singerTrail.add(at, f.pitch);
                    }
                    vocal->update(time);
                    if (time < runStart) {
                        const int count = int(std::ceil(runStart - time));
                        if (count != shownCount) {
                            shownCount = count;
                            audio.playSfx(Sfx::Count, .8f);
                        }
                    }
                    if (vocal->lastRated != shownRated) {
                        // An awful phrase stings like a dropped note; a run of
                        // awesome ones shimmers like a streak.
                        shownRated = vocal->lastRated;
                        const int r = vocal->phrases[size_t(shownRated)].rating;
                        if (r == int(VocalRating::Awful)) {
                            audio.playSfx(Sfx::Miss, .5f);
                            if (settings.rumble)
                                controller.rumble(.35f, .06);
                        } else if (r == int(VocalRating::Awesome) && vocal->streak % 4 == 0)
                            audio.playSfx(Sfx::Streak, .7f);
                    }
                    if (vocal->powerActive && !wasPower) {
                        callout = "STAR POWER!", calloutSub.clear();
                        calloutAt = powerFlashAt = now();
                        audio.playSfx(Sfx::StarPower);
                        if (settings.rumble)
                            controller.rumble(1, .35);
                    }
                    wasPower = vocal->powerActive;
                    if (vocal->failed) {
                        audio.pause(true);
                        audio.playSfx(Sfx::Fail);
                        frozen = time;
                        screen = Screen::Results;
                    } else if (auto e = audio.error(); !e.empty()) {
                        audio.pause(true);
                        screen = Screen::Paused;
                        message = e;
                    } else if (practiceMode && (time > practiceTo + .4 || audio.position() > audio.duration() + 0.3)) {
                        vocal->update(time + 1); // the loop's last phrase is rated before it restarts
                        lastLoopPct = int(vocal->accuracy() * 100);
                        ++practiceLoops;
                        restartLoop();
                    } else if (!practiceMode && audio.position() > audio.duration() + 0.3) {
                        vocal->update(time + 1);
                        audio.pause(true);
                        audio.playSfx(Sfx::Win);
                        frozen = time;
                        screen = Screen::Results;
                        // Recorded like any part: stars from the share of each
                        // phrase filled; a "full combo" is no phrase under Good.
                        const double accuracy = vocal->accuracy();
                        const int under = vocal->ratings[0] + vocal->ratings[1] + vocal->ratings[2];
                        const std::string folder = song->folder.filename().string(), part = vocalPartName(singPart);
                        const auto *before = scores.find(folder, part, singDifficulty);
                        previousBest = before ? before->score : -1;
                        newBest = scores.submit(folder, part, singDifficulty,
                                                {int(vocal->score), starsFor(accuracy, false), int(accuracy * 100),
                                                 under == 0 && vocal->rated() > 0});
                        try {
                            scores.save(scoresPath);
                        } catch (const std::exception &e) {
                            message = e.what();
                        }
                    }
                }
            } else if (screen == Screen::Playing) {
                double time = songTime();
                // Minus pauses unless it was bound to star power; Plus always does.
                if (pause || (back && !(ctl.star == 4 && press(4)))) {
                    frozen = time;
                    audio.pause(true);
                    audio.playSfx(Sfx::Back);
                    screen = Screen::Paused;
                } else {
                    const bool throwing = press(ctl.star) || key(SDL_SCANCODE_LSHIFT);
                    if (duelState) {
                        if (throwing && duelState->fire(time) != duel::Attack::None)
                            audio.playSfx(Sfx::StarPower);
                    } else if (throwing)
                        session->activate();
                    uint8_t playFrets = frets;
                    if (duelState) {
                        duelState->update(time, uint8_t(frets & ~duelLastFrets));
                        duelLastFrets = frets;
                        playFrets = duelState->mask(frets, time);
                    }
                    // On a keyboard, holding W wobbles a virtual bar.
                    if (keys[SDL_SCANCODE_W])
                        whammyInput = float(.5 + .5 * std::sin(now() * 25));
                    session->whammy(whammyInput, time);
                    session->update(time, playFrets, up || down || press(ctl.open) || key(SDL_SCANCODE_SPACE),
                                    press(ctl.open) || key(SDL_SCANCODE_SPACE), pressTime(time));
                    if (duelState)
                        while (session->power >= .25) { // each star phrase arms an attack instead
                            session->power -= .25;
                            duelState->armed = std::min(2, duelState->armed + 1);
                        }
                    if (time < runStart) {
                        // Count the song (or the practice loop) in with drumstick clicks.
                        const int count = int(std::ceil(runStart - time));
                        if (count != shownCount) {
                            shownCount = count;
                            audio.playSfx(Sfx::Count, .8f);
                        }
                    }
                    if (session->misses > shownMisses) {
                        // One screech per fumble, not one per note: a dropped run
                        // would otherwise machine-gun the sound.
                        if (now() - lastMissSound > .4) {
                            audio.playSfx(Sfx::Miss, .75f);
                            lastMissSound = now();
                        }
                        if (settings.rumble && now() - lastMissRumble > .15) {
                            controller.rumble(.35f, .06);
                            lastMissRumble = now();
                        }
                        shownMisses = session->misses;
                    }
                    // Shout out long streaks and star power, the moments worth celebrating.
                    if (session->combo / 50 > milestone) {
                        milestone = session->combo / 50;
                        callout = tr("{} NOTE STREAK!", milestone * 50);
                        calloutAt = now();
                        audio.playSfx(Sfx::Streak);
                    } else if (session->combo < milestone * 50)
                        milestone = session->combo / 50;
                    if (session->powerActive && !wasPower) {
                        callout = "STAR POWER!", calloutSub.clear();
                        calloutAt = now();
                        powerFlashAt = now();
                        audio.playSfx(Sfx::StarPower);
                        if (settings.rumble)
                            controller.rumble(1, .35);
                    }
                    // A solo just ended: how much of it landed, and what it paid.
                    if (session->lastSolo.at > shownSoloAt) {
                        shownSoloAt = session->lastSolo.at;
                        const auto &solo = session->lastSolo;
                        const int pct = solo.total ? solo.hit * 100 / solo.total : 0;
                        callout = pct == 100 ? std::string(tr("PERFECT SOLO!")) : tr("SOLO {}%", pct);
                        calloutSub = "+" + grouped(int(solo.bonus));
                        calloutAt = now();
                        audio.playSfx(Sfx::Streak);
                        if (settings.rumble)
                            controller.rumble(.6f, .18);
                    }
                    wasPower = session->powerActive;
                    // Guitar cuts out while the meter is in the red, as in the originals.
                    audio.muteGuitar(session->inRed());
                    if (session->failed) {
                        audio.pause(true);
                        audio.muteGuitar(false);
                        audio.playSfx(Sfx::Fail);
                        frozen = time;
                        screen = Screen::Results;
                        if (duelState) {
                            duelOutcome = -1;
                            careerNews = tr("{} wins this one. Throw more attacks!", duel::rivals()[size_t(duelRival)].name);
                            careerCash.clear(), careerNewsAt = now();
                        }
                    } else if (auto e = audio.error(); !e.empty()) {
                        audio.pause(true);
                        screen = Screen::Paused;
                        message = e;
                    } else if (practiceMode && (time > practiceTo + .4 || audio.position() > audio.duration() + 0.3)) {
                        // End of the loop: note how it went and go round again.
                        const int judged = session->hits + session->misses;
                        lastLoopPct = judged ? session->hits * 100 / judged : 100;
                        ++practiceLoops;
                        restartLoop();
                    } else if (!practiceMode && (audio.position() > audio.duration() + 0.3 ||
                                                 (duelState && duelState->rivalOut()))) {
                        audio.pause(true);
                        audio.playSfx(Sfx::Win);
                        frozen = time;
                        screen = Screen::Results;
                        // Only a finished song is recorded; a failed one never is.
                        const double accuracy =
                            session->state.empty() ? 1 : double(session->hits) / double(session->state.size());
                        const std::string folder = song->folder.filename().string();
                        const auto *before = scores.find(folder, session->track->instrument, session->track->difficulty);
                        previousBest = before ? before->score : -1;
                        newBest = scores.submit(folder, session->track->instrument, session->track->difficulty,
                                                {int(session->score), starsFor(accuracy, false), int(accuracy * 100),
                                                 session->misses == 0});
                        if (careerRun && careerTier < career.tiers.size()) {
                            // A chart without the career's difficulty was played at the nearest
                            // one; it still counts for the career.
                            if (session->track->difficulty != career.difficulty)
                                scores.submit(folder, "Guitar", career.difficulty,
                                              {int(session->score), starsFor(accuracy, false), int(accuracy * 100),
                                               session->misses == 0});
                            const auto &tier = career.tiers[careerTier];
                            // The Inferno has no setlist to pay for: only its duel.
                            const int earned = tier.songs.empty() ? 0
                                             : career.award(tier.songs[std::min(careerSong, tier.songs.size() - 1)],
                                                            careerTier, starsFor(accuracy, false));
                            careerCash = earned ? tr("+${} cash", grouped(earned)) : std::string();
                            if (tier.songs.empty()) {
                                careerNews.clear();
                            } else if (!careerHadNext && career.tierOpen(scores, careerTier + 1)) {
                                const auto &v = career::venues()[size_t(career.tiers[careerTier + 1].venue)];
                                careerNews = tr("NEW VENUE: {}", tr(v.name));
                            } else if (!careerHadEncore && career.encoreOpen(scores, careerTier))
                                careerNews = tr("ENCORE! The crowd wants one more");
                            else if (careerTier + 1 == career.tiers.size() &&
                                     career.cleared(scores, tier.songs.back()))
                                careerNews = tr("{} conquered the world", career.band);
                            else
                                careerNews = tr("Gig done at {}", tr(career::venues()[size_t(tier.venue)].name));
                            careerNewsAt = now();
                            if (duelState) {
                                const auto &rv = duel::rivals()[size_t(duelRival)];
                                const bool won = duelState->rivalOut() || session->meter >= duelState->rivalMeter;
                                duelOutcome = won ? 1 : -1;
                                if (won && !career.beaten.count(duelRival)) {
                                    career.beaten.insert(duelRival);
                                    const int prize = career::Career::duelPrize(duelRival);
                                    career.cash += prize;
                                    careerCash = tr("+${} prize", grouped(prize));
                                }
                                if (won && duelRival == duel::finalBoss)
                                    careerNews = tr("{} sent {} back downstairs. Legends forever!", career.band, rv.name);
                                else if (won && careerTier + 1 < career.tiers.size())
                                    careerNews = tr("You beat {}! NEW VENUE: {}", rv.name,
                                                    tr(career::venues()[size_t(career.tiers[careerTier + 1].venue)].name));
                                else if (won)
                                    careerNews = tr("You beat {}! {} rules the world", rv.name, career.band);
                                else
                                    careerNews = tr("{} wins this one. Throw more attacks!", rv.name),
                                    careerCash.clear();
                            }
                            saveCareer();
                        } else if (duelState) {
                            // A Battle menu rematch: the same rules, nothing to pay out.
                            const auto &rv = duel::rivals()[size_t(duelRival)];
                            const bool won = duelState->rivalOut() || session->meter >= duelState->rivalMeter;
                            duelOutcome = won ? 1 : -1;
                            careerNews = won ? tr("You beat {}!", rv.name) : tr("{} wins this one. Throw more attacks!", rv.name);
                            careerCash.clear(), careerNewsAt = now();
                        }
                        try {
                            scores.save(scoresPath);
                        } catch (const std::exception &e) {
                            message = e.what();
                        }
                    }
                }
            } else if (screen == Screen::Paused) {
                // Resume, restart, change difficulty, quit. Back and Plus resume, so
                // backing out of a pause can never throw the song away.
                if (up || down) {
                    pauseRow = (pauseRow + 4 + (down ? 1 : -1)) % 4;
                    audio.playSfx(Sfx::Move);
                }
                const bool resume = pause || back || (accept && pauseRow == 0);
                if (resume) {
                    if (audio.error().empty()) {
                        // Count back in rather than dropping the player straight into notes.
                        countdownAt = now(), countdownShown = 0;
                        message.clear();
                        screen = Screen::Countdown;
                    } else if (back) {
                        audio.stop();
                        audio.playSfx(Sfx::Back);
                        screen = Screen::Library;
                    }
                } else if (accept && pauseRow == 1) {
                    audio.playSfx(Sfx::Select);
                    if (practiceMode)
                        restartLoop();
                    else
                        launch(LaunchKind::Solo);
                } else if (accept && pauseRow == 2) {
                    audio.stop();
                    audio.playSfx(Sfx::Select, .7f);
                    if (practiceMode)
                        openSections();
                    else
                        openSelect(false);
                } else if (accept && pauseRow == 3) {
                    audio.stop();
                    audio.playSfx(Sfx::Back);
                    screen = careerRun ? Screen::Career : battleRun ? Screen::Battle : Screen::Library;
                    message.clear();
                }
            } else if (screen == Screen::Countdown) {
                const double left = 3 - (now() - countdownAt);
                if (pause || back) {
                    audio.playSfx(Sfx::Back);
                    screen = Screen::Paused;
                } else if (left <= 0) {
                    restartClock();
                    audio.pause(false);
                    screen = Screen::Playing;
                } else if (int(std::ceil(left)) != countdownShown) {
                    countdownShown = int(std::ceil(left));
                    audio.playSfx(Sfx::Count, .8f);
                }
            } else if (screen == Screen::MicCheck) {
                // Everything the mic hears, live: level, pitch and claps.
                for (const auto &f : micFrames) {
                    micLevel = f.level;
                    micPeak = std::max(micPeak, f.level);
                    if (f.pitch >= 0)
                        micPitch = f.pitch, micHeardAt = f.time;
                    // Claps, as loud and sharp as it takes to deploy star power.
                    if (f.onset && VocalSession::clapAtMic(f.onsetLevel, f.onsetRise))
                        micOnsetAt = f.time;
                    micTrail.add(f.time, f.pitch);
                    // Auto-level: the room, then the singer, each after half a
                    // second to settle in.
                    if (levelStep == 1 && f.time >= levelStepAt + .5)
                        levelQuiet.push_back(f.level);
                    if (levelStep == 2 && f.time >= levelStepAt + .5)
                        levelSung.push_back(f.level);
                }
                int &boost = settings.micBoost[size_t(mic.kind())];
                const bool measuring = levelStep == 1 || levelStep == 2;
                if (levelStep == 1 && now() - levelStepAt >= 3.5) {
                    levelStep = 2, levelStepAt = now();
                    audio.playSfx(Sfx::Count, .8f);
                } else if (levelStep == 2 && now() - levelStepAt >= 3.5) {
                    levelResult = autoLevel(levelQuiet, levelSung, boost, settings.micGate());
                    boost = levelResult.boost;
                    levelStep = 3;
                    audio.playSfx(levelResult.verdict == AutoLevel::Good ? Sfx::Streak : Sfx::Toggle);
                }
                if ((secondary || key(SDL_SCANCODE_TAB)) && mic.active() && !measuring) {
                    levelQuiet.clear(), levelSung.clear();
                    levelStep = 1, levelStepAt = now();
                    audio.playSfx(Sfx::Select, .7f);
                } else if ((left || right) && !measuring) {
                    boost = clampBoost(boost + (right ? micBoostStep : -micBoostStep));
                    levelStep = 0;
                    audio.playSfx(Sfx::Toggle, .8f);
                } else if ((up || down) && !measuring) {
                    settings.micSensitivity = std::clamp(settings.micSensitivity + (up ? 1 : -1), 0, 2);
                    audio.playSfx(Sfx::Toggle, .8f);
                } else if (back && measuring) {
                    levelStep = 0; // stop measuring, keep the boost
                    audio.playSfx(Sfx::Back);
                } else if (back || (accept && !measuring)) {
                    audio.playSfx(Sfx::Back);
                    screen = micCheckReturn;
                }
            } else if (screen == Screen::Calibrate) {
                const double time = calibrationTime();
                if (!calibration.done()) {
                    const uint8_t rising = frets & uint8_t(~calibrationFrets);
                    calibrationFrets = frets;
                    if (back) {
                        audio.stop();
                        audio.playSfx(Sfx::Back);
                        screen = Screen::Settings;
                    } else if (calibratingMic) {
                        // The mic's taps are claps it hears, timed as a song would time
                        // them. (A file feeding the mic on desktop keeps to the clicks.)
                        mic.align(time);
                        for (const auto &f : micFrames)
                            if (f.onset && !calibration.done() && calibration.tap(micTime(f.time, time, false)) &&
                                calibration.done()) {
                                audio.stop();
                                audio.playSfx(Sfx::Streak);
                            }
                    } else if (rising || up || down || press(1) || key(SDL_SCANCODE_SPACE)) {
                        calibration.tap(pressTime(time));
                        if (calibration.done()) {
                            audio.stop();
                            audio.playSfx(Sfx::Streak);
                        }
                    }
                } else if (accept) {
                    (calibratingVideo ? settings.videoMs : calibratingMic ? settings.micMs : settings.audioMs) =
                        calibrationResult();
                    settings.save(config);
                    audio.playSfx(Sfx::Select);
                    screen = Screen::Settings;
                } else if (secondary || key(SDL_SCANCODE_R)) {
                    audio.playSfx(Sfx::Select, .7f);
                    startCalibration(calibratingVideo, calibratingMic);
                } else if (back) {
                    audio.playSfx(Sfx::Back);
                    screen = Screen::Settings;
                }
            } else if (screen == Screen::Results && now() - screenChangedAt < resultsLockout) {
                // The song can end, or fail, in the middle of a run of notes, and
                // B is the orange fret. Presses aimed at the song must not land on
                // this menu and throw the results away, so it waits a moment.
            } else if (screen == Screen::Results) {
                if (secondary && !resultSections.empty()) {
                    showSections = !showSections;
                    audio.playSfx(Sfx::Toggle);
                }
                // Continue, retry, change difficulty.
                if (up || down) {
                    const int rows = offsetTip ? 4 : 3;
                    resultRow = (resultRow + rows + (down ? 1 : -1)) % rows;
                    audio.playSfx(Sfx::Move);
                }
                if (back || (accept && resultRow == 0)) {
                    audio.stop();
                    audio.playSfx(Sfx::Back);
                    screen = careerRun ? Screen::Career : battleRun ? Screen::Battle : Screen::Library;
                } else if (accept && resultRow == 1) {
                    audio.playSfx(Sfx::Select);
                    launch(LaunchKind::Solo);
                } else if (accept && resultRow == 2 && (careerRun || battleRun)) {
                    audio.stop();
                    audio.playSfx(Sfx::Back);
                    screen = careerRun ? Screen::Career : Screen::Battle;
                } else if (accept && resultRow == 2) {
                    audio.stop();
                    audio.playSfx(Sfx::Select, .7f);
                    openSelect(false);
                } else if (accept && resultRow == 3 && offsetTip && !offsetTipApplied) {
                    // Late hits mean the song should be judged later: a positive
                    // audio offset does exactly that, and moves the notes with it.
                    settings.audioMs = std::clamp(settings.audioMs + offsetTip, -500.0, 500.0);
                    offsetTipApplied = true;
                    try {
                        settings.save(config);
                    } catch (const std::exception &e) {
                        message = e.what();
                    }
                    audio.playSfx(Sfx::Select);
                }
            }
            // Downloads finishing while the player is elsewhere: check the card
            // again behind the menus, so the new songs join the list.
            if (ftp)
                ftpStatus = ftp->status();
            if (ftpCardChanged && !ftpRunning() && !refresh.valid()) {
                // Songs copied over FTP join the list once the server stops,
                // the same way finished downloads do.
                ftpCardChanged = false;
                refreshVersion = libraryVersion;
                refresh = std::async(std::launch::async, [&root, known = entries, &stopRefresh] {
                    runInBackground();
                    return fret::scanLibrary(root, known, {}, &stopRefresh);
                });
            }
            if (downloader && screen != Screen::Download && !refresh.valid() && downloader->completed() != downloadsSeen) {
                downloadsSeen = downloader->completed();
                refreshVersion = libraryVersion;
                refresh = std::async(std::launch::async, [&root, known = entries, &stopRefresh] {
                    runInBackground();
                    return fret::scanLibrary(root, known, {}, &stopRefresh);
                });
            }
            // The background check of the card: when it finds the cached list out
            // of date, swap in the fresh one, keeping the cursor on its song.
            // Not during a song: swapping the list in sorts it and writes the cache
            // to the card, and a write there is a hitch the player would feel.
            if (refresh.valid() && screen != Screen::Playing && screen != Screen::Countdown &&
                refresh.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                std::vector<Entry> fresh;
                try {
                    fresh = refresh.get();
                } catch (const std::exception &e) {
                    SDL_Log("Switch Hero: %s", e.what());
                    fresh = entries;
                }
                auto byFolder = [](std::vector<Entry> v) {
                    std::sort(v.begin(), v.end(), [](const Entry &a, const Entry &b) { return a.folder < b.folder; });
                    return v;
                };
                // A scan or deletion since it started makes it stale; the next start checks again.
                if (refreshVersion == libraryVersion && byFolder(fresh) != byFolder(entries)) {
                    const fs::path keep = selected < entries.size() ? entries[selected].folder : fs::path();
                    entries = std::move(fresh);
                    bool kept = false;
                    for (size_t i = 0; i < entries.size(); ++i)
                        if (entries[i].folder == keep)
                            selected = i, kept = true;
                    if (!kept)
                        selected = entries.empty() ? 0 : std::min(selected, entries.size() - 1);
                    sortEntries(); // the kept song stays selected
                    ++libraryVersion;
                    ownedAt = -1; // the download list rechecks what is in the library
                    // The song under the cursor went away: load whatever is there now,
                    // unless a song is already chosen and being set up or played.
                    if (!kept && (screen == Screen::Main || screen == Screen::Library))
                        selectEntry();
                    saveLibrary();
                }
            }
            // The setlists a loader thread dealt: a new career begins, or an old
            // one keeps its band, cash, shop and beaten rivals on the new ladder.
            if (tiersBuilding.valid() && tiersBuilding.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                std::vector<career::Tier> tiers;
                try {
                    tiers = tiersBuilding.get();
                } catch (const std::exception &e) {
                    SDL_Log("Switch Hero: %s", e.what());
                }
                if (tiersForNew && tiers.empty()) {
                    audio.playSfx(Sfx::Back);
                    message = tr("Add some songs first: the career builds its setlists from your library");
                } else if (tiersForNew) {
                    const auto keep = career; // a restart keeps cash and the shop
                    career = career::Career{};
                    career.active = true, career.band = careerBand, career.difficulty = careerSetup;
                    career.bandMode = bandCareer;
                    career.tiers = std::move(tiers);
                    if (keep.active)
                        career.cash = keep.cash, career.owned = keep.owned, career.guitar = keep.guitar,
                        career.jacket = keep.jacket, career.pyro = keep.pyro;
                    saveCareer();
                    careerSetup = -1, careerTier = 0, careerSong = 0;
                    careerNews = tr("{} is born. First stop: {}", career.band,
                                    tr(career::venues()[size_t(career.tiers[0].venue)].name));
                    careerCash.clear(), careerNewsAt = now();
                    audio.playSfx(Sfx::Win, .6f);
                } else if (!tiers.empty()) {
                    career.tiers = std::move(tiers);
                    career.stale = false;
                    saveCareer();
                    careerNews = career.staleFrom == 2
                                     ? tr("New venues and bosses for your difficulty: the road goes on past the stadium")
                                     : tr("Setlists rebuilt: easiest charts first, harder every venue");
                    career.staleFrom = 0;
                    careerCash.clear(), careerNewsAt = now();
                    careerTier = 0;
                    for (size_t t = 0; t < career.tiers.size(); ++t)
                        if (career.tierOpen(scores, t))
                            careerTier = t;
                    careerSong = 0;
                }
            }
            // A song start landing: the stems are open, so starting is cheap now.
            if (launchKind != LaunchKind::None && launching.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                Launch l = launching.get();
                const LaunchKind kind = launchKind;
                launchKind = LaunchKind::None;
                if (l.error.empty())
                    readyAudio = std::move(l.audio);
                if (kind == LaunchKind::Solo)
                    start(); // without the stems it opens them itself and reports why it cannot
                else if (kind == LaunchKind::Multi)
                    startMulti();
                else
                    try {
                        if (!l.error.empty())
                            throw std::runtime_error(l.error);
                        const bool gig = kind == LaunchKind::Gig;
                        const int t = findTrack(*l.song, "Guitar",
                                                nearestDifficulty(*l.song, "Guitar", gig ? career.difficulty : settings.difficulty));
                        if (t < 0)
                            throw std::runtime_error(tr("This song has no guitar part"));
                        song = std::move(l.song);
                        trackIndex = size_t(t);
                        singPart = -1; // careers and rivals are played on guitar
                        longestSustain = 0;
                        for (const auto &track : song->tracks)
                            for (const auto &note : track.notes)
                                for (double end : note.end)
                                    longestSustain = std::max(longestSustain, end - note.time);
                        practiceMode = false;
                        if (gig) {
                            careerHadEncore = career.encoreOpen(scores, careerTier);
                            careerHadNext = career.tierOpen(scores, careerTier + 1);
                            multiplayer = false, careerRun = true;
                            duelRun = launchDuel, duelRival = launchRival;
                            if (bandCareer) {
                                // The band picks its parts in the lobby, then plays together.
                                duelRun = false, multiplayer = true;
                                multiMode = launchDuel ? MultiMode::BandDuel : MultiMode::Band;
                                openLobby();
                            } else
                                start();
                        } else {
                            duelRival = launchRival, battleRun = true;
                            if (launchTogether) {
                                multiplayer = true, duelRun = false, multiMode = MultiMode::BandDuel;
                                openLobby();
                            } else {
                                multiplayer = false, duelRun = true, multiMode = MultiMode::Versus;
                                start();
                            }
                        }
                    } catch (const std::exception &e) {
                        audio.playSfx(Sfx::Back);
                        message = e.what();
                    }
                readyAudio.reset();
            }
            // Background chart loads: start one once the cursor rests, install it
            // when it lands, and let superseded ones finish and drop.
            staleLoads.erase(std::remove_if(staleLoads.begin(), staleLoads.end(),
                                            [](std::future<Loaded> &f) {
                                                return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
                                            }),
                             staleLoads.end());
            if (loadPending && now() - selectionChangedAt > .15 && selected < entries.size()) {
                loading = std::async(std::launch::async, [folder = entries[selected].folder] {
                    runInBackground();
                    return loadEntry(folder);
                });
                loadPending = false;
            }
            if (loading.valid() && loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                auto l = loading.get();
                if (selected < entries.size() && entries[selected].folder == l.folder && !song)
                    install(std::move(l));
            }
            // The preview plays only while picking a song. It starts once the cursor
            // settles, fades in, and fades out again before looping, so browsing
            // quickly never stutters audio on and off.
            audio.setVolumes(settings.musicVolume / 10.0f, settings.sfxVolume / 10.0f);
            if (screen == Screen::Library || screen == Screen::Select) {
                const std::string folder = song ? song->folder.string() : std::string();
                if (previewActive && previewFolder != folder) {
                    audio.stop();
                    previewActive = false;
                }
                const double age = now() - previewStartedAt;
                if (previewActive && age > 26.5)
                    previewActive = false, previewFolder.clear(); // loop from the start point
                if (!previewActive && song && folder != previewFolder && now() - selectionChangedAt > .6) {
                    previewFolder = folder;
                    const double at = previewPoint(*song);
                    if (previewLoading.valid())
                        stalePreviews.push_back(std::move(previewLoading));
                    previewLoadingFolder = folder;
                    previewLoading = std::async(std::launch::async,
                                                [stems = song->audio, length = song->duration + song->offset, at] {
                                                    runInBackground();
                                                    return Audio::prepare(stems, length, at);
                                                });
                }
                if (previewLoading.valid() &&
                    previewLoading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                    try {
                        auto prepared = previewLoading.get();
                        if (previewLoadingFolder == folder) {
                            audio.setSongGain(0);
                            audio.playPrepared(std::move(prepared));
                            previewActive = true;
                            previewStartedAt = now();
                        }
                    } catch (const std::exception &) {
                        // A song that cannot preview still plays or reports its
                        // error when started; the list just stays quiet.
                    }
                }
                if (previewActive)
                    audio.setSongGain(float(std::clamp(std::min(age / 1.0, (26.5 - age) / 1.5), 0.0, 1.0)));
            } else if (screen == Screen::Download && downloader && !ftpRunning()) {
                // A chart heard before it is downloaded: the downloader fetches it
                // into a hidden folder, and it plays from its preview point.
                const std::string rowMd5 =
                    downloadRow < downloads.results.size() ? downloads.results[downloadRow].md5 : std::string();
                if (!listenMd5.empty() && listenMd5 != rowMd5) {
                    listenMd5.clear(); // the cursor moved on
                    downloader->stopPreview();
                }
                if (previewActive && previewFolder != listenMd5) {
                    audio.stop();
                    previewActive = false;
                    previewFolder.clear();
                }
                const double age = now() - previewStartedAt;
                if (previewActive && age > 26.5) {
                    // Once through is enough; the fetched chart stays ready to download.
                    audio.stop();
                    previewActive = false;
                    listenMd5.clear();
                }
                if (!listenMd5.empty() && !previewActive && previewFolder != listenMd5 &&
                    downloads.preview == Downloader::View::Preview::Ready && downloads.previewMd5 == listenMd5) {
                    previewFolder = listenMd5;
                    if (previewLoading.valid())
                        stalePreviews.push_back(std::move(previewLoading));
                    previewLoadingFolder = listenMd5;
                    previewLoading = std::async(std::launch::async, [folder = downloads.previewFolder] {
                        runInBackground();
                        const Song heard = loadSong(folder);
                        return Audio::prepare(heard.audio, heard.duration + heard.offset, previewPoint(heard));
                    });
                }
                if (previewLoading.valid() &&
                    previewLoading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                    try {
                        auto prepared = previewLoading.get();
                        if (previewLoadingFolder == listenMd5 && !listenMd5.empty()) {
                            audio.setSongGain(0);
                            audio.playPrepared(std::move(prepared));
                            previewActive = true;
                            previewStartedAt = now();
                        }
                    } catch (const std::exception &e) {
                        if (previewLoadingFolder == listenMd5)
                            listenError = e.what(), listenMd5.clear();
                    }
                }
                if (previewActive)
                    audio.setSongGain(float(std::clamp(std::min(age / 1.0, (26.5 - age) / 1.5), 0.0, 1.0)));
            } else if (previewActive || previewLoading.valid()) {
                if (previewActive)
                    audio.stop();
                if (previewLoading.valid())
                    stalePreviews.push_back(std::move(previewLoading));
                previewActive = false;
                previewFolder.clear();
            }
            stalePreviews.erase(std::remove_if(stalePreviews.begin(), stalePreviews.end(),
                                               [](auto &f) {
                                                   return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
                                               }),
                                stalePreviews.end());
            const double ui = now();
            if (screen != previousScreen) {
                if (screen == Screen::Paused)
                    pauseRow = 0;
                if (screen == Screen::Results) {
                    resultRow = 0, offsetTip = 0, offsetTipApplied = false;
                    showSections = false;
                    resultSections.clear();
                }
                // The timing tip is single player only: in multiplayer `session`
                // is null - every player has their own - and there is no one run
                // to offer a fix for. Reading it unguarded crashed the console
                // the moment any multiplayer song ended.
                if (screen == Screen::Results && session) {
                    resultSections = sectionStats(*song, *session);
                    // The median of the hits' timing errors: one fluffed note
                    // cannot drag it, and it needs enough hits to mean anything.
                    std::vector<double> errors;
                    for (const auto &st : session->state)
                        if (st.result == 1)
                            errors.push_back(st.error);
                    if (errors.size() >= 12) {
                        std::nth_element(errors.begin(), errors.begin() + std::ptrdiff_t(errors.size() / 2), errors.end());
                        const int ms = int(std::lround(errors[errors.size() / 2] * 1000));
                        if (std::abs(ms) >= 6)
                            offsetTip = ms;
                    }
                }
                previousScreen = screen, screenChangedAt = ui;
            }
            if (session) {
                if (session->score > shownScore)
                    scorePopAt = ui;
                if (session->multiplier() != shownMultiplier)
                    multiplierPopAt = ui, shownMultiplier = session->multiplier();
                shownScore = session->score;
            }
            const std::string glyphAccept = acceptGlyph(settings.wiiGuitar), glyphBack = backGlyph(settings.wiiGuitar),
                              glyphAlt = altGlyph(settings.wiiGuitar);
            // The decoder only runs while a song is on screen.
            if (screen != Screen::Playing && screen != Screen::Paused && screen != Screen::Countdown &&
                screen != Screen::Results && video.active())
                video.close();
            if (screen == Screen::Language) {
                wall(ui, ink::crt);
                auto title = stencil(66, ink::chrome, {116, 122, 138, 255});
                title.align = Align::Center, title.glow = alpha(ink::crt, .5f), title.glowSpread = 1.2f;
                text(640, 70, "SWITCH", title);
                auto burning = stencil(66, {255, 196, 60, 255}, {206, 26, 20, 255});
                burning.align = Align::Center, burning.glow = alpha(ink::blood, .85f), burning.glowSpread = 1.25f;
                text(654, 126, "HERO", burning);
                auto head = stencil(44);
                head.align = Align::Center;
                text(640, 262, tr("CHOOSE YOUR LANGUAGE"), head);
                std::vector<std::string> names;
                for (int i = 0; i < lang::Count; ++i)
                    names.push_back(lang::nativeName(lang::Language(i)));
                menu(640, 390, 74, names, languageRow, ui, 420, 36);
                auto sub = body(18, ink::dim);
                sub.align = Align::Center;
                text(640, 600, tr("you can change it later in options"), sub);
                hints({{glyphAccept, tr("SELECT")}});
            } else if (screen == Screen::Main) {
                wall(ui, ink::crt);
                // The logo, then the menu in three groups (careers, playing, the
                // rest) with air between them; what the row under the cursor
                // does is said once, on the right, under the mixtape.
                auto title = stencil(88, ink::chrome, {116, 122, 138, 255});
                title.glow = alpha(ink::crt, .55f), title.glowSpread = 1.2f;
                text(70, 34, "SWITCH", title);
                auto burning = stencil(88, {255, 196, 60, 255}, {206, 26, 20, 255});
                burning.glow = alpha(ink::blood, .85f), burning.glowSpread = 1.25f;
                text(88, 108, "HERO", burning);
                text(98, 198, tr("burned mixtape vol. 1"), marker(26, {198, 200, 212, 255}, -3));
                text(452, 176, "\\m/", marker(34, {150, 152, 166, 255}, -14));
                star(1210, 96, 18, 12, {255, 198, 44, 255}, {18, 18, 22, 255});
                star(40, 600, 13, -8, {226, 32, 44, 255}, {18, 18, 22, 255});
                burnedCd(930, 306, 190, ui);
                tape(930, 544, 230, 56, -3);
                {
                    auto s = marker(26, ink::marker, -3);
                    s.align = Align::Center;
                    text(930, 526, tr(entries.size() == 1 ? "{} SONG" : "{} SONGS", entries.size()), s);
                }
                menu(300, 276, 40,
                     {tr("CAREER"), tr("BAND CAREER"), tr("QUICKPLAY"), tr("PRACTICE"), tr("MULTIPLAYER"), tr("BATTLE"),
                      tr("DOWNLOAD SONGS"), tr("OPTIONS"), tr("QUIT")},
                     mainRow, ui, 400, 24, {}, {2, 6}, 14);
                static const char *const blurbs[] = {"from the garage to the stadium",
                                                     "two to four players, one band, all the way to the Inferno",
                                                     "pick a song from your library", "loop a section until you nail it",
                                                     "two to four players, split screen",
                                                     "rematch the rivals, or battle each other",
                                                     "grab charts from chorus encore",
                                                     "controls, calibration and gameplay", "back to the homebrew menu"};
                auto blurb = body(20, ink::dim);
                blurb.align = Align::Center, blurb.maxWidth = 620;
                // Say why the multiplayer entry will refuse before it is picked, not after.
                text(930, 612, tr((mainRow == 1 || mainRow == 4) && !platform::docked() ? "dock the console to play multiplayer"
                                                                                       : blurbs[mainRow]),
                     blurb);
                if (!message.empty())
                    text(60, 664, message, marker(22, messageInk(), -1));
                hints({{glyphAccept, tr("SELECT")}, {glyphBack, tr("QUIT")}});
                {
                    auto version = body(15, ink::faint);
                    version.align = Align::Right;
                    text(1236, 684, "v" SWITCH_HERO_VERSION, version);
                }
            } else if (screen == Screen::Sections && song) {
                wall(ui, ink::crt);
                text(58, 24, tr("PRACTICE"), stencil(60, ink::chrome, {116, 122, 138, 255}));
                {
                    const bool sung = singPart >= 0 || trackIndex >= song->tracks.size();
                    const std::string part = sung ? vocalPartName(singPart) : song->tracks[trackIndex].instrument;
                    const int difficulty = sung ? singDifficulty : song->tracks[trackIndex].difficulty;
                    auto sub = marker(26, {198, 200, 212, 255}, -2);
                    sub.maxWidth = 760;
                    text(72, 104, plainTitle(song->name) + "  /  " + tr(part) + " " + tr(difficultyName(difficulty)), sub);
                }
                photo(albumArt, 250, 380, 250, -7 + hash01(uint32_t(selected) * 977) * 5);
                burnedCd(372, 350, 142, ui);
                plate(600, 150, 620, 480);
                text(630, 170, tr(practiceStep == 0 ? "Pick where the loop starts." : "Pick where the loop ends."),
                     body(18, ink::dim));
                const size_t n = practiceList.size();
                const int rows = 7;
                const int first = std::clamp(int(sectionRow) - rows / 2, 0, std::max(0, int(n) - rows));
                for (int i = 0; i < rows && first + i < int(n); ++i) {
                    const size_t k = size_t(first + i);
                    const float y = 214 + i * 50;
                    const bool on = k == sectionRow;
                    // While choosing the end, the loop so far is lit.
                    const bool inLoop = practiceStep == 1 && k >= practiceFirst && k <= sectionRow;
                    if (inLoop)
                        rect(620, y - 8, 580, 46, alpha(ink::acid, .12f));
                    if (on) {
                        rect(620, y - 8, 580, 46, {0, 0, 0, 120});
                        glow(640, y + 14, 34, 34, alpha(ink::acid, .8f));
                    }
                    disc(640, y + 14, 6, 6, on || inLoop ? ink::acid : SDL_Color{44, 46, 54, 255},
                         on || inLoop ? mix(ink::acid, SDL_Color{0, 0, 0, 255}, .45f) : SDL_Color{26, 26, 32, 255});
                    auto name = body(22, on ? ink::white : SDL_Color{200, 204, 214, 255});
                    name.maxWidth = 400;
                    text(664, y, sectionName(practiceList[k].name), name);
                    auto at = body(16, ink::dim);
                    at.align = Align::Right;
                    text(1190, y + 4, timeText(practiceList[k].time), at);
                    if (practiceStep == 1 && k == practiceFirst) {
                        auto tag = marker(18, ink::acid, -2);
                        tag.align = Align::Right;
                        text(1130, y + 2, tr("start"), tag);
                    }
                }
                if (first > 0)
                    text(900, 186, "^", marker(24, ink::faint));
                if (first + rows < int(n))
                    text(900, 560, "v", marker(24, ink::faint));
                if (practiceStep == 1 && n) {
                    const double to = sectionRow + 1 < n ? practiceList[sectionRow + 1].time : song->duration;
                    text(630, 594, tr("loop length {}", timeText(to - practiceList[practiceFirst].time)),
                         body(18, ink::dim));
                }
                if (!message.empty())
                    text(600, 640, message, marker(22, messageInk(), -1));
                hints({{glyphAccept, tr(practiceStep == 0 ? "START HERE" : "END HERE")}, {glyphBack, tr("BACK")}});
            } else if (screen == Screen::Select && song) {
                wall(ui, ink::crt);
                const bool askingPart = selectStep == 0;
                text(58, 24, tr(askingPart ? "SELECT INSTRUMENT" : "SELECT DIFFICULTY"), stencil(60, ink::chrome, {116, 122, 138, 255}));
                {
                    auto sub = marker(26, {198, 200, 212, 255}, -2);
                    sub.maxWidth = 760;
                    text(72, 104, plainTitle(song->name) + (askingPart || parts.size() < 2 ? "" : "  /  " + tr(selectedPart())),
                         sub);
                }
                photo(albumArt, 250, 380, 250, -7 + hash01(uint32_t(selected) * 977) * 5);
                burnedCd(372, 350, 142, ui);
                {
                    auto name = marker(28, {226, 228, 236, 255}, -2);
                    name.align = Align::Center, name.maxWidth = 460;
                    text(300, 540, plainTitle(song->name), name);
                    auto by = body(19, ink::dim);
                    by.align = Align::Center, by.maxWidth = 460;
                    text(300, 584, song->artist, by);
                }
                plate(600, 150, 620, 480);
                // One row per choice: the selected one is a strip of tape with the
                // name in Sharpie, the rest stamped on the plate.
                auto row = [&](float cy, bool on, bool live, const std::string &label, int i) {
                    const float angle = (hash01(uint32_t(i) * 131 + 7) - .5f) * 2.5f;
                    if (on) {
                        glow(910, cy, 700, 120, alpha(ink::acid, .22f));
                        tape(910, cy, 580, 78, angle);
                        text(660, cy - 26, label, marker(38, ink::marker, angle));
                        text(616 + 3 * std::sin(float(ui) * 6), cy - 30, ">", marker(44, ink::acid, angle));
                    } else
                        text(664, cy - 20, label, stencil(32, live ? ink::chrome : SDL_Color{70, 72, 82, 255},
                                                          live ? ink::steel : SDL_Color{50, 52, 60, 255}));
                };
                const char *const *letters = difficultyLetters();
                if (askingPart) {
                    // A song with more parts than the plate holds (guitars, keys,
                    // vocals and three harmonies) scrolls.
                    const float spacing = parts.size() > 4 ? 88 : 100;
                    partScroll.follow(partRow, int(parts.size()), ScrollList::fit(214, spacing, 40, 622));
                    for (int i = partScroll.first; i < partScroll.last; ++i) {
                        const float cy = 214 + float(i - partScroll.first) * spacing;
                        const bool on = i == partRow;
                        row(cy, on, true, tr(parts[size_t(i)]), i);
                        for (int d = 0; d < 4; ++d) {
                            const bool has = charted(*song, parts[size_t(i)], d);
                            const float lx = 1044 + d * 36;
                            disc(lx, cy, 14, 14, has ? SDL_Color{255, 196, 40, 255} : SDL_Color{40, 40, 48, 255},
                                 has ? SDL_Color{160, 96, 10, 255} : SDL_Color{26, 26, 32, 255}, 20);
                            auto l = body(15, has ? ink::marker : ink::faint);
                            l.align = Align::Center;
                            text(lx, cy - 9, letters[d], l);
                        }
                    }
                    scrollMarks(partScroll, 610, 600, 156, 624, ui);
                } else {
                    const int sung = vocalPart(selectedPart());
                    for (int d = 0; d < 4; ++d) {
                        const float cy = 222 + d * 108;
                        const int t = findTrack(*song, selectedPart(), d);
                        const bool on = d == diffRow, live = charted(*song, selectedPart(), d);
                        row(cy, on, live, tr(difficultyName(d)), d);
                        for (int i = 0; i < 4; ++i)
                            star(1060 + i * 34, cy - (on ? 8 : 4), 13, float(i) * 7,
                                 !live ? SDL_Color{40, 40, 48, 255}
                                 : i <= d ? SDL_Color{255, 196, 40, 255} : SDL_Color{62, 62, 72, 255},
                                 {18, 18, 22, 255});
                        if (live)
                            if (const auto *best = scores.find(song->folder.filename().string(), selectedPart(), d))
                                bestLine(666, cy + 16, *best, on ? SDL_Color{50, 48, 56, 255} : ink::dim);
                        auto count = body(16, on ? SDL_Color{60, 58, 66, 255} : live ? ink::dim : ink::faint);
                        count.align = Align::Right;
                        text(1150, cy + 12,
                             !live      ? std::string(tr("not charted"))
                             : sung >= 0 ? tr("{} phrases", song->vocals[size_t(sung)].phrases.size())
                                        : tr("{} notes", song->tracks[size_t(t)].notes.size()),
                             count);
                    }
                }
                if (settings.noFail) {
                    tape(1150, 150, 170, 46, 7);
                    auto nf = marker(24, ink::marker, 7);
                    nf.align = Align::Center;
                    text(1150, 134, tr("NO FAIL"), nf);
                }
                if (!message.empty())
                    text(600, 640, message, marker(22, messageInk(), -1));
                if (!askingPart && vocalPart(selectedPart()) >= 0)
                    hints({{glyphAccept, tr("PLAY")},
                           {glyphBack, tr("BACK")},
                           {settings.wiiGuitar ? fretGlyph(3) : "X", tr(settings.noFail ? "NO FAIL: ON" : "NO FAIL: OFF")},
                           {glyphAlt, tr("MIC CHECK")}});
                else
                    hints({{glyphAccept, tr(askingPart ? "SELECT" : "PLAY")},
                           {glyphBack, tr("BACK")},
                           {settings.wiiGuitar ? fretGlyph(3) : "X", tr(settings.noFail ? "NO FAIL: ON" : "NO FAIL: OFF")}});
                auto mode = body(16, ink::dim);
                mode.align = Align::Right;
                text(1222, 680, tr(settings.wiiGuitar ? "wii guitar mode" : settings.gamepad ? "press-to-hit mode" : "strum mode"),
                     mode);
            } else if (screen == Screen::Career || screen == Screen::Shop) {
                // The venue itself plays behind the menus.
                const size_t tiers = career.tiers.size();
                const size_t tierAt = tiers ? std::min(careerTier, tiers - 1) : 0;
                const auto &venueList = career::venues();
                stage::Cues cues;
                cues.time = ui, cues.beat = ui * 2.1, cues.multiplier = 3, cues.meter = .72;
                cues.venue = careerSetup >= 0 || !tiers ? 3 : career.tiers[tierAt].venue;
                if (careerSetup < 0 && tiers && screen == Screen::Career && career.tiers[tierAt].rival == duel::finalBoss)
                    cues.rival = duel::finalBoss, cues.rivalColor = duel::rivals()[size_t(duel::finalBoss)].color,
                    cues.bandDuel = true; // the boss waits on his stage with the band across from him
                const auto &items = career::shop();
                dress(cues, screen == Screen::Shop ? &items[std::min(shopRow, items.size() - 1)] : nullptr);
                stage::draw(cues);
                rect(0, 0, W, H, {0, 0, 0, 110});
                auto gold = SDL_Color{255, 196, 40, 255}, lockInk = SDL_Color{110, 110, 120, 255};
                auto wrap = [&](float x, float y, float width, const std::string &textIn, float size, SDL_Color ink) {
                    std::istringstream words(textIn);
                    std::string line, w;
                    float yy = y;
                    while (words >> w) {
                        const std::string tryLine = line.empty() ? w : line + " " + w;
                        if (!line.empty() && measure(tryLine, Face::Body, size) > width) {
                            text(x, yy, line, body(size, ink));
                            yy += size * 1.3f, line = w;
                        } else
                            line = tryLine;
                    }
                    if (!line.empty())
                        text(x, yy, line, body(size, ink));
                };
                auto cashLine = [&]() {
                    auto c = stencil(40, {200, 255, 120, 255}, {60, 160, 40, 255});
                    c.align = Align::Right, c.glow = alpha(ink::acid, .35f);
                    text(1220, 26, "$ " + grouped(career.cash), c);
                };
                static const char *const diffNames[4] = {"EASY", "MEDIUM", "HARD", "EXPERT"};
                if (careerSetup >= 0) {
                    auto head = stencil(64, ink::chrome, {116, 122, 138, 255});
                    head.glow = alpha(ink::crt, .5f);
                    text(60, 28, tr(bandCareer ? "NEW BAND CAREER" : "NEW CAREER"), head);
                    text(64, 118, tr("your band"), marker(26, {198, 200, 212, 255}, -2));
                    auto name = stencil(52, {255, 196, 60, 255}, {206, 26, 20, 255});
                    name.glow = alpha(ink::blood, .8f), name.maxWidth = 1100;
                    text(64, 150, careerBand, name);
                    menu(330, 330, 66, {tr("EASY"), tr("MEDIUM"), tr("HARD"), tr("EXPERT")}, careerSetup, ui, 420, 32);
                    static const char *const why[4] = {"a gentle start, forgiving crowds", "a real warm-up",
                                                       "the real deal", "every note, no mercy"};
                    auto b = body(18, ink::dim);
                    b.align = Align::Center;
                    text(330, 600, tr(why[careerSetup]), b);
                    // What each step of difficulty adds past the stadium.
                    static const char *const road[4] = {"8 venues and 3 rivals",
                                                        "+ the Harbour Barge and its boss, Capitã Maré",
                                                        "+ the Glacier Festival and its boss, Grizzlo",
                                                        "+ the Orbital Arena, Zorg Nebula, and Lived in the Inferno"};
                    auto rd = body(17, careerSetup ? SDL_Color{255, 196, 40, 255} : ink::dim);
                    rd.align = Align::Center, rd.maxWidth = 600;
                    text(330, 626, tr(road[careerSetup]), rd);
                    plate(700, 300, 520, 250);
                    text(730, 322, tr("HOW IT WORKS"), stencil(28));
                    wrap(730, 368, 460,
                         bandCareer ? tr("Two to four players, each on their own part. The band shares one meter and "
                                         "earns the average of everyone's stars, so nobody gets carried. After the "
                                         "stadium, the Inferno: Lived, the final boss.")
                                    : tr("From a garage to a stadium, and one more venue with its own boss for each step of "
                                         "difficulty. Clear three songs to unlock the encore, play the encore to unlock the "
                                         "next venue. On Expert, Lived waits in the Inferno."),
                         18, ink::white);
                    if (career.active)
                        text(730, 500, tr("Starting over keeps your cash and the shop"), body(16, ink::acid));
                    std::vector<std::pair<std::string, std::string>> h = {{glyphAccept, tr("START")},
                                                                          {glyphAlt, tr("ANOTHER NAME")}};
#ifdef __SWITCH__
                    h.push_back({"X", tr("TYPE A NAME")});
#endif
                    h.push_back({glyphBack, tr("BACK")});
                    hints(h);
                } else if (screen == Screen::Career) {
                    auto bandStyle = stencil(46, {255, 196, 60, 255}, {206, 26, 20, 255});
                    bandStyle.glow = alpha(ink::blood, .8f), bandStyle.maxWidth = 760;
                    text(56, 24, career.band, bandStyle);
                    text(60, 86, std::string(tr(bandCareer ? "BAND CAREER" : "CAREER")) + "  /  " + tr(diffNames[career.difficulty]),
                         marker(24, {198, 200, 212, 255}, -1));
                    cashLine();
                    {
                        int maxStars = 0;
                        for (const auto &t : career.tiers)
                            maxStars += 5 * int(t.songs.size());
                        auto st = body(22, ink::white);
                        st.align = Align::Right;
                        const std::string line = tr("{} / {} stars", career.totalStars(scores), maxStars);
                        star(1220 - measure(line, Face::Body, 22) - 18, 98, 11, 0, gold, {18, 18, 22, 255});
                        text(1220, 84, line, st);
                    }
                    if (tiers) {
                        const auto &tier = career.tiers[tierAt];
                        const auto &venue = venueList[size_t(tier.venue)];
                        const bool open = career.tierOpen(scores, tierAt);
                        // Venue card.
                        plate(50, 136, 500, 312);
                        text(76, 156, tr("VENUE {} OF {}", tierAt + 1, tiers), marker(22, ink::marker, -1));
                        auto vn = stencil(38, open ? ink::chrome : lockInk, open ? SDL_Color{116, 122, 138, 255} : lockInk);
                        vn.maxWidth = 450;
                        text(76, 190, tr(venue.name), vn);
                        wrap(78, 246, 440, tr(venue.blurb), 18, open ? ink::white : lockInk);
                        text(78, 352, tr("capacity {}", grouped(venue.capacity)), body(18, ink::dim));
                        star(86, 404, 10, 0, gold, {18, 18, 22, 255});
                        text(104, 392, tr("{} / {} stars here", career.tierStars(scores, tierAt), 5 * int(tier.songs.size())),
                             body(20, ink::white));
                        if (!open)
                            sticker(440, 300, 54, -12, ink::blood, tr("LOCKED"));
                        // One pip per venue.
                        for (size_t t = 0; t < tiers; ++t) {
                            const float x = 80 + float(t) * (440.f / std::max<size_t>(1, tiers - 1 ? tiers - 1 : 1));
                            const bool tOpen = career.tierOpen(scores, t);
                            const auto &tt = career.tiers[t];
                            const bool done = tOpen && (tt.songs.empty() ? career.beaten.count(tt.rival) > 0
                                                                         : career.cleared(scores, tt.songs.back()));
                            const SDL_Color fill = done ? gold : tOpen ? ink::acid : SDL_Color{50, 50, 58, 255};
                            if (t == tierAt)
                                glow(x, 490, 70, 70, alpha(fill, .5f));
                            disc(x, 490, t == tierAt ? 15 : 11, t == tierAt ? 15 : 11, fill, mix(fill, {0, 0, 0, 255}, .4f), 24);
                            if (t + 1 < tiers)
                                thickLine(x + 16, 490, x + 440.f / std::max<size_t>(1, tiers - 1) - 16, 490, 3,
                                          career.tierOpen(scores, t + 1) ? ink::acid : SDL_Color{50, 50, 58, 255});
                        }
                        auto pipHint = body(16, ink::dim);
                        pipHint.align = Align::Center;
                        text(300, 516, tr("left / right to change venue"), pipHint);
                        // Setlist.
                        plate(590, 136, 640, 82.f + 74 * float(tier.songs.size() + (tier.rival >= 0 ? 1 : 0)));
                        text(616, 154, tr("SETLIST"), marker(24, ink::marker, -1));
                        const bool encoreOpen = career.encoreOpen(scores, tierAt);
                        for (size_t i = 0; i < tier.songs.size(); ++i) {
                            const auto &g = tier.songs[i];
                            const float y = 196 + 74 * float(i);
                            const bool encore = i + 1 == tier.songs.size() && tier.songs.size() > 1;
                            const bool playable = open && (!encore || encoreOpen);
                            if (i == careerSong) {
                                glow(910, y + 30, 700, 110, alpha(ink::acid, .16f));
                                rect(604, y, 612, 64, {255, 255, 255, 24});
                                rect(604, y, 5, 64, ink::acid);
                            }
                            auto nm = body(25, playable ? ink::white : lockInk);
                            nm.maxWidth = encore ? 330 : 420;
                            text(624, y + 4, g.name, nm);
                            auto ar = body(17, playable ? ink::dim : SDL_Color{80, 80, 90, 255});
                            ar.maxWidth = 420;
                            text(624, y + 36, g.artist, ar);
                            if (encore)
                                sticker(960, y + 32, 30, -8, encoreOpen ? SDL_Color{226, 32, 44, 255} : lockInk, tr("ENCORE"));
                            const int st = career.stars(scores, g);
                            for (int k = 0; k < 5; ++k)
                                star(1062 + k * 32, y + 32, 12, 0, k < st ? gold : SDL_Color{55, 55, 64, 255}, {18, 18, 22, 255});
                            if (encore && !encoreOpen && open) {
                                auto why = body(14, lockInk);
                                why.align = Align::Right;
                                text(1210, y + 50, tr("clear 3 songs"), why);
                            }
                        }
                    }
                    if (tiers && career.tiers[tierAt].rival >= 0) {
                        const auto &tier = career.tiers[tierAt];
                        const auto &rv = duel::rivals()[size_t(tier.rival)];
                        const SDL_Color rc = {Uint8(rv.color >> 16), Uint8(rv.color >> 8), Uint8(rv.color), 255};
                        const float y = 196 + 74 * float(tier.songs.size());
                        const bool open = career.duelOpen(scores, tierAt), beaten = career.beaten.count(tier.rival) > 0;
                        if (careerSong == tier.songs.size()) {
                            glow(910, y + 30, 700, 110, alpha(rc, .2f));
                            rect(604, y, 612, 64, {255, 255, 255, 24});
                            rect(604, y, 5, 64, rc);
                        }
                        sticker(650, y + 32, 30, -8, open ? rc : lockInk, tr(rv.bandOnly ? "BOSS" : "DUEL"));
                        auto nm = stencil(28, open ? ink::chrome : lockInk, open ? rc : lockInk);
                        nm.maxWidth = 380;
                        text(716, y + 2, rv.name, nm);
                        auto ti = body(16, open ? ink::dim : SDL_Color{80, 80, 90, 255});
                        ti.maxWidth = 360;
                        text(718, y + 38, tr(rv.title), ti);
                        auto st = body(18, beaten ? ink::acid : open ? gold : lockInk);
                        st.align = Align::Right;
                        text(1210, y + 20, beaten ? tr("BEATEN") : open ? tr("+${} prize", grouped(career::Career::duelPrize(tier.rival)))
                                                                    : tier.songs.empty() ? tr("beat MK-77 first")
                                                                                         : tr("after the encore"),
                             st);
                    }
                    hints({{glyphAccept, tr("PLAY")}, {glyphAlt, tr("SHOP")}, {"X", tr("NEW CAREER")}, {glyphBack, tr("BACK")}});
                } else {
                    auto head = stencil(64, ink::chrome, {116, 122, 138, 255});
                    head.glow = alpha(ink::crt, .5f);
                    text(60, 28, tr("SHOP"), head);
                    text(64, 104, tr("looks for the stage"), marker(24, {198, 200, 212, 255}, -2));
                    cashLine();
                    // Ten rows at a time, following the cursor, so the list keeps
                    // inside its plate and clear of the button hints.
                    const size_t shown = std::min<size_t>(10, items.size());
                    const size_t first = std::min(shopRow > 4 ? shopRow - 4 : 0, items.size() - shown);
                    plate(50, 150, 600, 40.f + 40 * float(shown));
                    if (first > 0)
                        text(350, 152, "^", body(15, ink::dim));
                    if (first + shown < items.size())
                        text(350, 172 + 40 * float(shown), "v", body(15, ink::dim));
                    static const char *const kinds[3] = {"guitar", "jacket", "stage"};
                    for (size_t i = first; i < first + shown; ++i) {
                        const auto &it = items[i];
                        const float y = 168 + 40 * float(i - first);
                        if (i == shopRow) {
                            rect(64, y - 2, 572, 38, {255, 255, 255, 26});
                            rect(64, y - 2, 5, 38, ink::acid);
                        }
                        if (it.kind != career::Item::Stage) {
                            const SDL_Color sw = {Uint8(it.color >> 16), Uint8(it.color >> 8), Uint8(it.color), 255};
                            disc(92, y + 17, 11, 11, sw, mix(sw, {0, 0, 0, 255}, .4f), 16);
                        } else
                            glow(92, y + 17, 34, 34, {255, 150, 40, 220});
                        text(116, y + 2, tr(it.name), body(22, ink::white));
                        text(330, y + 6, tr(kinds[it.kind]), body(16, ink::dim));
                        const bool owned = career.owns(it.id);
                        const bool equipped = (it.kind == career::Item::Guitar && career.guitar == it.id) ||
                                              (it.kind == career::Item::Jacket && career.jacket == it.id) ||
                                              (it.kind == career::Item::Stage && owned && career.pyro);
                        auto pr = body(20, equipped ? ink::acid : owned ? ink::white : career.cash >= it.price ? gold : lockInk);
                        pr.align = Align::Right;
                        text(620, y + 4, equipped ? tr("EQUIPPED") : owned ? tr("OWNED") : "$ " + grouped(it.price), pr);
                    }
                    const auto &sel = items[std::min(shopRow, items.size() - 1)];
                    auto pv = marker(26, {198, 200, 212, 255}, -3);
                    pv.align = Align::Center;
                    text(940, 600, tr(sel.kind == career::Item::Stage ? "preview: fire columns in star power"
                                                                      : "preview on stage"),
                         pv);
                    const bool owned = career.owns(sel.id);
                    hints({{glyphAccept, tr(owned ? (sel.kind == career::Item::Stage ? "SWITCH ON / OFF" : "EQUIP") : "BUY")},
                           {glyphBack, tr("BACK")}});
                }
                if (ui - careerNewsAt < 6 && !careerNews.empty()) {
                    const float in = std::min(1.0f, float(ui - careerNewsAt) * 4);
                    tape(640, 640, 820 * in, 64, -1.5f);
                    auto n = marker(30, ink::marker, -1.5f);
                    n.align = Align::Center, n.maxWidth = 760;
                    text(640, 616, careerNews + (careerCash.empty() ? "" : "   " + careerCash), n);
                }
                if (!message.empty())
                    text(60, 590, message, marker(22, messageInk(), -1));
            } else if (screen == Screen::Battle) {
                const auto &rv = duel::rivals();
                const bool pvp = battleRow >= rv.size();
                stage::Cues cues;
                cues.time = ui, cues.beat = ui * 2.1, cues.multiplier = 3, cues.meter = .72;
                cues.venue = pvp ? 6 : career::hostVenue(battleRival(battleRow));
                if (!pvp) {
                    const int br = battleRival(battleRow);
                    cues.rival = br, cues.rivalColor = rv[size_t(br)].color;
                    cues.bandDuel = rv[size_t(br)].bandOnly || battleBand == 1;
                }
                dress(cues, nullptr);
                stage::draw(cues);
                rect(0, 0, W, H, {0, 0, 0, 120});
                auto head = stencil(64, ink::chrome, {116, 122, 138, 255});
                head.glow = alpha(ink::crt, .5f);
                text(60, 28, tr("BATTLE"), head);
                text(64, 104, tr("rematch the rivals, or battle each other"), marker(24, {198, 200, 212, 255}, -2));
                const SDL_Color lockInk{110, 110, 120, 255};
                plate(50, 140, 560, 24.f + 58 * float(rv.size() + 1));
                for (size_t i = 0; i <= rv.size(); ++i) {
                    const float y = 156 + 58 * float(i);
                    const bool isPvp = i == rv.size();
                    const int ri = isPvp ? 0 : battleRival(i);
                    const auto &who = rv[size_t(ri)];
                    const bool open = isPvp || battleOpen(ri);
                    const SDL_Color rc = isPvp ? ink::acid : SDL_Color{Uint8(who.color >> 16), Uint8(who.color >> 8), Uint8(who.color), 255};
                    if (i == battleRow) {
                        glow(330, y + 24, 600, 90, alpha(rc, .2f));
                        rect(64, y - 4, 532, 54, {255, 255, 255, 24});
                        rect(64, y - 4, 5, 54, rc);
                    }
                    auto nm = stencil(26, open ? ink::chrome : lockInk, open ? rc : lockInk);
                    nm.maxWidth = 330;
                    text(86, y, isPvp ? std::string(tr("PLAYER VS PLAYER")) : std::string(who.name), nm);
                    auto ti = body(15, open ? ink::dim : SDL_Color{80, 80, 90, 255});
                    ti.maxWidth = 360;
                    text(88, y + 30, isPvp ? tr("two to four players attack each other") : tr(who.title), ti);
                    auto st = body(17, open ? ink::acid : lockInk);
                    st.align = Align::Right;
                    const bool beaten = !isPvp && (bandSave.beaten.count(ri) || soloSave.beaten.count(ri));
                    text(586, y + 6, isPvp ? tr("2-4 PLAYERS") : beaten ? tr("BEATEN") : open ? tr("UNLOCKED") : tr("LOCKED"), st);
                    if (!isPvp && ri == duel::finalBoss)
                        sticker(86 + measure(who.name, Face::Stencil, 26) + 50, y + 14, 22, -6, open ? rc : lockInk, tr("BOSS"));
                }
                plate(660, 150, 570, 330);
                if (pvp) {
                    text(690, 172, tr("PLAYER VS PLAYER"), stencil(34, ink::chrome, ink::acid));
                    auto b = body(19, ink::white);
                    b.maxWidth = 510;
                    text(692, 230, tr("Pick any song. Star phrases arm attacks;"), b);
                    text(692, 258, tr("press star power to throw one at the leader."), b);
                    text(692, 300, tr("An empty meter knocks you out."), b);
                    text(692, 328, tr("Last one standing wins."), b);
                } else {
                    const int br = battleRival(battleRow);
                    const auto &r = rv[size_t(br)];
                    const SDL_Color rc{Uint8(r.color >> 16), Uint8(r.color >> 8), Uint8(r.color), 255};
                    auto big = stencil(48, {255, 255, 255, 255}, rc);
                    big.glow = alpha(rc, .7f), big.maxWidth = 520;
                    text(690, 168, r.name, big);
                    auto q = body(18, ink::white);
                    q.maxWidth = 520;
                    text(692, 236, std::string("\"") + tr(r.taunt) + "\"", q);
                    const career::Gig gig = rivalSong(rivalReached(bandSave, br) ? bandSave : soloSave, br);
                    text(692, 290, tr("song"), body(16, ink::dim));
                    auto sn = body(22, battleOpen(br) ? ink::white : lockInk);
                    sn.maxWidth = 520;
                    text(692, 312, battleOpen(br) && !gig.folder.empty() ? gig.name + "  /  " + gig.artist : "???", sn);
                    text(692, 370, tr("mode"), body(16, ink::dim));
                    const bool band = r.bandOnly || battleBand == 1;
                    auto md = marker(30, ink::acid, -1);
                    text(692, 392, (r.bandOnly ? std::string() : "<  ") + tr(band ? "BAND (2-4 PLAYERS)" : "SOLO") + (r.bandOnly ? "" : "  >"), md);
                }
                if (!message.empty())
                    text(60, 640, message, marker(22, messageInk(), -1));
                hints({{glyphAccept, tr("FIGHT")}, {"^v", tr("CHOOSE")}, {"<>", tr("SOLO / BAND")}, {glyphBack, tr("BACK")}});
            } else if (screen == Screen::Library) {
                wall(ui, ink::crt);
                text(58, 24, tr(practiceMode ? "PRACTICE" : battleRun && multiplayer ? "BATTLE" : "QUICKPLAY"), stencil(74, ink::chrome, {116, 122, 138, 255}));
                text(72, 110, tr("pick a track off the mixtape"), marker(26, {198, 200, 212, 255}, -3));
                text(470, 118, "\\m/", marker(34, {150, 152, 166, 255}, -14));
                if (!entries.empty()) {
                    // Current order, on a strip of tape like a label on the case.
                    tape(690, 66, 230, 46, -2.5f);
                    auto by = marker(22, ink::marker, -2.5f);
                    by.align = Align::Center;
                    text(690, 50, tr("by {}", tr(sortNames[settings.sortMode])), by);
                }
                star(1246, 186, 16, 12, {255, 198, 44, 255}, {18, 18, 22, 255});
                star(28, 322, 13, -8, {226, 32, 44, 255}, {18, 18, 22, 255});
                tape(1128, 74, 210, 54, 3.5f);
                {
                    auto s = marker(26, ink::marker, 3.5f);
                    s.align = Align::Center;
                    text(1128, 58, tr(entries.size() == 1 ? "{} SONG" : "{} SONGS", entries.size()), s);
                }
                if (entries.empty()) {
                    plate(230, 250, 820, 230);
                    text(640, 285, tr("NO SONGS FOUND"), [] { auto s = stencil(52); s.align = Align::Center; return s; }());
                    auto line1 = body(20, ink::dim);
                    line1.align = Align::Center;
                    text(640, 360, tr("Copy extracted Clone Hero song folders into"), line1);
                    auto path = marker(24, ink::acid, -1);
                    path.align = Align::Center;
                    text(640, 395, root.string(), path);
                    text(640, 440, tr("Each folder needs notes.chart or notes.mid plus audio"), line1);
                    auto line2 = body(20, ink::white);
                    line2.align = Align::Center;
                    text(640, 468, tr("or press + to download charts"), line2);
                } else {
                    const int rows = 6;
                    int first = std::clamp(int(selected) - rows / 2, 0, std::max(0, int(entries.size()) - rows));
                    for (int row = 0; row < rows && first + row < int(entries.size()); ++row) {
                        const int index = first + row;
                        const bool on = size_t(index) == selected;
                        const float cy = 228 + row * 72, cx = 380 + (on ? 22 : 0);
                        const float angle = (hash01(uint32_t(index) * 61) - .5f) * 3;
                        if (on)
                            glow(cx, cy, 760, 130, alpha(ink::acid, .22f));
                        tape(cx, cy, 620, 66, angle, on ? 1.0f : .66f);
                        const int best = scores.bestStars(entries[index].folder.filename().string());
                        if (best >= 0)
                            for (int i = 0; i < 5; ++i)
                                star(cx + 190 + i * 20, cy - 16, 8, angle,
                                     i < best ? SDL_Color{255, 196, 40, 255} : SDL_Color{96, 96, 104, 255},
                                     {18, 18, 22, 255});
                        auto name = marker(30, ink::marker, angle);
                        name.maxWidth = best >= 0 ? 460 : 520;
                        text(cx - 286, cy - 36, plainTitle(entries[index].name), name);
                        auto sub = body(17, {58, 58, 64, 255});
                        sub.angle = angle, sub.maxWidth = 520;
                        text(cx - 284, cy + 4, entries[index].error.empty() ? entries[index].artist : tr("UNSUPPORTED SONG"), sub);
                        if (entries[index].video) {
                            // The song ships its own video: a small play-button tag.
                            rect(cx + 222, cy + 6, 70, 20, {18, 18, 22, 235});
                            quad({cx + 230, cy + 10}, {cx + 240, cy + 16}, {cx + 230, cy + 22}, {cx + 230, cy + 16}, ink::acid);
                            text(cx + 245, cy + 8, tr("VIDEO"), body(13, ink::white));
                        }
                        if (on) {
                            text(cx - 340, cy - 34, ">", marker(48, ink::acid, angle));
                            const float wobble = 1 + .04f * std::sin(float(ui) * 4);
                            thickLine(cx - 286, cy + 33, cx - 286 + 300 * wobble, cy + 36, 3, alpha(ink::acid, .85f));
                        }
                    }
                    if (first > 0)
                        text(380, 176, "^", marker(28, ink::faint));
                    if (first + rows < int(entries.size()))
                        text(380, 632, "v", marker(28, ink::faint));
                    {
                        auto pos = marker(22, ink::faint, -2);
                        pos.align = Align::Right;
                        text(692, 636, std::to_string(selected + 1) + " / " + std::to_string(entries.size()), pos);
                    }
                    // Cover art tucked behind the disc, like a sleeve in the case.
                    photo(albumArt, 878, 286, 236, -9 + hash01(uint32_t(selected) * 977) * 7);
                    burnedCd(1010, 262, 150, ui);
                    {
                        // The disc is labelled from the list, so it never waits on the chart.
                        auto disc = marker(28, ink::marker, -8);
                        disc.align = Align::Center, disc.maxWidth = 210;
                        text(985, 158, plainTitle(entries[selected].name), disc);
                        auto sub = marker(20, {70, 60, 80, 255}, -8);
                        sub.align = Align::Center, sub.maxWidth = 200;
                        text(985, 196, entries[selected].artist, sub);
                    }
                    if (!song && loadInFlight()) {
                        plate(812, 520, 350, 108);
                        const int dots = int(std::fmod(ui * 3, 4.0));
                        text(838, 560, tr("reading chart") + std::string(size_t(dots), '.'), body(18, ink::dim));
                    }
                    if (song) {
                        // What the chart offers: each part with its difficulties,
                        // lit when charted, as the setup screen will ask for them.
                        const auto songPartList = songParts(*song);
                        const int shownParts = std::min(3, int(songPartList.size()));
                        const float plateH = 100 + shownParts * 38;
                        plate(812, 628 - plateH, 350, plateH);
                        float py = 628 - plateH + 24;
                        const char *const *letters = difficultyLetters();
                        for (int i = 0; i < shownParts; ++i, py += 38) {
                            const auto &part = songPartList[size_t(i)];
                            text(838, py, tr(part), stencil(22));
                            for (int d = 0; d < 4; ++d) {
                                const bool has = charted(*song, part, d);
                                const float lx = 1010 + d * 34;
                                look::disc(lx + 12, py + 13, 14, 14, has ? SDL_Color{255, 196, 40, 255} : SDL_Color{40, 40, 48, 255},
                                     has ? SDL_Color{160, 96, 10, 255} : SDL_Color{26, 26, 32, 255}, 20);
                                auto l = body(15, has ? ink::marker : ink::faint);
                                l.align = Align::Center;
                                text(lx + 12, py + 4, letters[d], l);
                            }
                        }
                        if (int(songPartList.size()) > shownParts)
                            text(838, py - 6, tr("+ {} more", songPartList.size() - size_t(shownParts)),
                                 body(15, ink::dim));
                        text(838, py + 2, timeText(song->duration) + "   " +
                                              tr(song->audio.size() == 1 ? "{} STEM" : "{} STEMS", song->audio.size()),
                             body(17, ink::dim));
                        if (!song->warnings.empty()) {
                            auto w = body(14, ink::blood);
                            w.align = Align::Right;
                            text(1140, py + 4, tr("chart warnings"), w);
                        }
                        // The best on the part and difficulty the setup screen will open on.
                        std::string part = songPartList.front();
                        for (const auto &p : songPartList)
                            if (partIndex(p) == settings.part)
                                part = p;
                        const int diff = nearestDifficulty(*song, part, settings.difficulty);
                        if (const auto *best = scores.find(song->folder.filename().string(), part, diff))
                            bestLine(838, py + 32, *best, ink::white, 16);
                        else
                            text(838, py + 32, tr("not played on {} {}", tr(part), tr(difficultyName(diff))),
                                 body(16, ink::faint));
                    }
                }
                if (!message.empty())
                    text(60, 644, message, marker(22, messageInk(), -1));
                // The group a jump landed on, or the new order, stamped over the list.
                if (const float pop = decay(ui - jumpShownAt, .7); pop > 0 && !confirmDelete) {
                    auto big = stencil(jumpLabel.size() > 2 ? 90.0f : 150.0f, ink::chrome, {116, 122, 138, 255});
                    big.align = Align::Center, big.glow = alpha(ink::blood, .8f * pop), big.glowSpread = 1.25f;
                    big.top = alpha(big.top, std::min(1.0f, pop * 2)), big.bottom = alpha(big.bottom, std::min(1.0f, pop * 2));
                    big.outline = alpha(big.outline, std::min(1.0f, pop * 2));
                    text(380, 330 - 30 * (1 - pop), jumpLabel, big);
                }
                if (confirmDelete && selected < entries.size()) {
                    // Deleting is permanent, so it says exactly what goes and
                    // starts on the safe choice.
                    rect(0, 0, W, H, {5, 5, 8, 220});
                    plate(290, 150, 700, 420);
                    auto head = stencil(46, ink::chrome, {116, 122, 138, 255});
                    head.align = Align::Center, head.glow = alpha(ink::blood, .8f), head.glowSpread = 1.2f;
                    text(640, 176, tr("DELETE SONG?"), head);
                    tape(640, 276, 560, 58, -1.2f);
                    auto name = marker(28, ink::marker, -1.2f);
                    name.align = Align::Center, name.maxWidth = 500;
                    text(640, 258, plainTitle(entries[selected].name), name);
                    auto line = body(18, ink::dim);
                    line.align = Align::Center, line.maxWidth = 620;
                    text(640, 322, tr("Removes this folder and everything in it from the SD card."), line);
                    text(640, 348, tr("This can't be undone."), line);
                    auto path = body(15, ink::faint);
                    path.align = Align::Center, path.maxWidth = 620;
                    text(640, 378, entries[selected].folder.filename().string(), path);
                    menu(640, 448, 62, {tr("KEEP IT"), tr("DELETE")}, deleteRow, ui, 360, 30);
                    hints({{glyphAccept, tr("CONFIRM")}, {glyphBack, tr("CANCEL")}});
                } else
                    hints({{glyphAccept, tr("SELECT SONG")},
                           {glyphBack, tr("BACK")},
                           {glyphAlt, tr("OPTIONS")},
                           {"+", tr("DOWNLOAD")},
                           {settings.wiiGuitar ? fretGlyph(3) : "X", tr("DELETE")},
                           {settings.wiiGuitar ? fretGlyph(4) : "ZR", tr("SORT")}});
            } else if (screen == Screen::Settings) {
                wall(ui, ink::crt);
                text(58, 24, tr("OPTIONS"), stencil(78, ink::chrome, {116, 122, 138, 255}));
                text(72, 118, tr(optionsPage < 0 ? "tune your rig" : optionPages[size_t(optionsPage)].first),
                     marker(26, {198, 200, 212, 255}, -3));
                plate(60, 166, 1160, 462);
                // A plate row: LED, name on the left, value on the right.
                // `edge` is where the row ends: narrower beside the Customize preview.
                float rowBand = 50; // the highlight's height, trimmed when rows sit closer
                auto optionRow = [&](float y, bool on, const std::string &label, const std::string &value,
                                     const std::string &note, bool arrows, const std::string &glyph = "",
                                     float edge = 1200) {
                    if (on) {
                        rect(80, y + 15 - rowBand / 2, edge - 80, rowBand, {0, 0, 0, 120});
                        glow(98, y + 14, 34, 34, alpha(ink::acid, .8f));
                    }
                    look::disc(98, y + 14, 6, 6, on ? ink::acid : SDL_Color{44, 46, 54, 255},
                               on ? mix(ink::acid, SDL_Color{0, 0, 0, 255}, .45f) : SDL_Color{26, 26, 32, 255});
                    text(126, y, label, body(26, on ? ink::white : SDL_Color{182, 186, 198, 255}));
                    if (!note.empty())
                        text(126 + measure(label, Face::Body, 26) + 24, y + 7, note, body(17, ink::faint));
                    auto v = marker(28, on ? ink::acid : SDL_Color{214, 216, 226, 255}, -1);
                    v.align = Align::Right;
                    // Arrows mark the values that left/right changes.
                    const float right = edge - (arrows ? 54 : 20);
                    text(right, y - 5, value, v);
                    if (!glyph.empty())
                        hintButton(right - measure(value, Face::Marker, 28) - 40, y - 1, glyph, "");
                    if (arrows) {
                        auto arrow = body(22, on ? ink::acid : ink::faint);
                        arrow.align = Align::Center;
                        text(right - measure(value, Face::Marker, 28) - 24, y, "<", arrow);
                        text(edge - 30, y, ">", arrow);
                    }
                };
                std::string help;
                // Rows end above the help line; a longer list scrolls.
                constexpr float listTop = 170, listBottom = 562;
                if (optionsPage < 0) {
                    const int count = int(optionPages.size()) + 1; // the pages, then Back
                    optionsScroll.follow(optionsTop, count, ScrollList::fit(196, 54, 40, listBottom));
                    for (int i = optionsScroll.first; i < optionsScroll.last; ++i) {
                        const bool back = i == count - 1;
                        optionRow(196 + float(i - optionsScroll.first) * 54, i == optionsTop,
                                  tr(back ? "BACK" : optionPages[size_t(i)].first), "",
                                  back ? "" : tr(optionPages[size_t(i)].second), false);
                    }
                    scrollMarks(optionsScroll, 80, 1120, listTop, listBottom, ui);
                    help = tr(optionsTop < int(optionPages.size()) ? "Options save when you leave this screen."
                                                                   : "Save and go back.");
                } else {
                    const auto rows = optionRows(optionsPage, settings, confirmReset);
                    // Eight or nine rows (Controls has nine) close up to stay above the
                    // help line; more than that scroll.
                    const float spacing = rows.size() > 7 ? 41 : rows.size() > 6 ? 50 : rows.size() > 5 ? 56 : 70;
                    rowBand = std::min(50.0f, spacing);
                    const bool customizing = optionsPage == CustomizePage;
                    const float edge = customizing ? 700 : 1200;
                    pageScroll.follow(settingRow, int(rows.size()),
                                      ScrollList::fit(192, spacing, 15 + rowBand / 2, listBottom));
                    for (int i = pageScroll.first; i < pageScroll.last; ++i) {
                        const auto &r = rows[size_t(i)];
                        const bool on = i == settingRow;
                        const bool waiting = r.id == Opt::Fret && remapping == r.fret;
                        optionRow(192 + float(i - pageScroll.first) * spacing, on, r.label,
                                  waiting ? tr("PRESS A BUTTON...") : r.value, r.note, r.adjust, waiting ? "" : r.glyph,
                                  edge);
                    }
                    scrollMarks(pageScroll, 80, edge - 80, listTop, listBottom, ui);
                    if (customizing && !diagnostics) {
                        // Autoplay: frets go down as notes reach the line and stay
                        // down through sustains; the chart restarts every loop.
                        const double loop = 5.6, t = std::fmod(ui, loop) - 1.6;
                        if (!previewSession || t < previewClock)
                            previewSession = std::make_unique<Session>(previewSong, previewTrack);
                        previewClock = t;
                        uint8_t held = 0;
                        bool open = false;
                        for (const auto &n : previewTrack.notes) {
                            if (std::abs(n.time - t) < .03) {
                                open = open || n.mask == 32;
                                held |= n.mask & 31;
                            }
                            for (int l = 0; l < 5; ++l)
                                if ((n.mask & (1 << l)) && n.time <= t && t < n.end[size_t(l)])
                                    held |= uint8_t(1 << l);
                        }
                        previewSession->update(t, held, false, open);
                        if (!previewTarget)
                            previewTarget = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888,
                                                              SDL_TEXTUREACCESS_TARGET, W, H);
                        look::flush();
                        if (previewTarget && SDL_SetRenderTarget(renderer, previewTarget) == 0) {
                            SDL_SetRenderDrawColor(renderer, 10, 10, 14, 255);
                            SDL_RenderClear(renderer);
                            // Sustains are drawn while their head is within this of the line.
                            const double keep = longestSustain;
                            longestSustain = std::max(keep, 1.0);
                            highway(previewSong, *previewSession, settings, t, held, ui);
                            longestSustain = keep;
                            look::flush();
                            SDL_SetRenderTarget(renderer, nullptr);
                            // The board and fret buttons, cropped from the full frame.
                            const SDL_Rect crop{300, 96, 680, 604};
                            const float h = 370, w = h * crop.w / crop.h;
                            const SDL_FRect dest{960 - w / 2, 184, w, h};
                            rect(dest.x - 4, dest.y - 4, dest.w + 8, dest.h + 8, {0, 0, 0, 170});
                            look::flush();
                            SDL_RenderCopyF(renderer, previewTarget, &crop, &dest);
                        }
                    }
                    help = rows[size_t(std::clamp(settingRow, 0, int(rows.size()) - 1))].help;
                }
                if (remapping == Controls::Star)
                    help = tr("Press the button for star power. Plus cancels.");
                else if (remapping >= 0)
                    help = tr("Press the button or trigger for this fret. Minus cancels.");
                // Help for the selected row, engraved along the bottom of the plate.
                rect(84, 566, 1112, 1, {0, 0, 0, 150});
                rect(84, 567, 1112, 1, {176, 180, 192, 42});
                if (!message.empty())
                    text(98, 578, message, marker(24, messageInk(), -1));
                else {
                    auto h = body(20, {206, 208, 218, 255});
                    h.maxWidth = 1090;
                    text(98, 582, help, h);
                }
                if (diagnostics) {
                    // Live input, so a silent guitar can be told apart from a
                    // wrong mapping without guessing.
                    rect(0, 0, W, H, {5, 5, 8, 226});
                    plate(150, 120, 980, 470);
                    auto head = stencil(44);
                    head.align = Align::Center;
                    text(640, 140, tr("CONTROLLER TEST"), head);
                    const auto probe = controller.probe();
                    const uint64_t normalized = buttons;
                    auto lines = std::vector<std::pair<std::string, std::string>>{
                        {tr("normal controller"), tr(probe.standard ? "connected" : "not connected")},
                        {tr("player one (guitar)"), tr(probe.guitar ? "connected" : "not connected")},
                        {tr("guitar mode"), tr(settings.wiiGuitar ? "on" : "off")},
                    };
#ifdef __SWITCH__
                    char styles[64];
                    std::snprintf(styles, sizeof(styles), "0x%08x / 0x%08x", probe.standardStyle, probe.guitarStyle);
                    lines.push_back({tr("styles (normal/player one)"), styles});
                    char raw[64];
                    std::snprintf(raw, sizeof(raw), "0x%08llx / 0x%08llx", (unsigned long long)probe.standardRaw,
                                  (unsigned long long)probe.guitarRaw);
                    lines.push_back({tr("raw buttons"), raw});
#else
                    lines.push_back({tr("controller"), probe.name});
#endif
                    std::string pressed;
                    for (int b = 0; b <= 33; ++b)
                        if (normalized & bit(b))
                            pressed += (pressed.empty() ? "" : " ") + bindingName(b);
                    lines.push_back({tr("buttons seen by the game"), pressed.empty() ? tr("none") : pressed});
                    const uint8_t testFrets = frets;
                    std::string fretText;
                    const char *fretNames[] = {"green", "red", "yellow", "blue", "orange"};
                    for (int i = 0; i < 5; ++i)
                        if (testFrets & (1 << i))
                            fretText += (fretText.empty() ? "" : " ") + std::string(tr(fretNames[i]));
                    lines.push_back({tr("frets"), fretText.empty() ? tr("none") : fretText});
                    lines.push_back({tr("strum"), tr((normalized & (bit(11) | bit(12))) ? "yes" : "no")});
                    for (size_t i = 0; i < lines.size(); ++i) {
                        const float y = 210 + i * 46;
                        text(200, y, lines[i].first, body(22, ink::dim));
                        auto value = marker(26, ink::acid, -1);
                        value.align = Align::Right;
                        text(1080, y - 4, lines[i].second, value);
                    }
                    auto hint = body(18, ink::faint);
                    hint.align = Align::Center;
                    text(640, 556, tr("Press the guitar's frets and strum. Nothing here means the guitar is not "
                                      "reaching the game."), hint);
                    // B is one of the buttons being tested, so Minus closes the panel.
                    hintButton(556, 620, settings.wiiGuitar ? glyphBack : "-", tr("CLOSE"));
                } else if (optionsPage < 0)
                    hints({{glyphAccept, tr("OPEN")}, {glyphBack, tr("SAVE & BACK")}});
                else
                    hints({{glyphAccept, tr("SELECT")}, {"<>", tr("CHANGE")}, {glyphBack, tr("BACK")}});
            } else if (screen == Screen::Download && ftpRunning()) {
                wall(ui, ink::crt);
                text(58, 24, tr("FTP MODE"), stencil(78, ink::chrome, {116, 122, 138, 255}));
                text(72, 118, tr("copy songs from a computer"), marker(26, {198, 200, 212, 255}, -3));
                plate(60, 170, 1160, 440);
                const auto &st = ftpStatus;
                if (st.address.empty()) {
                    auto warn = marker(34, ink::blood, -2);
                    warn.maxWidth = 1080;
                    text(100, 210, tr("No network: connect the console to the internet first."), warn);
                } else {
                    text(100, 204, tr("Connect an FTP client to:"), body(24, ink::dim));
                    auto big = stencil(64, ink::acid, {96, 190, 40, 255});
                    big.maxWidth = 1080;
                    text(100, 244, "ftp://" + st.address + ":" + std::to_string(st.port), big);
                }
                auto info = body(24, ink::white);
                info.maxWidth = 1080;
                text(100, 344, tr("Log in as anonymous, with any password."), info);
                text(100, 384, tr("Only the songs folder is shared. Put each song in its own folder."), info);
                char mb[32];
                std::snprintf(mb, sizeof mb, "%.1f", double(st.received) / (1024.0 * 1024.0));
                auto counts = marker(28, ink::white, -1);
                text(100, 450, tr(st.clients == 1 ? "{} client connected" : "{} clients connected", st.clients), counts);
                text(520, 450, tr("{} MB received", mb), counts);
                if (!st.last.empty()) {
                    auto last = body(20, ink::dim);
                    last.maxWidth = 1080;
                    text(100, 510, tr("last: {}", st.last), last);
                }
                text(100, 556, tr("New songs join the list when you stop FTP mode."), body(20, ink::faint));
                hints({{"+", tr("STOP FTP")}});
            } else if (screen == Screen::Download) {
                wall(ui, ink::crt);
                text(58, 24, tr("DOWNLOAD"), stencil(78, ink::chrome, {116, 122, 138, 255}));
                text(72, 118, tr("charts from chorus encore"), marker(26, {198, 200, 212, 255}, -3));
                // Search field.
                rect(60, 160, 1160, 52, {0, 0, 0, 150});
                rect(60, 211, 1160, 1, {176, 180, 192, 42});
                {
                    const bool empty = query.empty();
                    std::string shown = empty && !typing ? tr("newest charts - press Y to search") : query;
                    if (typing && std::fmod(ui, 1.0) < .55)
                        shown += "_";
                    auto field = body(24, empty && !typing ? ink::faint : ink::white);
                    field.maxWidth = 1100;
                    text(84, 172, shown, field);
                }
                // The results on the left; everything known about the highlighted
                // chart on the right, so it can be judged before it is fetched.
                plate(60, 226, 644, 380);
                const auto &results = downloads.results;
                const int rows = 6;
                const int first =
                    std::clamp(int(downloadRow) - rows / 2, 0, std::max(0, int(results.size()) - rows));
                // Intensity: six pips, as Clone Hero rates a part. -1 is unrated.
                auto pips = [](float x, float y, int intensity, float r, float step) {
                    for (int p = 0; p < 6; ++p) {
                        const bool lit = p < intensity;
                        disc(x + p * step, y, r, r, lit ? SDL_Color{255, 198, 44, 255} : SDL_Color{70, 72, 84, 255},
                             lit ? SDL_Color{150, 90, 10, 255} : SDL_Color{38, 40, 48, 255}, 12);
                    }
                    if (intensity < 0)
                        text(x + 6 * step - 2, y - 11, "?", body(16, ink::faint));
                };
                for (int i = 0; i < rows && first + i < int(results.size()); ++i) {
                    const auto &c = results[size_t(first + i)];
                    const bool on = size_t(first + i) == downloadRow;
                    const bool have = size_t(first + i) < owned.size() && owned[size_t(first + i)];
                    const float y = 246 + i * 58;
                    if (on) {
                        rect(80, y - 6, 604, 54, {0, 0, 0, 120});
                        glow(98, y + 20, 34, 34, alpha(ink::acid, .8f));
                    }
                    disc(98, y + 20, 6, 6, on ? ink::acid : SDL_Color{44, 46, 54, 255},
                         on ? mix(ink::acid, SDL_Color{0, 0, 0, 255}, .45f) : SDL_Color{26, 26, 32, 255});
                    auto name = body(22, have ? ink::dim : on ? ink::white : SDL_Color{200, 204, 214, 255});
                    name.maxWidth = 420;
                    text(122, y, c.name, name);
                    auto by = body(15, ink::dim);
                    by.maxWidth = 420;
                    text(122, y + 26, c.artist, by);
                    pips(566, y + 14, c.guitarDifficulty, 4.5f, 13);
                    // Where the chart stands: in the library, downloading, or waiting its turn.
                    const auto queuedAt = std::find(downloads.queued.begin(), downloads.queued.end(), c.md5);
                    std::string tagText;
                    SDL_Color tagInk = ink::acid;
                    if (have)
                        tagText = tr("in library");
                    else if (c.md5 == downloads.current)
                        tagText = tr("downloading {}%", int(downloads.progress * 100)), tagInk = {255, 196, 40, 255};
                    else if (queuedAt != downloads.queued.end())
                        tagText = tr("queued #{}", queuedAt - downloads.queued.begin() + 1), tagInk = {120, 200, 255, 255};
                    if (!tagText.empty()) {
                        auto tag = marker(18, tagInk, -2);
                        tag.align = Align::Right;
                        text(684, y + 22, tagText, tag);
                    }
                }
                plate(720, 226, 500, 380);
                if (downloadRow < results.size()) {
                    const auto &c = results[downloadRow];
                    // Cover, or a blank disc while it loads or when there is none.
                    if (downloadArt)
                        photo(downloadArt, 800, 312, 118, -4);
                    else
                        burnedCd(800, 312, 60, ui);
                    const float tx = 878, tw = 322;
                    auto title = marker(26, {232, 234, 240, 255}, -1.5f);
                    title.maxWidth = tw;
                    text(tx, 244, c.name, title);
                    auto artist = body(18, ink::white);
                    artist.maxWidth = tw;
                    text(tx, 284, c.artist, artist);
                    auto small = body(15, ink::dim);
                    small.maxWidth = tw;
                    std::string album = c.album;
                    if (!c.year.empty())
                        album += album.empty() ? c.year : " (" + c.year + ")";
                    text(tx, 310, album, small);
                    std::string about = c.genre;
                    if (c.seconds > 0)
                        about += (about.empty() ? "" : "  /  ") + timeText(c.seconds);
                    text(tx, 330, about, small);
                    if (!c.charter.empty())
                        text(tx, 350, tr("charted by {}", c.charter), small);

                    // Parts: name, intensity, then notes per difficulty (a dash
                    // where the part has no chart for it).
                    const float colX[4] = {1026, 1074, 1122, 1170};
                    const char *const *letters = difficultyLetters();
                    rect(740, 382, 460, 1, {0, 0, 0, 150});
                    rect(740, 383, 460, 1, {176, 180, 192, 42});
                    text(744, 392, tr("part"), body(13, ink::faint));
                    text(896, 392, tr("intensity"), body(13, ink::faint));
                    for (int d = 0; d < 4; ++d) {
                        disc(colX[d], 400, 10, 10, {255, 196, 40, 255}, {160, 96, 10, 255}, 16);
                        auto l = body(12, ink::marker);
                        l.align = Align::Center;
                        text(colX[d], 393, letters[d], l);
                    }
                    const float rowH = c.parts.size() > 4 ? 28 : 32;
                    float py = 420;
                    for (const auto &part : c.parts) {
                        auto label = stencil(19);
                        label.maxWidth = 146;
                        text(744, py, tr(part.instrument), label);
                        pips(902, py + 11, part.intensity, 5, 13);
                        for (int d = 0; d < 4; ++d) {
                            auto n = body(14, part.charted(d) ? ink::white : ink::faint);
                            n.align = Align::Center;
                            text(colX[d], py + 3, part.charted(d) ? std::to_string(part.notes[size_t(d)]) : "-", n);
                        }
                        py += rowH;
                    }
                    if (c.parts.empty())
                        text(744, py, tr("no part details"), body(15, ink::faint));

                    // What the chart asks of the player, and what else it carries.
                    std::vector<std::string> features;
                    for (const auto &part : c.parts)
                        if (part.instrument == "Guitar" && part.peakNps[3] > 0)
                            features.push_back(tr("peak {} notes/s", int(std::lround(part.peakNps[3]))));
                    if (c.solos)
                        features.push_back(tr("solos"));
                    if (c.openNotes)
                        features.push_back(tr("open notes"));
                    if (c.tapNotes)
                        features.push_back(tr("tap notes"));
                    if (c.vocals)
                        features.push_back(tr("vocals"));
                    std::string featureLine;
                    for (const auto &f : features)
                        featureLine += (featureLine.empty() ? "" : "   ") + f;
                    auto featureStyle = body(15, ink::acid);
                    featureStyle.maxWidth = 460;
                    text(744, 546, featureLine, featureStyle);
                    if (!c.otherParts.empty()) {
                        std::string others;
                        for (const auto &o : c.otherParts)
                            others += (others.empty() ? "" : ", ") + tr(o);
                        auto otherStyle = body(14, ink::faint);
                        otherStyle.maxWidth = 460;
                        text(744, 568, tr("also has {} (not playable)", others), otherStyle);
                    }
                    // Listening before downloading.
                    std::string heard;
                    SDL_Color heardInk = ink::dim;
                    if (!listenError.empty() && listenMd5.empty())
                        heard = tr("cannot preview: {}", listenError), heardInk = ink::blood;
                    else if (listenMd5 == c.md5 && previewActive)
                        heard = tr("previewing"), heardInk = ink::acid;
                    else if (listenMd5 == c.md5 && downloads.previewMd5 == c.md5) {
                        if (downloads.preview == Downloader::View::Preview::Failed)
                            heard = tr("cannot preview: {}", tr(downloads.previewError)), heardInk = ink::blood;
                        else
                            heard = tr("fetching preview {}%", int(downloads.previewProgress * 100));
                    }
                    if (!heard.empty()) {
                        auto hs = body(15, heardInk);
                        hs.maxWidth = 460;
                        text(744, 586, heard, hs);
                    }
                }
                if (results.empty() && downloads.state == Downloader::State::Idle && downloads.error.empty()) {
                    auto none = body(22, ink::dim);
                    none.align = Align::Center;
                    text(382, 390, downloads.page ? tr("No guitar charts matched.") : "", none);
                }
                // Status line: progress, errors, or what the list holds.
                if (downloads.state == Downloader::State::Downloading) {
                    ledMeter(66, 628, 420, 14, 28, downloads.progress, true, ui);
                    char mb[32];
                    std::snprintf(mb, sizeof mb, "%.1f MB", downloads.megabytes);
                    std::string line = tr(downloads.status) + "   " + mb;
                    if (!downloads.queued.empty())
                        line += "   " + tr("{} more queued", downloads.queued.size());
                    auto status = body(18, ink::dim);
                    status.maxWidth = 690;
                    text(510, 622, line, status);
                } else if (!downloads.error.empty())
                    text(62, 620, tr(downloads.error), marker(22, ink::blood, -1));
                else if (downloads.state == Downloader::State::Searching)
                    text(62, 622, tr("searching..."), body(18, ink::dim));
                else if (downloads.downloads != downloadsSeen && !downloads.lastFolder.empty())
                    text(62, 620, tr("added {}", downloads.lastFolder), marker(22, ink::acid, -1));
                else if (downloads.page)
                    text(62, 622, tr(downloads.found == 1 ? "{} guitar chart" : "{} guitar charts", downloads.found),
                         body(18, ink::faint));
                if (typing) {
                    hints({{"ENT", tr("SEARCH")}, {"ESC", tr("CANCEL")}}); // desktop typing only
                } else {
                    std::vector<std::pair<std::string, std::string>> items = {
                        {glyphAccept, tr(downloads.current.empty() && downloads.queued.empty() ? "DOWNLOAD" : "QUEUE")},
                        {glyphAlt, tr("SEARCH")},
                        {settings.wiiGuitar ? fretGlyph(4) : std::string("ZR"),
                         tr(listenMd5.empty() ? "PREVIEW" : "STOP")},
                        {"+", tr("FTP")},
                        {glyphBack, tr("BACK")}};
                    if (!downloads.current.empty() || !downloads.queued.empty())
                        items.push_back({settings.wiiGuitar ? fretGlyph(3) : "X", tr("CANCEL ALL")});
                    hints(items);
                }
            } else if (screen == Screen::MicCheck) {
                wall(ui, ink::crt);
                text(58, 24, tr("MIC CHECK"), stencil(60, ink::chrome, {116, 122, 138, 255}));
                text(72, 104, mic.active() && mic.error().empty() ? tr("listening to: {}", tr(mic.name())) : micProblem(),
                     marker(26, {198, 200, 212, 255}, -2));
                plate(60, 150, 1160, 470);
                if (!mic.warning().empty()) {
                    auto w = body(16, ink::blood);
                    w.maxWidth = 760;
                    text(110, 164, tr(mic.warning()), w);
                }
                // Level: loudness on a -90 to 0 dBFS scale (boost included), with
                // the voice gate marked, so a quiet mic or a noisy room is plain to see.
                const float bx = 110, bw = 1060, by = 196, floorDb = -90;
                auto dbX = [&](float db) { return bx + bw * std::clamp((db - floorDb) / -floorDb, 0.0f, 1.0f); };
                const bool loudEnough = micLevel >= settings.micGate();
                rect(bx, by, bw, 26, {24, 24, 30, 255});
                rect(bx, by, dbX(micLevel) - bx, 26, loudEnough ? ink::acid : SDL_Color{120, 126, 142, 255});
                rect(dbX(micPeak) - 2, by - 4, 4, 34, ink::white);
                micPeak = std::max(micLevel, micPeak - .3f); // the peak marker sinks slowly
                rect(dbX(settings.micGate()) - 1.5f, by - 10, 3, 46, ink::blood);
                text(dbX(settings.micGate()) + 8, by + 32, tr("voice gate"), body(15, ink::blood));
                text(bx, by + 32, "-90 dB", body(15, ink::faint));
                {
                    auto r = body(15, ink::faint);
                    r.align = Align::Right;
                    text(bx + bw, by + 32, "0 dB", r);
                    char level[32];
                    std::snprintf(level, sizeof level, "%.0f dB", double(micLevel));
                    r = body(18, ink::dim);
                    r.align = Align::Right;
                    text(bx + bw, by - 30, level, r);
                }
                // The note heard, big, and the last few seconds of pitch on a
                // little staff of Cs.
                const bool heard = now() - micHeardAt < .3;
                const int boost = settings.micBoost[size_t(mic.kind())];
                if (levelStep > 0) {
                    // Auto-level, step by step, where the note would show.
                    rect(100, 262, 380, 284, {6, 6, 10, 225});
                    text(122, 276, tr("AUTO-LEVEL"), stencil(26, ink::chrome, ink::steel));
                    const float stepped = float(std::clamp((now() - levelStepAt) / 3.5, 0.0, 1.0));
                    static const char *const steps[2] = {"Stay quiet", "Sing a long note"};
                    for (int k = 0; k < 2; ++k) {
                        const float y = 330 + float(k) * 62;
                        const bool on = levelStep == k + 1, done = levelStep > k + 1;
                        const SDL_Color c = on ? ink::acid : done ? ink::white : ink::faint;
                        text(122, y, std::to_string(k + 1), stencil(26, c, mix(c, {0, 0, 0, 255}, .3f)));
                        text(156, y + 2, tr(steps[k]), body(22, c));
                        rect(156, y + 34, 300, 6, {40, 40, 48, 255});
                        rect(156, y + 34, 300 * (done ? 1 : on ? stepped : 0), 6, c);
                    }
                    if (levelStep == 3) {
                        static const char *const verdicts[] = {"LEVEL SET", "NOISY ROOM", "STILL QUIET", "NO VOICE HEARD"};
                        const bool good = levelResult.verdict == AutoLevel::Good;
                        text(122, 462, tr(verdicts[levelResult.verdict]), stencil(24, good ? ink::acid : ink::blood,
                                                                                  good ? SDL_Color{80, 150, 30, 255} : ink::blood));
                        text(122, 496, tr("Boost: {}", "+" + std::to_string(levelResult.boost) + " dB"), body(22, ink::white));
                    }
                } else {
                    int octave = 0;
                    const char *name = heard ? noteName(micPitch, octave) : nullptr;
                    if (heard) {
                        auto big = stencil(110, ink::acid, {80, 150, 30, 255});
                        big.align = Align::Center;
                        text(280, 290, std::string(name) + std::to_string(octave), big);
                    }
                    auto hz = body(20, ink::dim);
                    hz.align = Align::Center;
                    char line[48];
                    std::snprintf(line, sizeof line, "%.0f Hz", heard ? hzFromMidi(micPitch) : 0.0);
                    text(280, 420, heard ? std::string(line) : std::string(tr("sing a note")), hz);
                    if (now() - micOnsetAt < .4) {
                        auto clap = stencil(40, ink::white, ink::power);
                        clap.align = Align::Center, clap.glow = alpha(ink::power, .7f);
                        text(280, 470, tr("CLAP!"), clap);
                    }
                }
                const float gx = 500, gw = 680, gy = 286, gh = 250;
                rect(gx, gy, gw, gh, {6, 6, 10, 220});
                const float lowP = 36, highP = 84; // C2 to C6
                auto gY = [&](float p) { return gy + gh - (std::clamp(p, lowP, highP) - lowP) / (highP - lowP) * gh; };
                for (int c = 36; c <= 84; c += 12) {
                    rect(gx, gY(float(c)), gw, 1, {150, 160, 190, 40});
                    text(gx + 6, gY(float(c)) + (c == 84 ? 4 : -18), "C" + std::to_string(c / 12 - 1), body(13, ink::faint));
                }
                {
                    const double span = 4, t1 = now();
                    float px = -1, py = 0;
                    double pt = 0;
                    for (size_t k = 0; k < micTrail.count; ++k) {
                        const auto &[t, p] = micTrail.points[(micTrail.next + PitchTrail::capacity - micTrail.count + k) %
                                                             PitchTrail::capacity];
                        if (t < t1 - span || p < 0) {
                            px = -1;
                            continue;
                        }
                        const float x = gx + gw - float((t1 - t) / span) * gw, y = gY(p);
                        if (px >= 0 && t - pt < .05)
                            thickLine(px, py, x, y, 3, ink::acid);
                        px = x, py = y, pt = t;
                    }
                }
                {
                    static const char *const sensitivity[] = {"LOW", "NORMAL", "HIGH"};
                    auto info = body(18, ink::dim);
                    text(110, 556, tr("Boost: {}", "+" + std::to_string(boost) + " dB") + "     " +
                                       tr("Sensitivity: {}", tr(sensitivity[settings.micSensitivity])) + "     " +
                                       tr("Mic delay: {} ms", int(settings.micMs)),
                         info);
                    // What to do now: the steps of auto-level, what it found, or how to read the screen.
                    static const char *const verdictHelp[] = {
                        "Your singing now sits well above the voice gate, and the quiet room below it.",
                        "The room is almost as loud as your singing: sing closer to the mic, or somewhere quieter.",
                        "Still quiet at the most boost the room allows: sing closer, or turn the mic up if it can.",
                        "No singing was heard, so the boost is unchanged. Press Y and sing when it asks."};
                    const char *line = levelStep == 1   ? "Stay quiet for three seconds: auto-level is listening to the room."
                                       : levelStep == 2 ? "Now sing a long note, as loud as you would in a song."
                                       : levelStep == 3 ? verdictHelp[levelResult.verdict]
                                                        : "Sing or talk: the bar should pass the gate and the note follow "
                                                          "your voice. Y sets the boost for you.";
                    auto help = body(17, levelStep == 3 && levelResult.verdict != AutoLevel::Good ? ink::blood : ink::faint);
                    help.maxWidth = 1060;
                    text(110, 586, tr(line), help);
                }
                if (levelStep == 1 || levelStep == 2)
                    hints({{glyphBack, tr("STOP")}});
                else
                    hints({{"<>", tr("BOOST")}, {"^v", tr("SENSITIVITY")}, {glyphAlt, tr("AUTO-LEVEL")}, {glyphBack, tr("BACK")}});
            } else if (screen == Screen::Calibrate) {
                const double time = calibrationTime();
                const bool done = calibration.done();
                wall(ui, ink::crt);
                if (calibratingVideo && !done)
                    highway(calibrationSong, *calibrationSession, settings, time - settings.videoMs / 1000, frets, ui);
                text(46, 24, tr("CALIBRATE"), stencil(56, ink::chrome, {116, 122, 138, 255}));
                text(52, 92, tr(calibratingVideo ? "visual offset" : calibratingMic ? "mic delay" : "audio offset"),
                     marker(24, {198, 200, 212, 255}, -3));
                // Taps panel, where the score plate sits in a song.
                plate(38, 158, 252, 330);
                text(64, 184, tr("TAPS"), stencil(22, ink::steel, {80, 84, 96, 255}));
                text(64, 212,
                     std::to_string(calibration.errors.size()) + " / " + std::to_string(calibration.needed),
                     stencil(52));
                // Each tap's error on a +-150 ms rule, so a drifting or uneven
                // hand is visible, not just a number.
                const float ruleX = 64, ruleW = 200, ruleY = 330, rangeMs = 150;
                rect(ruleX, ruleY, ruleW, 2, {70, 72, 84, 255});
                rect(ruleX + ruleW / 2 - 1, ruleY - 14, 2, 30, {110, 114, 128, 255});
                text(ruleX, ruleY + 22, tr("early"), body(14, ink::faint));
                auto lateLabel = body(14, ink::faint);
                lateLabel.align = Align::Right;
                text(ruleX + ruleW, ruleY + 22, tr("late"), lateLabel);
                for (size_t i = 0; i < calibration.errors.size(); ++i) {
                    const float ms = float(std::clamp(calibration.errors[i] * 1000, -double(rangeMs), double(rangeMs)));
                    const float x = ruleX + ruleW / 2 + ms / rangeMs * ruleW / 2;
                    const bool latest = i + 1 == calibration.errors.size();
                    if (latest)
                        glow(x, ruleY + 1, 30, 30, alpha(ink::acid, .7f));
                    rect(x - 1.5f, ruleY - 10, 3, 22, latest ? ink::acid : alpha(ink::acid, .45f));
                }
                if (!calibration.errors.empty()) {
                    char median[16];
                    std::snprintf(median, sizeof median, "%+d", int(std::round(calibration.median() * 1000)));
                    text(64, 400, tr("median {} ms", median), body(20, ink::dim));
                }
                if (!done) {
                    if (calibratingMic) {
                        auto big = stencil(64);
                        big.align = Align::Center;
                        text(700, 280, tr(time < calibration.warmup ? "LISTEN" : "CLAP"), big);
                        auto hint = body(22, ink::dim);
                        hint.align = Align::Center;
                        text(700, 370, tr("Clap or tap the mic on every click."), hint);
                        text(700, 402, mic.active() ? tr("listening to: {}", tr(mic.name())) : micProblem(), hint);
                    } else if (!calibratingVideo) {
                        // Nothing on screen moves with the beat: the ears alone set the taps.
                        auto big = stencil(64);
                        big.align = Align::Center;
                        text(700, 280, tr(time < calibration.warmup ? "LISTEN" : "TAP"), big);
                        auto hint = body(22, ink::dim);
                        hint.align = Align::Center;
                        text(700, 370, tr("Tap any fret or strum on every click."), hint);
                        text(700, 402, tr("Close your eyes if it helps."), hint);
                    } else {
                        auto hint = body(20, ink::dim);
                        hint.align = Align::Center;
                        text(1100, 250, tr("Clicks are muted."), hint);
                        text(1100, 280, tr("Tap as each note"), hint);
                        text(1100, 306, tr("crosses the line."), hint);
                    }
                    if (calibratingMic)
                        hintButton(58, 676, glyphBack, tr("CANCEL"));
                    else
                        button(58, 676, "-", tr("CANCEL"));
                } else {
                    rect(0, 0, W, H, {5, 5, 8, 150});
                    plate(390, 190, 620, 330);
                    auto head = stencil(40);
                    head.align = Align::Center;
                    text(700, 214, tr(calibratingVideo ? "VISUAL OFFSET" : calibratingMic ? "MIC DELAY" : "AUDIO / INPUT OFFSET"),
                         head);
                    const double was = calibratingVideo ? settings.videoMs : calibratingMic ? settings.micMs : settings.audioMs;
                    auto value = stencil(72, ink::acid, mix(ink::acid, SDL_Color{20, 40, 10, 255}, .5f));
                    value.align = Align::Center;
                    text(700, 280, std::to_string(int(calibrationResult())) + " ms", value);
                    auto sub = body(20, ink::dim);
                    sub.align = Align::Center;
                    text(700, 380, tr("was {} ms", int(was)), sub);
                    // A wide spread means the median is a guess; say so rather than
                    // quietly saving it.
                    if (calibration.spread() > .025) {
                        auto warn = marker(22, ink::blood, -1);
                        warn.align = Align::Center;
                        text(700, 420, tr("taps were uneven - retry for a steadier read"), warn);
                    }
                    hints({{glyphAccept, tr("KEEP")}, {glyphAlt, tr("RETRY")}, {glyphBack, tr("CANCEL")}}, 430, 470);
                }
            } else if (screen == Screen::Lobby && song) {
                wall(ui, ink::crt);
                {
                    // What the band is about to play: a gig, a duel, a battle.
                    std::string mode = tr("MULTIPLAYER");
                    if (multiMode == MultiMode::Band && careerTier < career.tiers.size())
                        mode = tr(career::venues()[size_t(career.tiers[careerTier].venue)].name);
                    else if (multiMode == MultiMode::BandDuel && duelRival >= 0)
                        mode = std::string(tr("VS")) + " " + duel::rivals()[size_t(duelRival)].name;
                    else if (multiMode == MultiMode::Battle)
                        mode = tr("PLAYER VS PLAYER");
                    auto h = stencil(68, ink::chrome, {116, 122, 138, 255});
                    h.maxWidth = 1160;
                    text(58, 24, mode, h);
                    if (multiMode != MultiMode::Versus) {
                        auto r = body(17, ink::acid);
                        r.align = Align::Right;
                        text(1224, 40, tr(multiMode == MultiMode::Battle ? "star phrases arm attacks: throw them with star power"
                                          : multiMode == MultiMode::BandDuel ? "one band meter against the rival: everyone attacks"
                                                                             : "one band meter: the band earns everyone's average stars"),
                             r);
                    }
                }
                {
                    auto sub = marker(26, ink::marker, -2);
                    tape(300, 118, 520, 50, -1);
                    text(300, 100, plainTitle(song->name), [&] {
                        auto s = sub;
                        s.align = Align::Center;
                        return s;
                    }());
                }
                if (multiMode != MultiMode::Battle && (hasVocals(*song) || hasHarmonies(*song))) {
                    // The microphone seat: whoever sings needs no pad, so any
                    // player sets it up from theirs.
                    const bool on = micSeat >= 0;
                    rect(640, 94, 584, 58, {0, 0, 0, on ? Uint8(150) : Uint8(90)});
                    if (on)
                        glow(668, 123, 40, 40, alpha(ink::acid, .8f));
                    look::disc(668, 123, 7, 7, on ? ink::acid : SDL_Color{44, 46, 54, 255},
                               on ? mix(ink::acid, SDL_Color{0, 0, 0, 255}, .45f) : SDL_Color{26, 26, 32, 255});
                    text(690, 101, tr("MICROPHONE"), stencil(24, on ? ink::chrome : ink::dim, on ? ink::steel : ink::faint));
                    auto v = marker(24, on ? ink::acid : ink::dim, -1);
                    v.align = Align::Right;
                    text(1210, 97, on ? std::string(tr(vocalPartName(micSeat))) + "  " + tr(difficultyName(micSeatDiff))
                                      : std::string(tr("nobody sings")),
                         v);
                    auto how = body(15, ink::faint);
                    how.align = Align::Right;
                    text(1210, 128, tr(on ? "Y: what to sing   X: difficulty" : "Y: add a singer on the mic"), how);
                }
                for (size_t p = 0; p < seats.size(); ++p) {
                    // Tall enough that the fifth row (hand) clears the plate's bottom screws.
                    const float x = 64 + float(p % 2) * 600, y = 176 + float(p / 2) * 222;
                    plate(x, y, 560, 210);
                    const auto &seat = seats[p];
                    text(x + 24, y + 18, tr("PLAYER {}", p + 1), stencil(30, ink::chrome, ink::steel));
                    if (!controller.connected(p)) {
                        text(x + 24, y + 80, tr("no controller"), marker(26, ink::faint, -2));
                        continue;
                    }
                    if (!seat.joined) {
                        text(x + 24, y + 80, tr("press A to join"), marker(28, ink::dim, -3));
                        continue;
                    }
                    // Five rows, each changed with left/right once picked with up/down.
                    const std::string part =
                        lobbyParts.empty() ? std::string("Guitar") : lobbyParts[size_t(seat.partRow)];
                    const std::string values[seatFields] = {tr(part), tr(difficultyName(seat.diffRow)),
                                                            tr(highwayThemes[size_t(seat.highway)].name),
                                                            tr(look::palettes()[size_t(seat.palette)].name),
                                                            tr(seat.lefty > 0 ? "Lefty" : "Default")};
                    static const char *const labels[seatFields] = {"part", "difficulty", "highway", "notes",
                                                                   "hand"};
                    for (int f = 0; f < seatFields; ++f) {
                        const float ry = y + 56 + float(f) * 26;
                        const bool on = f == seat.field;
                        if (on)
                            rect(x + 14, ry - 3, 532, 26, {0, 0, 0, 110});
                        text(x + 30, ry, tr(labels[f]), body(17, on ? ink::white : ink::dim));
                        auto v = marker(22, on ? ink::acid : SDL_Color{214, 216, 226, 255}, -1);
                        v.align = Align::Right, v.maxWidth = 250;
                        text(x + 520, ry - 3, values[f], v);
                        if (on) {
                            auto arrow = body(18, ink::acid);
                            arrow.align = Align::Center;
                            text(x + 520 - std::min(250.0f, measure(values[f], Face::Marker, 22)) - 16, ry, "<", arrow);
                            text(x + 536, ry, ">", arrow);
                        }
                        if (f == 3) // a swatch of the palette's five fret colours
                            for (int l = 0; l < 5; ++l)
                                disc(x + 150 + float(l) * 18, ry + 10, 6, 6,
                                     look::palettes()[size_t(seat.palette)].lanes[size_t(l)],
                                     mix(look::palettes()[size_t(seat.palette)].lanes[size_t(l)], {0, 0, 0, 255}, .4f), 16);
                    }
                }
                {
                    size_t ready = micSeat >= 0 && multiMode != MultiMode::Battle ? 1 : 0;
                    for (auto &s : seats)
                        if (s.joined)
                            ++ready;
                    auto note = marker(26, ready >= 2 ? ink::acid : ink::dim, -2);
                    note.align = Align::Center;
                    text(640, 622, tr(ready >= 2 ? "press PLUS to start" : "at least two players needed"),
                         note);
                }
                if (!message.empty())
                    text(60, 690, message, marker(22, messageInk(), -1));
                hints({{glyphAccept, tr("JOIN")}, {"^v", tr("CHOOSE")}, {"<>", tr("CHANGE")}, {glyphBack, tr("LEAVE")}});
            } else if (multi && song) {
                // During the count-in the board is frozen where the song will
                // resume, so everyone can see what is about to arrive.
                const double time = screen == Screen::Playing ? songTime() : frozen;
                const size_t n = multi->size();
                // A singer's lane takes a band across the top of the screen,
                // and the boards move down under it.
                const bool sings = !multi->singers.empty();
                const float laneBand = sings ? 182 : 0;
                // The wall is the room everyone is in, so it is drawn once behind
                // every pane rather than once per pane, where the seams would show.
                // A band (or a battle) plays on a stage instead: the venue, the
                // band, and the rival when there is one. A song's own video,
                // when the player turned videos on, takes the stage's place.
                if (multiMode != MultiMode::Versus && settings.stage && !video.active()) {
                    stage::Cues cues;
                    cues.time = time;
                    cues.beat = song->tickAt(time) / song->resolution;
                    int best = 1;
                    for (size_t i = 0; i < n; ++i) {
                        const auto &p = (*multi)[i];
                        cues.hits += p.hits, cues.misses += p.misses, cues.power = cues.power || p.powerActive;
                        best = std::max(best, p.multiplier());
                    }
                    for (const auto &sg : multi->singers)
                        cues.power = cues.power || sg.powerActive, best = std::max(best, sg.multiplier());
                    cues.multiplier = best, cues.meter = multi->bandMeter(), cues.meterRed = Session::meterRed;
                    cues.failed = multi->bandFailed;
                    cues.venue = careerRun && careerTier < career.tiers.size() ? career.tiers[careerTier].venue
                               : duelRival >= 0 && multiMode == MultiMode::BandDuel ? career::hostVenue(duelRival)
                                                                                    : 6;
                    dress(cues, nullptr);
                    if (duelState) {
                        cues.rival = duelRival, cues.rivalColor = duel::rivals()[size_t(duelRival)].color;
                        cues.bandDuel = true;
                        double hurt = -1e9;
                        for (size_t i = 0; i < n; ++i)
                            hurt = std::max(hurt, seatThrownAt[i]);
                        cues.rivalHurtAt = hurt, cues.rivalStrikeAt = lastRivalStrike;
                        cues.outcome = duelOutcome;
                        if (duelOutcome && screen == Screen::Results)
                            cues.time = ui, cues.beat = ui * 2.2, cues.rivalHurtAt = cues.rivalStrikeAt = -1e9;
                    }
                    stage::draw(cues);
                } else {
                    // The video is the same: one picture behind every board.
                    wall(ui, ink::crt);
                    backdrop(time - settings.videoMs / 1000);
                }
                // Against a rival the boards step aside while the boss walks on
                // (the count-in) and when it is over, so the stage is the show.
                const bool stageOnly = duelState && settings.stage &&
                                       ((screen == Screen::Countdown && time < 1) || screen == Screen::Results);
                // Each board wears its own player's highway and note colours.
                Settings looks = settings;
                for (size_t i = 0; i < (stageOnly ? 0 : n); ++i) {
                    const auto &p = (*multi)[i];
                    const auto &seat = seats[i < lobbySeats.size() ? lobbySeats[i] : i];
                    look::setViewport(i, n, laneBand);
                    look::setPalette(size_t(seat.palette)); // prepared when the song started
                    looks.highway = seat.highway;
                    // An attack bends this player's board: mirrored, or the notes rushing in.
                    const auto &fx = seatFx[i];
                    const bool struck = fx.kind != duel::Attack::None && time < fx.until;
                    looks.lefty = (seat.lefty > 0) != (struck && fx.kind == duel::Attack::Lefty);
                    looks.travel = settings.travel * (struck && fx.kind == duel::Attack::Speed ? .55 : 1);
                    highway(*song, p, looks, time - settings.videoMs / 1000, seatFretsNow[i], ui, splitBoard);
                    if (struck && fx.kind == duel::Attack::Blackout) {
                        const Uint8 a = Uint8(250 - 20 * std::abs(std::sin(ui * 23 + double(i))));
                        quad({402, 100}, {878, 100}, {960, 380}, {320, 380}, {4, 4, 6, a}, {4, 4, 6, a}, {4, 4, 6, a},
                             {4, 4, 6, a});
                        quad({320, 380}, {960, 380}, {1000, 490}, {280, 490}, {4, 4, 6, a}, {4, 4, 6, a}, {4, 4, 6, 0},
                             {4, 4, 6, 0});
                    }
                    if (struck && fx.kind == duel::Attack::String) {
                        const int lane = looks.lefty ? 4 - fx.lane : fx.lane;
                        const float x = 640 + float(lane - 2) * 166;
                        thickLine(x - 44, 590, x + 44, 676, 12, ink::blood);
                        thickLine(x + 44, 590, x - 44, 676, 12, ink::blood);
                        auto c = stencil(40, {255, 255, 255, 255}, {255, 120, 120, 255});
                        c.align = Align::Center;
                        text(x, 528, tr("{}x", fx.presses), c);
                    }
                    if (attackMode()) {
                        // Who hit this board with what, and what this player holds.
                        if (struck) {
                            const SDL_Color rc = seatFrom[i] >= 0 || !duelState ? SDL_Color{255, 120, 60, 255}
                                                 : SDL_Color{Uint8(duel::rivals()[size_t(duelRival)].color >> 16),
                                                             Uint8(duel::rivals()[size_t(duelRival)].color >> 8),
                                                             Uint8(duel::rivals()[size_t(duelRival)].color), 255};
                            auto r = stencil(44, {255, 255, 255, 255}, rc);
                            r.align = Align::Center, r.glow = alpha(rc, .8f);
                            const std::string from = seatFrom[i] >= 0
                                ? tr("P{}", (size_t(seatFrom[i]) < lobbySeats.size() ? lobbySeats[size_t(seatFrom[i])] : size_t(seatFrom[i])) + 1)
                                : duelState ? std::string(duel::rivals()[size_t(duelRival)].name) : std::string();
                            text(640, 300, from + ": " + tr(duel::attackName(fx.kind)) + "!", r);
                        }
                        if (seatArmed[i] > 0) {
                            const float pulse = .6f + .4f * std::abs(std::sin(ui * 6));
                            auto a = stencil(34, {255, 255, 255, 255}, {120, 220, 255, 255});
                            a.glow = alpha(ink::power, .7f * pulse);
                            text(46, 352, tr("ATTACK READY x{}", seatArmed[i]), a);
                        }
                        if (time - seatThrownAt[i] < 2 && seatThrown[i] != duel::Attack::None) {
                            auto t = stencil(40, {200, 255, 120, 255}, {60, 160, 40, 255});
                            t.align = Align::Center, t.glow = alpha(ink::acid, .6f);
                            text(640, 240, tr("YOU THREW {}!", tr(duel::attackName(seatThrown[i]))), t);
                        }
                    }
                    if (multi->isOut(i)) {
                        // Out: the board goes dark until a bandmate's star power brings them back.
                        rect(0, 0, W, H, {0, 0, 0, 170});
                        auto o = stencil(110, {255, 90, 80, 255}, {120, 10, 10, 255});
                        o.align = Align::Center, o.glow = alpha(ink::blood, .8f);
                        text(640, 250, tr("OUT"), o);
                        auto w = marker(34, ink::white, -2);
                        w.align = Align::Center;
                        text(640, 400, tr(multiMode == MultiMode::Battle ? "knocked out of the battle"
                                          : multiMode == MultiMode::BandDuel ? "a bandmate's attack brings you back"
                                                                             : "a bandmate's star power brings you back"),
                             w);
                    }
                    // A compact HUD: at a quarter of the screen the full one does
                    // not fit, and what matters mid-song is score, streak and how
                    // close the meter is to the floor.
                    {
                        // The whole column sits below the shared song bar, which
                        // is drawn once at screen level further down: in
                        // quadrants a pane's first 90 units land under it.
                        auto tag = stencil(26, ink::chrome, ink::steel);
                        text(46, 190, "P" + std::to_string((i < lobbySeats.size() ? lobbySeats[i] : i) + 1), tag);
                        text(46, 224, std::to_string(int(p.score)), stencil(44));
                        text(46, 274, tr("{} streak", p.combo),
                             marker(24, p.combo ? ink::acid : ink::dim, -3));
                        const int judged = p.hits + p.misses;
                        text(46, 306, tr("{}% hit", judged ? p.hits * 100 / judged : 100),
                             body(20, ink::faint));
                        sticker(1150, 200, 44, 9, p.powerActive ? ink::power : ink::blood,
                                "x" + std::to_string(p.multiplier()));
                        ledMeter(980, 258, 200, 16, 12, float(p.power), p.powerActive, ui);
                        rockMeter(1218, 300, 26, 300, float(p.meter), ui, p.inRed());
                    }
                    // How the last note landed. Sized up from single player's
                    // because a pane is drawn at half scale or less.
                    if (settings.hitRatings && p.lastTierAt > -1e8) {
                        const float pop = decay(time - p.lastTierAt, .45);
                        if (pop > 0) {
                            static const char *const names[4] = {"", "GOOD", "GREAT", "PERFECT"};
                            const SDL_Color tint = p.lastTier == 3   ? SDL_Color{255, 214, 84, 255}
                                                   : p.lastTier == 2 ? ink::acid
                                                                     : SDL_Color{170, 176, 190, 255};
                            auto j = stencil(44 + 18 * pop, tint, mix(tint, SDL_Color{30, 30, 36, 255}, .5f));
                            j.align = Align::Center;
                            j.glow = alpha(tint, .55f * pop), j.glowSpread = 1.2f;
                            text(640, 428 - 26 * pop, names[p.lastTier], j);
                            // Which side of the beat it fell on, so a loose hit
                            // is correctable rather than mysterious.
                            if (p.lastTier < 3) {
                                const float span = 190;
                                const float off = std::clamp(float(p.lastError / p.window), -1.0f, 1.0f);
                                rect(640 - span / 2, 500, span, 3, alpha(SDL_Color{120, 126, 142, 255}, pop * .8f));
                                rect(640 + off * span / 2 - 3, 492, 6, 19, alpha(tint, pop));
                                auto l = body(21, alpha(SDL_Color{170, 176, 190, 255}, pop * .9f));
                                l.align = Align::Center;
                                text(640, 516, tr(p.lastError < 0 ? "EARLY" : "LATE"), l);
                            }
                        }
                    }
                    // Streak and star-power shouts, this player's own.
                    if (seatCalloutAt[i] > 0 && ui - seatCalloutAt[i] < 1.4) {
                        const float t = float((ui - seatCalloutAt[i]) / 1.4);
                        const float pop = 1 + .45f * std::pow(1 - std::min(t * 4, 1.0f), 3.0f);
                        auto c = stencil(62 * pop, ink::acid, {255, 210, 40, 255});
                        c.align = Align::Center, c.glow = alpha(ink::acid, .7f * (1 - t)), c.glowSpread = 1.3f;
                        c.top = alpha(c.top, std::min(1.0f, (1 - t) * 3));
                        c.bottom = alpha(c.bottom, std::min(1.0f, (1 - t) * 3));
                        text(640, 182 - 30 * t, seatCallout[i], c);
                    }
                    look::clearViewport();
                }
                look::setPalette(size_t(settings.palette)); // back to player one's for the menus
                // Dividers, drawn full screen so they are one clean line rather
                // than two half-lines meeting at a seam.
                if (!stageOnly) {
                    const SDL_Color seam{20, 20, 24, 235};
                    if (n == 2)
                        rect(W / 2 - 2, laneBand, 4, H - laneBand, seam);
                    else if (n > 2) {
                        rect(W / 2 - 2, laneBand, 4, H - laneBand, seam);
                        rect(0, laneBand + (H - laneBand) / 2 - 2, W, 4, seam);
                    }
                }
                // The song is the one thing everyone shares, so it is named once
                // for the room rather than repeated on all four boards. It sits
                // on the screen, not in a pane: with two players that lands in
                // the empty band above the panes, and with four it rides over
                // the top of the boards, which is why the per-player columns
                // start below it.
                if (sings && !stageOnly) {
                    // The singer: their lane across the top, with a compact HUD at
                    // its left end, the same read-outs as a board's.
                    const auto &sg = multi->singers.front();
                    const int sungPart = int(sg.part - song->vocals.data());
                    const VocalSinger view{&sg, sungPart, ink::acid, &singerTrail};
                    // The lane first: notes just past the line run on under the HUD.
                    vocalLane.draw(160, 4, W - 160, 118, 58, time - settings.videoMs / 1000, ui, &view, 1);
                    rect(0, 0, 160, laneBand - 2, {6, 6, 10, 228});
                    text(12, 10, tr("MIC"), stencil(24, ink::chrome, ink::steel));
                    {
                        auto pn = body(14, ink::dim);
                        pn.maxWidth = 100;
                        text(12, 38, tr(vocalPartName(sungPart)), pn);
                        const std::string value = std::to_string(int(sg.score));
                        text(12, 58, value, stencil(fitSize(value, stencil(30), 104)));
                    }
                    sticker(132, 30, 18, 9, sg.powerActive ? ink::power : ink::blood, "x" + std::to_string(sg.multiplier()));
                    text(12, 96, tr("{} streak", sg.streak), marker(18, sg.streak ? ink::acid : ink::dim, -3));
                    // While a clap would deploy overdrive, the gauge lights up and says so.
                    if (sg.canDeploy(time - settings.videoMs / 1000)) {
                        clapCue(12, 144, 100, 9, ui, false);
                        text(12, 114, tr("CLAP!"), marker(22, ink::power, -3));
                    } else
                        text(12, 120, tr("{}% on pitch", sg.pitched > 0 ? int(sg.onPitch * 100 / sg.pitched) : 0), body(13, ink::faint));
                    ledMeter(12, 144, 100, 9, 8, float(sg.power), sg.powerActive, ui);
                    rockMeter(132, 62, 12, 94, float(sg.meter), ui, sg.inRed());
                    text(12, 160, timeText(audio.position()) + " / " + timeText(audio.duration()), body(13, ink::faint));
                    if (multi->isOut(n)) {
                        rect(0, 0, W, laneBand, {0, 0, 0, 170});
                        auto o = stencil(70, {255, 90, 80, 255}, {120, 10, 10, 255});
                        o.align = Align::Center, o.glow = alpha(ink::blood, .8f);
                        text(640, 40, tr("OUT"), o);
                    }
                    if (calloutAt > 0 && ui - calloutAt < 1.4) {
                        const float t = float((ui - calloutAt) / 1.4);
                        auto c = stencil(44, ink::acid, {255, 210, 40, 255});
                        c.align = Align::Center, c.glow = alpha(ink::acid, .7f * (1 - t));
                        c.top = alpha(c.top, std::min(1.0f, (1 - t) * 3)), c.bottom = alpha(c.bottom, std::min(1.0f, (1 - t) * 3));
                        text(760, 30 - 20 * t, callout, c);
                    }
                }
                if (!sings && (screen == Screen::Playing || screen == Screen::Countdown)) {
                    rect(0, 0, W, 78, {8, 8, 11, 170});
                    tape(250, 40, 440, 54, -1.5f);
                    {
                        auto s = marker(26, ink::marker, -1.5f);
                        s.align = Align::Center, s.maxWidth = 380;
                        text(250, 24, plainTitle(song->name), s);
                    }
                    text(500, 30, song->artist, body(17, ink::dim));
                    {
                        auto t = body(21, ink::dim);
                        t.align = Align::Right;
                        text(1252, 18, timeText(audio.position()) + " / " + timeText(audio.duration()), t);
                    }
                    const float progress =
                        float(std::clamp(audio.position() / std::max(1.0, audio.duration()), 0.0, 1.0));
                    rect(976, 54, 276, 3, {60, 62, 74, 255});
                    rect(976, 54, 276 * progress, 3, ink::chrome);
                    glow(976 + 276 * progress, 55, 26, 26, alpha(ink::blood, .9f));
                }
                if ((multi->band || duelState) && (screen == Screen::Playing || screen == Screen::Countdown)) {
                    // The band's one meter along the bottom; in a duel, pulling against the rival's.
                    const float bw = 560, x0 = 640 - bw / 2, y0 = H - 40;
                    rect(x0 - 12, y0 - 30, bw + 24, 62, {10, 10, 14, 215});
                    const float bm = float(multi->bandMeter());
                    const std::string bandLabel = careerRun && !career.band.empty() ? career.band : std::string(tr("THE BAND"));
                    auto nm = body(16, ink::white);
                    nm.maxWidth = duelState ? 260 : 540;
                    if (duelState) {
                        const auto &rv = duel::rivals()[size_t(duelRival)];
                        const SDL_Color rc{Uint8(rv.color >> 16), Uint8(rv.color >> 8), Uint8(rv.color), 255};
                        const float rw = float(duelState->rivalMeter);
                        rect(x0, y0 - 6, (bw / 2 - 8) * bm, 14, ink::acid);
                        rect(640 + 8 + (bw / 2 - 8) * (1 - rw), y0 - 6, (bw / 2 - 8) * rw, 14, rc);
                        text(x0, y0 - 28, bandLabel, nm);
                        nm.align = Align::Right;
                        text(x0 + bw, y0 - 28, rv.name, nm);
                        auto vs = stencil(24, {255, 196, 60, 255}, {206, 26, 20, 255});
                        vs.align = Align::Center;
                        text(640, y0 - 12, "VS", vs);
                    } else {
                        const bool red = bm < Session::meterRed;
                        rect(x0, y0 - 6, bw, 14, {40, 40, 48, 255});
                        rect(x0, y0 - 6, bw * float(MultiSession::bandFloor), 14, {120, 20, 20, 255});
                        rect(x0, y0 - 6, bw * bm, 14, red ? ink::blood : bm > Session::meterGreen ? ink::acid : SDL_Color{255, 196, 40, 255});
                        text(x0, y0 - 28, bandLabel + "  /  " + tr("BAND METER"), nm);
                    }
                    if (multi->savedAt > -1e8 && time - multi->savedAt < 2) {
                        const float t = float((time - multi->savedAt) / 2);
                        auto sv = stencil(72, {255, 255, 255, 255}, ink::power);
                        sv.align = Align::Center, sv.glow = alpha(ink::power, .8f * (1 - t));
                        text(640, 320 - 30 * t, tr("SAVED!"), sv);
                    }
                }
                if (screen == Screen::Countdown && stageOnly) {
                    // The boss walks on: name, title and a word for the band.
                    const auto &rv = duel::rivals()[size_t(duelRival)];
                    const SDL_Color rc{Uint8(rv.color >> 16), Uint8(rv.color >> 8), Uint8(rv.color), 255};
                    const float a = std::min(1.0f, float(ui - countdownAt) * 3);
                    rect(0, 470, W, 170, {0, 0, 0, Uint8(170 * a)});
                    auto big = stencil(70, {255, 255, 255, Uint8(255 * a)}, alpha(rc, a));
                    big.align = Align::Center, big.glow = alpha(rc, .8f * a);
                    text(640, 478, rv.name, big);
                    auto ti = marker(26, alpha({198, 200, 212, 255}, a), -1);
                    ti.align = Align::Center;
                    text(640, 556, tr(rv.title), ti);
                    auto q = body(20, alpha(ink::white, a));
                    q.align = Align::Center;
                    text(640, 598, std::string("\"") + tr(rv.taunt) + "\"", q);
                }
                if (screen == Screen::Countdown) {
                    rect(0, 0, W, H, {5, 5, 8, Uint8(stageOnly ? 40 : 120)});
                    const double left = std::max(0.0, 3 - (ui - countdownAt));
                    const float beat = float(std::ceil(left) - left); // 0 at each new number
                    const float pop = 1 + .35f * decay(beat, .35);
                    auto s = stencil(150 * pop, ink::chrome, {150, 40, 40, 255});
                    s.align = Align::Center, s.glow = alpha(ink::blood, .85f), s.glowSpread = 1.25f;
                    text(640, 232 - 150 * (pop - 1) * .5f, std::to_string(std::max(1, int(std::ceil(left)))), s);
                    auto ready = marker(30, {206, 208, 218, 255}, -3);
                    ready.align = Align::Center;
                    if (!stageOnly)
                        text(640, 430, tr("get ready"), ready);
                }
                if (screen == Screen::Paused || screen == Screen::Results) {
                    rect(0, 0, W, H, {5, 5, 8, Uint8(stageOnly ? 70 : 238)});
                    auto heading = stencil(84, ink::chrome, {116, 122, 138, 255});
                    heading.align = Align::Center;
                    heading.glow = alpha(ink::blood, .8f), heading.glowSpread = 1.2f;
                    std::string title = tr(screen == Screen::Paused ? "PAUSED" : "FINAL STANDINGS");
                    std::string subtitle;
                    if (screen == Screen::Results && multiMode == MultiMode::Battle && battleWinner >= 0) {
                        const size_t w = size_t(battleWinner);
                        title = tr("PLAYER {} WINS!", (w < lobbySeats.size() ? lobbySeats[w] : w) + 1);
                    } else if (screen == Screen::Results && multiMode == MultiMode::BandDuel) {
                        const auto &rv = duel::rivals()[size_t(duelRival)];
                        title = tr(duelOutcome > 0 ? "VICTORY!" : "DEFEAT");
                        subtitle = duelOutcome > 0 ? tr("The band beat {}", rv.name) : tr("{} wins this one. Throw more attacks!", rv.name);
                    } else if (screen == Screen::Results && multiMode == MultiMode::Band) {
                        title = tr(multi->bandFailed ? "BOOED OFF" : "GIG DONE");
                    }
                    text(640, 40, title, heading);
                    if (screen == Screen::Results && multiMode == MultiMode::Band && !multi->bandFailed) {
                        // The band's stars: everyone's average, rounded down.
                        const SDL_Color gold{255, 196, 40, 255};
                        for (int k = 0; k < 5; ++k)
                            star(560 + k * 40, 150, 16, 0, k < bandStarsNow ? gold : SDL_Color{55, 55, 64, 255}, {18, 18, 22, 255});
                        subtitle = tr("band stars: the average of everyone's");
                    }
                    if (screen == Screen::Results && !subtitle.empty()) {
                        auto sub = marker(24, ink::marker, -1);
                        sub.align = Align::Center;
                        tape(640, 196, 760, 44, -1);
                        text(640, 180, subtitle, sub);
                    }
                    if (screen == Screen::Paused)
                        menu(640, 300, 62, {tr("RESUME"), tr("RESTART"), tr("QUIT TO SONG LIST")}, pauseRow, ui, 560, 34);
                    if (screen == Screen::Results && stageOnly) {
                        // The stage stays in view: the band in a row along the bottom.
                        rect(0, 520, W, 130, {5, 5, 8, 200});
                        const size_t members = multi->members();
                        const float colW = float(W) / float(members);
                        for (size_t i = 0; i < members; ++i) {
                            const float cx = colW * (float(i) + .5f);
                            const size_t seat = i < lobbySeats.size() ? lobbySeats[i] : i;
                            auto who = stencil(28, ink::white, ink::dim);
                            who.align = Align::Center, who.maxWidth = colW - 10;
                            text(cx, 532, i < n ? tr("PLAYER {}", seat + 1) + "  " + tr((*multi)[i].track->instrument)
                                                : std::string(tr("MIC")), who);
                            auto sc = stencil(34);
                            sc.align = Align::Center;
                            text(cx, 568, grouped(int(i < n ? (*multi)[i].score : multi->singers[i - n].score)), sc);
                            const int rowStars = i < n ? seatStars[i] : singerStars;
                            for (int k = 0; k < 5; ++k)
                                star(cx - 60 + k * 30, 626, 10, 0,
                                     k < rowStars ? SDL_Color{255, 196, 40, 255} : SDL_Color{55, 55, 64, 255}, {18, 18, 22, 255});
                        }
                    } else if (screen == Screen::Results) {
                        const auto board = multi->standings();
                        // Five rows (four boards and a singer) close up to stay above the note.
                        const float first = multiMode == MultiMode::Versus ? 168 : 232;
                        const float spacing = std::min(multiMode == MultiMode::Versus ? 104.0f : 98.0f,
                                                       (650 - first) / float(std::max<size_t>(1, board.size())));
                        for (size_t r = 0; r < board.size(); ++r) {
                            const auto &row = board[r];
                            const float y = first + float(r) * spacing;
                            const bool winner = row.rank == 1;
                            tape(640, y + 42, 1020, std::min(92.0f, spacing - 6), r % 2 ? .6f : -.6f, winner ? 1.f : .82f);
                            auto place = stencil(58, winner ? SDL_Color{255, 214, 84, 255} : ink::chrome,
                                                 winner ? SDL_Color{190, 140, 20, 255} : ink::steel);
                            text(170, y + 8, std::to_string(row.rank), place);
                            // The singer's row: the mic, their part, phrase streak and share of phrases filled.
                            const bool singerRow = row.player >= n;
                            const VocalSession *sg = singerRow ? &multi->singers[row.player - n] : nullptr;
                            const Session *player = singerRow ? nullptr : &(*multi)[row.player];
                            const size_t seat = row.player < lobbySeats.size() ? lobbySeats[row.player] : row.player;
                            text(240, y + 16, singerRow ? std::string(tr("MIC")) : tr("PLAYER {}", seat + 1),
                                 stencil(34, ink::white, ink::dim));
                            text(240, y + 58,
                                 singerRow ? std::string(tr(vocalPartName(int(sg->part - song->vocals.data())))) + "  /  " +
                                                 tr(difficultyName(sg->difficulty))
                                           : std::string(tr(player->track->instrument)) + "  /  " +
                                                 tr(difficultyName(player->track->difficulty)),
                                 body(18, ink::faint));
                            auto value = stencil(46);
                            value.align = Align::Right;
                            text(900, y + 18, grouped(int(row.score)), value);
                            auto detail = body(19, ink::dim);
                            detail.align = Align::Right;
                            text(1100, y + 14, tr(singerRow ? "{}% sung" : "{}% hit", int(row.accuracy * 100)), detail);
                            text(1100, y + 44, tr("{} streak", row.maxCombo), detail);
                            if (row.fullCombo && (singerRow || player->hits > 0))
                                sticker(1178, y + 42, 32, -10, {255, 196, 40, 255}, "FC");
                            const int rowStars = singerRow ? singerStars : seatStars[row.player];
                            if (multiMode == MultiMode::Band || multiMode == MultiMode::BandDuel)
                                for (int k = 0; k < 5; ++k)
                                    star(560 + k * 28, y + 74, 10, 0,
                                         k < rowStars ? SDL_Color{255, 196, 40, 255} : SDL_Color{55, 55, 64, 255},
                                         {18, 18, 22, 255});
                        }
                    }
                    auto note = marker(26, ink::dim, -2);
                    note.align = Align::Center;
                    if (screen == Screen::Results)
                        text(640, 668, tr(careerRun ? "A plays again   B returns to the career"
                                          : battleRun ? "A plays again   B returns to the battles"
                                                      : "A plays again   B returns to the song list"),
                             note);
                    else
                        hints({{glyphAccept, tr("SELECT")}, {glyphBack, tr("RESUME")}});
                }
                if (!message.empty())
                    text(60, H - 28, message, marker(22, messageInk(), -1));
            } else if (vocal && song) {
                // Vocals in single player: the lane across the top, the lyrics
                // under it, and the HUD beside the stage, where a guitar's
                // board would be.
                const double time = screen == Screen::Playing ? songTime() : frozen;
                const double drawn = time - settings.videoMs / 1000;
                if (settings.stage && !video.active()) {
                    stage::Cues cues;
                    cues.time = time;
                    cues.beat = song->tickAt(time) / song->resolution;
                    cues.combo = vocal->streak * 10, cues.multiplier = vocal->multiplier();
                    cues.hits = vocal->rated() - vocal->ratings[0] - vocal->ratings[1];
                    cues.misses = vocal->ratings[0] + vocal->ratings[1];
                    cues.power = vocal->powerActive, cues.failed = vocal->failed;
                    cues.meter = vocal->meter, cues.meterRed = Session::meterRed;
                    dress(cues, nullptr);
                    stage::draw(cues);
                } else {
                    wall(ui, vocal->powerActive ? ink::power : ink::crt);
                    backdrop(drawn);
                }
                const VocalSinger singer{vocal.get(), singPart, ink::acid, &singerTrail};
                vocalLane.draw(0, 84, W, 176, 84, drawn, ui, &singer, 1);
                tape(214, 42, 360, 48, -1.5f);
                {
                    auto s = marker(23, ink::marker, -1.5f);
                    s.align = Align::Center, s.maxWidth = 310;
                    text(214, 27, plainTitle(song->name), s);
                    auto by = body(15, ink::dim);
                    by.maxWidth = 480;
                    text(414, 34, song->artist + "  /  " + tr(vocalPartName(singPart)) + " " + tr(difficultyName(singDifficulty)),
                         by);
                    auto t = body(19, ink::dim);
                    t.align = Align::Right;
                    text(1236, 24, timeText(audio.position()) + " / " + timeText(audio.duration()), t);
                    const float progress = float(std::clamp(audio.position() / std::max(1.0, audio.duration()), 0.0, 1.0));
                    rect(960, 58, 276, 3, {60, 62, 74, 255});
                    rect(960, 58, 276 * progress, 3, ink::chrome);
                    glow(960 + 276 * progress, 59, 26, 26, alpha(ink::blood, .9f));
                }
                // The guitar HUD's plates and gauges, below the lyrics.
                plate(38, 396, 236, 214);
                auto engrave = [](float y) {
                    rect(62, y, 188, 1, {0, 0, 0, 150});
                    rect(62, y + 1, 188, 1, {176, 180, 192, 42});
                };
                text(62, 418, tr("SCORE"), stencil(18, ink::dim, ink::faint));
                {
                    const std::string value = std::to_string(int(vocal->score));
                    const float size = fitSize(value, stencil(54), 188);
                    auto sc = stencil(size);
                    if (vocal->powerActive)
                        sc.glow = alpha(ink::power, .5f), sc.glowSpread = 1.2f;
                    text(60, 438 + (54 - size) * .5f, value, sc);
                }
                engrave(506);
                text(64, 516, tr("phrase streak"), marker(22, ink::dim, -3));
                text(60, 538, std::to_string(vocal->streak), stencil(46, vocal->streak ? ink::acid : ink::faint,
                                                                       vocal->streak ? SDL_Color{110, 190, 30, 255} : ink::faint));
                {
                    auto rate = body(18, ink::dim);
                    rate.align = Align::Right;
                    text(250, 556, tr("{}% on pitch", vocal->pitched > 0 ? int(vocal->onPitch * 100 / vocal->pitched) : 0), rate);
                }
                if (vocal->multiplier() >= 4)
                    glow(1090, 450, 200, 200, alpha(vocal->powerActive ? ink::power : ink::blood, .45f));
                sticker(1090, 450, 50, 9, vocal->powerActive ? ink::power : ink::blood, "x" + std::to_string(vocal->multiplier()));
                text(990, 526, "STAR POWER", stencil(17, ink::dim, ink::faint));
                // Overdrive to deploy: the gauge lights up while a clap would do it
                // (as the lane says), and otherwise waits for the next gap.
                const bool clap = vocal->canDeploy(drawn);
                if (clap)
                    clapCue(990, 552, 200, 18, ui, true);
                ledMeter(990, 552, 200, 18, 12, float(vocal->power), vocal->powerActive, ui);
                if (vocal->powerActive)
                    text(990, 580, tr("BURNING"), marker(22, ink::power, -2));
                else if (clap)
                    text(990, 578, tr("CLAP!"), marker(26, ink::power, -2));
                else if (vocal->power >= .5) {
                    const std::string wait = tr("clap between phrases");
                    text(990, 580, wait, marker(fitSize(wait, marker(22), 200), ink::dim, -3));
                }
                if (practiceMode) {
                    plate(972, 622, 258, 90);
                    text(992, 634, tr("PRACTICE"), stencil(18, ink::dim, ink::faint));
                    text(992, 660,
                         lastLoopPct < 0 ? tr("loop {}", practiceLoops + 1)
                                         : tr("loop {}   last {}%", practiceLoops + 1, lastLoopPct),
                         marker(22, ink::acid, -2));
                } else {
                    const bool danger = vocal->inRed() && !vocal->noFail;
                    auto label = stencil(18, danger ? ink::blood : ink::dim, danger ? ink::blood : ink::faint);
                    label.align = Align::Center;
                    text(1227, 372, "ROCK", label);
                    rockMeter(1214, 396, 26, 214, float(vocal->meter), ui, danger);
                    if (vocal->noFail) {
                        auto safe = marker(18, ink::acid, -4);
                        safe.align = Align::Center;
                        text(1222, 620, tr("no fail"), safe);
                    } else if (danger && std::fmod(ui, .7) < .45) {
                        auto warn = marker(20, ink::blood, -5);
                        warn.align = Align::Center;
                        text(1218, 620, tr("danger!"), warn);
                    }
                    if (danger)
                        rect(0, 0, W, H, {200, 20, 20, Uint8(10 + 14 * (.5f + .5f * std::sin(float(ui) * 14)))});
                }
                if (vocal->powerActive) {
                    const float pulse = .6f + .4f * std::sin(float(ui) * 6);
                    glow(0, 460, 620, 900, alpha(ink::power, .3f * pulse));
                    glow(W, 460, 620, 900, alpha(ink::power, .3f * pulse));
                }
                if (const float flash = decay(ui - powerFlashAt, .3); flash > 0)
                    rect(0, 0, W, H, {210, 240, 255, Uint8(150 * flash)});
                if (time < runStart) {
                    const double left = runStart - time;
                    const float beat = float(std::ceil(left) - left);
                    const float pop = 1 + .35f * decay(1 - beat, .35);
                    auto c = stencil(130 * pop, ink::chrome, {150, 40, 40, 255});
                    c.align = Align::Center, c.glow = alpha(ink::blood, .85f), c.glowSpread = 1.25f;
                    text(640, 380 - 130 * (pop - 1) * .5f, std::to_string(int(std::ceil(left))), c);
                    auto ready = marker(30, {206, 208, 218, 255}, -3);
                    ready.align = Align::Center;
                    text(640, 540, tr("get ready"), ready);
                }
                if (calloutAt > 0 && ui - calloutAt < 1.4) {
                    const float t = float((ui - calloutAt) / 1.4);
                    const float pop = 1 + .45f * std::pow(1 - std::min(t * 4, 1.0f), 3.0f);
                    auto c = stencil(52 * pop, ink::acid, {255, 210, 40, 255});
                    c.align = Align::Center, c.glow = alpha(ink::acid, .7f * (1 - t)), c.glowSpread = 1.3f;
                    c.top = alpha(c.top, std::min(1.0f, (1 - t) * 3)), c.bottom = alpha(c.bottom, std::min(1.0f, (1 - t) * 3));
                    text(640, 420 - 30 * t, callout, c);
                }
                if (const float show = std::clamp(float(runStart + 12 - time) / 1.5f, 0.0f, 1.0f); show > 0)
                    text(46, 686, tr("Plus pause    sing into the mic    clap between phrases for star power"),
                         body(16, alpha(ink::dim, show)));
                if (screen == Screen::Countdown) {
                    rect(0, 0, W, H, {5, 5, 8, 120});
                    const double left = std::max(0.0, 3 - (ui - countdownAt));
                    const float beat = float(std::ceil(left) - left);
                    const float pop = 1 + .35f * decay(beat, .35);
                    auto c = stencil(150 * pop, ink::chrome, {150, 40, 40, 255});
                    c.align = Align::Center, c.glow = alpha(ink::blood, .85f), c.glowSpread = 1.25f;
                    text(640, 380 - 150 * (pop - 1) * .5f, std::to_string(std::max(1, int(std::ceil(left)))), c);
                }
                if (screen == Screen::Paused || screen == Screen::Results) {
                    rect(0, 0, W, H, {5, 5, 8, 238});
                    auto heading = stencil(96, ink::chrome, {116, 122, 138, 255});
                    heading.align = Align::Center, heading.glow = alpha(ink::blood, .8f), heading.glowSpread = 1.2f;
                    const bool failed = vocal->failed;
                    text(640, 76, tr(screen == Screen::Paused ? "PAUSED" : failed ? "SONG FAILED" : "SONG COMPLETE"), heading);
                    if (screen == Screen::Results) {
                        const double accuracy = vocal->accuracy();
                        const int stars = starsFor(accuracy, failed);
                        glow(354, 306, 300, 300, alpha(failed ? ink::blood : ink::acid, .3f));
                        auto rankStyle = stencil(190, failed ? SDL_Color{240, 90, 90, 255} : ink::chrome,
                                                 failed ? SDL_Color{120, 20, 20, 255} : SDL_Color{116, 122, 138, 255});
                        rankStyle.align = Align::Center;
                        rankStyle.glow = alpha(failed ? ink::blood : ink::crt, .8f), rankStyle.glowSpread = 1.25f;
                        text(354, 206, std::string(1, rankFor(accuracy, failed)), rankStyle);
                        auto played = marker(24, {198, 200, 212, 255}, -2);
                        played.align = Align::Center;
                        text(354, 400, std::string(tr(vocalPartName(singPart))) + "  /  " + tr(difficultyName(singDifficulty)), played);
                        if (!failed && newBest) {
                            glow(1120, 240, 240, 120, alpha(ink::acid, .3f + .15f * std::sin(float(ui) * 6)));
                            tape(1120, 240, 210, 56, 8);
                            auto nb = marker(28, ink::blood, 8);
                            nb.align = Align::Center;
                            text(1120, 222, tr("NEW BEST!"), nb);
                        }
                        if (!failed && previousBest >= 0) {
                            auto was = body(17, ink::dim);
                            was.align = Align::Center;
                            text(1120, 300, tr(newBest ? "was {}" : "best {}", grouped(newBest ? previousBest : std::max(previousBest, 0))),
                                 was);
                        }
                        const std::string value = grouped(int(vocal->score));
                        const float size = fitSize(value, stencil(84), 440);
                        auto score = stencil(size);
                        score.align = Align::Center;
                        text(840, 200 + (84 - size) * .5f, value, score);
                        auto scoreLabel = stencil(20, ink::dim, ink::faint);
                        scoreLabel.align = Align::Center;
                        text(840, 176, tr("FINAL SCORE"), scoreLabel);
                        for (int i = 0; i < 5; ++i)
                            star(700 + i * 70, 322, 28, (hash01(uint32_t(i) * 7) - .5f) * 16,
                                 i < stars ? SDL_Color{255, 198, 44, 255} : SDL_Color{48, 48, 56, 255}, {14, 14, 18, 255});
                        auto verdict = marker(40, failed ? ink::blood : ink::acid, -4);
                        verdict.align = Align::Center;
                        text(840, 362,
                             tr(failed ? "the crowd is booing"
                                       : accuracy >= .97 ? "flawless!" : accuracy >= .9 ? "shredded it" :
                                         accuracy >= .8 ? "solid set" : accuracy >= .65 ? "not bad" : "keep practicing"),
                             verdict);
                        // The phrases by rating, the time on pitch and the streak.
                        const auto &r = vocal->ratings;
                        std::vector<std::pair<std::string, std::string>> stats = {
                            {tr("awesome / strong / good"), std::to_string(r[5]) + " / " + std::to_string(r[4]) + " / " + std::to_string(r[3])},
                            {tr("ok / messy / awful"), std::to_string(r[2]) + " / " + std::to_string(r[1]) + " / " + std::to_string(r[0])},
                            {tr("on pitch"), vocal->pitched > 0 ? std::to_string(int(vocal->onPitch * 100 / vocal->pitched)) + "%"
                                                                : std::string("-")},
                            {tr("best phrase streak"), std::to_string(vocal->bestStreak)}};
                        if (vocal->percussionTotal > 0)
                            stats.push_back({tr("percussion"), std::to_string(vocal->percussionHit) + " / " +
                                                                   std::to_string(vocal->percussionTotal)});
                        const float step = stats.size() > 4 ? 46 : 56;
                        for (size_t i = 0; i < stats.size(); ++i) {
                            const float ty = 444 + float(i) * step, angle = (hash01(uint32_t(i) * 31) - .5f) * 3;
                            tape(840, ty, 520, step - 6, angle);
                            text(606, ty - 22, stats[i].first, marker(24, ink::marker, angle));
                            auto v = marker(26, {40, 40, 46, 255}, angle);
                            v.align = Align::Right, v.maxWidth = 330;
                            text(1074, ty - 24, stats[i].second, v);
                        }
                    } else {
                        tape(640, 250, 520, 60, -1.2f);
                        auto line = marker(30, ink::marker, -1.2f);
                        line.align = Align::Center, line.maxWidth = 440;
                        text(640, 232, plainTitle(song->name), line);
                        auto held = body(20, ink::dim);
                        held.align = Align::Center;
                        text(640, 312, tr("the amp is still humming"), held);
                    }
                    if (screen == Screen::Paused) {
                        menu(640, 392, 62,
                             {tr("RESUME"), tr(practiceMode ? "RESTART LOOP" : "RESTART"),
                              tr(practiceMode ? "CHANGE SECTIONS" : "CHANGE DIFFICULTY"), tr("QUIT TO SONG LIST")},
                             pauseRow, ui, 460, 32, {audio.error().empty(), true, true, true});
                        hints({{glyphAccept, tr("SELECT")}, {glyphBack, tr("RESUME")}});
                    } else {
                        menu(354, 478, 62, {tr("CONTINUE"), tr("RETRY"), tr("CHANGE DIFFICULTY")}, resultRow, ui, 400, 30);
                        if (ui - screenChangedAt >= resultsLockout)
                            hints({{glyphAccept, tr("SELECT")}, {glyphBack, tr("CONTINUE")}});
                    }
                    if (!message.empty()) {
                        auto m = marker(22, messageInk(), -1);
                        m.align = Align::Center;
                        text(640, 644, message, m);
                    }
                }
            } else if (session && song) {
                double time = screen == Screen::Playing ? songTime() : frozen;
                // The stage, unless the song's own video is playing in its place.
                if (settings.stage && !video.active()) {
                    stage::Cues cues;
                    cues.time = time;
                    cues.beat = song->tickAt(time) / song->resolution;
                    cues.combo = session->combo, cues.multiplier = session->multiplier();
                    cues.hits = session->hits, cues.misses = session->misses;
                    cues.power = session->powerActive, cues.failed = session->failed;
                    cues.meter = session->meter, cues.meterRed = Session::meterRed;
                    cues.held = frets;
                    cues.venue = careerRun && careerTier < career.tiers.size() ? career.tiers[careerTier].venue : -1;
                    dress(cues, nullptr);
                    if (duelState) {
                        cues.rival = duelRival, cues.rivalColor = duel::rivals()[size_t(duelRival)].color;
                        cues.rivalHurtAt = duelState->thrownAt, cues.rivalStrikeAt = duelState->receivedAt;
                        cues.outcome = duelOutcome;
                        if (duelOutcome && screen == Screen::Results) // keep the celebration moving
                            cues.time = ui, cues.beat = ui * 2.2, cues.rivalHurtAt = cues.rivalStrikeAt = -1e9;
                    }
                    stage::draw(cues);
                } else {
                    wall(ui, session->powerActive ? ink::power : ink::crt);
                    backdrop(time - settings.videoMs / 1000);
                }
                // A rival's attack bends the highway: mirrored, or the notes rushing in.
                Settings looks = settings;
                if (duelState && duelState->suffering(duel::Attack::Lefty, time))
                    looks.lefty = !looks.lefty;
                if (duelState && duelState->suffering(duel::Attack::Speed, time))
                    looks.travel *= .55;
                highway(*song, *session, looks, time - settings.videoMs / 1000, frets, ui);
                if (duelState) {
                    const auto &rv = duel::rivals()[size_t(duelRival)];
                    const SDL_Color rc = {Uint8(rv.color >> 16), Uint8(rv.color >> 8), Uint8(rv.color), 255};
                    const auto &fx = duelState->onPlayer;
                    // Blackout: the far end of the board goes dark, with a flicker.
                    if (duelState->suffering(duel::Attack::Blackout, time)) {
                        const Uint8 a = Uint8(250 - 20 * std::abs(std::sin(ui * 23)));
                        rect(462, 140, 356, 200, {4, 4, 6, a});
                        quad({438, 340}, {842, 340}, {880, 470}, {400, 470}, {4, 4, 6, a}, {4, 4, 6, a}, {4, 4, 6, 0},
                             {4, 4, 6, 0});
                    }
                    // Broken string: the dead fret, and how many presses mend it.
                    if (duelState->suffering(duel::Attack::String, time)) {
                        const int lane = looks.lefty ? 4 - fx.lane : fx.lane;
                        const float x = 640 + (lane - 2) * 116.5f;
                        thickLine(x - 34, 566, x + 34, 634, 9, ink::blood);
                        thickLine(x + 34, 566, x - 34, 634, 9, ink::blood);
                        auto n = stencil(30, {255, 255, 255, 255}, {255, 120, 120, 255});
                        n.align = Align::Center;
                        text(x, 512, tr("{}x", fx.presses), n);
                    }
                    // The tug of war at the top: band against rival.
                    const float pw = float(session->meter), rw = float(duelState->rivalMeter);
                    rect(480, 14, 320, 40, {10, 10, 14, 200});
                    rect(484, 20, 152 * pw, 12, ink::acid);
                    rect(644 + 152 * (1 - rw), 20, 152 * rw, 12, rc);
                    auto nm = body(15, ink::white);
                    nm.maxWidth = 150;
                    text(484, 34, career.band.empty() ? std::string(tr("YOU")) : career.band, nm);
                    nm.align = Align::Right;
                    text(796, 34, rv.name, nm);
                    auto vs = stencil(22, {255, 196, 60, 255}, {206, 26, 20, 255});
                    vs.align = Align::Center;
                    text(640, 16, "VS", vs);
                    // Attacks: armed in hand, thrown, and received.
                    if (duelState->armed > 0) {
                        const float pulse = .6f + .4f * std::abs(std::sin(ui * 6));
                        auto a = stencil(26, {255, 255, 255, 255}, {120, 220, 255, 255});
                        a.glow = alpha(ink::power, .7f * pulse);
                        text(960, 566, tr("ATTACK READY x{}", duelState->armed), a);
                    }
                    if (time - duelState->thrownAt < 2.2) {
                        auto t = stencil(34, {200, 255, 120, 255}, {60, 160, 40, 255});
                        t.align = Align::Center, t.glow = alpha(ink::acid, .6f);
                        text(640, 96, tr("YOU THREW {}!", tr(duel::attackName(duelState->thrown))), t);
                    }
                    if (time < fx.until && fx.kind != duel::Attack::None) {
                        auto r = stencil(30, {255, 255, 255, 255}, rc);
                        r.align = Align::Center, r.glow = alpha(rc, .8f);
                        text(640, 96, tr("{}: {}!", rv.name, tr(duel::attackName(fx.kind))), r);
                        const float left = float((fx.until - time) / (fx.until - fx.from));
                        rect(540, 134, 200 * left, 5, rc);
                    }
                    // The rival walks on: name, title and a word for the band.
                    if (time < 5.5) {
                        const float in = std::min(1.0f, float(time) * 3), out = std::min(1.0f, float(5.5 - time) * 2);
                        const float a = in * out;
                        rect(0, 250, W, 170, {0, 0, 0, Uint8(170 * a)});
                        auto big = stencil(64, {255, 255, 255, Uint8(255 * a)}, alpha(rc, a));
                        big.align = Align::Center, big.glow = alpha(rc, .8f * a);
                        text(640, 262, rv.name, big);
                        auto ti = marker(26, alpha({198, 200, 212, 255}, a), -1);
                        ti.align = Align::Center;
                        text(640, 336, tr(rv.title), ti);
                        auto q = body(20, alpha(ink::white, a));
                        q.align = Align::Center;
                        text(640, 378, std::string("\"") + tr(rv.taunt) + "\"", q);
                    }
                }
                // Call the timing. A hit that the game cannot tell you was tight is a
                // hit that feels the same as one scraped in at the edge of the window,
                // which is why landing notes read as mushy.
                if (settings.hitRatings && session->lastTierAt > -1e8) {
                    const float pop = decay(time - session->lastTierAt, .45);
                    if (pop > 0) {
                        static const char *const names[4] = {"", "GOOD", "GREAT", "PERFECT"};
                        const SDL_Color tint = session->lastTier == 3 ? SDL_Color{255, 214, 84, 255}
                                               : session->lastTier == 2 ? ink::acid
                                                                        : SDL_Color{170, 176, 190, 255};
                        auto s = stencil(30 + 14 * pop, tint, mix(tint, SDL_Color{30, 30, 36, 255}, .5f));
                        s.align = Align::Center;
                        s.glow = alpha(tint, .55f * pop), s.glowSpread = 1.2f;
                        text(640, 432 - 24 * pop, tr(names[session->lastTier]), s);
                        // Anything short of perfect also says which side of the beat you
                        // were on, so the miss is correctable rather than mysterious.
                        if (session->lastTier < 3) {
                            const float span = 150;
                            const float off =
                                std::clamp(float(session->lastError / session->window), -1.0f, 1.0f);
                            rect(640 - span / 2, 494, span, 2, alpha(SDL_Color{120, 126, 142, 255}, pop * .8f));
                            rect(640 + off * span / 2 - 2, 488, 4, 14, alpha(tint, pop));
                            auto l = body(15, alpha(SDL_Color{170, 176, 190, 255}, pop * .9f));
                            l.align = Align::Center;
                            text(640, 506, tr(session->lastError < 0 ? "EARLY" : "LATE"), l);
                        }
                    }
                }
                // Song label on a strip of tape, as if written on the CD case.
                tape(214, 46, 360, 48, -1.5f);
                {
                    auto s = marker(23, ink::marker, -1.5f);
                    s.align = Align::Center, s.maxWidth = 310;
                    text(214, 31, plainTitle(song->name), s);
                }
                {
                    auto by = body(15, ink::dim);
                    by.maxWidth = 380;
                    text(46, 82, song->artist + "  /  " + tr(session->track->instrument) + " " +
                                     tr(difficultyName(session->track->difficulty)),
                         by);
                }
                // Not in a duel: the tug of war and the rival's call-outs use that space.
                if (settings.lyrics && !song->lyrics.empty() && !duelState) {
                    // The phrase being sung, lit up to the syllable, on a dark band
                    // over the far end of the board; between phrases, the next one
                    // shows dimmed a moment before it starts.
                    const double lt = time - settings.videoMs / 1000;
                    const LyricPhrase *phrase = nullptr;
                    bool upcoming = false;
                    for (const auto &ph : song->lyrics) {
                        if (ph.startTime - .05 <= lt && lt < ph.endTime) {
                            phrase = &ph;
                            break;
                        }
                        if (ph.startTime > lt) {
                            if (ph.startTime - lt < 1.5)
                                phrase = &ph, upcoming = true;
                            break;
                        }
                    }
                    if (phrase) {
                        const std::string line = phrase->line();
                        const size_t sung = upcoming ? 0 : phrase->sungBytes(lt);
                        float size = 30;
                        const float widest = 720;
                        if (const float w = measure(line, Face::Body, size); w > widest)
                            size = std::max(16.0f, size * widest / w);
                        const float w = measure(line, Face::Body, size), x = 640 - w / 2;
                        rect(x - 18, 136, w + 36, size + 16, {0, 0, 0, 150});
                        const std::string done = line.substr(0, sung), rest = line.substr(sung);
                        auto litStyle = body(size, ink::acid);
                        litStyle.glow = alpha(ink::acid, .5f);
                        if (!done.empty())
                            text(x, 142, done, litStyle);
                        if (!rest.empty())
                            text(x + measure(done, Face::Body, size), 142, rest,
                                 body(size, upcoming ? ink::faint : SDL_Color{232, 234, 240, 255}));
                    }
                }
                {
                    auto t = body(19, ink::dim);
                    t.align = Align::Right;
                    text(1236, 30, timeText(audio.position()) + " / " + timeText(audio.duration()), t);
                }
                const float progress = float(std::clamp(audio.position() / std::max(1.0, audio.duration()), 0.0, 1.0));
                rect(960, 66, 276, 3, {60, 62, 74, 255});
                rect(960, 66, 276 * progress, 3, ink::chrome);
                glow(960 + 276 * progress, 67, 26, 26, alpha(ink::blood, .9f));
                // The read-outs are bolted to an amp faceplate rather than floating on
                // the wall. Unanchored text sitting in the dark is what makes a HUD
                // read as debug output with a nice font; a panel gives the numbers a
                // surface, a shadow and a shared light. The panel and the gauges
                // opposite sit in one band beside the near half of the board,
                // leaving the stage above them clear.
                plate(38, 322, 236, 214);
                // Engraved rules, cut into the panel: a dark score with a lit lower
                // lip, the way a stamped line catches light from above.
                auto engrave = [](float y) {
                    rect(62, y, 188, 1, {0, 0, 0, 150});
                    rect(62, y + 1, 188, 1, {176, 180, 192, 42});
                };
                text(62, 344, tr("SCORE"), stencil(18, ink::dim, ink::faint));
                {
                    // Shrink long scores to the plate rather than running off it, and
                    // keep them centred on the same line.
                    const std::string value = std::to_string(int(session->score));
                    const float size = fitSize(value, stencil(54), 188);
                    const float pop = 1 + .12f * decay(ui - scorePopAt, .22);
                    auto s = stencil(size * pop);
                    if (session->powerActive)
                        s.glow = alpha(ink::power, .5f), s.glowSpread = 1.2f;
                    text(60, 364 + (54 - size) * .5f - size * (pop - 1) * .5f, value, s);
                }
                engrave(432);
                // The streak is the number to watch; the hit rate is a glance.
                text(64, 442, tr("streak"), marker(22, ink::dim, -3));
                text(60, 464, std::to_string(session->combo), stencil(46, session->combo ? ink::acid : ink::faint,
                                                                       session->combo ? SDL_Color{110, 190, 30, 255} : ink::faint));
                {
                    const int judged = session->hits + session->misses;
                    auto rate = body(18, ink::dim);
                    rate.align = Align::Right;
                    text(250, 490, std::to_string(judged ? session->hits * 100 / judged : 100) + "%", rate);
                }
                {
                    const float pop = 1 + .3f * decay(ui - multiplierPopAt, .35);
                    const float spin = 9 + 14 * decay(ui - multiplierPopAt, .35);
                    if (session->multiplier() >= 4)
                        glow(1090, 376, 200 * pop, 200 * pop, alpha(session->powerActive ? ink::power : ink::blood, .45f));
                    sticker(1090, 376, 50 * pop, spin, session->powerActive ? ink::power : ink::blood,
                            "x" + std::to_string(session->multiplier()));
                }
                text(990, 452, "STAR POWER", stencil(17, ink::dim, ink::faint));
                if (const float fill = decay(time - session->lastWhammyGain, .25); fill > 0)
                    glow(1090, 488, 280, 80, alpha(ink::power, .5f * fill)); // the bar is filling from a whammy
                ledMeter(990, 478, 200, 18, 12, float(session->power), session->powerActive, ui);
                if (session->powerActive)
                    text(990, 506, tr("BURNING"), marker(22, ink::power, -2));
                else if (session->power >= .5 && std::fmod(ui, 1.0) < .6)
                    text(990, 506, tr(settings.wiiGuitar ? "hit MINUS !" : "hit X !"), marker(22, ink::acid, -3));
                if (practiceMode) {
                    // Practice cannot fail, so the loop takes the rock meter's place.
                    plate(972, 548, 258, 112);
                    text(992, 564, tr("PRACTICE"), stencil(18, ink::dim, ink::faint));
                    std::string range = practiceList.empty() ? std::string() : sectionName(practiceList[practiceFirst].name);
                    if (practiceLast != practiceFirst && practiceLast < practiceList.size())
                        range += " - " + sectionName(practiceList[practiceLast].name);
                    auto r = body(17, ink::white);
                    r.maxWidth = 220;
                    text(992, 588, range, r);
                    text(992, 616,
                         lastLoopPct < 0 ? tr("loop {}", practiceLoops + 1)
                                         : tr("loop {}   last {}%", practiceLoops + 1, lastLoopPct),
                         marker(22, ink::acid, -2));
                } else {
                    // Rock meter: the tug of war that decides whether the set survives.
                    const bool danger = session->inRed() && !session->noFail;
                    auto label = stencil(18, danger ? ink::blood : ink::dim, danger ? ink::blood : ink::faint);
                    label.align = Align::Center;
                    text(1227, 298, "ROCK", label);
                    rockMeter(1214, 322, 26, 214, float(session->meter), ui, danger);
                    if (session->noFail) {
                        auto safe = marker(18, ink::acid, -4);
                        safe.align = Align::Center;
                        text(1222, 546, tr("no fail"), safe);
                    } else if (danger && std::fmod(ui, .7) < .45) {
                        auto warn = marker(20, ink::blood, -5);
                        warn.align = Align::Center;
                        text(1218, 546, tr("danger!"), warn);
                    }
                    if (danger) // the room goes red as the crowd turns
                        rect(0, 0, W, H, {200, 20, 20, Uint8(10 + 14 * (.5f + .5f * std::sin(float(ui) * 14)))});
                }
                if (session->powerActive) {
                    // Rim light: the stage rig kicks in while star power burns.
                    const float pulse = .6f + .4f * std::sin(float(ui) * 6);
                    glow(0, 360, 620, 1000, alpha(ink::power, .3f * pulse));
                    glow(W, 360, 620, 1000, alpha(ink::power, .3f * pulse));
                }
                if (const float flash = decay(ui - powerFlashAt, .3); flash > 0)
                    rect(0, 0, W, H, {210, 240, 255, Uint8(150 * flash)});
                if (time < runStart) {
                    // Each count lands with a thump, down to the song or the practice loop.
                    const double left = runStart - time;
                    const float beat = float(std::ceil(left) - left); // 0 at the flip, 1 just before
                    const float pop = 1 + .35f * decay(1 - beat, .35);
                    auto s = stencil(150 * pop, ink::chrome, {150, 40, 40, 255});
                    s.align = Align::Center, s.glow = alpha(ink::blood, .85f), s.glowSpread = 1.25f;
                    text(640, 232 - 150 * (pop - 1) * .5f, std::to_string(int(std::ceil(left))), s);
                    auto ready = marker(30, {206, 208, 218, 255}, -3);
                    ready.align = Align::Center;
                    text(640, 430, tr("get ready"), ready);
                }
                if (const int k = session->activeSolo(time); k >= 0) {
                    // The running solo: notes landed so far, as the originals count it.
                    const auto kk = size_t(k);
                    const int judged = session->soloJudged[kk], hit = session->soloHit[kk];
                    auto sc = marker(26, {120, 200, 255, 255}, -2);
                    sc.align = Align::Center, sc.glow = alpha({40, 120, 255, 255}, .6f), sc.glowSpread = 1.2f;
                    text(640, 104,
                         tr("SOLO  {} / {}  {}%", hit, session->soloTotal[kk], judged ? hit * 100 / judged : 100), sc);
                }
                if (calloutAt > 0 && ui - calloutAt < 1.4 && !calloutSub.empty()) {
                    const float t = float((ui - calloutAt) / 1.4);
                    auto sub = marker(30, {255, 220, 90, 255}, -3);
                    sub.align = Align::Center;
                    sub.top = sub.bottom = alpha(sub.top, std::min(1.0f, (1 - t) * 3));
                    text(640, 262 - 30 * t, calloutSub, sub);
                }
                if (calloutAt > 0 && ui - calloutAt < 1.4) {
                    const float t = float((ui - calloutAt) / 1.4);
                    const float pop = 1 + .45f * std::pow(1 - std::min(t * 4, 1.0f), 3.0f);
                    auto s = stencil(52 * pop, ink::acid, {255, 210, 40, 255});
                    s.align = Align::Center, s.glow = alpha(ink::acid, .7f * (1 - t)), s.glowSpread = 1.3f;
                    s.top = alpha(s.top, std::min(1.0f, (1 - t) * 3)), s.bottom = alpha(s.bottom, std::min(1.0f, (1 - t) * 3));
                    text(640, 196 - 30 * t, callout, s);
                }
                // Sits in the corner the vignette darkens most, so it needs to start
                // brighter than ink::faint to stay readable through the grade.
                // The controls reminder is for the first bars only; after that it
                // is one more line of text under the board.
                if (const float show = std::clamp(float(runStart + 12 - time) / 1.5f, 0.0f, 1.0f); show > 0)
                    text(46, 686,
                         tr(settings.wiiGuitar || !settings.gamepad
                                ? "Plus pause    strum with no frets for open notes    {} star power"
                                : "Plus pause    any fret hits open notes    {} star power",
                            // The patched MissionControl sends the guitar's own Minus as X.
                            settings.wiiGuitar && settings.guitar.star == 3 ? std::string(tr("Minus"))
                                                                            : bindingName(settings.controls().star)),
                         body(16, alpha(ink::dim, show)));
                if (screen == Screen::Countdown) {
                    // The frozen board stays visible so the player can see what is coming.
                    rect(0, 0, W, H, {5, 5, 8, 120});
                    const double left = std::max(0.0, 3 - (ui - countdownAt));
                    const float beat = float(std::ceil(left) - left); // 0 at each new number
                    const float pop = 1 + .35f * decay(beat, .35);
                    auto s = stencil(150 * pop, ink::chrome, {150, 40, 40, 255});
                    s.align = Align::Center, s.glow = alpha(ink::blood, .85f), s.glowSpread = 1.25f;
                    text(640, 232 - 150 * (pop - 1) * .5f, std::to_string(std::max(1, int(std::ceil(left)))), s);
                    auto ready = marker(30, {206, 208, 218, 255}, -3);
                    ready.align = Align::Center;
                    text(640, 430, tr("get ready"), ready);
                }
                if (screen == Screen::Paused || screen == Screen::Results) {
                    rect(0, 0, W, H, {5, 5, 8, 238});
                    auto heading = stencil(96, ink::chrome, {116, 122, 138, 255});
                    heading.align = Align::Center, heading.glow = alpha(ink::blood, .8f), heading.glowSpread = 1.2f;
                    const bool failed = session->failed;
                    if (failed)
                        heading.glow = alpha(ink::blood, .95f);
                    text(640, 76, tr(screen == Screen::Paused ? "PAUSED" : failed ? "SONG FAILED" : "SONG COMPLETE"),
                         heading);
                    if (screen == Screen::Results) {
                        const float accuracy = session->state.empty() ? 1 : float(session->hits) / session->state.size();
                        const int stars = starsFor(accuracy, failed);
                        const std::string rank(1, rankFor(accuracy, failed));
                        // Big stamped rank, like a grade scrawled on the CD sleeve.
                        glow(354, 306, 300, 300, alpha(failed ? ink::blood : ink::acid, .3f));
                        auto rankStyle = stencil(190, failed ? SDL_Color{240, 90, 90, 255} : ink::chrome,
                                                 failed ? SDL_Color{120, 20, 20, 255} : SDL_Color{116, 122, 138, 255});
                        rankStyle.align = Align::Center;
                        rankStyle.glow = alpha(failed ? ink::blood : ink::crt, .8f), rankStyle.glowSpread = 1.25f;
                        text(354, 206, rank, rankStyle);
                        auto played = marker(24, {198, 200, 212, 255}, -2);
                        played.align = Align::Center;
                        text(354, 400, tr(session->track->instrument) + "  /  " + tr(difficultyName(session->track->difficulty)),
                             played);
                        if (!failed && session->misses == 0 && session->hits > 0)
                            sticker(470, 336, 40, -12, {255, 196, 40, 255}, "FC");
                        if (!failed && newBest) {
                            glow(1120, 240, 240, 120, alpha(ink::acid, .3f + .15f * std::sin(float(ui) * 6)));
                            tape(1120, 240, 210, 56, 8);
                            auto nb = marker(28, ink::blood, 8);
                            nb.align = Align::Center;
                            text(1120, 222, tr("NEW BEST!"), nb);
                        }
                        if (!failed && previousBest >= 0) {
                            auto was = body(17, ink::dim);
                            was.align = Align::Center;
                            text(1120, 300, tr(newBest ? "was {}" : "best {}", grouped(newBest ? previousBest : std::max(previousBest, 0))),
                                 was);
                        }
                        const std::string value = grouped(int(session->score));
                        const float size = fitSize(value, stencil(84), 440);
                        auto score = stencil(size);
                        score.align = Align::Center;
                        text(840, 200 + (84 - size) * .5f, value, score);
                        auto scoreLabel = stencil(20, ink::dim, ink::faint);
                        scoreLabel.align = Align::Center;
                        text(840, 176, tr("FINAL SCORE"), scoreLabel);
                        for (int i = 0; i < 5; ++i)
                            star(700 + i * 70, 322, 28, (hash01(uint32_t(i) * 7) - .5f) * 16,
                                 i < stars ? SDL_Color{255, 198, 44, 255} : SDL_Color{48, 48, 56, 255}, {14, 14, 18, 255});
                        auto verdict = marker(40, failed ? ink::blood : ink::acid, -4);
                        verdict.align = Align::Center;
                        text(840, 362,
                             tr(failed ? "the crowd is booing"
                                       : accuracy >= .97f ? "flawless!" : accuracy >= .9f ? "shredded it" :
                                         accuracy >= .8f ? "solid set" : accuracy >= .65f ? "not bad" : "keep practicing"),
                             verdict);
                        // Stats scrawled on strips of tape.
                        const std::array<std::pair<std::string, std::string>, 4> stats = {
                            std::pair{std::string(tr("notes hit")), std::to_string(session->hits) + " / " + std::to_string(session->state.size())},
                            {tr("best streak"), std::to_string(session->maxCombo)},
                            // How clean the run was, not just how much of it landed.
                            {tr("perfect / great / good"), std::to_string(session->tierCounts[3]) + " / " +
                                                           std::to_string(session->tierCounts[2]) + " / " +
                                                           std::to_string(session->tierCounts[1])},
                            {tr("accuracy"), std::to_string(int(accuracy * 100)) + "%"}};
                        for (int i = 0; i < 4; ++i) {
                            const float ty = 444 + i * 56, angle = (hash01(uint32_t(i) * 31) - .5f) * 3;
                            tape(840, ty, 520, 50, angle);
                            auto key = marker(24, ink::marker, angle);
                            text(606, ty - 24, stats[i].first, key);
                            auto value = marker(26, {40, 40, 46, 255}, angle);
                            value.align = Align::Right, value.maxWidth = 330;
                            text(1074, ty - 26, stats[i].second, value);
                        }
                    } else {
                        tape(640, 250, 520, 60, -1.2f);
                        auto line = marker(30, ink::marker, -1.2f);
                        line.align = Align::Center, line.maxWidth = 440;
                        text(640, 232, plainTitle(song->name), line);
                        auto held = body(20, ink::dim);
                        held.align = Align::Center;
                        text(640, 312, tr("the amp is still humming"), held);
                    }
                    if (screen == Screen::Paused) {
                        menu(640, 392, 62,
                             {tr("RESUME"), tr(practiceMode ? "RESTART LOOP" : "RESTART"),
                              tr(practiceMode ? "CHANGE SECTIONS" : "CHANGE DIFFICULTY"), tr("QUIT TO SONG LIST")},
                             pauseRow, ui, 460, 32, {audio.error().empty(), true, true, true});
                        hints({{glyphAccept, tr("SELECT")}, {glyphBack, tr("RESUME")}});
                    } else {
                        std::vector<std::string> items = {tr("CONTINUE"), tr("RETRY"), tr("CHANGE DIFFICULTY")};
                        if (offsetTip)
                            items.push_back(offsetTipApplied ? tr("TIMING FIXED")
                                                             : tr("FIX TIMING ({} MS)", (offsetTip > 0 ? "+" : "") +
                                                                                            std::to_string(offsetTip)));
                        menu(354, 478, offsetTip ? 52 : 62, items, resultRow, ui, 400, 30,
                             offsetTip ? std::vector<bool>{true, true, true, !offsetTipApplied} : std::vector<bool>{});
                        if (offsetTip) {
                            auto why = body(17, ink::dim);
                            why.align = Align::Center;
                            text(840, 646,
                                 offsetTipApplied ? tr("audio offset now {} ms", int(settings.audioMs))
                                                  : tr(offsetTip > 0 ? "you hit {} ms late on average"
                                                                     : "you hit {} ms early on average",
                                                       std::abs(offsetTip)),
                                 why);
                        }
                        if (session->soloBonus > 0) {
                            auto sb = body(16, ink::dim);
                            sb.align = Align::Center;
                            text(840, 404, tr("solo bonus +{}", grouped(int(session->soloBonus))), sb);
                        }
                        if (showSections && !resultSections.empty()) {
                            // Section by section: where the song was won and lost.
                            plate(590, 150, 650, 486);
                            text(614, 168, tr("SECTIONS"), stencil(22, ink::dim, ink::faint));
                            const auto &rs = resultSections;
                            size_t weakest = rs.size();
                            double worst = 2;
                            for (size_t i = 0; i < rs.size(); ++i)
                                if (rs[i].total >= 3 && double(rs[i].hit) / rs[i].total < worst)
                                    worst = double(rs[i].hit) / rs[i].total, weakest = i;
                            const int cols = rs.size() > 11 ? 2 : 1;
                            const size_t perCol = std::min<size_t>(11, (rs.size() + size_t(cols) - 1) / size_t(cols));
                            const size_t shown = std::min(rs.size(), perCol * size_t(cols));
                            const float rowH = 36, colW = cols == 2 ? 300 : 600;
                            for (size_t i = 0; i < shown; ++i) {
                                const float x = 612 + float(i / perCol) * 310, y = 206 + float(i % perCol) * rowH;
                                const int pct = rs[i].hit * 100 / rs[i].total;
                                const SDL_Color c = pct >= 90 ? ink::acid : pct >= 70 ? SDL_Color{255, 196, 40, 255} : ink::blood;
                                auto name = body(16, i == weakest ? ink::blood : ink::white);
                                name.maxWidth = colW * .46f;
                                text(x, y, rs[i].name, name);
                                const float bx = x + colW * .48f, bw = colW * .32f;
                                rect(bx, y + 7, bw, 8, {40, 40, 48, 255});
                                rect(bx, y + 7, bw * float(pct) / 100, 8, c);
                                auto p = body(16, c);
                                p.align = Align::Right;
                                text(x + colW - 16, y, std::to_string(pct) + "%", p);
                            }
                            if (shown < rs.size())
                                text(612, 206 + float(perCol) * rowH, tr("+ {} more", rs.size() - shown), body(15, ink::dim));
                            if (weakest < rs.size())
                                text(614, 598, tr("weakest: {}", rs[weakest].name), marker(22, ink::blood, -1));
                        }
                        if (ui - screenChangedAt >= resultsLockout) { // hints appear once presses count
                            if (resultSections.empty())
                                hints({{glyphAccept, tr("SELECT")}, {glyphBack, tr("CONTINUE")}});
                            else
                                hints({{glyphAccept, tr("SELECT")},
                                       {glyphBack, tr("CONTINUE")},
                                       {glyphAlt, tr(showSections ? "SUMMARY" : "SECTIONS")}});
                        }
                    }
                    if (!message.empty()) {
                        auto m = marker(22, messageInk(), -1);
                        m.align = Align::Center;
                        text(640, 644, message, m);
                    }
                }
            }

            // A song or the setlists loading behind the screen. Short loads never
            // show it; a long one says what the game is waiting for.
            if (busy() && now() - busySince > .15) {
                const float in = std::min(1.0f, float(now() - busySince - .15) * 5);
                rect(0, 0, W, H, {0, 0, 0, Uint8(150 * in)});
                rect(0, 318, W, 84, {8, 8, 12, Uint8(235 * in)});
                rect(0, 318, W, 2, alpha(ink::acid, .8f * in));
                rect(0, 400, W, 2, alpha(ink::acid, .8f * in));
                auto label = stencil(40, ink::chrome, {150, 156, 172, 255});
                std::string what = tr("LOADING"), widest;
                if (tiersBuilding.valid()) {
                    // How many charts are read so far, once it is known how many need reading.
                    const size_t total = setlistCount ? setlistCount->total.load() : 0;
                    what = total ? tr("BUILDING THE SETLISTS  {} / {}", std::min(setlistCount->read.load(), total), total)
                                 : tr("BUILDING THE SETLISTS");
                    if (total)
                        widest = tr("BUILDING THE SETLISTS  {} / {}", total, total);
                }
                // Placed by its widest form and the dots beside it, so it stays put while it counts.
                const float left = 640 - measure(widest.empty() ? what : widest, Face::Stencil, 40) / 2;
                label.align = Align::Left;
                text(left, 334, what, label);
                text(left + measure(what, Face::Stencil, 40) + 6, 334, std::string(size_t(ui * 3) % 4, '.'), label);
            }
            // Quick fade whenever the screen changes.
            if (const float fade = decay(ui - screenChangedAt, .22); fade > 0)
                rect(0, 0, W, H, {0, 0, 0, Uint8(210 * fade)});
            // Grade the finished frame before anything reads it back, so a
            // screenshot shows what the player actually sees.
            grade(ui);
            {
                // Frame timing, summed over each second so it can be read off a TV:
                // the average says how heavy frames are, the worst says whether
                // anything hitched. During a song it adds how far the song clock
                // sits from the audio and how hard it is leaning to close the gap.
                static double lastFrame = now(), windowStart = now(), sum = 0, worst = 0, shownAvg = 0, shownWorst = 0;
                static int frames = 0;
                const double t = now(), frameMs = (t - lastFrame) * 1000;
                lastFrame = t, sum += frameMs, worst = std::max(worst, frameMs), ++frames;
                if (t - windowStart >= 1) {
                    shownAvg = sum / frames, shownWorst = worst;
                    sum = worst = 0, frames = 0, windowStart = t;
                }
                if (timing || settings.timingOverlay) {
                    char line[128];
                    int n = std::snprintf(line, sizeof line, "frame avg %.1f  worst %.1f ms", shownAvg, shownWorst);
                    if (session && screen == Screen::Playing)
                        std::snprintf(line + n, sizeof line - size_t(n), "   drift %+.1f ms  rate %.4f", clock.drift * 1000,
                                      clock.rate);
                    const auto style = body(15, shownWorst > 20 ? ink::blood : ink::acid);
                    rect(474, 8, measure(line, Face::Body, 15) + 20, 26, {0, 0, 0, 190});
                    text(484, 12, line, style);
                }
            }
#ifndef __SWITCH__
            // Desktop screenshots of the career screens for development:
            // SWITCH_HERO_OPEN=career|shop|setup [--screenshot FILE.bmp]
            if (const char *open = std::getenv("SWITCH_HERO_OPEN"); open && !smoke) {
                static int frames = 0;
                const std::string o = open;
                if (o == "building") {
                    // The notice while a new Expert career's setlists are dealt
                    // (SWITCH_HERO_OPEN=building), shot once a third of the
                    // charts to read are read. Start without weights.cache.
                    if (frames == 0 && (screen == Screen::Main || screen == Screen::Language)) {
                        screen = Screen::Career, careerSetup = 3, careerBand = career::bandName(careerSeed);
                        tiersForNew = true, busySince = now() - 1;
                        tiersBuilding = std::async(std::launch::async, [job = tiersJob(careerSetup)]() mutable { return job(); });
                    }
                    if (setlistCount && setlistCount->total && setlistCount->read * 3 >= setlistCount->total && !shot.empty()) {
                        screenshot(shot);
                        running = false;
                    }
                }
                if (frames == 0 && (screen == Screen::Main || screen == Screen::Language) &&
                    (o == "band" || o == "bandsetup" || o == "battle" || o == "multi")) {
                    // Band career, battles and band play, for screenshots:
                    // SWITCH_HERO_OPEN=band|bandsetup|battle|multi, SWITCH_HERO_BEATEN=n (rivals beaten),
                    // SWITCH_HERO_MULTI=band|duel|battle, SWITCH_HERO_PLAYERS=2..4, SWITCH_HERO_SONG=part of a title,
                    // SWITCH_HERO_RESULT=win|lose, SWITCH_HERO_FX=lefty|speed|blackout|string (on player one).
                    bandCareer = true;
                    career = career::Career{};
                    career.bandMode = bandCareer;
                    if (o != "bandsetup") {
                        career.tiers = buildTiers(2);
                        career.active = !career.tiers.empty(), career.band = career::bandName(careerSeed + 3);
                        career.difficulty = 2, career.cash = 4200;
                        if (const char *b = std::getenv("SWITCH_HERO_BEATEN")) {
                            for (int r = 0; r < std::atoi(b); ++r)
                                career.beaten.insert(r);
                            for (const auto &t : career.tiers)
                                for (const auto &g : t.songs)
                                    career.recordBand(g, 4);
                        }
                    }
                    careerSetup = o == "bandsetup" ? 2 : -1, careerBand = career::bandName(careerSeed + 3);
                    if (const char *t = std::getenv("SWITCH_HERO_TIER"))
                        careerTier = std::min(size_t(std::atoi(t)), career.tiers.empty() ? 0 : career.tiers.size() - 1);
                    if (const char *r = std::getenv("SWITCH_HERO_ROW"))
                        careerSong = battleRow = size_t(std::atoi(r));
                    if (std::getenv("SWITCH_HERO_BANDMODE"))
                        battleBand = 1;
                    screen = Screen::Career;
                    if (o == "battle") {
                        // Pretend a solo career has met the first rivals too.
                        bandCareer = false;
                        bandSave = career, soloSave = career, soloSave.bandMode = false;
                        screen = Screen::Battle;
                    }
                    if (o == "multi") {
                        const std::string m = std::getenv("SWITCH_HERO_MULTI") ? std::getenv("SWITCH_HERO_MULTI") : "band";
                        multiMode = m == "duel" ? MultiMode::BandDuel : m == "battle" ? MultiMode::Battle : MultiMode::Band;
                        careerRun = multiMode != MultiMode::Battle, battleRun = multiMode == MultiMode::Battle;
                        careerTier = multiMode == MultiMode::BandDuel ? career.tiers.size() - 1 : std::min<size_t>(careerTier, 3);
                        duelRival = multiMode == MultiMode::BandDuel ? career.tiers.back().rival : -1;
                        std::string want = std::getenv("SWITCH_HERO_SONG") ? std::getenv("SWITCH_HERO_SONG") : "";
                        fs::path folder = multiMode == MultiMode::BandDuel ? root / career.tiers.back().duel.folder
                                                                           : root / career.tiers[careerTier].songs[0].folder;
                        for (const auto &e : entries)
                            if (!want.empty() && e.name.find(want) != std::string::npos)
                                folder = e.folder;
                        song = std::make_unique<Song>(loadSong(folder));
                        multiplayer = true;
                        openLobby();
                        const int players = std::getenv("SWITCH_HERO_PLAYERS") ? std::atoi(std::getenv("SWITCH_HERO_PLAYERS")) : 2;
                        for (int p = 0; p < std::clamp(players, 2, 4); ++p) {
                            seats[size_t(p)].joined = true;
                            if (lobbyParts.size() > 1 && p == 1)
                                seats[1].partRow = 1; // the bass, when the song has one
                            seats[size_t(p)].diffRow = nearestDifficulty(*song, lobbyParts[size_t(seats[size_t(p)].partRow)], 2);
                        }
                        // SWITCH_HERO_MIC=Vocals|Harmony 1..3 seats a singer (SWITCH_HERO_MIC_WAV
                        // sings), SWITCH_HERO_AT=seconds starts there, SWITCH_HERO_LOBBY=1
                        // stays in the lobby.
                        if (const char *m = std::getenv("SWITCH_HERO_MIC"))
                            micSeat = vocalPart(m), micSeatDiff = 2;
                        if (!std::getenv("SWITCH_HERO_LOBBY"))
                            startMulti();
                        if (const char *at = std::getenv("SWITCH_HERO_AT"); at && multi) {
                            const double from = std::atof(at);
                            audio.loadAt(*song, from + song->offset, .5);
                            for (auto &p : multi->players)
                                p.startAt(from);
                            for (auto &sg : multi->singers)
                                sg.startAt(from);
                        }
                        if (!std::getenv("SWITCH_HERO_COUNTDOWN") && multi) {
                            audio.pause(false);
                            restartClock();
                            screen = Screen::Playing;
                        }
                    }
                }
                if (o == "multi" && multi && frames > 0) {
                    // Nobody is holding a pad: keep the meters up, and stage what was asked for.
                    for (size_t i = 0; i < multi->size(); ++i)
                        if (!multi->isOut(i))
                            (*multi)[i].meter = std::max((*multi)[i].meter, .55 + .1 * double(i));
                    if (std::getenv("SWITCH_HERO_OUT") && multi->size() > 1)
                        multi->out.resize(multi->size(), 0), multi->out[1] = 1;
                    if (const char *fx = std::getenv("SWITCH_HERO_FX")) {
                        const std::string f = fx;
                        auto &e = seatFx[0];
                        e.kind = f == "lefty" ? duel::Attack::Lefty : f == "speed" ? duel::Attack::Speed
                               : f == "blackout" ? duel::Attack::Blackout : duel::Attack::String;
                        e.from = 0, e.until = 1e9, e.lane = 1, e.presses = 4, seatFrom[0] = duelState ? -1 : 1;
                        seatArmed[1] = 2;
                    }
                    if (duelState)
                        duelState->rivalMeter = std::min(duelState->rivalMeter, .42);
                    if (const char *r = std::getenv("SWITCH_HERO_RESULT"); r && frames == 200 && screen == Screen::Playing) {
                        const bool win = std::string(r) == "win";
                        if (duelState)
                            duelState->rivalMeter = win ? 0 : 1;
                        if (multiMode == MultiMode::Battle)
                            multi->out.resize(multi->size(), 0), multi->out[1] = 1;
                        for (size_t i = 0; i < multi->size(); ++i)
                            (*multi)[i].hits = int((*multi)[i].state.size()) * (9 - int(i)) / 10, (*multi)[i].score = 180000 - 30000 * double(i),
                            (*multi)[i].maxCombo = 240 - 70 * int(i);
                        audio.pause(true);
                        screen = Screen::Results;
                        screenChangedAt = now();
                        finishMulti(!win && multiMode == MultiMode::Band);
                    }
                }
                if (frames == 0 && o == "duel") {
                    // A solo Expert career duel: SWITCH_HERO_OPEN=duel SWITCH_HERO_RIVAL=n.
                    bandCareer = false;
                    career = career::Career{};
                    career.tiers = buildTiers(3);
                    career.active = true, career.difficulty = 3, career.band = career::bandName(careerSeed);
                    const int want = std::getenv("SWITCH_HERO_RIVAL") ? std::atoi(std::getenv("SWITCH_HERO_RIVAL")) : 4;
                    for (size_t t = 0; t < career.tiers.size(); ++t)
                        if (career.tiers[t].rival == want)
                            careerTier = t;
                    const auto &tier = career.tiers[careerTier];
                    song = std::make_unique<Song>(loadSong(root / tier.duel.folder));
                    trackIndex = size_t(std::max(0, findTrack(*song, "Guitar", nearestDifficulty(*song, "Guitar", 3))));
                    careerRun = true, duelRun = true, duelRival = tier.rival, careerSong = tier.songs.size();
                    start();
                    restartClock();
                    screen = Screen::Playing;
                }
                if (o == "duel" && session && frames > 0)
                    session->meter = .7;
                if (o == "vocals" || o == "miccheck" || o == "vocaloptions" || o == "select") {
                    // Vocals, for screenshots and play-throughs with a file as the mic
                    // (SWITCH_HERO_MIC_WAV): SWITCH_HERO_OPEN=vocals, SWITCH_HERO_SONG=part
                    // of a title, SWITCH_HERO_PART=Vocals|Harmony 1..3, SWITCH_HERO_DIFF=0..3,
                    // SWITCH_HERO_AT=seconds into the song. The run's tallies are printed
                    // when it ends; SWITCH_HERO_RESULT=1 takes the screenshot of the results. Frames run at about 60 a second, so the file feed
                    // keeps pace with them. SWITCH_HERO_OPEN=miccheck opens the mic check (with
                    // SWITCH_HERO_AUTOLEVEL=1 running auto-level, and SWITCH_HERO_MIC_WAV_GAIN=dB
                    // making the file quieter), and with SWITCH_HERO_CALIBRATE=1 the mic calibration; vocaloptions opens the
                    // options page SWITCH_HERO_PAGE (the Vocals page, or -1 for the list of
                    // pages) on SWITCH_HERO_ROW; select opens SWITCH_HERO_SONG's instruments on
                    // SWITCH_HERO_ROW.
                    SDL_Delay(15);
                    const int row = std::getenv("SWITCH_HERO_ROW") ? std::atoi(std::getenv("SWITCH_HERO_ROW")) : 0;
                    if (frames == 0 && o == "vocaloptions") {
                        optionsReturn = Screen::Main;
                        optionsPage = std::getenv("SWITCH_HERO_PAGE") ? std::atoi(std::getenv("SWITCH_HERO_PAGE")) : VocalsPage;
                        (optionsPage < 0 ? optionsTop : settingRow) = row;
                        screen = Screen::Settings;
                    } else if (frames == 0 && o == "select") {
                        const std::string want = std::getenv("SWITCH_HERO_SONG") ? std::getenv("SWITCH_HERO_SONG") : "";
                        for (const auto &e : entries)
                            if (!want.empty() && e.name.find(want) != std::string::npos)
                                song = std::make_unique<Song>(loadSong(e.folder));
                        if (song) {
                            openSelect(true);
                            selectStep = 0, partRow = std::clamp(row, 0, int(parts.size()) - 1);
                        }
                    } else if (frames == 0 && o == "miccheck" && std::getenv("SWITCH_HERO_CALIBRATE")) {
                        startCalibration(false, true);
                    } else if (frames == 0 && o == "miccheck") {
                        micCheckReturn = Screen::Settings;
                        screen = Screen::MicCheck;
                    } else if (frames == 1 && o == "miccheck" && std::getenv("SWITCH_HERO_AUTOLEVEL")) {
                        levelQuiet.clear(), levelSung.clear();
                        levelStep = 1, levelStepAt = now();
                    } else if (frames == 0) {
                        const std::string want = std::getenv("SWITCH_HERO_SONG") ? std::getenv("SWITCH_HERO_SONG") : "";
                        for (const auto &e : entries)
                            if (!want.empty() && e.name.find(want) != std::string::npos)
                                song = std::make_unique<Song>(loadSong(e.folder));
                        if (song) {
                            singPart = vocalPart(std::getenv("SWITCH_HERO_PART") ? std::getenv("SWITCH_HERO_PART") : "Vocals");
                            singDifficulty = std::getenv("SWITCH_HERO_DIFF") ? std::atoi(std::getenv("SWITCH_HERO_DIFF")) : 3;
                            start();
                            if (const char *at = std::getenv("SWITCH_HERO_AT"); at && vocal) {
                                const double from = std::atof(at);
                                audio.loadAt(*song, from + song->offset, .5);
                                newRun();
                                vocal->startAt(from);
                                runStart = from;
                                audio.pause(false);
                                restartClock();
                            }
                        }
                    }
                    static bool reported = false;
                    if (reported && std::getenv("SWITCH_HERO_RESULT") && now() - screenChangedAt > 1.5) {
                        screenshot(shot); // the results, once their buttons show
                        running = false;
                    }
                    if (vocal && screen == Screen::Results && !reported) {
                        reported = true;
                        std::cout << "vocals: score " << int(vocal->score) << " accuracy " << vocal->accuracy()
                                  << " on pitch " << (vocal->pitched > 0 ? vocal->onPitch / vocal->pitched : 0) << " ratings";
                        for (int r : vocal->ratings)
                            std::cout << ' ' << r;
                        std::cout << " percussion " << vocal->percussionHit << "/" << vocal->percussionTotal << '\n';
                    }
                }
                if (frames == 0 && o == "menu")
                    screen = Screen::Main, mainRow = std::getenv("SWITCH_HERO_ROW") ? std::atoi(std::getenv("SWITCH_HERO_ROW")) : 1;
                else if (frames == 0 && (screen == Screen::Main || screen == Screen::Language)) {
                    if (o == "setup") {
                        careerSetup = std::getenv("SWITCH_HERO_ROW") ? std::atoi(std::getenv("SWITCH_HERO_ROW")) : 2, careerBand = career::bandName(careerSeed);
                    } else {
                        if (!career.active) {
                            std::vector<career::SetlistSong> pool;
                            for (const auto &e : entries)
                                if (e.error.empty())
                                    pool.push_back({e.folder, e.name, e.artist});
                            career.tiers = career::buildSetlists(pool, career.difficulty);
                            career.active = !career.tiers.empty(), career.band = career::bandName(careerSeed);
                            career.cash = 1850;
                        }
                        careerSetup = -1;
                    }
                    if (const char *t = std::getenv("SWITCH_HERO_TIER"))
                        careerTier = size_t(std::atoi(t));
                    if (const char *r = std::getenv("SWITCH_HERO_ROW"))
                        careerSong = shopRow = size_t(std::atoi(r));
                    screen = o == "shop" ? Screen::Shop : Screen::Career;
                }
                const int at = std::getenv("SWITCH_HERO_FRAMES") ? std::atoi(std::getenv("SWITCH_HERO_FRAMES")) : 120;
                // SWITCH_HERO_SECONDS takes the screenshot that long after the first
                // frame instead, for screens that run on the clock (the mic check).
                static const double opened = now();
                const char *after = std::getenv("SWITCH_HERO_SECONDS");
                if ((after ? (++frames, now() - opened >= std::atof(after)) : ++frames == at) && !shot.empty()) {
                    screenshot(shot);
                    running = false;
                }
            }
#endif
            if (smoke && ++smokeFrames == 360) {
                if (screen != Screen::Playing || session->hits < 2 || !audio.error().empty())
                    throw std::runtime_error("Virtual controller gameplay smoke failed");
                screenshot(shot);
                std::cout << "Smoke: " << session->hits
                          << " notes hit through SDL virtual controller; screenshot " << shot << '\n';
                running = false;
            }
            look::flush(); // the timing overlay is drawn after grade()
            SDL_RenderPresent(renderer);
            for (auto *t : retired)
                SDL_DestroyTexture(t);
            retired.clear();
            previousButtons = buttons;
            for (int i = 0; i < SDL_NUM_SCANCODES; ++i)
                previousKeys[i] = keys[i];
            if (smoke) SDL_Delay(16);
        }
        // Shut down in the reverse order things were created: the console fatals
        // if the process returns with the audio or graphics devices still open.
        stopRefresh = true; // a background card check stops at the next folder
        if (refresh.valid())
            refresh.wait();
        audio.stop();
        if (!smoke)
            try {
                settings.save(config);
            } catch (const std::exception &e) {
                SDL_Log("Switch Hero: %s", e.what());
            }
        if (virtualPad)
            SDL_JoystickClose(virtualPad);
        controller.close();
        mic.close(); // before SDL_Quit, and before the console's audio input goes
        SDL_DestroyTexture(albumArt);
        if (previewTarget)
            SDL_DestroyTexture(previewTarget);
        if (downloadArt)
            SDL_DestroyTexture(downloadArt);
        for (auto *t : retired)
            SDL_DestroyTexture(t);
        video.close(); // its texture belongs to the renderer
        look::shutdown();
        SDL_DestroyRenderer(renderer);
        look::renderer = nullptr;
        SDL_DestroyWindow(window);
        SDL_Quit();
#ifdef __SWITCH__
        romfsExit();
#endif
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Switch Hero: " << e.what() << '\n';
        SDL_Quit();
#ifdef __SWITCH__
        romfsExit();
#endif
        return 1;
    }
}
