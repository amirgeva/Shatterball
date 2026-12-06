#include "app/audio.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace shatter {
namespace {

constexpr float kTwoPi = 6.28318530718f;

struct Noise {
    uint32_t s = 0x12345678u;
    float next() {
        s = s * 1664525u + 1013904223u;
        return float(s >> 8) / float(1u << 23) - 1.f;
    }
};

// One-pole low-pass filter.
struct LowPass {
    float y = 0.f;
    float operator()(float x, float k) { return y += (x - y) * k; }
};

float semitones(float base, float steps) { return base * std::pow(2.f, steps / 12.f); }

}  // namespace

bool Audio::init() {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        SDL_Log("Audio unavailable: %s", SDL_GetError());
        return false;
    }
    SDL_AudioSpec want{}, have{};
    want.freq = 44100;
    want.format = AUDIO_F32SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = &Audio::callback;
    want.userdata = this;
    device_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!device_) {
        SDL_Log("No audio device: %s", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }
    rate_ = have.freq;
    synthesize();
    voices_.reserve(32);
    SDL_PauseAudioDevice(device_, 0);
    return true;
}

void Audio::shutdown() {
    if (device_) {
        SDL_CloseAudioDevice(device_);
        device_ = 0;
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
}

void Audio::play(Sfx sfx, float volume) {
    if (!device_ || muted_) return;
    SDL_LockAudioDevice(device_);
    if (voices_.size() < 24) voices_.push_back(Voice{int(sfx), 0, volume});
    SDL_UnlockAudioDevice(device_);
}

void SDLCALL Audio::callback(void* user, Uint8* stream, int len) {
    auto* self = static_cast<Audio*>(user);
    float* out = reinterpret_cast<float*>(stream);
    const size_t frames = size_t(len) / sizeof(float);
    std::fill(out, out + frames, 0.f);
    for (size_t v = 0; v < self->voices_.size();) {
        Voice& voice = self->voices_[v];
        const std::vector<float>& snd = self->sounds_[voice.sound];
        const size_t n = std::min(frames, snd.size() - voice.pos);
        for (size_t i = 0; i < n; ++i) out[i] += snd[voice.pos + i] * voice.volume;
        voice.pos += n;
        if (voice.pos >= snd.size()) {
            self->voices_[v] = self->voices_.back();
            self->voices_.pop_back();
        } else {
            ++v;
        }
    }
    // Soft clip so a shower of bricks saturates instead of crackling.
    for (size_t i = 0; i < frames; ++i) out[i] = std::tanh(out[i] * 1.2f) * 0.85f;
}

void Audio::synthesize() {
    const float rate = float(rate_);
    auto make = [&](float seconds) { return std::vector<float>(size_t(seconds * rate)); };
    auto at = [&](Sfx s) -> std::vector<float>& { return sounds_[int(s)]; };
    Noise noise;

    // A plucked tone with a few harmonics, added at `start` seconds.
    auto note = [&](std::vector<float>& s, float start, float freq, float decay, float gain, float h2 = 0.3f,
                    float h3 = 0.12f) {
        for (size_t i = size_t(start * rate); i < s.size(); ++i) {
            const float t = float(i) / rate - start;
            const float ph = kTwoPi * freq * t;
            const float env = std::exp(-t * decay) * std::min(1.f, t * 600.f);
            s[i] += (std::sin(ph) + h2 * std::sin(2.f * ph) + h3 * std::sin(3.f * ph)) * env * gain;
        }
    };

    {  // Paddle: a rounded "bop" that drops in pitch.
        auto& s = at(Sfx::Paddle) = make(0.16f);
        float ph = 0.f;
        for (size_t i = 0; i < s.size(); ++i) {
            const float t = float(i) / rate;
            ph += kTwoPi * (250.f + 170.f * std::exp(-t * 45.f)) / rate;
            const float v = std::sin(ph) + 0.25f * std::sin(2.f * ph) + 0.1f * std::sin(3.f * ph);
            s[i] = v * std::exp(-t * 26.f) * std::min(1.f, t * 900.f) * 0.42f;
        }
    }
    {  // Wall: a soft wooden tick.
        auto& s = at(Sfx::Wall) = make(0.05f);
        for (size_t i = 0; i < s.size(); ++i) {
            const float t = float(i) / rate;
            s[i] = (std::sin(kTwoPi * 1650.f * t) * 0.7f + noise.next() * 0.4f * std::exp(-t * 400.f)) *
                   std::exp(-t * 110.f) * 0.11f;
        }
    }
    {  // Glass: bright, slightly inharmonic chimes up a major pentatonic scale.
        const float steps[kGlassPitches] = {0.f, 2.f, 4.f, 7.f, 9.f, 12.f, 14.f, 16.f};
        for (int n = 0; n < kGlassPitches; ++n) {
            auto& s = sounds_[int(Sfx::Glass0) + n] = make(0.45f);
            const float f = semitones(659.25f, steps[n]);
            for (size_t i = 0; i < s.size(); ++i) {
                const float t = float(i) / rate;
                const float v = std::sin(kTwoPi * f * t) * std::exp(-t * 11.f) +
                                0.45f * std::sin(kTwoPi * f * 2.76f * t) * std::exp(-t * 20.f) +
                                0.22f * std::sin(kTwoPi * f * 5.4f * t) * std::exp(-t * 34.f) +
                                noise.next() * 0.5f * std::exp(-t * 500.f);
                s[i] = v * std::min(1.f, t * 2000.f) * 0.2f;
            }
        }
    }
    auto metal = [&](std::vector<float>& s, float f, const float* ratios, int count, float decay, float knock,
                     float gain) {
        LowPass lp;
        for (size_t i = 0; i < s.size(); ++i) {
            const float t = float(i) / rate;
            float v = 0.f;
            for (int k = 0; k < count; ++k)
                v += std::sin(kTwoPi * f * ratios[k] * t) * std::exp(-t * decay * (1.f + 0.35f * float(k))) /
                     float(k + 1);
            v += lp(noise.next(), 0.3f) * knock * std::exp(-t * 90.f);
            s[i] = v * std::min(1.f, t * 1500.f) * gain;
        }
    };
    {  // Dent: a ringing ping off silver.
        const float r[4] = {1.f, 1.48f, 2.03f, 2.72f};
        metal(at(Sfx::Dent) = make(0.35f), 1180.f, r, 4, 16.f, 1.2f, 0.17f);
    }
    {  // Crunch: silver giving way: a lower ping over a gritty burst.
        const float r[4] = {1.f, 1.52f, 2.11f, 2.9f};
        auto& s = at(Sfx::Crunch) = make(0.4f);
        metal(s, 820.f, r, 4, 14.f, 2.5f, 0.16f);
        LowPass lp;
        for (size_t i = 0; i < s.size(); ++i) {
            const float t = float(i) / rate;
            s[i] += lp(noise.next(), 0.5f) * std::exp(-t * 22.f) * 0.22f;
        }
    }
    {  // Steel: a dull clank.
        const float r[4] = {1.f, 1.59f, 2.14f, 2.83f};
        metal(at(Sfx::Steel) = make(0.25f), 410.f, r, 4, 24.f, 3.f, 0.2f);
    }
    {  // Launch: a quick rising chirp.
        auto& s = at(Sfx::Launch) = make(0.16f);
        float ph = 0.f;
        for (size_t i = 0; i < s.size(); ++i) {
            const float t = float(i) / rate;
            ph += kTwoPi * (330.f + 5200.f * t) / rate;
            s[i] = (std::sin(ph) + 0.2f * std::sin(3.f * ph)) * std::sin(3.14159f * t / 0.16f) * 0.2f;
        }
    }
    {  // Catch: a sticky low "thup".
        auto& s = at(Sfx::Catch) = make(0.18f);
        float ph = 0.f;
        LowPass lp;
        for (size_t i = 0; i < s.size(); ++i) {
            const float t = float(i) / rate;
            ph += kTwoPi * (120.f + 140.f * std::exp(-t * 30.f)) / rate;
            s[i] = (std::sin(ph) * 0.8f + lp(noise.next(), 0.15f) * 1.5f * std::exp(-t * 40.f)) * std::exp(-t * 20.f) *
                   std::min(1.f, t * 800.f) * 0.45f;
        }
    }
    {  // PowerUp: a bright rising arpeggio.
        auto& s = at(Sfx::PowerUp) = make(0.55f);
        const float notes[4] = {523.25f, 659.25f, 783.99f, 1046.5f};
        for (int n = 0; n < 4; ++n) note(s, 0.055f * float(n), notes[n], n == 3 ? 7.f : 14.f, 0.11f, 0.35f, 0.2f);
    }
    {  // PowerDown: a wobbly falling figure.
        auto& s = at(Sfx::PowerDown) = make(0.6f);
        float ph = 0.f;
        for (size_t i = 0; i < s.size(); ++i) {
            const float t = float(i) / rate;
            const float f = 520.f * std::exp(-t * 1.6f) * (1.f + 0.04f * std::sin(kTwoPi * 11.f * t));
            ph += kTwoPi * f / rate;
            const float sq = std::sin(ph) + 0.33f * std::sin(3.f * ph) + 0.2f * std::sin(5.f * ph);
            s[i] = sq * std::exp(-t * 4.f) * std::min(1.f, t * 500.f) * 0.17f;
        }
    }
    {  // Split: three quick blips.
        auto& s = at(Sfx::Split) = make(0.3f);
        const float notes[3] = {1318.5f, 1568.f, 1975.5f};
        for (int n = 0; n < 3; ++n) note(s, 0.045f * float(n), notes[n], 26.f, 0.1f, 0.2f, 0.f);
    }
    {  // LifeLost: a long fall in pitch over a burst of noise.
        auto& s = at(Sfx::LifeLost) = make(1.1f);
        float ph = 0.f;
        LowPass lp;
        for (size_t i = 0; i < s.size(); ++i) {
            const float t = float(i) / rate;
            ph += kTwoPi * (60.f + 840.f * std::exp(-t * 3.2f)) / rate;
            const float tone = std::sin(ph) + 0.3f * std::sin(3.f * ph);
            const float burst = lp(noise.next(), 0.25f) * 2.f * std::exp(-t * 7.f);
            s[i] = (tone * 0.5f * std::exp(-t * 2.4f) + burst) * std::min(1.f, t * 600.f) * 0.32f;
        }
    }
    {  // LevelClear: a quick climbing fanfare that settles on a chord.
        auto& s = at(Sfx::LevelClear) = make(1.6f);
        const float notes[6] = {523.25f, 659.25f, 783.99f, 1046.5f, 783.99f, 1046.5f};
        const float starts[6] = {0.f, 0.09f, 0.18f, 0.27f, 0.42f, 0.5f};
        for (int n = 0; n < 6; ++n) note(s, starts[n], notes[n], n == 5 ? 2.2f : 8.f, 0.1f, 0.35f, 0.15f);
        note(s, 0.5f, 659.25f, 2.2f, 0.06f);
    }
    {  // ExtraLife: a cheerful two-bar jingle.
        auto& s = at(Sfx::ExtraLife) = make(0.9f);
        const float notes[6] = {1046.5f, 1318.5f, 1568.f, 1318.5f, 1568.f, 2093.f};
        for (int n = 0; n < 6; ++n) note(s, 0.075f * float(n), notes[n], n == 5 ? 5.f : 16.f, 0.08f, 0.3f, 0.1f);
    }
    {  // GameOver: a slow falling minor line.
        auto& s = at(Sfx::GameOver) = make(2.f);
        const float notes[4] = {392.f, 311.13f, 261.63f, 196.f};
        for (int n = 0; n < 4; ++n) note(s, 0.32f * float(n), notes[n], n == 3 ? 1.6f : 4.f, 0.13f, 0.45f, 0.25f);
    }
    {  // Victory: a longer fanfare.
        auto& s = at(Sfx::Victory) = make(2.6f);
        const float notes[9] = {523.25f, 659.25f, 783.99f, 1046.5f, 783.99f, 1046.5f, 1318.5f, 1174.7f, 1568.f};
        const float starts[9] = {0.f, 0.1f, 0.2f, 0.3f, 0.5f, 0.6f, 0.7f, 0.9f, 1.05f};
        for (int n = 0; n < 9; ++n) note(s, starts[n], notes[n], n == 8 ? 1.6f : 7.f, 0.1f, 0.35f, 0.15f);
        note(s, 1.05f, 1046.5f, 1.6f, 0.06f);
        note(s, 1.05f, 783.99f, 1.6f, 0.05f);
    }
    {  // Tick: menu navigation.
        auto& s = at(Sfx::Tick) = make(0.035f);
        for (size_t i = 0; i < s.size(); ++i) {
            const float t = float(i) / rate;
            s[i] = std::sin(kTwoPi * 1250.f * t) * std::exp(-t * 140.f) * 0.1f;
        }
    }
    {  // Select: a confirming double blip.
        auto& s = at(Sfx::Select) = make(0.25f);
        note(s, 0.f, 880.f, 22.f, 0.1f, 0.25f, 0.f);
        note(s, 0.06f, 1318.5f, 14.f, 0.1f, 0.25f, 0.f);
    }
}

}  // namespace shatter
