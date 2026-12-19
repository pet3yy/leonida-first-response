#include "hud.h"

#include "ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace hud {
namespace {

using namespace ui;

std::string g_who, g_line;
uint64_t g_lineUntil = 0, g_cardUntil = 0;
std::string g_title;
std::vector<Row> g_rows;

// What the panel's buttons share while it is being drawn.
Btn g_under;
void touch(Btn b, float x, float y, float w, float h) {
    if (g_pointer.over(x, y, w, h)) g_under = b;
}

struct Look { uint32_t fill, line, text; };
constexpr Look kUnlit{kRaised, kEdge, kDim}, kLitPink{kPinkDeep, kPink, kWhite}, kLitTeal{kTealDeep, kTeal, kWhite}, kLitAmber{kAmberDeep, kAmber, kWhite};

void button(Btn b, const char* key, const char* one, const char* two, float x, float y, float w, float h, const Look& k) {
    touch(b, x, y, w, h);
    box(x, y, w, h, 0.006f, k.fill, g_pointer.over(x, y, w, h) ? kWhite : k.line);
    if (two) label(one, x + w / 2.f, y + h * 0.32f, 0.0145f, k.text, kCentre), label(two, x + w / 2.f, y + h * 0.68f, 0.0145f, k.text, kCentre);
    else label(one, x + w / 2.f, y + h / 2.f, 0.0185f, k.text, kCentre);
    label(key, x + 0.0045f, y + 0.0075f, 0.0105f, k.line == kEdge ? kDim : k.line);
}

}  // namespace

Btn elsPanel(const Els& e, uint64_t ms, bool* click) {
    constexpr float kW = 0.330f, kH = 0.200f, kPad = 0.012f, kGap = 0.006f, kBtnH = 0.039f;
    const float x = edge() - kW, y = 0.965f - kH, in = x + kPad, inW = kW - 2.f * kPad, cell = (inW - 3.f * kGap) / 4.f;
    const float row1 = y + 0.042f, row2 = row1 + kBtnH + kGap, low = row2 + kBtnH + 0.013f;
    const auto col = [&](int i) { return in + static_cast<float>(i) * (cell + kGap); };
    g_under = Btn::None;
    round(x, y, kW, kH, 0.012f, kGlass);

    // the two pages, and T to turn
    static const struct { Btn b; const char* name; } kTabs[2] = {{Btn::TabLights, "ELS"}, {Btn::TabRadar, "RDR"}};
    for (int i = 0; i < 2; ++i) {
        const bool on = e.radar == (i == 1);
        const float tx = in + static_cast<float>(i) * 0.050f;
        touch(kTabs[i].b, tx, y + 0.009f, 0.047f, 0.026f);
        if (on) round(tx, y + 0.009f, 0.047f, 0.026f, 0.006f, kWell);
        label(kTabs[i].name, tx + 0.0235f, y + 0.022f, 0.0175f, on ? kAmber : kText, kCentre);
    }
    label("T", in + 0.108f, y + 0.022f, 0.0125f, kDim, kCentre);

    // our own light bar: red and blue swap sides, faster with every stage
    constexpr int kLamps = 10;
    const float barX = in + 0.126f, lamp = (in + inW - barX) / kLamps;
    const bool flip = ms / (e.stage == 1 ? 600 : e.stage == 2 ? 350 : 200) % 2 != 0;
    for (int i = 0; i < kLamps; ++i) {
        const bool red = i < kLamps / 2, on = (e.stage || e.manual) && red == flip && (e.stage != 1 || i % 2 == (red ? 0 : 1));
        round(barX + lamp * static_cast<float>(i), y + 0.0165f, lamp - 0.0025f, 0.011f, 0.003f, red ? (on ? 0xFF2A4DFF : 0x3A1420FF) : (on ? 0x2E86FFFF : 0x12263FFF));
    }

    if (!e.radar) {
        const bool sound = e.siren || e.manual;
        const auto tone = [&](Btn b) { return e.tone != b && !(sound && e.now == b) ? kUnlit : sound ? kLitPink : Look{kRaised, kDim, kText}; };
        button(Btn::Man, "1", "MAN", nullptr, col(0), row1, cell, kBtnH, e.manual ? kLitPink : kUnlit);
        button(Btn::Auto, "2", "AUTO", nullptr, col(1), row1, cell, kBtnH, tone(Btn::Auto));
        button(Btn::Wail, "3", "WAIL", nullptr, col(2), row1, cell, kBtnH, tone(Btn::Wail));
        button(Btn::Phaser, "4", "PHSR", nullptr, col(3), row1, cell, kBtnH, tone(Btn::Phaser));
        static const struct { Btn b; const char *key, *one, *two; } kScene[4] = {
            {Btn::LeftAlley, "5", "LEFT", "ALLEY"}, {Btn::RightAlley, "6", "RIGHT", "ALLEY"}, {Btn::TakeDown, "7", "TAKE", "DOWN"}, {Btn::Spot, "8", "SPOT", "LIGHT"}};
        for (int i = 0; i < 4; ++i) button(kScene[i].b, kScene[i].key, kScene[i].one, kScene[i].two, col(i), row2, cell, kBtnH, e.scene >> i & 1u ? kLitTeal : kUnlit);
    } else {
        const auto speed = [](int v) { return v < 0 ? std::string("--") : std::to_string(v); };
        const struct { const char* name; std::string value; uint32_t colour; } kShown[3] = {
            {"PATROL", speed(e.own), kTeal}, {e.locked ? "LOCKED" : e.rear ? "BEHIND" : "AHEAD", speed(e.target), e.locked ? kPink : kAmber}, {"FASTEST", speed(e.fastest), kCoral}};
        const float wide = (inW - 2.f * kGap) / 3.f;
        for (int i = 0; i < 3; ++i) {
            const float wx = in + static_cast<float>(i) * (wide + kGap);
            round(wx, row1, wide, kBtnH, 0.006f, kWell);
            label(kShown[i].name, wx + 0.007f, row1 + kBtnH / 2.f, 0.0125f, kDim);
            label(kShown[i].value, wx + wide - 0.007f, row1 + kBtnH / 2.f, 0.029f, kShown[i].colour, kRight);
        }
        button(Btn::Front, "1", "FRONT", nullptr, col(0), row2, cell, kBtnH, e.rear ? kUnlit : kLitAmber);
        button(Btn::Rear, "2", "REAR", nullptr, col(1), row2, cell, kBtnH, e.rear ? kLitAmber : kUnlit);
        button(Btn::Lock, "3", "LOCK", nullptr, col(2), row2, cell, kBtnH, e.locked ? kLitPink : kUnlit);
        button(Btn::Clear, "4", "CLEAR", nullptr, col(3), row2, cell, kBtnH, kUnlit);
    }

    // the slide switch; the knob glides to its place
    static const struct { const char* name; uint32_t colour; } kStages[4] = {{"OFF", kText}, {"CRUISE", kTeal}, {"ALERT", kCoral}, {"CODE 3", kPink}};
    static float knob = 0.f;
    static uint64_t drawn = 0;
    const float want = static_cast<float>(e.stage);
    knob = ms - drawn > 500 ? want : knob + (want - knob) * (1.f - std::exp(-static_cast<float>(ms - drawn) / 60.f));
    if (std::fabs(want - knob) < 0.01f) knob = want;  // the overlay only repaints when something changed
    drawn = ms;
    const float part = cell * 2.f + kGap, stop = part / 4.f, trackY = low + 0.006f;
    round(in, trackY, part, 0.015f, 0.0075f, kWell);
    if (knob > 0.f) round(in + 0.002f, trackY + 0.002f, stop * (knob + 0.5f), 0.011f, 0.0055f, kStages[e.stage].colour);
    for (int i = 0; i < 4; ++i) {
        const float mid = in + stop * (static_cast<float>(i) + 0.5f);
        touch(static_cast<Btn>(static_cast<int>(Btn::Stage0) + i), mid - stop / 2.f, low - 0.004f, stop, 0.046f);
        round(mid - 0.0015f, trackY + 0.006f, 0.003f, 0.003f, 0.0015f, kDim);
        label(kStages[i].name, mid, low + 0.034f, 0.0135f, e.stage == i ? (i ? kStages[i].colour : kWhite) : kDim, kCentre);
    }
    box(in + stop * (knob + 0.5f) - 0.009f, trackY - 0.0035f, 0.018f, 0.022f, 0.005f, kText, kWhite);
    label("Q", in + stop * (knob + 0.5f), trackY + 0.0075f, 0.0125f, kWell, kCentre);

    // the traffic arrows
    static const char* const kArrowKeys[4] = {"9", "0", "-", "="};
    const float side = (cell * 2.f + kGap - 3.f * kGap) / 4.f;
    for (int i = 0; i < 4; ++i) {
        const Btn b = static_cast<Btn>(static_cast<int>(Btn::ArrowLeft) + i);
        const Look& k = e.arrows == b ? kLitAmber : kUnlit;
        const float bx = col(2) + static_cast<float>(i) * (side + kGap), cx = bx + side / 2.f, cy = low + kBtnH / 2.f + 0.002f;
        button(b, kArrowKeys[i], "", nullptr, bx, low, side, kBtnH, k);
        const uint32_t c = e.arrows == b ? kAmber : kDim;
        if (i == 0) arrow(cx, cy, 0.008f, -1.f, c);
        if (i == 1) arrow(cx - 0.006f, cy, 0.0065f, -1.f, c), arrow(cx + 0.006f, cy, 0.0065f, 1.f, c);
        if (i == 2) arrow(cx, cy, 0.008f, 1.f, c);
        if (i == 3) {
            const float p[3][2] = {{cx, cy - 0.009f}, {cx + 0.010f, cy + 0.008f}, {cx - 0.010f, cy + 0.008f}};
            poly(p, 3, c);
            label("!", cx, cy + 0.002f, 0.0135f, kWell, kCentre);
        }
    }

    if (g_pointer.over(x, y, kW, kH)) blockGameInput(VH_BLOCK_MOUSE);
    *click = g_pointer.click;
    return g_pointer.down ? g_under : Btn::None;
}

void prompt(const char* key, const std::string& t) {
    constexpr float kSize = 0.021f, kY = 0.865f, kH = 0.038f;
    const float kw = std::max(width(key, kSize) + 0.016f, 0.028f), w = kw + width(t, kSize) + 0.034f, x = -w / 2.f;
    round(x, kY, w, kH, 0.009f, kGlass);
    round(x + 0.005f, kY + 0.005f, kw, kH - 0.010f, 0.006f, kPink);
    label(key, x + 0.005f + kw / 2.f, kY + kH / 2.f, kSize, kWhite, kCentre);
    label(t, x + kw + 0.016f, kY + kH / 2.f, kSize, kWhite);
}

void guide(const std::string& t, float angle, float metres) {
    constexpr float kSize = 0.019f, kY = 0.045f, kH = 0.038f, kArrow = 0.042f, kR = 0.0125f;
    char dist[24];
    if (metres < 1000.f) snprintf(dist, sizeof(dist), "%.0f m", metres);
    else snprintf(dist, sizeof(dist), "%.1f km", metres / 1000.f);
    const float w = kArrow + width(t, kSize) + 0.082f, x = -w / 2.f;
    round(x, kY, w, kH, 0.009f, kGlass);
    // steps of 5 degrees: the overlay only repaints when something changed
    const float a = std::round(angle / 0.0873f) * 0.0873f, dx = std::sin(a), dy = -std::cos(a), cx = x + kArrow / 2.f, cy = kY + kH / 2.f;
    static const float kShape[4][2] = {{1.f, 0.f}, {-0.8f, 0.8f}, {-0.35f, 0.f}, {-0.8f, -0.8f}};  // tip, wing, notch, wing
    float p[4][2];
    for (int i = 0; i < 4; ++i) {
        const float u = kShape[i][0] * kR, v = kShape[i][1] * kR;
        p[i][0] = cx + u * dx - v * dy, p[i][1] = cy + u * dy + v * dx;
    }
    poly(p, 4, kPink);
    label(t, x + kArrow, cy, kSize, kWhite);
    label(dist, x + w - 0.014f, cy, kSize, kTeal, kRight);
}

void say(const std::string& who, const std::string& line) {
    g_who = who, g_line = line;
    g_lineUntil = GetTickCount64() + 2500 + 55 * line.size();
}

void card(const std::string& title, const std::vector<Row>& rows) { g_title = title, g_rows = rows, g_cardUntil = GetTickCount64() + 15000; }
void clearCard() { g_rows.clear(); }

void tick(uint64_t ms) {
    if (ms < g_lineUntil) {
        constexpr float kSize = 0.023f, kY = 0.793f;
        const float w = std::max(width(g_line, kSize, kBody), width(g_who, 0.016f)) + 0.044f;
        round(-w / 2.f, kY, w, 0.062f, 0.010f, (kGlass & 0xFFFFFF00u) | 0xC8u);
        label(g_who, 0.f, kY + 0.017f, 0.016f, kAmber, kCentre);
        label(g_line, 0.f, kY + 0.040f, kSize, kWhite, kCentre, kBody);
    }
    if (!g_rows.empty() && ms < g_cardUntil) {
        constexpr float kW = 0.36f, kRow = 0.031f, kHead = 0.044f, kY = 0.11f, kSize = 0.020f;
        const float x = edge() - kW, h = kHead + kRow * static_cast<float>(g_rows.size()) + 0.010f;
        round(x, kY, kW, h, 0.012f, kGlass);
        round(x + 0.014f, kY + 0.013f, 0.004f, kHead - 0.024f, 0.002f, kPink);
        label(g_title, x + 0.026f, kY + kHead / 2.f + 0.001f, 0.020f, kWhite);
        for (size_t i = 0; i < g_rows.size(); ++i) {
            const float y = kY + kHead + kRow * static_cast<float>(i);
            if (i % 2 == 0) round(x + 0.007f, y, kW - 0.014f, kRow, 0.005f, kRaised);
            label(g_rows[i].name, x + 0.016f, y + kRow / 2.f, kSize, kDim, kLeft, kBody);
            label(g_rows[i].value, x + kW - 0.016f, y + kRow / 2.f, kSize, g_rows[i].bad ? kRed : kWhite, kRight);
        }
    }
}

}  // namespace hud
