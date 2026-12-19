// Colours, shapes, text and the mouse, shared by the menu and everything drawn during play, so they look like one thing.
// Units are window heights; x counts from the middle of the window, so nothing stretches on a wide screen.
#pragma once
#include "main.h"
#include "mouse.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ui {

// 0xRRGGBBAA. Night water, with Vice City's sunset for whatever is on.
constexpr uint32_t kGlass = 0x0B1521E6, kRaised = 0x182636FF, kEdge = 0x34485CFF, kWell = 0x060D15FF, kWhite = 0xFFFFFFFF, kText = 0xDCE7F0FF,
                   kDim = 0x8499ACFF, kPink = 0xFF3D81FF, kPinkDeep = 0x5A1838FF, kCoral = 0xFF8A4CFF, kTeal = 0x2FD9C4FF, kTealDeep = 0x0F4540FF,
                   kAmber = 0xFFC24AFF, kAmberDeep = 0x55401AFF, kRed = 0xFF4D5EFF;
constexpr int kBold = 2, kBody = 3, kLeft = 0, kCentre = 1, kRight = 2;

inline float g_alpha = 1.f;  // of everything drawn, for fading

inline float aspect() {
    static HWND wnd = nullptr;
    static float ar = 16.f / 9.f;
    static ULONGLONG checked = 0;
    const ULONGLONG now = GetTickCount64();
    if (checked && now - checked < 1000) return ar;
    checked = now;
    RECT r{};
    if (!wnd || !IsWindowVisible(wnd) || !GetClientRect(wnd, &r) || r.bottom <= 0) {
        struct Best { HWND wnd; long long area; } best{};
        EnumWindows([](HWND w, LPARAM p) -> BOOL {
            DWORD pid = 0;
            RECT c{};
            GetWindowThreadProcessId(w, &pid);
            if (pid == GetCurrentProcessId() && IsWindowVisible(w) && GetClientRect(w, &c)) {
                Best* const b = reinterpret_cast<Best*>(p);
                if (static_cast<long long>(c.right) * c.bottom > b->area) *b = {w, static_cast<long long>(c.right) * c.bottom};
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&best));
        wnd = best.wnd;
        if (!wnd || !GetClientRect(wnd, &r)) r = {};
    }
    ar = r.right > 0 && r.bottom > 0 ? static_cast<float>(r.right) / static_cast<float>(r.bottom) : 16.f / 9.f;
    return ar;
}
// Half the width of the middle 16:9 of the window, where a super-ultrawide player still looks.
inline float edge() { return std::min(aspect(), 16.f / 9.f) / 2.f - 0.045f; }

inline float X(float x) { return 0.5f + x / aspect(); }
inline uint32_t faded(uint32_t c) { return (c & 0xFFFFFF00u) | static_cast<uint32_t>(static_cast<float>(c & 255u) * g_alpha); }

inline void rect(float x, float y, float w, float h, uint32_t c) { drawRect(X(x), y, w / aspect(), h, faded(c)); }
inline void poly(const float (*p)[2], int n, uint32_t c) {
    float xy[64];
    for (int i = 0; i < n; ++i) xy[2 * i] = X(p[i][0]), xy[2 * i + 1] = p[i][1];
    drawPoly(xy, n, faded(c));
}
inline void round(float x, float y, float w, float h, float r, uint32_t c) {
    constexpr int kSteps = 4;  // per corner
    float p[4 * (kSteps + 1)][2];
    r = std::min(r, std::min(w, h) / 2.f);
    const float mid[4][2] = {{x + w - r, y + r}, {x + w - r, y + h - r}, {x + r, y + h - r}, {x + r, y + r}};
    int n = 0;
    for (int corner = 0; corner < 4; ++corner)
        for (int i = 0; i <= kSteps; ++i, ++n) {
            const float a = 1.570796f * (static_cast<float>(corner) - 1.f + static_cast<float>(i) / kSteps);
            p[n][0] = mid[corner][0] + r * std::cos(a), p[n][1] = mid[corner][1] + r * std::sin(a);
        }
    poly(p, n, c);
}
// FILL has to be solid: the edge lies under it.
inline void box(float x, float y, float w, float h, float r, uint32_t fill, uint32_t line, float thick = 0.0016f) {
    round(x, y, w, h, r, line);
    round(x + thick, y + thick, w - 2.f * thick, h - 2.f * thick, r - thick, fill);
}
// A triangle pointing left (-1) or right (1).
inline void arrow(float x, float y, float size, float way, uint32_t c) {
    const float p[3][2] = {{x + way * size, y}, {x - way * size * 0.6f, y - size}, {x - way * size * 0.6f, y + size}};
    poly(p, 3, c);
}

inline void text(const std::string& s, float x, float y, float size, uint32_t c, int align = kLeft, int font = kBold) {
    drawTextFont(s.c_str(), X(x), y, size, faded(c), align, font);
}
// The middle of its capitals at Y, with DirectWrite's measures of Bahnschrift.
inline void label(const std::string& s, float x, float y, float size, uint32_t c, int align = kLeft, int font = kBold) {
    text(s, x, y - size * 0.644f, size, c, align, font);
}
// Measured once and remembered: measuring is the slow part of drawing.
inline float width(const std::string& s, float size, int font = kBold) {
    static std::unordered_map<std::string, float> known;
    static float ar = 0.f;
    if (ar != aspect() || known.size() > 300) known.clear(), ar = aspect();
    const std::string key = s + '\n' + std::to_string(static_cast<int>(size * 10000.f) * 8 + font);
    const auto it = known.find(key);
    if (it != known.end()) return it->second;
    const float w = getTextWidthFont(s.c_str(), size, font) * aspect();
    if (w > 0.f) known[key] = w;  // 0 until the host knows the window
    return w;
}
inline std::vector<std::string> wrap(const std::string& s, float room, float size, int font) {
    std::vector<std::string> out;
    std::string line;
    for (size_t p = 0; p <= s.size();) {
        const size_t q = std::min(s.find(' ', p), s.size());
        const std::string word = s.substr(p, q - p), longer = line.empty() ? word : line + " " + word;
        if (!line.empty() && width(longer, size, font) > room) out.push_back(line), line = word;
        else line = longer;
        p = q + 1;
    }
    if (!line.empty()) out.push_back(line);
    return out;
}

// The mouse: the cursor where it is free (the menu window sees to that), or a pointer of our own (OURS, to be drawn)
// while the window is open and the layer still holds the cursor. Otherwise not ON.
struct Pointer {
    float x, y;
    bool on, moved, down, click;
    bool back, ours;  // back: a right click
    int wheel;        // notches since the last frame, up is above 0
    bool over(float left, float top, float w, float h) const { return on && x >= left && x < left + w && y >= top && y < top + h; }
};
inline Pointer g_pointer{};
// Once a frame, before anything is drawn.
inline void readPointer() {
    static int32_t wheel = 0;
    static bool right = false;
    VhMouse m{};
    m.size = sizeof(m);
    CURSORINFO cursor{};
    cursor.cbSize = sizeof(cursor);
    RECT clip{};
    const Pointer was = g_pointer;
    const bool known = getMouseState(&m) != FALSE;
    Pointer p{};
    int dx = 0, dy = 0;
    if (known && mouse::moved(&dx, &dy)) {
        const float tall = static_cast<float>(std::max(1, GetSystemMetrics(SM_CYSCREEN))), side = aspect() / 2.f;
        p.on = p.ours = true;
        p.x = std::clamp((was.ours ? was.x : -0.35f) + static_cast<float>(dx) / tall, -side, side);
        p.y = std::clamp((was.ours ? was.y : 0.5f) + static_cast<float>(dy) / tall, 0.f, 0.995f);
    } else if (known && m.inside && GetCursorInfo(&cursor) && (cursor.flags & CURSOR_SHOWING) && GetClipCursor(&clip) && clip.right - clip.left > 64)
        p.on = true, p.x = (m.x - 0.5f) * aspect(), p.y = m.y;
    p.moved = p.on && (std::fabs(p.x - was.x) > 0.001f || std::fabs(p.y - was.y) > 0.001f);
    p.down = p.on && (m.buttons & 1u), p.click = p.down && was.on && !was.down;
    const bool r = p.on && (m.buttons & 2u);
    p.back = r && was.on && !right, right = r;
    if (p.on && was.on) p.wheel = (m.wheel - wheel) / 120;
    if (p.wheel || !p.on || !was.on) wheel = m.wheel;  // a fine wheel's small steps add up
    g_pointer = p;
}

}  // namespace ui
