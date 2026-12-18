#include "neonmenu.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace nm {
namespace {

using u32 = uint32_t;

// ---- keys (fallbacks for SDKs that lack the VK_GAMEPAD_* names) ----
#ifndef VK_GAMEPAD_A
#define VK_GAMEPAD_A 0xC3
#define VK_GAMEPAD_B 0xC4
#define VK_GAMEPAD_DPAD_UP 0xCB
#define VK_GAMEPAD_DPAD_DOWN 0xCC
#define VK_GAMEPAD_DPAD_LEFT 0xCD
#define VK_GAMEPAD_DPAD_RIGHT 0xCE
#define VK_GAMEPAD_VIEW 0xD0
#endif
// F12 is free of the layers' and ViceMenu's keys (F4 ViceMenu, F1-F3/F7-F9 VIctory, F5-F10 larp/VODKA, F11 Garage, Insert reload).
constexpr DWORD kToggleKey = VK_F12;

// ---- palette (0xRRGGBB) ----
constexpr u32 kNight = 0x0B0620, kPlum = 0x140A33, kPurple = 0x5A1A9A, kPink = 0xFF2E93, kOrange = 0xFF9A3C;
constexpr u32 kCyan = 0x19E6FF, kYellow = 0xFFD23F, kLav = 0xCDBDFF, kWhite = 0xFFFFFF;

// ---- layout, in units of window HEIGHT (x is divided by the aspect ratio when drawn, so nothing is stretched) ----
constexpr float kW = 0.34f, kBan = 0.12f, kSub = 0.038f, kRow = 0.040f, kSkew = 0.012f, kArrowBar = 0.028f;
constexpr int kVis = 10;

// ---- state ----
Menu* g_root = nullptr;
std::vector<Menu*> g_stack;
bool g_open = false, g_toggleReq = false, g_snap = true;
float g_fade = 0.f, g_hl = 0.f;
DWORD g_q[32];
int g_qn = 0;
int g_fTitle = 2, g_fBold = 2, g_fBody = 3;
std::string g_title = "Leonida", g_tagline = "FIRST RESPONSE";
float g_ar = 16.f / 9.f, g_ox = 0.f, g_oy = 0.07f;
int g_frame = 0;

// ---- drawing helpers ----
u32 rgba(u32 rgb, float a) {
    float v = std::clamp(a * g_fade, 0.f, 255.f);
    return (rgb << 8) | static_cast<u32>(v);
}
u32 mix(u32 a, u32 b, float t) {
    auto ch = [&](int s) {
        float x = static_cast<float>((a >> s) & 255) * (1.f - t) + static_cast<float>((b >> s) & 255) * t;
        return static_cast<u32>(x + 0.5f);
    };
    return (ch(16) << 16) | (ch(8) << 8) | ch(0);
}
float FX(float xh) { return g_ox + xh / g_ar - (1.f - g_fade) * 0.03f; }
float FY(float yh) { return g_oy + yh; }

void R(float x, float y, float w, float h, u32 rgb, float a = 255.f) {
    drawRect(FX(x), FY(y), w / g_ar, h, rgba(rgb, a));
}
void Poly(const float (*p)[2], int n, u32 rgb, float a = 255.f) {
    float xy[32];
    for (int i = 0; i < n; ++i) { xy[2 * i] = FX(p[i][0]); xy[2 * i + 1] = FY(p[i][1]); }
    drawPoly(xy, n, rgba(rgb, a));
}
void L(float x1, float y1, float x2, float y2, float w, u32 rgb, float a = 255.f) {
    drawLine(FX(x1), FY(y1), FX(x2), FY(y2), w, rgba(rgb, a));
}
void T(const std::string& s, float x, float y, float size, u32 rgb, float a, int align, int font) {
    drawTextFont(s.c_str(), FX(x), FY(y), size, rgba(rgb, a), align, font);
}
float TW(const std::string& s, float size, int font) { return textWidth(s, size, font); }

void tri(float x, float y, float s, bool right, u32 rgb, float a = 255.f) {
    const float d = right ? s : -s;
    const float p[3][2] = {{x + d, y}, {x, y - s}, {x, y + s}};
    Poly(p, 3, rgb, a);
}
void vtri(float x, float y, float s, bool down, u32 rgb, float a = 255.f) {
    const float d = down ? s : -s;
    const float p[3][2] = {{x, y + d}, {x - s, y}, {x + s, y}};
    Poly(p, 3, rgb, a);
}
// Slanted row: leans "/" on both edges.
void slat(float y, float h, u32 rgb, float a) {
    const float p[4][2] = {{kSkew, y}, {kW, y}, {kW - kSkew, y + h}, {0.f, y + h}};
    Poly(p, 4, rgb, a);
}

void windowMetrics() {
    struct Ctx { int w = 0, h = 0; HWND wnd = nullptr; };
    static Ctx c;
    RECT known;
    if (c.wnd && IsWindowVisible(c.wnd) && GetClientRect(c.wnd, &known) && known.bottom > 0) c.w = known.right, c.h = known.bottom;
    else c = Ctx{}, EnumWindows(
        [](HWND wnd, LPARAM lp) -> BOOL {
            DWORD pid = 0;
            GetWindowThreadProcessId(wnd, &pid);
            if (pid != GetCurrentProcessId() || !IsWindowVisible(wnd)) return TRUE;
            RECT r;
            GetClientRect(wnd, &r);
            auto* ctx = reinterpret_cast<Ctx*>(lp);
            if (static_cast<long long>(r.right) * r.bottom > static_cast<long long>(ctx->w) * ctx->h) {
                ctx->w = r.right;
                ctx->h = r.bottom;
                ctx->wnd = wnd;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&c));
    g_ar = (c.w > 0 && c.h > 0) ? static_cast<float>(c.w) / static_cast<float>(c.h) : 16.f / 9.f;
    // Keep the menu inside a centred 16:9 area so it isn't flung to the far edge of a super-ultrawide screen.
    const float safeW = std::min(1.f, (16.f / 9.f) / g_ar);
    g_ox = (1.f - safeW) / 2.f + 0.06f / g_ar;
}

// ---- the banner: night sky, striped sun, neon grid ----
void banner() {
    const float horizon = kBan * 0.80f;
    constexpr int kStrips = 28;
    for (int i = 0; i < kStrips; ++i) {
        const float t = static_cast<float>(i) / (kStrips - 1);
        u32 c = t < 0.5f ? mix(0x140A3C, kPurple, t / 0.5f) : mix(kPurple, kPink, (t - 0.5f) / 0.5f);
        if (t > 0.85f) c = mix(kPink, kOrange, (t - 0.85f) / 0.15f);
        R(0, horizon * i / kStrips, kW, horizon / kStrips + 0.0006f, c);
    }
    // sun: slabs of a circle, gaps widening toward the horizon
    const float cx = kW * 0.74f, r = kBan * 0.50f;
    float y = horizon - r;
    while (y < horizon) {
        const float bh = r * 0.12f, k = (y - (horizon - r)) / r;
        const float gap = k > 0.35f ? bh * (k - 0.2f) * 1.1f : 0.f;
        const float h = std::min(bh - gap, horizon - y);
        if (h > 0.f) {
            const float yc = y + h * 0.5f, dy = yc - horizon;
            const float dx = std::sqrt(std::max(0.f, r * r - dy * dy));
            R(cx - dx, y, 2.f * dx, h, mix(kYellow, kPink, k));
        }
        y += bh;
    }
    // ground + perspective grid
    R(0, horizon, kW, kBan - horizon, kNight);
    for (int i = 0; i <= 8; ++i) L(kW * 0.5f, horizon, kW * i / 8.f, kBan, 0.0010f, kCyan, 150.f);
    for (int i = 1; i <= 3; ++i) {
        const float t = static_cast<float>(i) / 3.f, yy = horizon + (kBan - horizon) * t * t;
        L(0, yy, kW, yy, 0.0010f, kCyan, 130.f);
    }
    L(0, horizon, kW, horizon, 0.0016f, kCyan, 230.f);
    // title: cyan and pink ghosts under white, for the chromatic neon look
    T(g_title, 0.022f - 0.0016f, 0.016f + 0.0016f, 0.052f, kCyan, 230.f, 0, g_fTitle);
    T(g_title, 0.022f + 0.0016f, 0.016f - 0.0016f, 0.052f, kPink, 230.f, 0, g_fTitle);
    T(g_title, 0.022f, 0.016f, 0.052f, kWhite, 255.f, 0, g_fTitle);
    T(g_tagline, 0.024f, horizon + 0.004f, 0.016f, kCyan, 255.f, 0, g_fBold);
    R(0, kBan - 0.0022f, kW, 0.0022f, kPink);
}

// ---- one row's right-hand control ----
void control(const Item& it, float y, bool selected) {
    const float cy = y + kRow * 0.5f, rx = kW - 0.034f;
    switch (it.kind) {
        case Kind::Check: {
            const float s = 0.0115f;
            const float o[4][2] = {{rx, cy - s}, {rx + s, cy}, {rx, cy + s}, {rx - s, cy}};
            Poly(o, 4, selected ? kWhite : kCyan);
            const float s2 = s - 0.0026f;
            const float in[4][2] = {{rx, cy - s2}, {rx + s2, cy}, {rx, cy + s2}, {rx - s2, cy}};
            Poly(in, 4, kNight);
            if (it.checked) {
                const float s3 = s2 - 0.0020f;
                const float f[4][2] = {{rx, cy - s3}, {rx + s3, cy}, {rx, cy + s3}, {rx - s3, cy}};
                Poly(f, 4, kPink);
            }
            break;
        }
        case Kind::List: {
            if (it.opts.empty()) break;
            const std::string& v = it.opts[static_cast<size_t>(it.sel) % it.opts.size()];
            const float size = 0.0245f, vx = kW - 0.040f;
            T(v, vx, y + (kRow - size * 1.2f) * 0.5f, size, selected ? kWhite : kLav, 255.f, 2, g_fBody);
            if (selected) {
                const float w = TW(v, size, g_fBody);
                tri(vx - w - 0.020f, cy, 0.0075f, false, kCyan);
                tri(vx + 0.012f, cy, 0.0075f, true, kCyan);
            }
            break;
        }
        case Kind::Sub: {
            for (int k = 0; k < 2; ++k) {
                const float x = kW - 0.050f + 0.009f * static_cast<float>(k), a = selected ? 255.f : 170.f;
                L(x, cy - 0.008f, x + 0.008f, cy, 0.0024f, kCyan, a);
                L(x + 0.008f, cy, x, cy + 0.008f, 0.0024f, kCyan, a);
            }
            break;
        }
        default: break;
    }
}

std::vector<std::string> wrap(const std::string& s, float maxW, float size) {
    std::vector<std::string> out;
    std::string cur;
    size_t p = 0;
    while (p <= s.size()) {
        size_t q = s.find(' ', p);
        if (q == std::string::npos) q = s.size();
        const std::string w = s.substr(p, q - p), t = cur.empty() ? w : cur + " " + w;
        if (!cur.empty() && TW(t, size, g_fBody) > maxW) { out.push_back(cur); cur = w; } else cur = t;
        p = q + 1;
    }
    if (!cur.empty()) out.push_back(cur);
    if (out.size() > 3) out.resize(3);
    return out;
}

void draw(float dt) {
    if (++g_frame % 30 == 1) windowMetrics();
    Menu* m = g_stack.back();
    const int n = static_cast<int>(m->items.size());
    const int rows = std::min(n, kVis);

    const float ban = m->compact ? 0.f : kBan;
    if (!m->compact) banner();
    else R(0, -0.0022f, kW, 0.0022f, kPink);

    // subtitle strip with the counter
    R(0, ban, kW, kSub, kNight, 240.f);
    T(m->subtitle, 0.022f, ban + (kSub - 0.021f * 1.2f) * 0.5f, 0.021f, kYellow, 255.f, 0, g_fBold);
    const std::string counter = std::to_string(n ? m->cur + 1 : 0) + " / " + std::to_string(n);
    T(counter, kW - 0.020f, ban + (kSub - 0.021f * 1.2f) * 0.5f, 0.021f, kCyan, 255.f, 2, g_fBold);

    // rows: slats first, then the gliding highlight, then text
    const float y0 = ban + kSub;
    for (int i = 0; i < rows; ++i) slat(y0 + kRow * static_cast<float>(i) + 0.001f, kRow - 0.002f, i % 2 ? kPlum : 0x1B0F42, 225.f);

    const float target = static_cast<float>(m->cur - m->top);
    g_hl = g_snap ? target : g_hl + (target - g_hl) * (1.f - std::exp(-dt * 22.f));
    g_snap = false;
    const float hy = y0 + kRow * g_hl;
    constexpr int kSlices = 16;
    for (int s = 0; s < kSlices; ++s) {
        const float u0 = static_cast<float>(s) / kSlices, u1 = static_cast<float>(s + 1) / kSlices;
        const float w = kW - kSkew, h = kRow - 0.002f, y = hy + 0.001f;
        const float p[4][2] = {{kSkew + u0 * w, y}, {kSkew + u1 * w + 0.0006f, y}, {u1 * w + 0.0006f, y + h}, {u0 * w, y + h}};
        Poly(p, 4, mix(kPink, kOrange, (u0 + u1) * 0.5f), 250.f);
    }
    const float pulse = 190.f + 65.f * std::sin(static_cast<float>(GetTickCount64() % 2000) / 2000.f * 6.2832f);
    L(kSkew, hy + 0.001f, 0.f, hy + kRow - 0.001f, 0.0030f, kCyan, pulse);
    L(0.f, hy + kRow - 0.001f, kW - kSkew, hy + kRow - 0.001f, 0.0016f, kCyan, pulse);

    for (int i = 0; i < rows; ++i) {
        const int idx = m->top + i;
        if (idx >= n) break;
        const Item& it = m->items[static_cast<size_t>(idx)];
        const bool sel = idx == m->cur;
        const float y = y0 + kRow * static_cast<float>(i), size = 0.0245f;
        T(it.label, (sel ? 0.030f : 0.024f), y + (kRow - size * 1.2f) * 0.5f, size, sel ? kWhite : kLav, 255.f, 0, g_fBody);
        control(it, y, sel);
    }

    // scroll arrows strip
    const float yb = y0 + kRow * static_cast<float>(rows);
    const float bar = m->compact && n <= kVis ? 0.f : kArrowBar;
    if (bar > 0.f) {
        R(0, yb, kW, kArrowBar, kNight, 240.f);
        if (m->top > 0) vtri(kW * 0.5f - 0.016f, yb + kArrowBar * 0.5f, 0.0075f, false, kPink);
        if (m->top + kVis < n) vtri(kW * 0.5f + 0.016f, yb + kArrowBar * 0.5f, 0.0075f, true, kPink);
        L(kW * 0.5f - 0.040f, yb + kArrowBar * 0.5f, kW * 0.5f - 0.026f, yb + kArrowBar * 0.5f, 0.0014f, kCyan, 120.f);
        L(kW * 0.5f + 0.026f, yb + kArrowBar * 0.5f, kW * 0.5f + 0.040f, yb + kArrowBar * 0.5f, 0.0014f, kCyan, 120.f);
    }

    // side scroll thumb
    if (n > kVis) {
        const float th = kRow * kVis, tl = th * kVis / n, ty = th * m->top / n;
        R(kW + 0.006f, y0, 0.004f, th, kPlum, 200.f);
        R(kW + 0.006f, y0 + ty, 0.004f, tl, kCyan);
    }

    // description footer
    if (n) {
        const Item& it = m->items[static_cast<size_t>(m->cur)];
        if (!it.desc.empty()) {
            const float size = 0.021f, lh = size * 1.25f;
            static std::string wrapped;
            static std::vector<std::string> lines;
            static float ar = 0.f;
            if (wrapped != it.desc || ar != g_ar) wrapped = it.desc, ar = g_ar, lines = wrap(it.desc, kW - 0.044f, size);
            const float fh = 0.020f + lh * static_cast<float>(lines.size());
            const float yf = yb + bar;
            R(0, yf, kW, fh, kPlum, 235.f);
            R(0, yf, kW, 0.0022f, kPink);
            for (size_t i = 0; i < lines.size(); ++i)
                T(lines[i], 0.022f, yf + 0.011f + lh * static_cast<float>(i), size, kWhite, 255.f, 0, g_fBody);
        }
    }
}

// ---- input ----
void fire(Item& it) { if (it.onChange) it.onChange(it); }

void move(Menu* m, int d) {
    const int n = static_cast<int>(m->items.size());
    if (!n) return;
    m->cur = (m->cur + d + n) % n;
    if (m->cur < m->top) m->top = m->cur;
    if (m->cur >= m->top + kVis) m->top = m->cur - kVis + 1;
}

void handle(DWORD k) {
    Menu* m = g_stack.back();
    Item* it = m->items.empty() ? nullptr : &m->items[static_cast<size_t>(m->cur)];
    auto cycle = [&](int d) {
        if (!it || it->kind != Kind::List || it->opts.empty()) return;
        const int c = static_cast<int>(it->opts.size());
        it->sel = (it->sel + d + c) % c;
        fire(*it);
    };
    switch (k) {
        case VK_UP: case VK_GAMEPAD_DPAD_UP: move(m, -1); break;
        case VK_DOWN: case VK_GAMEPAD_DPAD_DOWN: move(m, 1); break;
        case VK_LEFT: case VK_GAMEPAD_DPAD_LEFT: cycle(-1); break;
        case VK_RIGHT: case VK_GAMEPAD_DPAD_RIGHT: cycle(1); break;
        case VK_RETURN: case VK_GAMEPAD_A:
            if (!it) break;
            if (it->kind == Kind::Check) { it->checked = !it->checked; fire(*it); }
            else if (it->kind == Kind::List) cycle(1);
            else if (it->kind == Kind::Sub && it->sub) { g_stack.push_back(it->sub); g_snap = true; }
            else fire(*it);
            break;
        case VK_BACK: case VK_GAMEPAD_B:
            if (g_stack.size() > 1) { g_stack.pop_back(); g_snap = true; } else g_open = false;
            break;
        default: break;
    }
}

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (isUp) return;
    if ((key == kToggleKey || key == VK_GAMEPAD_VIEW) && !wasDown) { g_toggleReq = true; return; }
    if (g_open && g_qn < 32) g_q[g_qn++] = key;
}

}  // namespace

void init(const char* bannerTitle, const char* tagline) {
    g_title = bannerTitle;
    g_tagline = tagline;
    int f = createFont("Segoe Script", 700, TRUE);
    g_fTitle = f >= 0 ? f : 2;
    keyboardHandlerRegister(onKey);
}

void close() { g_open = false; }
void open(Menu* m) { g_open = true, g_stack.assign(1, m), g_snap = true, g_qn = 0; }
bool isOpen() { return g_open; }
bool isOpen(const Menu* root) { return g_open && !g_stack.empty() && g_stack.front() == root; }

float textWidth(const std::string& s, float size, int font) {
    static std::unordered_map<std::string, float> known;
    static float ar = 0.f;
    if (ar != g_ar || known.size() > 300) known.clear(), ar = g_ar;
    const std::string key = s + '\n' + std::to_string(static_cast<int>(size * 10000.f) * 8 + font);
    const auto it = known.find(key);
    if (it != known.end()) return it->second;
    const float w = getTextWidthFont(s.c_str(), size, font) * g_ar;
    if (w > 0.f) known[key] = w;  // 0 until ViceHook knows the window
    return w;
}

float aspect() {
    static ULONGLONG checked = 0;
    const ULONGLONG now = GetTickCount64();
    if (now - checked > 1000) windowMetrics(), checked = now;
    return g_ar;
}

void shutdown() { keyboardHandlerUnregister(onKey); }

void tick(Menu* root) {
    static ULONGLONG last = GetTickCount64();
    const ULONGLONG now = GetTickCount64();
    const float dt = std::min(0.1f, static_cast<float>(now - last) / 1000.f);
    last = now;

    if (g_toggleReq) {
        g_toggleReq = false;
        g_open = !g_open;
        if (g_open) { g_root = root; g_stack.assign(1, root); g_snap = true; g_qn = 0; }
    }
    if (g_open) {
        blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);  // every frame, it lapses on its own
        for (int i = 0; i < g_qn && g_open; ++i) handle(g_q[i]);
    }
    g_qn = 0;

    g_fade = g_open ? std::min(1.f, g_fade + dt * 7.f) : std::max(0.f, g_fade - dt * 7.f);
    if (g_fade > 0.f && !g_stack.empty()) draw(dt);
}

}  // namespace nm
