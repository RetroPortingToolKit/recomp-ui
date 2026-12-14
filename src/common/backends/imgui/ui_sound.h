// ui_sound.h -- the launcher's and the in-game menu's sound: small cues made
// by synthesis, no sample files.
//
// Two parts:
//  * Cues (always available, no SDL): ui_sound::emit(Cue, pitch). Drawing code
//    calls it when something happens; with no engine installed it does nothing,
//    so code that only draws (and its tests) needs nothing else.
//  * The engine (only where UI_SOUND_ENGINE is defined before this header, with
//    SDL already included): one SDL audio stream, a handful of voices, a light
//    room around them. It is opened once and kept for the whole process, so a
//    cue that starts in the launcher (PLAY's swell) rings on into the game.
//
// Every note comes from one pentatonic scale, so any run of cues -- a pointer
// sweeping down a list, a gamepad stepping through rows -- is a little tune
// and never a clash. Higher on the screen is higher in pitch.
//
// A title picks its palette in theme_game.ini [sound] (launcher_theme_overrides.h):
// marimba (wood), glass (bells), soft (rounded blips) or none.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace ui_sound {

enum class Cue {
    Hover,   // the pointer reached a new item
    Nav,     // keyboard/gamepad moved to a new item
    Select,  // something was pressed or chosen
    Back,    // backed out of something
    Value,   // a setting's value changed (pitch: up high, down low)
    Error,   // refused
    Open,    // a menu opened
    Close,   // a menu closed
    Play,    // the game is starting
};

using Sink = void (*)(Cue, float pitch);
inline Sink &sink() { static Sink s = nullptr; return s; }
// pitch: 0 (low) .. 1 (high); a cue picks its note from it.
inline void emit(Cue cue, float pitch = 0.5f) {
    if (Sink s = sink()) s(cue, pitch);
}

#if defined(UI_SOUND_ENGINE)

enum class Palette { None, Marimba, Glass, Soft };

inline Palette palette_from_name(const char *name) {
    if (!name || !*name) return Palette::Soft;
    auto is = [&](const char *s) {
        const char *a = name;
        for (; *a && *s; ++a, ++s)
            if ((*a | 0x20) != (*s | 0x20)) return false;
        return !*a && !*s;
    };
    if (is("none") || is("off")) return Palette::None;
    if (is("marimba") || is("wood")) return Palette::Marimba;
    if (is("glass") || is("bells")) return Palette::Glass;
    return Palette::Soft;
}

class Engine {
public:
    // Opens the stream on first use; later calls only change palette/volume.
    // Call it from one thread (the UI's); cue() may come from any.
    bool open(Palette palette, float volume) {
        {
            std::lock_guard<std::mutex> lk(mu_);
            palette_ = palette;
            volume_ = volume < 0.0f ? 0.0f : (volume > 1.0f ? 1.0f : volume);
            if (opened_ || failed_) return opened_;
            if (palette_ == Palette::None) return false;
        }
        // SDL is called without our lock held: SDL runs the audio callback
        // under its own lock, and the callback takes ours, so holding ours
        // across SDL calls could deadlock the two threads. The device starts
        // paused in both SDL 2 and 3, so the room is ready before it runs.
#if SDL_MAJOR_VERSION >= 3
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) { std::lock_guard<std::mutex> lk(mu_); failed_ = true; return false; }
        SDL_AudioSpec spec;
        SDL_zero(spec);
        spec.format = SDL_AUDIO_F32;
        spec.channels = 2;
        spec.freq = 48000;
        SDL_AudioStream *stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                                            &Engine::sdl3_callback, this);
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (!stream) { failed_ = true; return false; }
            stream_ = stream;
            rate_ = 48000.0f;
            reverb_init();
            opened_ = true;
        }
        SDL_ResumeAudioStreamDevice(stream);
#else
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { std::lock_guard<std::mutex> lk(mu_); failed_ = true; return false; }
        SDL_AudioSpec want, have;
        SDL_zero(want);
        want.freq = 48000;
        want.format = AUDIO_F32SYS;
        want.channels = 2;
        want.samples = 512;
        want.callback = &Engine::sdl2_callback;
        want.userdata = this;
        const SDL_AudioDeviceID device = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (!device) { failed_ = true; return false; }
            device_ = device;
            rate_ = (float)have.freq;
            reverb_init();
            opened_ = true;
        }
        SDL_PauseAudioDevice(device, 0);
#endif
        return true;
    }

    // A cue becomes one or more voices; safe from any thread.
    void cue(Cue c, float pitch) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!opened_ || palette_ == Palette::None || volume_ <= 0.0f) return;
        const uint64_t now = clock_;
        pitch = pitch < 0.0f ? 0.0f : (pitch > 1.0f ? 1.0f : pitch);
        switch (c) {
        case Cue::Hover:
        case Cue::Nav: {
            // Ticks under 32 ms apart merge: a fast sweep stays a run of
            // notes, not a buzz.
            if (now - last_tick_ < (uint64_t)(0.032f * rate_)) return;
            last_tick_ = now;
            mallet(note(degree_to_semitone(scale_step(pitch, 10)), 72),
                   c == Cue::Nav ? 0.16f : 0.11f, 0, 0.55f);
            break;
        }
        case Cue::Select:
            mallet(note(0, 72), 0.20f, 0, 1.0f);
            mallet(note(7, 72), 0.17f, ms(55), 1.0f);
            break;
        case Cue::Back:
            mallet(note(7, 72), 0.15f, 0, 0.9f);
            mallet(note(0, 72), 0.14f, ms(55), 0.9f);
            break;
        case Cue::Value: {
            const int step = pitch >= 0.5f ? 4 : 2;
            mallet(note(step, 72), 0.15f, 0, 0.8f);
            mallet(note(pitch >= 0.5f ? 7 : 0, 72), 0.13f, ms(40), 0.8f);
            break;
        }
        case Cue::Error:
            mallet(note(0, 48), 0.24f, 0, 0.35f);
            mallet(note(-1, 48), 0.16f, ms(10), 0.35f);
            break;
        case Cue::Open:
            whoosh(0.30f, 900.0f, 3400.0f, 0.10f);
            mallet(note(7, 72), 0.13f, ms(120), 1.1f);
            break;
        case Cue::Close:
            whoosh(0.26f, 3000.0f, 800.0f, 0.08f);
            mallet(note(0, 72), 0.11f, ms(60), 0.9f);
            break;
        case Cue::Play: {
            // A rising arpeggio over a swelling chord, and air lifting under it.
            static const int arp[] = {0, 4, 7, 12, 16, 19};
            for (int i = 0; i < 6; ++i)
                mallet(note(arp[i], 60), 0.15f + 0.02f * i, ms(58 * i), 1.3f);
            static const int chord[] = {-12, -5, 0, 4};
            for (int i = 0; i < 4; ++i) pad(note(chord[i], 60), 0.085f, ms(40), 2.3f);
            whoosh(1.05f, 500.0f, 5200.0f, 0.12f);
            break;
        }
        }
    }

    bool is_open() const { return opened_; }

    // Fills `frames` stereo frames (interleaved float). The audio callback
    // calls it; a test can too.
    void render(float *out, int frames);

private:
    enum Kind { Mallet, Pad, Whoosh };
    struct Voice {
        Kind kind;
        float freq, amp, dur;   // dur: seconds to silence
        int64_t delay;          // samples before it starts
        float t = 0.0f;         // seconds since start
        float pan = 0.0f;       // -1..1
        float from = 0.0f, to = 0.0f;   // whoosh cutoff sweep (Hz)
        float lp = 0.0f, lp2 = 0.0f;
        float decay = 1.0f;     // mallet: >1 rings longer
        uint32_t noise = 0x1234567u;
    };

    std::mutex mu_;
    std::vector<Voice> voices_;
    Palette palette_ = Palette::Soft;
    float volume_ = 0.5f;
    float rate_ = 48000.0f;
    bool opened_ = false, failed_ = false;
    uint64_t clock_ = 0, last_tick_ = 0;
    uint32_t pan_seed_ = 0x9E3779B9u;
#if SDL_MAJOR_VERSION >= 3
    SDL_AudioStream *stream_ = nullptr;
    std::vector<float> scratch_;
#else
    SDL_AudioDeviceID device_ = 0;
#endif
    // A small room: two feedback combs and an allpass per side.
    std::vector<float> comb_[4];
    size_t comb_pos_[4] = {0, 0, 0, 0};
    std::vector<float> ap_[2];
    size_t ap_pos_[2] = {0, 0};

    int64_t ms(int m) const { return (int64_t)(m * 0.001f * rate_); }

    // Pentatonic (major): 0 2 4 7 9 per octave. `step` counts scale degrees.
    static int degree_to_semitone(int step) {
        static const int k[5] = {0, 2, 4, 7, 9};
        int oct = step >= 0 ? step / 5 : -((-step + 4) / 5);
        int d = step - oct * 5;
        return oct * 12 + k[d];
    }
    static int scale_step(float pitch, int range) {
        return (int)std::lround(pitch * (float)(range - 1));
    }
    // A note `semitones` above MIDI `root` (72 = C5, 60 = C4, 48 = C3).
    static float note(int semitones, int root) {
        return 440.0f * std::pow(2.0f, ((float)(root + semitones) - 69.0f) / 12.0f);
    }
    float next_pan() {
        pan_seed_ ^= pan_seed_ << 13; pan_seed_ ^= pan_seed_ >> 17; pan_seed_ ^= pan_seed_ << 5;
        return ((float)(pan_seed_ & 0xFFFF) / 65535.0f - 0.5f) * 0.5f;
    }

    void mallet(float f, float amp, int64_t delay, float decay) {
        Voice v{};
        v.kind = Mallet; v.freq = f; v.amp = amp; v.delay = delay; v.decay = decay;
        v.dur = (palette_ == Palette::Glass ? 2.2f : 1.2f) * decay;
        v.pan = next_pan();
        push(v);
    }
    void pad(float f, float amp, int64_t delay, float dur) {
        Voice v{};
        v.kind = Pad; v.freq = f; v.amp = amp; v.delay = delay; v.dur = dur;
        v.pan = next_pan() * 2.0f;
        push(v);
    }
    void whoosh(float dur, float from, float to, float amp) {
        Voice v{};
        v.kind = Whoosh; v.dur = dur; v.from = from; v.to = to; v.amp = amp;
        v.noise ^= (uint32_t)clock_;
        push(v);
    }
    void push(const Voice &v) {
        if (voices_.size() >= 48) voices_.erase(voices_.begin());   // oldest goes
        voices_.push_back(v);
    }

    float sample(Voice &v) {
        const float t = v.t;
        const float two_pi = 6.2831853f;
        switch (v.kind) {
        case Mallet: {
            const float d = 1.0f / v.decay;
            const float atk = 1.0f - std::exp(-t * 900.0f);
            float s = 0.0f;
            switch (palette_) {
            case Palette::Marimba:   // wood: fundamental, a 4th partial, a click
                s = std::sin(two_pi * v.freq * t) * std::exp(-t * 7.0f * d) +
                    0.30f * std::sin(two_pi * v.freq * 3.98f * t) * std::exp(-t * 30.0f * d) +
                    0.07f * std::sin(two_pi * v.freq * 9.2f * t) * std::exp(-t * 60.0f * d);
                if (t < 0.004f) s += 0.25f * noise(v) * (1.0f - t / 0.004f);
                break;
            case Palette::Glass:     // bell: inharmonic partials, long ring
                s = std::sin(two_pi * v.freq * t) * std::exp(-t * 3.2f * d) +
                    0.45f * std::sin(two_pi * v.freq * 2.756f * t) * std::exp(-t * 5.5f * d) +
                    0.22f * std::sin(two_pi * v.freq * 5.404f * t) * std::exp(-t * 9.0f * d) +
                    0.08f * std::sin(two_pi * v.freq * 8.93f * t) * std::exp(-t * 15.0f * d);
                break;
            default: {               // soft: a rounded blip
                const float a = 1.0f - std::exp(-t * 180.0f);
                s = a * (std::sin(two_pi * v.freq * t) +
                         0.12f * std::sin(two_pi * v.freq * 2.0f * t)) * std::exp(-t * 11.0f * d);
                break;
            }
            }
            return s * atk * v.amp;
        }
        case Pad: {
            // Three slightly detuned sines: a soft, breathing chord.
            const float attack = 0.55f, release = v.dur - attack;
            // Swell in, then a long fall that reaches silence exactly at dur
            // (no click when the voice is let go).
            const float u = (t - attack) / release;
            const float env = t < attack ? (t / attack) * (t / attack)
                                         : std::exp(-u * 2.8f) * std::max(0.0f, 1.0f - u);
            const float s = std::sin(two_pi * v.freq * t) +
                            0.6f * std::sin(two_pi * v.freq * 1.0035f * t + 1.3f) +
                            0.6f * std::sin(two_pi * v.freq * 0.9968f * t + 2.1f);
            return s * env * v.amp * 0.45f;
        }
        case Whoosh: {
            // Noise through a sweeping two-pole low-pass: air moving.
            const float u = t / v.dur;
            const float cutoff = v.from * std::pow(v.to / v.from, u);
            const float k = 1.0f - std::exp(-two_pi * cutoff / rate_);
            v.lp += (noise(v) - v.lp) * k;
            v.lp2 += (v.lp - v.lp2) * k;   // noise keeps these away from denormals
            const float env = std::sin(3.14159265f * std::min(u, 1.0f));
            return v.lp2 * env * env * v.amp * 2.2f;
        }
        }
        return 0.0f;
    }

    static float noise(Voice &v) {
        v.noise ^= v.noise << 13; v.noise ^= v.noise >> 17; v.noise ^= v.noise << 5;
        return (float)(v.noise & 0xFFFF) / 32767.5f - 1.0f;
    }

    void reverb_init() {
        const float scale = rate_ / 48000.0f;
        const int lens[4] = {1687, 2111, 1733, 2179};   // left pair, right pair
        for (int i = 0; i < 4; ++i) comb_[i].assign((size_t)(lens[i] * scale), 0.0f);
        ap_[0].assign((size_t)(347 * scale), 0.0f);
        ap_[1].assign((size_t)(373 * scale), 0.0f);
    }

    float comb(int i, float in) {
        std::vector<float> &b = comb_[i];
        const float out = b[comb_pos_[i]];
        // Flush the tail to zero: decaying feedback would otherwise sink into
        // denormal floats, which x86 handles slowly, on the audio thread.
        const float next = in + out * 0.46f;
        b[comb_pos_[i]] = std::fabs(next) < 1e-12f ? 0.0f : next;
        if (++comb_pos_[i] >= b.size()) comb_pos_[i] = 0;
        return out;
    }
    float allpass(int i, float in) {
        std::vector<float> &b = ap_[i];
        const float buf = b[ap_pos_[i]];
        const float out = -in + buf;
        const float next = in + buf * 0.5f;
        b[ap_pos_[i]] = std::fabs(next) < 1e-12f ? 0.0f : next;
        if (++ap_pos_[i] >= b.size()) ap_pos_[i] = 0;
        return out;
    }

    void render_locked(float *out, int frames) {
        if (!opened_ || comb_[0].empty() || ap_[0].empty()) {   // not ready: silence
            std::memset(out, 0, sizeof(float) * 2 * (size_t)(frames > 0 ? frames : 0));
            return;
        }
        const float dt = 1.0f / rate_;
        const float master = volume_ * 0.9f;
        for (int n = 0; n < frames; ++n) {
            float l = 0.0f, r = 0.0f;
            for (Voice &v : voices_) {
                if (v.delay > 0) { --v.delay; continue; }
                const float s = sample(v);
                l += s * (1.0f - v.pan) * 0.5f * 1.4f;
                r += s * (1.0f + v.pan) * 0.5f * 1.4f;
                v.t += dt;
            }
            // The room: a little of everything, mostly the high notes' tails.
            const float in = (l + r) * 0.5f;
            const float wl = allpass(0, comb(0, in) + comb(1, in));
            const float wr = allpass(1, comb(2, in) + comb(3, in));
            l += wl * 0.16f;
            r += wr * 0.16f;
            out[n * 2] = std::tanh(l * 1.15f) * master;
            out[n * 2 + 1] = std::tanh(r * 1.15f) * master;
            ++clock_;
        }
        // Voices that have finished leave.
        voices_.erase(std::remove_if(voices_.begin(), voices_.end(),
                                     [](const Voice &v) { return v.delay <= 0 && v.t > v.dur; }),
                      voices_.end());
    }

#if SDL_MAJOR_VERSION >= 3
    static void SDLCALL sdl3_callback(void *user, SDL_AudioStream *stream, int additional, int) {
        Engine *e = (Engine *)user;
        const int frames = additional / (int)(sizeof(float) * 2);
        if (frames <= 0) return;
        e->scratch_.resize((size_t)frames * 2);
        e->render(e->scratch_.data(), frames);
        SDL_PutAudioStreamData(stream, e->scratch_.data(), frames * (int)sizeof(float) * 2);
    }
#else
    static void SDLCALL sdl2_callback(void *user, Uint8 *stream, int len) {
        Engine *e = (Engine *)user;
        e->render((float *)stream, len / (int)(sizeof(float) * 2));
    }
#endif
};

inline void Engine::render(float *out, int frames) {
    std::lock_guard<std::mutex> lk(mu_);
    render_locked(out, frames);
}

// One engine for the process. Deliberately never destroyed: the host shuts SDL
// down before static destructors would run.
inline Engine &engine() { static Engine *e = new Engine(); return *e; }

// Routes emit() to the engine. Hover and Nav carry a pitch; the engine turns
// it into a scale degree itself.
inline void install(Palette palette, float volume) {
    engine().open(palette, volume);
    sink() = [](Cue c, float pitch) { engine().cue(c, pitch); };
}

#endif  // UI_SOUND_ENGINE

}  // namespace ui_sound
