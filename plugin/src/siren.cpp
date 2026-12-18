#include "siren.h"

#include "duty.h"
#include "radio.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace siren {
namespace {

constexpr float kPi = 3.14159265f, kLow = 650.f, kHigh = 1450.f;
constexpr Sound kOrder[] = {Sound::Wail, Sound::Yelp, Sound::Wail, Sound::HiLo, Sound::Yelp, Sound::Phaser};
constexpr float kLength[kSounds] = {4.6f, 3.6f, 4.0f, 2.4f};  // seconds, whole sweeps of each
constexpr float kFade = 0.07f;                                // a frame long, so that the next one starts in time
constexpr float kVolumes[] = {0.16f, 0.32f, 0.55f};
const wchar_t* const kFiles[kSounds] = {L"LeonidaFR-siren-wail.wav", L"LeonidaFR-siren-yelp.wav", L"LeonidaFR-siren-hilo.wav", L"LeonidaFR-siren-phaser.wav"};

int g_id = 0, g_next = 0, g_volume = 1;
bool g_on = false, g_burst = false;
Sound g_sound = Sound::Wail;
uint64_t g_endAt = 0;

// Up for RISE of the sweep, then down, evenly to the ear.
float sweep(float t, float period, float rise) {
    const float p = std::fmod(t, period) / period, up = p < rise ? p / rise : (1.f - p) / (1.f - rise);
    return kLow * std::pow(kHigh / kLow, up);
}

float pitch(Sound s, float t) {
    switch (s) {
        case Sound::Wail: return sweep(t, 4.6f, 0.36f);
        case Sound::Yelp: return sweep(t, 0.30f, 0.5f);
        case Sound::HiLo: return std::fmod(t, 1.f) < 0.5f ? 960.f : 720.f;
        default: return sweep(t, 0.06f, 0.5f);
    }
}

}  // namespace

const char* name(Sound s) {
    static const char* const kNames[kSounds] = {"WAIL", "YELP", "HI-LO", "PHASER"};
    return kNames[static_cast<int>(s)];
}

std::vector<int16_t> samples(Sound s) {
    const int n = static_cast<int>(kLength[static_cast<int>(s)] * radio::kRate);
    std::vector<int16_t> pcm;
    pcm.reserve(static_cast<size_t>(n));
    float phase = 0.f, low = 0.f, body = 0.f;
    for (int i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / radio::kRate, left = static_cast<float>(n - i) / radio::kRate;
        phase = std::fmod(phase + pitch(s, t) / radio::kRate, 1.f);
        const float square = std::tanh(5.f * (std::sin(2.f * kPi * phase) + 0.12f));  // the amplifier's near-square wave
        low += 0.50f * (square - low);                                               // the horn: no deep bass, dull top
        body += 0.10f * (low - body);
        const float edge = std::min({1.f, t / 0.01f, left / kFade});
        pcm.push_back(static_cast<int16_t>(std::clamp(0.62f * edge * (low - 0.75f * body), -1.f, 1.f) * 32000.f));
    }
    return pcm;
}

void init() {
    g_volume = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Siren", L"Volume", 1, duty::modsFile(L"LeonidaFR.ini").c_str())), 0, 2);
    for (int i = 0; i < kSounds; ++i)
        if (!radio::write(kFiles[i], samples(static_cast<Sound>(i)))) duty::log("siren: a sound couldn't be written to the temp folder");
}

// The sounds aren't looped: when the game is paused our script stands still, and the siren ends with its sweep.
void tick(bool on, bool burst, uint64_t now) {
    on = on || burst;
    if (on != g_on || burst != g_burst) {
        if (g_id) audioStop(g_id);
        g_id = 0, g_endAt = 0, g_on = on, g_burst = burst;
        if (!on) g_next = 0;
    }
    if (!on || now < g_endAt) return;
    g_sound = burst ? Sound::Phaser : kOrder[g_next++ % static_cast<int>(sizeof(kOrder) / sizeof(kOrder[0]))];
    g_id = radio::play(kFiles[static_cast<int>(g_sound)], kVolumes[g_volume]);
    g_endAt = now + static_cast<uint64_t>(1000.f * (kLength[static_cast<int>(g_sound)] - kFade));
}

Sound current() { return g_sound; }
int volume() { return g_volume; }
void setVolume(int v) {
    g_volume = v;
    if (g_id) audioVolume(g_id, kVolumes[v]);
    WritePrivateProfileStringW(L"Siren", L"Volume", std::to_wstring(v).c_str(), duty::modsFile(L"LeonidaFR.ini").c_str());
}

}  // namespace siren
