#pragma once
// The microphone: audio is captured and pitch-tracked on a thread of its own
// (never the render thread), and the frames reach the game through a
// lock-free queue, timed on the same clock as now() in main.cpp (SDL's
// performance counter, in seconds).
//
// Where the audio comes from:
// - Desktop: an SDL capture device, or, for tests, screenshots and automated
//   play-throughs, a WAV file named by SWITCH_HERO_MIC_WAV, fed through the
//   same pipeline in real time.
// - Switch: SDL has no capture there, so the console's audio input service
//   (libnx audin) is used directly. It opens the console's default input:
//   the headset jack or built-in headset. See the notes in mic.cpp.
//
// Each Microphone is one input with one detector, so a second singer later
// is a second Microphone; the game opens one today.
#include "pitch.hpp"
#include <memory>
#include <string>
#include <vector>

namespace fret {
class Microphone {
  public:
    Microphone();
    ~Microphone();
    Microphone(const Microphone &) = delete;
    Microphone &operator=(const Microphone &) = delete;
    // The inputs this platform offers, by name; "" is the default.
    static std::vector<std::string> devices();
    // Starts listening; `device` "" is the default input. False, with error()
    // saying why, when there is nothing to listen to. Opening the one already
    // open does nothing.
    bool open(const std::string &device = "");
    void close();
    bool active() const;
    // What is being listened to, for the mic check screen.
    std::string name() const;
    std::string error() const;
    // The detector's voice gate, dBFS.
    void setGate(float dbfs);
    // Appends the frames detected since the last call, oldest first.
    void drain(std::vector<PitchFrame> &out);
    // Desktop's file feed only: the file's `seconds` mark is now. Called every
    // frame of a song with the song time, the file is heard in step with the
    // song. Never called, the file loops from when it opened, for the mic check.
    void align(double seconds);

    struct Impl;

  private:
    std::unique_ptr<Impl> impl;
};
} // namespace fret
