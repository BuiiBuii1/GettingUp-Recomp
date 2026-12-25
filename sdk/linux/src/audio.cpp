// mixer output through SDL on Linux (PipeWire, PulseAudio or ALSA); audio/xaudio2.cpp is the Windows one
#include <SDL3/SDL.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "audio/audio.h"
#include "core/log.h"

namespace audio {

namespace {

// the console's stereo downmix in the DOLBY image: centre and back pair at -3 dB, no sub
constexpr float kFold = 0.707f;
constexpr uint32_t kFrames = kRate / 100;  // 10 ms

std::atomic<bool> g_surround{false};
std::atomic<bool> g_mono{false};
std::atomic<uint32_t> g_mode{kOutputAuto};
std::atomic<bool> g_mode_changed{false};
std::atomic<bool> g_paused{false};

struct Output {
    std::function<void(float*, uint32_t)> render;
    SDL_AudioStream* stream = nullptr;
    int channels = 2;  // the stream's: 6 with speakers for them, else 2
    std::vector<float> mix, folded;

    // SDL's audio thread asks for what the device takes next
    static void SDLCALL Fill(void* self, SDL_AudioStream* stream, int more, int) {
        Output& o = *static_cast<Output*>(self);
        while (more > 0) {
            o.render(o.mix.data(), kFrames);
            const float* out = o.mix.data();
            if (o.channels == 2) {
                o.Fold();
                out = o.folded.data();
            }
            int bytes = int(kFrames) * o.channels * int(sizeof(float));
            SDL_PutAudioStreamData(stream, out, bytes);
            more -= bytes;
        }
    }

    // source channels: front left and right, centre, sub, back left and right
    void Fold() {
        bool mono = g_mono;
        for (uint32_t i = 0; i < kFrames; i++) {
            const float* s = &mix[i * kChannels];
            float left = s[0] + kFold * (s[2] + s[4]), right = s[1] + kFold * (s[2] + s[5]);
            if (mono) left = right = (left + right) * 0.5f;
            folded[i * 2] = left;
            folded[i * 2 + 1] = right;
        }
    }

    void Close() {
        if (stream) SDL_DestroyAudioStream(stream);
        stream = nullptr;
    }

    bool Open() {
        Close();
        SDL_AudioSpec device{};
        SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &device, nullptr);
        uint32_t mode = g_mode;
        bool speakers = device.channels >= 6;
        g_surround = mode == kOutputSurround || (mode == kOutputAuto && speakers);
        g_mono = mode == kOutputMono;
        channels = g_surround && speakers ? 6 : 2;
        mix.assign(kFrames * kChannels, 0.0f);
        folded.assign(kFrames * 2, 0.0f);
        SDL_AudioSpec spec{SDL_AUDIO_F32, channels, int(kRate)};
        stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, Fill, this);
        if (!stream) return false;
        LOGR("audio: %s output, %d device channels, %s", g_mono ? "mono" : g_surround ? "5.1" : "stereo", device.channels,
             SDL_GetCurrentAudioDriver());
        if (!g_paused) SDL_ResumeAudioStreamDevice(stream);
        return true;
    }
};

// with no device the mix still runs at its rate, so the title's sounds play out and end
void RenderUnheard(Output& o) {
    using clock = std::chrono::steady_clock;
    auto start = clock::now();
    constexpr int kRetry = 500;  // 5 s
    for (int done = 0; done < kRetry;) {
        for (auto due = clock::now() - start; done < kRetry && done * std::chrono::milliseconds(10) < due; done++) o.render(o.mix.data(), kFrames);
        SDL_Delay(2);
    }
}

void Run(Output* o, bool open) {
    bool stopped = g_paused;
    for (;;) {
        if (!open) {
            RenderUnheard(*o);
            open = o->Open();
            stopped = g_paused;
            continue;
        }
        if (g_mode_changed.exchange(false)) {
            open = o->Open();
            continue;
        }
        if (g_paused != stopped) {
            stopped = !stopped;
            if (stopped) SDL_PauseAudioStreamDevice(o->stream);
            else SDL_ResumeAudioStreamDevice(o->stream);
        }
        SDL_Delay(10);
    }
}

}  // namespace

bool IsSurround() { return g_surround; }
bool IsMono() { return g_mono; }

void SetOutputMode(uint32_t mode) {
    if (g_mode.exchange(mode) != mode) g_mode_changed = true;
}
void SetPaused(bool paused) { g_paused = paused; }

void StartOutput(std::function<void(float*, uint32_t)> render) {
    auto* o = new Output;  // to the exit
    o->render = std::move(render);
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "game");
    bool open = SDL_InitSubSystem(SDL_INIT_AUDIO) && o->Open();
    g_mode_changed = false;
    if (!open) {
        LOGE("audio: no sound: %s", SDL_GetError());
        o->mix.assign(kFrames * kChannels, 0.0f);
    }
    std::thread(Run, o, open).detach();
}

}  // namespace audio
