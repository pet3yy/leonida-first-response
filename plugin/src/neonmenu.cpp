#include "neonmenu.h"

#include "ui.h"

#include <algorithm>
#include <cmath>

namespace nm {
namespace {

using namespace ui;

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
// F12 is free of the layers' and the other menus' keys (F4 Kerosene, F1-F3/F7-F9 VIctory, F5-F10 larp/VODKA, Insert VISE).
constexpr DWORD kToggleKey = VK_F12;

constexpr int kVisible = 8;  // rows, and choices of a list beside them
constexpr float kRow = 0.043f, kSize = 0.0215f;

std::vector<Menu*> g_tabs, g_stack;  // the stack starts with a tab, or with the menu of open()
size_t g_tab = 0;
bool g_window = false, g_onTabs = false;  // the cursor is on the tabs: up from the first row
bool g_open = false, g_toggleReq = false, g_snap = true;
float g_glow = 0.f;  // the highlight's row, gliding
DWORD g_q[32];
int g_qn = 0;
std::string g_status;
bool g_onDuty = false;

void fire(Item& it) { if (it.onChange) it.onChange(it); }
void toTab(size_t i) { g_tab = i, g_stack.assign(1, g_tabs[i]), g_snap = true; }
void turnTab(int d) { if (g_window) toTab((g_tab + g_tabs.size() + static_cast<size_t>(d)) % g_tabs.size()); }
void scroll(Menu* m) { m->top = std::clamp(m->top, std::max(0, m->cur - kVisible + 1), m->cur); }

void handle(DWORD k) {
    Menu* const m = g_stack.back();
    const int n = static_cast<int>(m->items.size());
    Item* const it = n && !g_onTabs ? &m->items[static_cast<size_t>(m->cur)] : nullptr;
    const auto cycle = [&](int d) {
        if (!it || it->kind != Kind::List) return turnTab(d);
        if (it->opts.empty()) return;
        const int c = static_cast<int>(it->opts.size());
        it->sel = (it->sel + d + c) % c;
        fire(*it);
    };
    const auto move = [&](int d) {
        const int places = n + (g_window ? 1 : 0);  // the tabs are one more place, above the first row
        if (!places) return;
        const int at = ((g_onTabs ? n : m->cur) + d + places) % places;
        g_onTabs = at == n;
        if (!g_onTabs) g_snap = g_snap || std::abs(at - m->cur) > 1, m->cur = at, scroll(m);
    };
    switch (k) {
        case VK_UP: case VK_GAMEPAD_DPAD_UP: move(-1); break;
        case VK_DOWN: case VK_GAMEPAD_DPAD_DOWN: move(1); break;
        case VK_LEFT: case VK_GAMEPAD_DPAD_LEFT: cycle(-1); break;
        case VK_RIGHT: case VK_GAMEPAD_DPAD_RIGHT: cycle(1); break;
        case 'Q': turnTab(-1); break;
        case 'E': turnTab(1); break;
        case VK_RETURN: case VK_GAMEPAD_A:
            if (g_onTabs) { g_onTabs = false; break; }
            if (!it) break;
            if (it->kind == Kind::Check) it->checked = !it->checked, fire(*it);
            else if (it->kind == Kind::List) cycle(1);
            else if (it->kind == Kind::Sub && it->sub) g_stack.push_back(it->sub), g_snap = true;
            else fire(*it);
            break;
        case VK_BACK: case VK_GAMEPAD_B:
            if (g_stack.size() > 1) g_stack.pop_back(), g_snap = true;
            else g_open = false;
            break;
        default: break;
    }
}

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (isUp) return;
    if (key == kToggleKey || key == VK_GAMEPAD_VIEW) { if (!wasDown) g_toggleReq = true; return; }
    if (g_open && g_qn < 32) g_q[g_qn++] = key;
}

// What the mouse did, carried out after drawing: the callbacks may change what is being drawn.
DWORD g_clicked;
int g_chosen;  // of the list beside the rows, -1 none

void toggle(float right, float cy, bool on) {
    round(right - 0.034f, cy - 0.009f, 0.034f, 0.018f, 0.009f, on ? kTeal : kWell);
    round(right - (on ? 0.0165f : 0.0325f), cy - 0.0075f, 0.015f, 0.015f, 0.0075f, on ? kWhite : kDim);
}

const std::string& choice(const Item& it) { return it.opts[static_cast<size_t>(it.sel) % it.opts.size()]; }
// Where the arrow to the choice before is, on a chosen list row that ends at RIGHT.
float backArrow(const Item& it, float right) { return right - 0.022f - width(choice(it), 0.0195f, kBody); }

void rows(Menu* m, float x, float y, float w, float dt) {
    const int n = static_cast<int>(m->items.size()), shown = std::min(n, kVisible);
    if (g_pointer.over(x, y, w, kRow * static_cast<float>(shown)) && (g_pointer.moved || g_pointer.click)) {
        m->cur = m->top + std::min(shown - 1, static_cast<int>((g_pointer.y - y) / kRow)), g_onTabs = false;
        const Item& it = m->items[static_cast<size_t>(m->cur)];
        if (g_pointer.click) g_clicked = it.kind == Kind::List && !it.opts.empty() && std::fabs(g_pointer.x - backArrow(it, x + w - 0.012f)) < 0.014f ? VK_LEFT : VK_RETURN;
    }
    if (g_pointer.wheel && g_pointer.over(x, y, w, kRow * static_cast<float>(shown))) m->cur = std::clamp(m->cur - g_pointer.wheel, 0, n - 1), g_onTabs = false, scroll(m);
    const float target = static_cast<float>(m->cur - m->top);
    g_glow = g_snap ? target : g_glow + (target - g_glow) * (1.f - std::exp(-dt * 24.f));
    if (std::fabs(target - g_glow) < 0.005f) g_glow = target;
    g_snap = false;
    if (n) {
        const float gy = y + kRow * g_glow + 0.002f;
        if (g_onTabs) round(x, gy, w, kRow - 0.004f, 0.008f, kRaised);
        else round(x, gy, w, kRow - 0.004f, 0.008f, kPink), round(x + 0.003f, gy + 0.008f, 0.003f, kRow - 0.020f, 0.0015f, kWhite);
    }
    for (int i = 0; i < shown && m->top + i < n; ++i) {
        const Item& it = m->items[static_cast<size_t>(m->top + i)];
        const bool on = m->top + i == m->cur && !g_onTabs;
        const float cy = y + kRow * (static_cast<float>(i) + 0.5f), right = x + w - 0.012f;
        label(it.label, x + 0.016f, cy, kSize, on ? kWhite : kText);
        if (it.kind == Kind::Check) toggle(right, cy, it.checked);
        else if (it.kind == Kind::List && !it.opts.empty()) {
            label(choice(it), on ? right - 0.012f : right, cy, 0.0195f, on ? kWhite : kDim, kRight, kBody);
            if (on) arrow(right - 0.003f, cy, 0.006f, 1.f, kWhite), arrow(backArrow(it, right), cy, 0.006f, -1.f, kWhite);
        } else if (it.kind == Kind::Sub) arrow(right - 0.003f, cy, 0.006f, 1.f, on ? kWhite : kDim);
    }
    if (n > kVisible) {
        const float all = kRow * kVisible;
        round(x + w + 0.004f, y, 0.003f, all, 0.0015f, kWell);
        round(x + w + 0.004f, y + all * static_cast<float>(m->top) / static_cast<float>(n), 0.003f, all * kVisible / static_cast<float>(n), 0.0015f, kDim);
    }
}

// Beside the rows: what the chosen one means, and all the choices of a list.
void detail(const Item& it, float x, float y, float w, float h) {
    round(x, y, w, h, 0.010f, kWell);
    const float in = x + 0.016f, room = w - 0.032f;
    label(it.label, in, y + 0.026f, 0.024f, kWhite);
    float at = y + 0.048f;
    for (const std::string& line : wrap(it.desc, room, 0.0185f, kBody)) text(line, in, at, 0.0185f, kDim, kLeft, kBody), at += 0.024f;
    at += 0.010f;
    if (it.kind == Kind::Check) {
        round(in, at, 0.070f, 0.030f, 0.008f, it.checked ? kTealDeep : kRaised);
        label(it.checked ? "ON" : "OFF", in + 0.035f, at + 0.015f, 0.0185f, it.checked ? kTeal : kDim, kCentre);
    }
    if (it.kind != Kind::List || it.opts.empty()) return;
    constexpr float kLine = 0.029f;
    const int n = static_cast<int>(it.opts.size()), fit = std::min(n, std::max(1, static_cast<int>((y + h - 0.008f - at) / kLine)));
    const int first = std::clamp(it.sel - fit / 2, 0, n - fit);
    if (g_pointer.wheel && g_pointer.over(x, y, w, h)) {
        const int to = std::clamp(it.sel - g_pointer.wheel, 0, n - 1);
        if (to != it.sel) g_chosen = to;
    }
    for (int i = first; i < first + fit; ++i, at += kLine) {
        const bool on = i == it.sel, over = g_pointer.over(in - 0.006f, at, room + 0.012f, kLine);
        if (on || over) round(in - 0.006f, at, room + 0.012f, kLine - 0.002f, 0.006f, on ? kTealDeep : kRaised);
        label(it.opts[static_cast<size_t>(i)], in + 0.004f, at + kLine / 2.f - 0.001f, 0.0185f, on ? kTeal : kText, kLeft, kBody);
        if (over && g_pointer.click) g_chosen = i;
    }
}

// A key cap and what it does; returns where the next one goes.
float hint(const char* key, const char* does, float x, float cy) {
    const float w = width(key, 0.0135f) + 0.012f;
    round(x, cy - 0.009f, w, 0.018f, 0.004f, kRaised);
    label(key, x + w / 2.f, cy, 0.0135f, kText, kCentre);
    label(does, x + w + 0.006f, cy, 0.0135f, kDim);
    return x + w + 0.006f + width(does, 0.0135f) + 0.018f;
}

void window(float dt) {
    constexpr float kW = 0.900f, kPad = 0.016f, kHead = 0.056f, kTabs = 0.040f, kList = 0.480f, kFoot = 0.036f;
    constexpr float kBody_ = kRow * kVisible, kH = kHead + kTabs + 0.012f + kBody_ + kFoot;
    const float x = -edge() - (1.f - g_alpha) * 0.02f, y = 0.5f - kH / 2.f, in = x + kPad, inW = kW - 2.f * kPad;
    Menu* const m = g_stack.back();
    round(x, y, kW, kH, 0.016f, kGlass);

    // a five-pointed badge and the name
    float star[10][2];
    for (int i = 0; i < 10; ++i) {
        const float a = 0.628319f * static_cast<float>(i), r = i % 2 ? 0.0062f : 0.0145f;
        star[i][0] = in + 0.015f + r * std::sin(a), star[i][1] = y + kHead / 2.f + 0.002f - r * std::cos(a);
    }
    poly(star, 10, kAmber);
    label("LEONIDA", in + 0.040f, y + kHead / 2.f + 0.002f, 0.030f, kWhite);
    label("FIRST RESPONSE", in + 0.040f + width("LEONIDA", 0.030f) + 0.010f, y + kHead / 2.f + 0.005f, 0.0175f, kPink);
    // the cross that closes it
    const float cx = in + inW - 0.013f, ccy = y + kHead / 2.f + 0.001f;
    const bool overCross = g_pointer.over(cx - 0.016f, ccy - 0.016f, 0.032f, 0.032f);
    round(cx - 0.013f, ccy - 0.013f, 0.026f, 0.026f, 0.007f, overCross ? kRed : kRaised);
    for (const float way : {-1.f, 1.f}) drawLine(X(cx - 0.005f), ccy - 0.005f * way, X(cx + 0.005f), ccy + 0.005f * way, 0.0022f, faded(overCross ? kWhite : kText));
    if (overCross && g_pointer.click) g_open = false;
    const float sw = width(g_status, 0.016f) + 0.036f, sx = cx - 0.024f - sw, sy = y + kHead / 2.f - 0.012f;
    round(sx, sy, sw, 0.026f, 0.013f, g_onDuty ? kTealDeep : kRaised);
    round(sx + 0.011f, sy + 0.0095f, 0.007f, 0.007f, 0.0035f, g_onDuty ? kTeal : kDim);
    label(g_status, sx + 0.024f, sy + 0.013f, 0.016f, g_onDuty ? kTeal : kDim);

    const float ty = y + kHead, tw = inW / static_cast<float>(g_tabs.size());
    round(in, ty, inW, kTabs, 0.010f, kWell);
    for (size_t i = 0; i < g_tabs.size(); ++i) {
        const float tx = in + tw * static_cast<float>(i);
        const bool on = i == g_tab, over = g_pointer.over(tx, ty, tw, kTabs);
        if (on) round(tx + 0.004f, ty + 0.004f, tw - 0.008f, kTabs - 0.008f, 0.007f, g_onTabs ? kPink : kRaised);
        label(g_tabs[i]->subtitle, tx + tw / 2.f, ty + kTabs / 2.f, 0.0195f, on && !g_onTabs ? kAmber : on || over ? kWhite : kDim, kCentre);
        if (over && g_pointer.click) g_chosen = -2 - static_cast<int>(i);
    }

    const float by = ty + kTabs + 0.012f;
    rows(m, in, by, kList, dt);
    if (!m->items.empty()) detail(m->items[static_cast<size_t>(m->cur)], in + kList + 0.016f, by, inW - kList - 0.016f, kBody_);

    const float fy = y + kH - kFoot / 2.f;
    if (g_pointer.on) {
        float at = hint("CLICK", "CHOOSE", in, fy);
        at = hint("WHEEL", "SCROLL", at, fy), hint("RIGHT CLICK", g_stack.size() > 1 ? "BACK" : "CLOSE", at, fy);
        return;
    }
    float hx = hint("Q  E", "TAB", in, fy);
    hx = hint("UP  DOWN", "MOVE", hx, fy), hx = hint("LEFT  RIGHT", "CHANGE", hx, fy), hx = hint("ENTER", "SELECT", hx, fy), hint("BACKSPACE", "CLOSE", hx, fy);
}

// White on a dark edge, like a cursor.
void drawPointer() {
    const float s = 0.026f, x = g_pointer.x, y = g_pointer.y;
    const float edge[4][2] = {{x - 0.0015f, y - 0.003f}, {x + 0.80f * s, y + 0.74f * s}, {x + 0.34f * s, y + 0.80f * s}, {x - 0.0015f, y + 1.18f * s}};
    const float fill[4][2] = {{x, y}, {x + 0.68f * s, y + 0.69f * s}, {x + 0.30f * s, y + 0.73f * s}, {x, y + 1.04f * s}};
    poly(edge, 4, kWell), poly(fill, 4, kWhite);
}

void card(float dt) {
    constexpr float kW = 0.360f, kPad = 0.010f, kHead = 0.046f;
    Menu* const m = g_stack.back();
    const int n = static_cast<int>(m->items.size());
    const std::vector<std::string> lines = n ? wrap(m->items[static_cast<size_t>(m->cur)].desc, kW - 4.f * kPad, 0.018f, kBody) : std::vector<std::string>{};
    const float list = kRow * static_cast<float>(std::min(n, kVisible)), foot = lines.empty() ? kPad : 0.020f + 0.023f * static_cast<float>(lines.size());
    const float x = -edge() - (1.f - g_alpha) * 0.02f, y = 0.16f, h = kHead + list + foot;
    round(x, y, kW, h, 0.014f, kGlass);
    round(x + 0.016f, y + 0.015f, 0.004f, kHead - 0.030f, 0.002f, kPink);
    label(m->subtitle, x + 0.028f, y + kHead / 2.f, 0.021f, kWhite);
    if (g_stack.size() > 1) label("BACK", x + kW - 0.030f, y + kHead / 2.f, 0.0145f, kDim, kRight), arrow(x + kW - 0.018f, y + kHead / 2.f, 0.005f, -1.f, kDim);
    rows(m, x + kPad, y + kHead, kW - 2.f * kPad, dt);
    for (size_t i = 0; i < lines.size(); ++i) text(lines[i], x + 2.f * kPad + 0.006f, y + kHead + list + 0.009f + 0.023f * static_cast<float>(i), 0.018f, kDim, kLeft, kBody);
    if (g_pointer.over(x, y, kW, h)) blockGameInput(VH_BLOCK_MOUSE);
}

}  // namespace

void init() { keyboardHandlerRegister(onKey); }
void shutdown() { keyboardHandlerUnregister(onKey), mouse::take(false); }

void close() { g_open = false, mouse::take(false); }
void open(Menu* m) { g_open = true, g_window = g_onTabs = false, g_stack.assign(1, m), g_snap = true, g_qn = 0; }
bool isOpen() { return g_open; }
const Item* chosen() { return g_open && g_window && !g_onTabs && !g_stack.back()->items.empty() ? &g_stack.back()->items[static_cast<size_t>(g_stack.back()->cur)] : nullptr; }
const Menu* tab() { return g_open && g_window ? g_stack.front() : nullptr; }
bool isOpen(const Menu* root) { return g_open && !g_stack.empty() && g_stack.front() == root; }
void status(const std::string& text, bool onDuty) { g_status = text, g_onDuty = onDuty; }

void tick(const std::vector<Menu*>& tabs) {
    static ULONGLONG last = GetTickCount64();
    const ULONGLONG now = GetTickCount64();
    const float dt = std::min(0.1f, static_cast<float>(now - last) / 1000.f);
    last = now;
    mouse::take(g_open && g_window);
    readPointer();

    if (g_toggleReq) {
        g_toggleReq = false;
        g_open = !g_open;
        if (g_open) g_tabs = tabs, g_window = true, g_onTabs = false, g_qn = 0, toTab(std::min(g_tab, tabs.size() - 1));
    }
    if (g_open) {
        // every frame, it lapses on its own; the window has the whole mouse, a card only what is over it
        blockGameInput((mouse::busy() ? 0u : VH_BLOCK_KEYBOARD) | VH_BLOCK_PAD_NAV | (g_window ? VH_BLOCK_MOUSE : 0u));
        for (int i = 0; i < g_qn && g_open; ++i) handle(g_q[i]);
    }
    g_qn = 0;

    static float fade = 0.f;
    fade = g_open ? std::min(1.f, fade + dt * 7.f) : std::max(0.f, fade - dt * 7.f);
    if (fade <= 0.f || g_stack.empty()) return;
    for (Menu* const m : g_stack) m->cur = std::clamp(m->cur, 0, std::max(0, static_cast<int>(m->items.size()) - 1)), scroll(m);
    g_clicked = 0, g_chosen = -1, g_alpha = fade;
    if (g_window) window(dt);
    else card(dt);
    if (g_pointer.ours) drawPointer();
    g_alpha = 1.f;
    if (!g_open) return;
    if (g_window && g_pointer.back) g_clicked = VK_BACK, g_chosen = -1;
    if (g_chosen <= -2) toTab(static_cast<size_t>(-2 - g_chosen)), g_onTabs = false;
    else if (g_chosen >= 0) {
        Item& it = g_stack.back()->items[static_cast<size_t>(g_stack.back()->cur)];
        it.sel = g_chosen, fire(it);
    } else if (g_clicked) handle(g_clicked);
}

}  // namespace nm
