// Writes the radio sounds to the temp folder and checks them: not silent, not clipped, the right length.
#define VICEHOOK_BUILDING
#include "../plugin/src/radio.cpp"

#include <cstdlib>
namespace duty { void log(const char* s, ...) { puts(s); } }
VH_API int audioPlay(const wchar_t*, float, BOOL) { return 1; }
VH_API int audioError(char*, int) { return 0; }

int main() {
    const float want[] = {6.5f, 3.4f, 1.1f};
    for (int c = 0; c < 3; ++c) {
        const std::vector<int16_t> s = radio::samples(static_cast<radio::Clip>(c));
        double sum = 0.0;
        int peak = 0, clipped = 0;
        for (const int16_t v : s) sum += double(v) * v, peak = std::max(peak, abs(v)), clipped += abs(v) >= 32000;
        const double seconds = double(s.size()) / radio::kRate, rms = sqrt(sum / s.size());
        printf("clip %d: %.2f s, peak %d, rms %.0f, clipped %d\n", c, seconds, peak, rms, clipped);
        if (fabs(seconds - want[c]) > 0.3 || rms < 300 || clipped) return puts("WRONG"), 1;
    }
    radio::init();
    return 0;
}
