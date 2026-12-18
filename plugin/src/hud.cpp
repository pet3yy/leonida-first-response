#include "hud.h"

#include "neonmenu.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace hud {
namespace {

// Units of window height, x from the middle of the window; divided by the aspect ratio when drawn, as the menu.
constexpr uint32_t kNight = 0x0B0620E0, kPlum = 0x1B0F42E6, kPink = 0xFF2E93FF, kOrange = 0xFF9A3CFF, kCyan = 0x19E6FFFF,
                   kYellow = 0xFFD23FFF, kLav = 0xCDBDFFFF, kWhite = 0xFFFFFFFF, kDim = 0x6F5FA8FF, kRed = 0xFF4D5EFF;
constexpr int kBold = 2, kBody = 3, kLeft = 0, kCentre = 1, kRight = 2;

std::string g_who, g_line;
uint64_t g_lineUntil = 0, g_cardUntil = 0;
std::string g_title;
std::vector<Row> g_rows;

float X(float x) { return 0.5f + x / nm::aspect(); }
// The right edge of the middle 16:9 of the window, where a super-ultrawide player still looks.
float rightEdge() { return std::min(nm::aspect(), 16.f / 9.f) / 2.f - 0.045f; }
void rect(float x, float y, float w, float h, uint32_t c) { drawRect(X(x), y, w / nm::aspect(), h, c); }
void slat(float x, float y, float w, float h, float lean, uint32_t c) {  // leans "/"
    const float p[8] = {X(x + lean), y, X(x + w), y, X(x + w - lean), y + h, X(x), y + h};
    drawPoly(p, 4, c);
}
void text(const std::string& s, float x, float y, float size, uint32_t c, int align, int font) {
    drawTextFont(s.c_str(), X(x), y, size, c, align, font);
}
float width(const std::string& s, float size, int font) { return nm::textWidth(s, size, font); }
void dot(float x, float y, float r, uint32_t c) {  // a diamond, like the menu's check marks
    const float p[8] = {X(x), y - r, X(x + r), y, X(x), y + r, X(x - r), y};
    drawPoly(p, 4, c);
}

}  // namespace

void elsPanel(const Els& e, uint64_t ms) {
    constexpr float kW = 0.315f, kH = 0.205f, kPad = 0.016f, kLean = 0.010f;
    const float x = rightEdge() - kW, y = 0.965f - kH, in = x + kPad, inW = kW - 2.f * kPad;
    const bool lit = e.stage > 0 || e.burst;

    slat(x, y, kW, kH, kLean, kNight);
    slat(x + kLean, y, kW - kLean, 0.0028f, 0.f, lit ? kPink : kDim);
    slat(x, y + kH - 0.0018f, kW - kLean, 0.0018f, 0.f, kCyan);

    // the light bar: red and blue sides swapping, faster with every stage
    constexpr int kSegments = 10;
    const uint64_t beat = e.stage == 1 ? 600 : e.stage == 2 ? 350 : 200;
    const bool flip = ms / beat % 2 != 0;
    const float seg = inW / kSegments;
    for (int i = 0; i < kSegments; ++i) {
        const bool red = i < kSegments / 2, on = lit && red == flip && (e.stage == 3 || e.burst || i % 2 == (red ? 0 : 1));
        slat(in + seg * static_cast<float>(i), y + 0.014f, seg - 0.003f, 0.015f, 0.004f,
             red ? (on ? 0xFF2A4DFF : 0x4A1226E0) : (on ? 0x2E7BFFFF : 0x122A5AE0));
    }

    // the three stages
    static const struct { const char *number, *name; uint32_t colour; } kStages[3] = {
        {"1", "CALM", 0x1496C8FF}, {"2", "FAST", 0xE07A1EFF}, {"3", "CODE 3", 0xE8207FFF}};
    const float cell = (inW - 0.012f) / 3.f, cy = y + 0.040f;
    for (int i = 0; i < 3; ++i) {
        const bool on = e.stage == i + 1;
        const float cx = in + static_cast<float>(i) * (cell + 0.006f);
        slat(cx, cy, cell, 0.052f, 0.009f, on ? kStages[i].colour : kPlum);
        if (on) slat(cx, cy + 0.0495f, cell - 0.009f, 0.0025f, 0.f, kWhite);
        text(kStages[i].number, cx + cell / 2.f, cy + 0.003f, 0.025f, on ? kWhite : kDim, kCentre, kBold);
        text(kStages[i].name, cx + cell / 2.f, cy + 0.031f, 0.0135f, on ? kWhite : kDim, kCentre, kBold);
    }

    // siren and its type
    const float ry = y + 0.104f, half = inW / 2.f;
    const bool sound = e.siren || e.burst;
    text("SIREN", in, ry, 0.0155f, kLav, kLeft, kBold);
    dot(in + 0.064f, ry + 0.0075f, 0.0065f, sound ? (flip ? kPink : kYellow) : 0x2A1A5AFF);
    text(e.burst ? "BURST" : e.siren ? "ON" : "OFF", in + 0.077f, ry, 0.0155f, sound ? kWhite : kDim, kLeft, kBold);
    text("TYPE", in + half + 0.002f, ry, 0.0155f, kLav, kLeft, kBold);
    for (int i = 0; i < 5; ++i)
        dot(in + half + 0.084f + 0.0135f * static_cast<float>(i), ry + 0.0075f, i == e.tone ? 0.0065f : 0.0040f,
            i == e.tone ? (sound ? kCyan : kLav) : 0x4A3A82FF);

    // the keys, in two rows of two
    rect(in, y + 0.132f, inW, 0.0010f, 0x5A1A9AFF);
    static const struct { const char *key, *does; } kKeys[4] = {{"Q", "NEXT STAGE"}, {"HOLD Q", "OFF"}, {"G", "SIREN"}, {"HOLD G", "BURST"}};
    for (int i = 0; i < 4; ++i) {
        const float kx = in + static_cast<float>(i % 2) * half, ky = y + 0.140f + static_cast<float>(i / 2) * 0.026f;
        const float w = width(kKeys[i].key, 0.0145f, kBold) + 0.014f;
        slat(kx, ky, w, 0.021f, 0.003f, 0x2A1A5AFF);
        text(kKeys[i].key, kx + w / 2.f, ky + 0.0018f, 0.0145f, kCyan, kCentre, kBold);
        text(kKeys[i].does, kx + w + 0.007f, ky + 0.0018f, 0.0145f, kLav, kLeft, kBold);
    }
}

void prompt(const char* key, const std::string& t) {
    constexpr float kSize = 0.021f, kY = 0.865f;
    const float kw = width(key, kSize, kBold) + 0.022f, tw = width(t, kSize, kBold) + 0.030f, x = -(kw + tw) / 2.f;
    slat(x, kY, kw + 0.004f, 0.034f, 0.008f, kPink);
    slat(x + kw - 0.004f, kY, tw + 0.004f, 0.034f, 0.008f, kNight);
    text(key, x + kw / 2.f, kY + 0.004f, kSize, kWhite, kCentre, kBold);
    text(t, x + kw + tw / 2.f - 0.002f, kY + 0.004f, kSize, kWhite, kCentre, kBold);
}

void guide(const std::string& t, float angle, float metres) {
    constexpr float kSize = 0.019f, kY = 0.045f, kH = 0.036f, kArrow = 0.052f, kR = 0.0125f;
    char dist[24];
    if (metres < 1000.f) snprintf(dist, sizeof(dist), "%.0f m", metres);
    else snprintf(dist, sizeof(dist), "%.1f km", metres / 1000.f);
    const float tw = width(t, kSize, kBold), dw = 0.050f, w = kArrow + tw + dw + 0.034f, x = -w / 2.f;
    slat(x, kY, kArrow, kH, 0.008f, 0x1B0F42F0);
    slat(x + kArrow - 0.004f, kY, w - kArrow, kH, 0.008f, kNight);
    slat(x, kY + kH - 0.0018f, w - 0.012f, 0.0018f, 0.f, kPink);
    // steps of 5 degrees: the overlay only repaints when something changed
    const float a = std::round(angle / 0.0873f) * 0.0873f, dx = std::sin(a), dy = -std::cos(a), cx = x + kArrow / 2.f, cy = kY + kH / 2.f;
    static const float kShape[4][2] = {{1.f, 0.f}, {-0.8f, 0.8f}, {-0.35f, 0.f}, {-0.8f, -0.8f}};  // tip, wing, notch, wing
    float p[8];
    for (int i = 0; i < 4; ++i) {
        const float u = kShape[i][0] * kR, v = kShape[i][1] * kR;
        p[2 * i] = X(cx + u * dx - v * dy), p[2 * i + 1] = cy + u * dy + v * dx;
    }
    drawPoly(p, 4, kOrange);
    text(t, x + kArrow + 0.010f, kY + 0.0065f, kSize, kWhite, kLeft, kBold);
    text(dist, x + w - 0.018f, kY + 0.0065f, kSize, kCyan, kRight, kBold);
}

void say(const std::string& who, const std::string& line) {
    g_who = who, g_line = line;
    g_lineUntil = GetTickCount64() + 2500 + 55 * line.size();
}

void card(const std::string& title, const std::vector<Row>& rows) { g_title = title, g_rows = rows, g_cardUntil = GetTickCount64() + 15000; }
void clearCard() { g_rows.clear(); }

void tick(uint64_t ms) {
    if (ms < g_lineUntil) {
        constexpr float kSize = 0.023f, kY = 0.795f;
        const float w = std::max(width(g_line, kSize, kBody), width(g_who, 0.017f, kBold)) + 0.050f;
        slat(-w / 2.f, kY, w, 0.058f, 0.012f, 0x0B0620C8);
        text(g_who, 0.f, kY + 0.005f, 0.017f, kYellow, kCentre, kBold);
        text(g_line, 0.f, kY + 0.025f, kSize, kWhite, kCentre, kBody);
    }
    if (!g_rows.empty() && ms < g_cardUntil) {
        constexpr float kW = 0.36f, kRow = 0.030f, kHead = 0.040f, kY = 0.11f, kSize = 0.020f;
        const float x = rightEdge() - kW, h = kHead + kRow * static_cast<float>(g_rows.size()) + 0.012f;
        rect(x, kY, kW, h, kNight);
        constexpr int kSlices = 12;  // the head runs from pink to orange, like the menu's highlight
        for (int i = 0; i < kSlices; ++i) {
            const uint32_t g = 0x2Eu + (0x9Au - 0x2Eu) * static_cast<uint32_t>(i) / kSlices, b = 0x93u - (0x93u - 0x3Cu) * static_cast<uint32_t>(i) / kSlices;
            rect(x + kW * static_cast<float>(i) / kSlices, kY, kW / kSlices + 0.0005f, kHead - 0.006f, 0xFF0000FFu | g << 16 | b << 8);
        }
        text(g_title, x + 0.014f, kY + 0.005f, 0.020f, kWhite, kLeft, kBold);
        for (size_t i = 0; i < g_rows.size(); ++i) {
            const float y = kY + kHead + kRow * static_cast<float>(i);
            if (i % 2 == 0) rect(x, y, kW, kRow, 0x1B0F4280);
            text(g_rows[i].name, x + 0.014f, y + 0.003f, kSize, kLav, kLeft, kBody);
            text(g_rows[i].value, x + kW - 0.014f, y + 0.003f, kSize, g_rows[i].bad ? kRed : kWhite, kRight, kBold);
        }
        rect(x, kY + h - 0.002f, kW, 0.002f, kCyan);
    }
}

}  // namespace hud
