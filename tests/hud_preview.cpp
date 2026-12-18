// Renders hud.cpp outside the game with GDI+: hud_preview <width> <height> <scene> <out.png>..
#define VICEHOOK_BUILDING  // the drawing calls are ours here, not imported
#include "../plugin/src/hud.cpp"
#include "../plugin/src/neonmenu.cpp"

#include <cstdlib>
#include <objidl.h>
#include <string>
using std::max;
using std::min;
#include <gdiplus.h>
using namespace Gdiplus;

static int W, H;
static Graphics* g;
static Color col(uint32_t c) { return Color(BYTE(c), BYTE(c >> 24), BYTE(c >> 16), BYTE(c >> 8)); }
static Font* font(float size, int f) {
    return new Font(f == 2 ? L"Bahnschrift Condensed" : L"Bahnschrift SemiBold SemiConden", size * float(H), f == 2 ? FontStyleBold : FontStyleRegular, UnitPixel);
}
static std::wstring wide(const char* s) { return std::wstring(s, s + strlen(s)); }
static float measure(const char* s, float size, int f) {
    Font* ft = font(size, f);
    RectF r;
    g->MeasureString(wide(s).c_str(), -1, ft, PointF(0, 0), StringFormat::GenericTypographic(), &r);
    delete ft;
    return r.Width;
}
VH_API void drawLine(float x1, float y1, float x2, float y2, float w, uint32_t c) { Pen p(col(c), w * H); g->DrawLine(&p, x1 * W, y1 * H, x2 * W, y2 * H); }
VH_API int createFont(const char*, int, BOOL) { return -1; }
VH_API void blockGameInput(uint32_t) {}
VH_API void keyboardHandlerRegister(KeyboardHandler) {}
VH_API void keyboardHandlerUnregister(KeyboardHandler) {}
VH_API void drawRect(float x, float y, float w, float h, uint32_t c) { SolidBrush b(col(c)); g->FillRectangle(&b, x * W, y * H, w * W, h * H); }
VH_API void drawPoly(const float* p, int n, uint32_t c) {
    std::vector<PointF> v;
    for (int i = 0; i < n; ++i) v.push_back(PointF(p[2 * i] * W, p[2 * i + 1] * H));
    SolidBrush b(col(c));
    g->FillPolygon(&b, v.data(), n);
}
VH_API void drawTextFont(const char* s, float x, float y, float size, uint32_t c, int align, int f) {
    Font* ft = font(size, f);
    SolidBrush b(col(c));
    const float w = align ? measure(s, size, f) : 0.f;
    g->DrawString(wide(s).c_str(), -1, ft, PointF(x * W - w * float(align) / 2.f, y * H), StringFormat::GenericTypographic(), &b);
    delete ft;
}
VH_API float getTextWidthFont(const char* s, float size, int f) { return measure(s, size, f) / float(W); }

int main(int, char** a) {
    W = atoi(a[1]), H = atoi(a[2]);
    const std::string scene = a[3];
    ULONG_PTR token;
    GdiplusStartupInput in;
    GdiplusStartup(&token, &in, nullptr);
    Bitmap bmp(W, H, PixelFormat32bppARGB);
    g = new Graphics(&bmp);
    g->SetSmoothingMode(SmoothingModeAntiAlias);
    g->SetTextRenderingHint(TextRenderingHintAntiAlias);
    LinearGradientBrush sky(Point(0, 0), Point(0, H), Color(255, 120, 150, 190), Color(255, 70, 72, 80));
    g->FillRectangle(&sky, 0, 0, W, H);
    if (scene == "off") hud::elsPanel({0, false, false, ""}, 0);
    if (scene == "stage2") hud::elsPanel({2, false, false, ""}, 0);
    if (scene == "stage3") hud::elsPanel({3, true, false, "MOTORBIKE"}, 0), hud::prompt("E", "PULL OVER");
    if (scene == "burst") hud::elsPanel({1, false, true, "POLICE"}, 0);
    if (scene == "stop") {
        static nm::Menu menu, sub;
        menu.subtitle = "MARISOL QUINTERO", menu.compact = true;
        sub.items.push_back(nm::button("x", ""));
        menu.items = {nm::submenu("Talk", "Ask them something.", &sub), nm::submenu("Check With Dispatch", "Run the name or the plate.", &sub),
                      nm::submenu("Search", "The person or the car.", &sub),
                      nm::button("Arrest", "Have a reason: a warrant, a stolen car, no licence, or something you found."),
                      nm::button("Back in the Car", "They get back in and wait."), nm::submenu("End the Stop", "Warning, ticket or let them go.", &sub)};
        menu.cur = 3;
        nm::init("Leonida", "FIRST RESPONSE"), nm::open(&menu);
        for (int i = 0; i < 12; ++i) g->FillRectangle(&sky, 0, 0, W, H), Sleep(20), nm::tick(&menu);
        hud::guide("TRAFFIC STOP", 0.8f, 46.f);
        hud::say("DRIVER", "Evening, officer. Was I going too fast back there?");
        hud::card("DISPATCH: NAME CHECK", {{"Name", "Marisol Quintero"}, {"Born", "14 Mar 1988"}, {"Licence", "SUSPENDED", true}, {"Warrants", "Burglary", true}});
        hud::tick(GetTickCount64());
    }
    if (scene == "callout") {
        hud::card("CALLOUT: ACTIVE SHOOTER", {{"Place", "Vice City Shopping Plaza"}, {"District", "Crosstown"}, {"Distance", "0.9 km"}, {"Response", "CODE 3", true}});
        hud::say("DISPATCH", "All units, active shooter at Vice City Shopping Plaza, Crosstown.");
        hud::prompt("Y", "ACCEPT CALLOUT"), hud::guide("SELECTED CAR", -0.4f, 23.f), hud::elsPanel({3, true, false, "RIOT VAN"}, 0);
        hud::tick(GetTickCount64());
    }
    CLSID png;
    CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png);
    return bmp.Save(wide(a[4]).c_str(), &png) == Ok ? 0 : 1;
}
