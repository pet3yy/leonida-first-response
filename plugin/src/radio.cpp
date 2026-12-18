#include "radio.h"

#include "duty.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>

namespace radio {
namespace {

constexpr float kPi = 3.14159265f;
const wchar_t* const kFiles[] = {L"LeonidaFR-radio-call.wav", L"LeonidaFR-radio-talk.wav", L"LeonidaFR-radio-key.wav"};

struct Maker {
    std::vector<float> out;
    std::mt19937 rng{7};
    float low = 0.f, high = 0.f;

    float hiss() {  // noise as a radio passes it on: roughly 300 to 3000 Hz
        const float n = std::uniform_real_distribution<float>(-1.f, 1.f)(rng);
        low += 0.55f * (n - low);
        high += 0.075f * (low - high);
        return low - high;
    }
    void silence(float s) { out.insert(out.end(), static_cast<size_t>(s * kRate), 0.f); }
    void tone(float hz, float s) {
        const int n = static_cast<int>(s * kRate);
        for (int i = 0; i < n; ++i) {
            const float t = static_cast<float>(i) / kRate, edge = std::min({1.f, static_cast<float>(i) / 120.f, static_cast<float>(n - i) / 120.f});
            const float w = std::sin(2.f * kPi * hz * t);
            out.push_back(edge * (0.34f * std::tanh(2.f * w) + 0.04f * hiss()));  // slightly overdriven, as through a small speaker
        }
    }
    void noise(float s, float from, float to) {
        const int n = static_cast<int>(s * kRate);
        for (int i = 0; i < n; ++i) out.push_back(hiss() * (from + (to - from) * static_cast<float>(i) / static_cast<float>(n)));
    }
    void message(float s) {  // key down, the open channel, key up with its squelch
        noise(0.012f, 1.3f, 0.5f), noise(0.05f, 0.55f, 0.1f);
        const int n = static_cast<int>(s * kRate);
        for (int i = 0; i < n; ++i) {
            const float t = static_cast<float>(i) / kRate;
            out.push_back(hiss() * (0.11f + 0.03f * std::sin(2.f * kPi * 0.7f * t)) + 0.008f * std::sin(2.f * kPi * 120.f * t));
        }
        noise(0.16f, 0.75f, 0.6f), noise(0.03f, 0.6f, 0.f);
    }
};

std::wstring path(const wchar_t* name) {
    wchar_t dir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, dir);
    return std::wstring(dir) + name;
}

}  // namespace

bool write(const wchar_t* name, const std::vector<int16_t>& pcm) {
    const uint32_t bytes = static_cast<uint32_t>(pcm.size() * 2), rate = kRate, fmtSize = 16, riff = 36 + bytes, perSecond = kRate * 2;
    const uint16_t kind = 1, channels = 1, block = 2, bits = 16;
    FILE* f = nullptr;
    if (_wfopen_s(&f, path(name).c_str(), L"wb") != 0 || !f) return false;
    fwrite("RIFF", 1, 4, f), fwrite(&riff, 4, 1, f), fwrite("WAVEfmt ", 1, 8, f), fwrite(&fmtSize, 4, 1, f), fwrite(&kind, 2, 1, f), fwrite(&channels, 2, 1, f);
    fwrite(&rate, 4, 1, f), fwrite(&perSecond, 4, 1, f), fwrite(&block, 2, 1, f), fwrite(&bits, 2, 1, f), fwrite("data", 1, 4, f), fwrite(&bytes, 4, 1, f);
    const bool ok = fwrite(pcm.data(), 2, pcm.size(), f) == pcm.size();
    return fclose(f) == 0 && ok;
}

std::vector<int16_t> samples(Clip c) {
    Maker m;
    if (c == Clip::Call) {
        for (int i = 0; i < 3; ++i) m.tone(740.f, 0.11f), m.tone(1180.f, 0.11f);
        m.silence(0.12f);
    }
    m.message(c == Clip::Call ? 5.5f : c == Clip::Talk ? 3.2f : 0.9f);
    std::vector<int16_t> pcm;
    pcm.reserve(m.out.size());
    for (const float s : m.out) pcm.push_back(static_cast<int16_t>(std::clamp(s, -1.f, 1.f) * 32000.f));
    return pcm;
}

void init() {
    for (const Clip c : {Clip::Call, Clip::Talk, Clip::Key})
        if (!write(kFiles[static_cast<int>(c)], samples(c))) duty::log("radio: a sound couldn't be written to the temp folder");
}

void play(Clip c) { play(kFiles[static_cast<int>(c)], 0.55f); }

int play(const wchar_t* name, float volume) {
    if (const int id = audioPlay(path(name).c_str(), volume, FALSE)) return id;
    char why[160] = {};
    audioError(why, sizeof(why));
    duty::log("radio: not played: %s", why);
    return 0;
}

}  // namespace radio
