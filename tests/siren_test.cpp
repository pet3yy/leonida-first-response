// The siren sounds: whole, not clipped, and each with its own sweep. Writes them to the temp folder too.
#define VICEHOOK_BUILDING
#include "../plugin/src/radio.cpp"
#define kPi kPiSiren
#include "../plugin/src/siren.cpp"

#include <cstdlib>
namespace duty { void log(const char* s, ...) { puts(s); } std::wstring modsFile(const wchar_t*) { return L"none.ini"; } }
int g_plays = 0;
VH_API int audioPlay(const wchar_t* p, float, BOOL) { wprintf(L"  %ls\n", wcsrchr(p, L'-')); return ++g_plays; }
VH_API int audioError(char*, int) { return 0; }
VH_API BOOL audioStop(int) { return TRUE; }
VH_API BOOL audioVolume(int, float) { return TRUE; }

int main() {
    for (int c = 0; c < siren::kSounds; ++c) {
        const std::vector<int16_t> s = siren::samples(static_cast<siren::Sound>(c));
        double sum = 0.0, step = 0.0;
        int peak = 0;
        // the pitch in windows of 0.1 s, by counting the zero crossings; how it moves tells the sounds apart
        double last = 0.0, low = 1e9, high = 0.0;
        const size_t w = radio::kRate / 10;
        for (size_t i = 0; i + w < s.size(); i += w) {
            int crossings = 0;
            for (size_t k = i + 1; k < i + w; ++k) crossings += (s[k - 1] < 0) != (s[k] < 0);
            const double hz = crossings * 5.0;
            if (i) step += fabs(hz - last);
            last = hz, low = std::min(low, hz), high = std::max(high, hz);
        }
        for (const int16_t v : s) sum += double(v) * v, peak = std::max(peak, abs(v));
        const double rms = sqrt(sum / s.size());
        printf("%s: %.1f s, %.0f-%.0f Hz, moves %.0f Hz/s, peak %d, rms %.0f\n", siren::name(static_cast<siren::Sound>(c)), double(s.size()) / radio::kRate, low, high,
               step * radio::kRate / s.size(), peak, rms);
        if (peak >= 32000 || rms < 3000 || low < 500.0 || high > 1700.0) return puts("WRONG"), 1;
    }
    siren::init();
    for (uint64_t now = 1000; now < 25000; now += 60) siren::tick(true, false, now);  // 24 s of siren: all four heard, in order
    if (g_plays != 7) return printf("WRONG: %d sounds\n", g_plays), 1;
    siren::tick(true, true, 25000), siren::tick(true, false, 25500);  // a burst starts at once, and the siren goes on after it
    if (g_plays != 9) return printf("WRONG: burst, %d\n", g_plays), 1;
    for (uint64_t now = 26000; now < 40000; now += 60) siren::tick(false, false, now);
    if (g_plays != 9) return puts("WRONG: sounds while off"), 1;
    return puts("siren ok"), 0;
}
