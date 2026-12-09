#include "mic.hpp"
#include "audio.hpp"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <thread>
#ifdef __SWITCH__
#include <malloc.h>
#include <switch.h>
#endif

namespace fret {
namespace {
double seconds() { return double(SDL_GetPerformanceCounter()) / double(SDL_GetPerformanceFrequency()); }
} // namespace

// Capture threads hand audio to push(); the detector runs right there, and
// its frames wait in a single-producer, single-consumer ring for the game.
struct Microphone::Impl {
    static constexpr size_t capacity = 1024; // ten seconds of frames
    std::array<PitchFrame, capacity> ring{};
    std::atomic<size_t> head{0}, tail{0}; // written by the capture side, read by the game
    std::atomic<float> gate{-55};
    std::unique_ptr<PitchDetector> detector;
    std::vector<PitchFrame> fresh;
    std::string name, error, device;
    std::atomic<bool> stopping{false};
    std::thread worker;

    void begin(int rate) {
        detector = std::make_unique<PitchDetector>(rate);
        fresh.reserve(64);
    }
    // From the capture thread: mono samples, the first captured at `time`.
    void push(const float *samples, size_t count, double time) {
        detector->setGate(gate);
        fresh.clear();
        detector->feed(samples, count, time, fresh);
        for (const auto &f : fresh) {
            const size_t h = head.load(std::memory_order_relaxed);
            if (h - tail.load(std::memory_order_acquire) >= capacity)
                break; // nobody is reading: drop rather than overwrite
            ring[h % capacity] = f;
            head.store(h + 1, std::memory_order_release);
        }
    }
    void drain(std::vector<PitchFrame> &out) {
        size_t t = tail.load(std::memory_order_relaxed);
        const size_t h = head.load(std::memory_order_acquire);
        for (; t != h; ++t)
            out.push_back(ring[t % capacity]);
        tail.store(t, std::memory_order_release);
    }

#ifndef __SWITCH__
    // ---------------------------------------------------------- desktop
    SDL_AudioDeviceID sdl = 0;
    static void captured(void *self, Uint8 *stream, int bytes) {
        auto *impl = static_cast<Impl *>(self);
        const size_t count = size_t(bytes) / sizeof(float);
        // The callback runs as a block finishes: its last sample is now.
        impl->push(reinterpret_cast<const float *>(stream), count, seconds() - double(count) / impl->sdlRate);
    }
    int sdlRate = 48000;
    bool openSdl(const std::string &which) {
        SDL_AudioSpec want{}, have{};
        want.freq = 48000, want.format = AUDIO_F32SYS, want.channels = 1, want.samples = 512;
        want.callback = &Impl::captured, want.userdata = this;
        sdl = SDL_OpenAudioDevice(which.empty() ? nullptr : which.c_str(), 1, &want, &have,
                                  SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
        if (!sdl) {
            error = SDL_GetError();
            return false;
        }
        sdlRate = have.freq;
        begin(have.freq);
        name = which.empty() ? std::string("default input") : which;
        SDL_PauseAudioDevice(sdl, 0);
        return true;
    }
    // A WAV file played into the pipeline in real time (SWITCH_HERO_MIC_WAV).
    std::vector<float> file;
    int fileRate = 48000;
    std::atomic<double> fileStart{0};
    std::atomic<bool> fileLoops{true};
    bool openFile(const std::string &path) {
        try {
            auto decoder = openDecoder(path);
            fileRate = decoder->rate;
            std::vector<float> block(size_t(4096 * decoder->channels));
            for (size_t got; (got = decoder->read(block.data(), 4096)) > 0;)
                for (size_t i = 0; i < got; ++i) {
                    float sum = 0;
                    for (int c = 0; c < decoder->channels; ++c)
                        sum += block[i * size_t(decoder->channels) + size_t(c)];
                    file.push_back(sum / float(decoder->channels));
                }
        } catch (const std::exception &e) {
            error = e.what();
            return false;
        }
        if (file.empty()) {
            error = "empty file";
            return false;
        }
        begin(fileRate);
        name = "file " + fs::path(path).filename().string();
        fileStart = seconds();
        worker = std::thread([this] {
            // Ten milliseconds at a time, at the pace a microphone would deliver
            // them. The file's position follows the anchor align() keeps moving,
            // so it stays in step with the song clock even where that clock runs
            // off the wall clock (SDL's dummy audio driver does, by a few percent).
            const size_t block = size_t(fileRate / 100);
            std::vector<float> chunk(block);
            double fed = 0; // file seconds fed so far
            while (!stopping) {
                const double start = fileStart, target = seconds() - start;
                if (std::abs(target - fed) > .5) // a jump: a song starting, a pause, a restart
                    fed = std::max(0.0, target - .05);
                while (fed + double(block) / fileRate <= target) {
                    for (size_t i = 0; i < block; ++i) {
                        auto at = int64_t(std::llround(fed * fileRate)) + int64_t(i);
                        if (fileLoops && at >= 0)
                            at %= int64_t(file.size());
                        chunk[i] = at >= 0 && at < int64_t(file.size()) ? file[size_t(at)] : 0.0f;
                    }
                    push(chunk.data(), block, start + fed);
                    fed += double(block) / fileRate;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(4));
            }
        });
        return true;
    }
#else
    // ---------------------------------------------------------- Switch
    // libnx's audin opens the console's default input, "BuiltInHeadset": the
    // headset jack (or the console's own headset path). On a console it was
    // measured at 48 kHz, two identical channels of 16-bit PCM, with a noise
    // floor near -67 dBFS; the device gain cannot be raised past 1, so any
    // level handling stays in software (the detector's gate).
    //
    // USB microphones are not reached this way yet: they need the input
    // opened by name through the audin:u service directly. That belongs in
    // openSwitch() alone; nothing else here depends on which input it is.
    static constexpr size_t buffers = 6, bufferBytes = 0x1000; // 1024 frames, about 21 ms each
    std::array<AudioInBuffer, buffers> wave{};
    std::array<void *, buffers> memory{};
    bool audinUp = false;
    bool openSwitch(const std::string &) {
        if (R_FAILED(audinInitialize())) {
            error = "the console's audio input is not available";
            return false;
        }
        audinUp = true;
        const int rate = int(audinGetSampleRate()), channels = int(audinGetChannelCount());
        if (audinGetPcmFormat() != PcmFormat_Int16 || rate <= 0 || channels <= 0) {
            error = "unexpected audio input format";
            closeSwitch();
            return false;
        }
        for (size_t i = 0; i < buffers; ++i) {
            memory[i] = memalign(0x1000, bufferBytes);
            if (!memory[i]) {
                error = "out of memory for the microphone";
                closeSwitch();
                return false;
            }
            wave[i] = {};
            wave[i].buffer = memory[i];
            wave[i].buffer_size = bufferBytes;
            wave[i].data_size = bufferBytes;
        }
        if (R_FAILED(audinStartAudioIn())) {
            error = "the console's audio input would not start";
            closeSwitch();
            return false;
        }
        for (auto &w : wave)
            audinAppendAudioInBuffer(&w);
        begin(rate);
        name = "console input";
        worker = std::thread([this, rate, channels] {
            // Beside the input poller on core 1, below it and the mixer but
            // above the loaders, so a chart loading never starves the mic.
            u64 mask = 0;
            if (R_SUCCEEDED(svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0)) && (mask & BIT(1)))
                svcSetThreadCoreMask(CUR_THREAD_HANDLE, 1, u32(BIT(1)));
            svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2D);
            std::vector<float> mono(bufferBytes / sizeof(int16_t));
            auto take = [&](AudioInBuffer *b) {
                const size_t frames = size_t(b->data_size) / (sizeof(int16_t) * size_t(channels));
                const auto *pcm = static_cast<const int16_t *>(b->buffer);
                for (size_t i = 0; i < frames; ++i) {
                    float sum = 0;
                    for (int c = 0; c < channels; ++c)
                        sum += pcm[i * size_t(channels) + size_t(c)];
                    mono[i] = sum / (32768.0f * float(channels));
                }
                push(mono.data(), frames, seconds() - double(frames) / rate);
                b->data_size = bufferBytes; // the whole buffer again, whatever the last capture filled
                audinAppendAudioInBuffer(b);
            };
            while (!stopping) {
                AudioInBuffer *released = nullptr;
                u32 count = 0;
                if (R_FAILED(audinWaitCaptureFinish(&released, &count, 100'000'000ULL)) || !released)
                    continue;
                take(released);
                // Several may have finished while that one was being read.
                while (R_SUCCEEDED(audinGetReleasedAudioInBuffer(&released, &count)) && count && released)
                    take(released);
            }
        });
        return true;
    }
    void closeSwitch() {
        if (audinUp) {
            audinStopAudioIn();
            audinExit();
            audinUp = false;
        }
        for (auto &m : memory) {
            free(m);
            m = nullptr;
        }
    }
#endif

    void shut() {
        stopping = true;
        if (worker.joinable())
            worker.join();
#ifndef __SWITCH__
        if (sdl)
            SDL_CloseAudioDevice(sdl);
        sdl = 0;
        file.clear();
#else
        closeSwitch();
#endif
        stopping = false;
        detector.reset();
        head = tail = 0;
    }
};

Microphone::Microphone() : impl(std::make_unique<Impl>()) {}
Microphone::~Microphone() { close(); }
std::vector<std::string> Microphone::devices() {
    std::vector<std::string> out{""};
#ifndef __SWITCH__
    if (!std::getenv("SWITCH_HERO_MIC_WAV"))
        for (int i = 0; i < SDL_GetNumAudioDevices(1); ++i)
            if (const char *n = SDL_GetAudioDeviceName(i, 1))
                out.push_back(n);
#endif
    return out;
}
bool Microphone::open(const std::string &device) {
    if (active() && impl->device == device)
        return true;
    close();
    impl->error.clear();
    impl->device = device;
    bool ok = false;
#ifndef __SWITCH__
    if (const char *wav = std::getenv("SWITCH_HERO_MIC_WAV"); wav && *wav)
        ok = impl->openFile(wav);
    else
        ok = impl->openSdl(device);
#else
    ok = impl->openSwitch(device);
#endif
    if (!ok)
        impl->shut();
    return ok;
}
void Microphone::close() {
    if (impl)
        impl->shut();
}
bool Microphone::active() const { return impl->detector != nullptr; }
std::string Microphone::name() const { return impl->name; }
std::string Microphone::error() const { return impl->error; }
void Microphone::setGate(float dbfs) { impl->gate = dbfs; }
void Microphone::drain(std::vector<PitchFrame> &out) {
    if (active())
        impl->drain(out);
}
void Microphone::align(double at) {
#ifndef __SWITCH__
    impl->fileLoops = false;
    impl->fileStart = seconds() - at;
#else
    (void)at;
#endif
}
} // namespace fret
