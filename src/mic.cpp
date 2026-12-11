#include "mic.hpp"
#include "audio.hpp"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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
    std::atomic<float> gate{-55}, gain{1};
    std::unique_ptr<PitchDetector> detector;
    std::vector<PitchFrame> fresh;
    std::vector<float> boosted;
    std::string name, device, warning;
    MicInput kind = MicInput::Desktop;
    // A capture thread can stop on an error of its own, so these are guarded.
    mutable std::mutex problemMutex;
    std::string error, code;
    std::atomic<bool> stopping{false};
    std::thread worker;

    void fail(const std::string &what, const std::string &number = {}) {
        std::lock_guard<std::mutex> lock(problemMutex);
        error = what, code = number;
    }
    void begin(int rate) {
        detector = std::make_unique<PitchDetector>(rate);
        fresh.reserve(64);
    }
    // From the capture thread: mono samples, the first captured at `time`.
    // The boost goes on first, so everything after it hears the louder signal.
    void push(const float *samples, size_t count, double time) {
        if (boosted.size() < count)
            boosted.resize(count); // grows once, to the capture's block size
        const float g = gain;
        for (size_t i = 0; i < count; ++i)
            boosted[i] = std::clamp(samples[i] * g, -1.0f, 1.0f);
        detector->setGate(gate);
        fresh.clear();
        detector->feed(boosted.data(), count, time, fresh);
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
            fail(SDL_GetError());
            return false;
        }
        sdlRate = have.freq;
        begin(have.freq);
        name = which.empty() ? std::string("default input") : which, kind = MicInput::Desktop;
        SDL_PauseAudioDevice(sdl, 0);
        return true;
    }
    // A WAV file played into the pipeline in real time (SWITCH_HERO_MIC_WAV).
    std::vector<float> file;
    int fileRate = 48000;
    std::atomic<double> fileStart{0};
    std::atomic<bool> fileLoops{true};
    bool openFile(const std::string &path) {
        // SWITCH_HERO_MIC_WAV_GAIN (dB) plays the file quieter or louder, to stand
        // in for a quiet microphone when trying the boost and auto-level.
        const char *level = std::getenv("SWITCH_HERO_MIC_WAV_GAIN");
        const float scale = level ? float(std::pow(10.0, std::atof(level) / 20)) : 1.0f;
        try {
            auto decoder = openDecoder(path);
            fileRate = decoder->rate;
            std::vector<float> block(size_t(4096 * decoder->channels));
            for (size_t got; (got = decoder->read(block.data(), 4096)) > 0;)
                for (size_t i = 0; i < got; ++i) {
                    float sum = 0;
                    for (int c = 0; c < decoder->channels; ++c)
                        sum += block[i * size_t(decoder->channels) + size_t(c)];
                    file.push_back(sum / float(decoder->channels) * scale);
                }
        } catch (const std::exception &e) {
            fail(e.what());
            return false;
        }
        if (file.empty()) {
            fail("empty file");
            return false;
        }
        begin(fileRate);
        name = "file " + fs::path(path).filename().string(), kind = MicInput::Desktop;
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
    // Two ways in, both through the console's audio input service (audin):
    //
    // The headset jack: libnx's audin opens the console's default input,
    // "BuiltInHeadset". On a console it was measured at 48 kHz, two identical
    // channels of 16-bit PCM, with a noise floor near -67 dBFS and speech at
    // -47 to -30.
    //
    // A USB microphone: the service lists each one as "Uac_" and a number
    // that changes every time it is plugged in, and opens it by that name. Its
    // buffers are queued with AppendUacInBuffer, each with the read/write
    // transfer memory that holds its samples (the plain append is refused for
    // USB inputs). One wireless USB microphone was tested: 48 kHz stereo
    // 16-bit, about 25 dB quieter than a headset, which the boost makes up.
    //
    // The device gain cannot be raised past 1 on either, so levels are handled
    // in software: the boost, then the detector's gate.
    static constexpr size_t buffers = 6, bufferBytes = 0x1000; // headset: 1024 frames, about 21 ms each
    std::array<AudioInBuffer, buffers> wave{};
    std::array<void *, buffers> memory{};
    bool audinUp = false;
    static std::string hex(Result rc) {
        char text[16];
        std::snprintf(text, sizeof text, "0x%x", unsigned(rc));
        return text;
    }
    // Moves the calling capture thread beside the input poller on core 1,
    // below it and the mixer but above the loaders, so a chart loading never
    // starves the mic.
    static void captureThread() {
        u64 mask = 0;
        if (R_SUCCEEDED(svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0)) && (mask & BIT(1)))
            svcSetThreadCoreMask(CUR_THREAD_HANDLE, 1, u32(BIT(1)));
        svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2D);
    }
    // Interleaved 16-bit PCM to mono, timed so its last sample is now.
    std::vector<float> mono;
    void takePcm(const int16_t *pcm, size_t frames, int channels, int rate) {
        if (mono.size() < frames)
            mono.resize(frames);
        for (size_t i = 0; i < frames; ++i) {
            float sum = 0;
            for (int c = 0; c < channels; ++c)
                sum += pcm[i * size_t(channels) + size_t(c)];
            mono[i] = sum / (32768.0f * float(channels));
        }
        push(mono.data(), frames, seconds() - double(frames) / rate);
    }
    bool openSwitch(const std::string &device) {
        if (device == "headset")
            return openHeadset(); // as before USB was supported: libnx's own session
        // Which input: the USB inputs the service lists right now, and the choice.
        std::vector<std::string> listed;
        Result rc = smGetService(&manager, "audin:u");
        managerUp = R_SUCCEEDED(rc);
        if (managerUp)
            rc = listInputs(listed);
        if (R_FAILED(rc) && device == "usb") {
            fail("the console's audio input is not available", hex(rc));
            return false;
        }
        const MicChoice choice = chooseMicInput(device, listed);
        if (choice.kind == MicChoice::NoUsb) {
            fail("no USB microphone found: plug it in and turn it on");
            return false;
        }
        if (choice.kind == MicChoice::Usb) {
            if (openUsb(choice.name))
                return true;
            if (device == "usb")
                return false;
            // Automatic tried the USB microphone it found and could not open it:
            // the headset jack instead, and the mic check says why.
            SDL_Log("Switch Hero: %s (%s); trying the headset jack", error.c_str(), code.c_str());
            warning = "The USB microphone would not open, so the headset jack is in use.";
            fail({});
        }
        closeUsb(); // only the manager is open here; libnx opens its own session
        return openHeadset();
    }
    bool openHeadset() {
        if (const Result rc = audinInitialize(); R_FAILED(rc)) {
            fail("the console's audio input is not available", hex(rc));
            return false;
        }
        audinUp = true;
        const int rate = int(audinGetSampleRate()), channels = int(audinGetChannelCount());
        if (audinGetPcmFormat() != PcmFormat_Int16 || rate <= 0 || channels <= 0) {
            fail("unexpected audio input format");
            closeSwitch();
            return false;
        }
        for (size_t i = 0; i < buffers; ++i) {
            memory[i] = memalign(0x1000, bufferBytes);
            if (!memory[i]) {
                fail("out of memory for the microphone");
                closeSwitch();
                return false;
            }
            wave[i] = {};
            wave[i].buffer = memory[i];
            wave[i].buffer_size = bufferBytes;
            wave[i].data_size = bufferBytes;
        }
        if (const Result rc = audinStartAudioIn(); R_FAILED(rc)) {
            fail("the console's audio input would not start", hex(rc));
            closeSwitch();
            return false;
        }
        for (auto &w : wave)
            audinAppendAudioInBuffer(&w);
        begin(rate);
        name = "headset jack", kind = MicInput::Headset;
        worker = std::thread([this, rate, channels] {
            captureThread();
            auto take = [&](AudioInBuffer *b) {
                takePcm(static_cast<const int16_t *>(b->buffer),
                        size_t(b->data_size) / (sizeof(int16_t) * size_t(channels)), channels, rate);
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
        closeUsb();
    }

    // USB, on the service directly: the manager lists and opens inputs, and
    // the opened input takes the buffers. 0x3000 bytes is 64 ms of 48 kHz
    // stereo 16-bit, the smallest whole number of pages that is also a whole
    // number of milliseconds. Three buffers are offered; if the service takes
    // fewer, capture goes on with those.
    static constexpr size_t usbBuffers = 3, usbBytes = 0x3000;
    static constexpr size_t nameLength = 0x100, listedMax = 8;
    struct UsbSlot {
        TransferMemory mem{};
        AudioInBuffer desc{};
        bool queued = false;
    };
    static_assert(offsetof(AudioInBuffer, buffer) == 8 && offsetof(AudioInBuffer, data_size) == 24,
                  "AudioInBuffer is laid out as the service expects");
    Service manager{}, input{};
    Event released{};
    bool managerUp = false, inputUp = false, eventUp = false, usbStarted = false;
    std::array<UsbSlot, usbBuffers> slots{};
    size_t allocated = 0, usable = 0;
    int usbChannels = 2;
    Result listInputs(std::vector<std::string> &out) {
        char names[listedMax][nameLength] = {};
        u32 count = 0;
        const Result rc = serviceDispatchOut(&manager, 4, count, // ListAudioInsAutoFiltered
                                             .buffer_attrs = {SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out},
                                             .buffers = {{names, sizeof names}});
        if (R_SUCCEEDED(rc))
            for (u32 i = 0; i < count && i < listedMax; ++i) {
                names[i][nameLength - 1] = 0;
                out.emplace_back(names[i]);
            }
        return rc;
    }
    // Queues slot i: its descriptor, its tag (the descriptor's address) and
    // its transfer memory, the one handle the USB append takes.
    Result submit(size_t i) {
        UsbSlot &s = slots[i];
        const u64 tag = u64(uintptr_t(&s.desc));
        const Result rc = serviceDispatchIn(&input, 10, tag, // AppendUacInBufferAuto
                                            .buffer_attrs = {SfBufferAttr_HipcAutoSelect | SfBufferAttr_In},
                                            .buffers = {{&s.desc, sizeof s.desc}}, .in_num_handles = 1,
                                            .in_handles = {s.mem.handle});
        if (R_SUCCEEDED(rc))
            s.queued = true;
        return rc;
    }
    bool openUsb(const std::string &listedName) {
        char inName[nameLength] = {}, opened[nameLength] = {};
        std::snprintf(inName, sizeof inName, "%s", listedName.c_str());
        const struct {
            u32 rate;
            u16 channels, reserved;
            u64 aruid;
        } request = {48000, 0, 0, appletGetAppletResourceUserId()};
        struct {
            u32 rate, channels, format, state;
        } format = {};
        Result rc = serviceDispatchInOut(&manager, 3, request, format, // OpenAudioInAuto
                                         .buffer_attrs = {SfBufferAttr_HipcAutoSelect | SfBufferAttr_In,
                                                          SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out},
                                         .buffers = {{inName, nameLength}, {opened, nameLength}},
                                         .in_send_pid = true, .in_num_handles = 1,
                                         .in_handles = {CUR_PROCESS_HANDLE}, .out_num_objects = 1,
                                         .out_objects = &input);
        if (R_FAILED(rc)) {
            fail("the USB microphone would not open", hex(rc));
            return false;
        }
        inputUp = true;
        opened[nameLength - 1] = 0;
        if (std::strncmp(opened, "Uac", 3) != 0 || format.rate != 48000 || (format.channels != 1 && format.channels != 2) ||
            format.format != PcmFormat_Int16) {
            fail("the USB microphone is not 16-bit audio at 48 kHz");
            return false;
        }
        usbChannels = int(format.channels);
        Handle event = INVALID_HANDLE;
        rc = serviceDispatch(&input, 4, .out_handle_attrs = {SfOutHandleAttr_HipcCopy}, // RegisterBufferEvent
                             .out_handles = &event);
        if (R_FAILED(rc)) {
            fail("the USB microphone would not open", hex(rc));
            return false;
        }
        eventLoadRemote(&released, event, true);
        eventUp = true;
        for (size_t i = 0; i < usbBuffers; ++i) {
            UsbSlot &s = slots[i];
            rc = tmemCreate(&s.mem, usbBytes, Perm_Rw);
            if (R_FAILED(rc))
                break;
            ++allocated;
            s.desc = {};
            s.desc.buffer = s.mem.src_addr;
            s.desc.buffer_size = s.desc.data_size = usbBytes;
            armDCacheFlush(s.desc.buffer, usbBytes);
            if (R_FAILED(rc = submit(i)))
                break;
            ++usable;
        }
        if (!usable) {
            fail("the USB microphone would not take its buffers", hex(rc));
            return false;
        }
        if (usable < usbBuffers)
            SDL_Log("Switch Hero: USB microphone took %zu of %zu buffers (%s)", usable, usbBuffers, hex(rc).c_str());
        if (R_FAILED(rc = serviceDispatch(&input, 1))) { // Start
            fail("the USB microphone would not start", hex(rc));
            return false;
        }
        usbStarted = true;
        begin(48000);
        name = "USB microphone", kind = MicInput::Usb;
        worker = std::thread([this] {
            captureThread();
            while (!stopping) {
                Result rc = eventWait(&released, 20'000'000ULL);
                if (R_FAILED(rc) && rc != KERNELRESULT(TimedOut)) {
                    fail("the USB microphone stopped", hex(rc));
                    return;
                }
                u64 tags[usbBuffers] = {};
                u32 count = 0;
                rc = serviceDispatchOut(&input, 9, count, // GetReleasedAudioInBuffersAuto
                                        .buffer_attrs = {SfBufferAttr_HipcAutoSelect | SfBufferAttr_Out},
                                        .buffers = {{tags, sizeof tags}});
                if (R_FAILED(rc) || count > usbBuffers) {
                    fail("the USB microphone stopped", hex(rc));
                    return;
                }
                for (u32 j = 0; j < count; ++j) {
                    size_t i = 0;
                    while (i < usable && u64(uintptr_t(&slots[i].desc)) != tags[j])
                        ++i;
                    if (i == usable || !slots[i].queued) {
                        fail("the USB microphone stopped");
                        return;
                    }
                    UsbSlot &s = slots[i];
                    s.queued = false;
                    armDCacheFlush(s.desc.buffer, usbBytes); // what the service wrote, not stale cache
                    takePcm(static_cast<const int16_t *>(s.desc.buffer), usbBytes / (sizeof(int16_t) * size_t(usbChannels)),
                            usbChannels, 48000);
                    if (R_FAILED(rc = submit(i))) {
                        fail("the USB microphone stopped", hex(rc));
                        return;
                    }
                }
            }
        });
        return true;
    }
    void closeUsb() {
        if (usbStarted)
            serviceDispatch(&input, 2); // Stop
        usbStarted = false;
        if (allocated && inputUp && serviceIsActive(&input)) {
            u8 pending = 0;
            serviceDispatchOut(&input, 14, pending); // FlushAudioInBuffers
        }
        if (inputUp)
            serviceClose(&input);
        inputUp = false;
        if (eventUp)
            eventClose(&released);
        eventUp = false;
        for (size_t i = 0; i < allocated; ++i) {
            tmemClose(&slots[i].mem);
            slots[i] = {};
        }
        allocated = usable = 0;
        if (managerUp)
            serviceClose(&manager);
        managerUp = false;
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
        name.clear(), warning.clear();
    }
};

Microphone::Microphone() : impl(std::make_unique<Impl>()) {}
Microphone::~Microphone() { close(); }
std::vector<std::string> Microphone::devices() {
#ifndef __SWITCH__
    std::vector<std::string> out{""};
    if (!std::getenv("SWITCH_HERO_MIC_WAV"))
        for (int i = 0; i < SDL_GetNumAudioDevices(1); ++i)
            if (const char *n = SDL_GetAudioDeviceName(i, 1))
                out.push_back(n);
    return out;
#else
    return {"", "usb", "headset"};
#endif
}
bool Microphone::open(const std::string &device) {
    if (active() && impl->device == device)
        return true;
    close();
    impl->fail({});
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
MicInput Microphone::kind() const { return impl->kind; }
std::string Microphone::error() const {
    std::lock_guard<std::mutex> lock(impl->problemMutex);
    return impl->error;
}
std::string Microphone::errorCode() const {
    std::lock_guard<std::mutex> lock(impl->problemMutex);
    return impl->code;
}
std::string Microphone::warning() const { return impl->warning; }
void Microphone::setGate(float dbfs) { impl->gate = dbfs; }
void Microphone::setBoost(int db) { impl->gain = boostGain(db); }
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
