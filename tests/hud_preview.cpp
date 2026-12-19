// Renders hud.cpp outside the game with GDI+: hud_preview <width> <height> <scene> <out.png>..
#define VICEHOOK_BUILDING  // the drawing calls are ours here, not imported
#include "../plugin/src/hud.cpp"
#include "../plugin/src/mouse.cpp"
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
VH_API BOOL getMouseState(VhMouse*) { return FALSE; }
VH_API void keyboardHandlerRegister(KeyboardHandler) {}
VH_API void keyboardHandlerUnregister(KeyboardHandler) {}
VH_API void drawRect(float x, float y, float w, float h, uint32_t c) { SolidBrush b(col(c)); g->FillRectangle(&b, x * W, y * H, w * W, h * H); }
VH_API void drawPoly(const float* p, int n, uint32_t c) {
    std::vector<PointF> v;
    for (int i = 0; i < n; ++i) v.push_back(PointF(p[2 * i] * W, p[2 * i + 1] * H));
    SolidBrush b(col(c));
    g->FillPolygon(&b, v.data(), n);
}
// DirectWrite, which draws it in game, puts this font's line gap above the text and GDI+ below: 0.2 of the size, measured.
VH_API void drawTextFont(const char* s, float x, float y, float size, uint32_t c, int align, int f) {
    Font* ft = font(size, f);
    SolidBrush b(col(c));
    const float w = align ? measure(s, size, f) : 0.f;
    g->DrawString(wide(s).c_str(), -1, ft, PointF(x * W - w * float(align) / 2.f, (y + 0.2f * size) * H), StringFormat::GenericTypographic(), &b);
    delete ft;
}
VH_API float getTextWidthFont(const char* s, float size, int f) { return measure(s, size, f) / float(W); }

// Menu keys and the mouse on the panel, checked without drawing to look at: hud_preview <w> <h> check -
static int check() {
    int wrong = 0, fired = 0;
    const auto is = [&](bool ok, const char* what) { if (!ok) ++wrong, printf("WRONG: %s\n", what); };
    nm::Menu one{"ONE", {}}, two{"TWO", {}}, none{"NONE", {}};
    one.items = {nm::check("a", "", false), nm::list("b", "", {"x", "y", "z"}, 2, [&](nm::Item&) { ++fired; })};
    for (int i = 0; i < 12; ++i) two.items.push_back(nm::button("c", "", [&](nm::Item&) { fired += 10; }));
    const auto press = [&](std::initializer_list<DWORD> keys) {
        for (const DWORD k : keys) nm::onKey(k, 0, 0, FALSE, FALSE, FALSE, FALSE), nm::tick({&one, &two, &none});
    };
    press({VK_F12, VK_RETURN});
    is(nm::isOpen() && one.items[0].checked, "F12 opens, Enter switches the first row");
    press({VK_DOWN, VK_RIGHT});
    is(one.items[1].sel == 0 && fired == 1, "a list goes round and tells");
    press({VK_DOWN, VK_RIGHT, VK_DOWN, VK_UP, VK_UP, VK_RETURN});
    is(nm::g_tab == 1 && two.cur == 11 && two.top == 4 && fired == 11, "past the last row are the tabs; up from the first row wraps and scrolls");
    press({'E', VK_DOWN, VK_UP, VK_RETURN});
    is(nm::g_tab == 2 && nm::isOpen(), "a tab without rows does no harm");
    press({VK_BACK}), mouse::take(false);
    is(!nm::isOpen(), "Backspace closes");

    // every button of the panel answers where it is drawn, and only there
    for (const bool radar : {false, true}) {
        hud::Els e;
        e.radar = radar;
        bool seen[32] = {}, click = false;
        for (float y = 0.5f; y < 1.f; y += 0.004f)
            for (float x = 0.2f; x < 0.9f; x += 0.004f) {
                ui::g_pointer = {x, y, true, true, true, true, false, false, 0};
                seen[static_cast<int>(hud::elsPanel(e, 1000, &click))] = true;
            }
        for (int b = 1; b <= static_cast<int>(hud::Btn::Stage3); ++b) {
            const bool tones = b <= static_cast<int>(hud::Btn::Spot), radars = b >= static_cast<int>(hud::Btn::Front) && b <= static_cast<int>(hud::Btn::Clear);
            if (seen[b] != (tones ? !radar : radars ? radar : true)) ++wrong, printf("WRONG: button %d on the %s page\n", b, radar ? "radar" : "light");
        }
    }
    printf(wrong ? "menu and panel: %d wrong\n" : "menu and panel: ok\n", wrong);
    return wrong;
}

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
    if (scene == "check") return check();
    const auto panel = [](hud::Els e) {
        bool click = false;
        hud::elsPanel(e, 1000, &click);  // first drawn after a while: the knob is in place at once
    };
    hud::Els e;
    if (scene == "off") panel(e);
    if (scene == "code3") {
        e.stage = 3, e.siren = true, e.tone = hud::Btn::Auto, e.now = hud::Btn::Phaser, e.scene = 4 | 8, e.arrows = hud::Btn::ArrowRight;
        panel(e), hud::prompt("E", "PULL OVER THIS CAR"), hud::guide("SELECTED CAR", -0.4f, 23.f);
    }
    if (scene == "manual") e.stage = 1, e.manual = true, e.scene = 1, e.arrows = hud::Btn::ArrowWarn, panel(e);
    if (scene == "radar") e.stage = 2, e.radar = true, e.own = 46, e.target = 71, e.fastest = 104, e.locked = true, e.arrows = hud::Btn::ArrowBoth, panel(e);
    if (scene == "menu" || scene == "uniform") {
        static nm::Menu shift{"SHIFT", {}}, callouts{"CALLOUTS", {}}, uniform{"UNIFORM", {}}, lights{"LIGHTS", {}};
        shift.items = {nm::check("On Duty", "Starts your shift at the station, in uniform, beside your patrol car.", true),
                       nm::list("Station", "Vice City Police Department", {"Downtown - VCPD", "Vice Beach - VBPD", "Waning Sands - LCSO", "Ambrosia - APD", "Belville - BPD", "Capri - CPD", "Hamlet - HPD", "Waning Sands - WSPD", "Watson Bay - WBPD"}, 2),
                       nm::list("Patrol Car", "Your agency's cars.", {"Buffalo", "Stanier"}), nm::button("Save Position (dev)", "Writes where you stand to a file.")};
        shift.cur = 1;
        uniform.items = {nm::list("Type", "The uniforms this station's agency has.", {"Patrol", "Motor Unit"}), nm::button("Change Into It", "Press again for another version of the same uniform.")};
        for (const char* piece : {"Cap", "Glasses", "Shirt", "Vest", "Belt", "Gloves", "Trousers", "Boots"}) uniform.items.push_back(nm::check(piece, "Wear this piece, or take it off.", piece[0] != 'G'));
        uniform.cur = 8;
        nm::status(scene == "menu" ? "ON DUTY  VCPD" : "OFF DUTY", scene == "menu"), nm::g_toggleReq = true, nm::g_tab = scene == "menu" ? 0 : 2;
        for (int i = 0; i < 12; ++i) g->FillRectangle(&sky, 0, 0, W, H), Sleep(20), nm::tick({&shift, &callouts, &uniform, &lights});
    }
    if (scene == "stop") {
        static nm::Menu menu, sub;
        menu.subtitle = "MARISOL QUINTERO";
        sub.items.push_back(nm::button("x", ""));
        menu.items = {nm::submenu("Talk", "Ask them something.", &sub), nm::submenu("Check With Dispatch", "Run the name or the plate.", &sub),
                      nm::submenu("Search", "The person or the car.", &sub),
                      nm::button("Arrest", "Have a reason: a warrant, a stolen car, no licence, or something you found."),
                      nm::button("Back in the Car", "They get back in and wait."), nm::submenu("End the Stop", "Warning, ticket or let them go.", &sub)};
        menu.cur = 3;
        nm::open(&menu);
        for (int i = 0; i < 12; ++i) g->FillRectangle(&sky, 0, 0, W, H), Sleep(20), nm::tick({&menu});
        hud::guide("TRAFFIC STOP", 0.8f, 46.f);
        hud::say("DRIVER", "Evening, officer. Was I going too fast back there?");
        hud::card("DISPATCH: NAME CHECK", {{"Name", "Marisol Quintero"}, {"Born", "14 Mar 1988"}, {"Licence", "SUSPENDED", true}, {"Warrants", "Burglary", true}});
        hud::tick(GetTickCount64());
    }
    if (scene == "callout") {
        hud::card("CALLOUT: TERRORIST SHOOTING", {{"Place", "Vice City Shopping Plaza"}, {"District", "Crosstown"}, {"Distance", "0.9 km"}, {"Response", "CODE 99 - ALL UNITS", true}});
        hud::say("DISPATCH", "All units, all units. Code 99, terrorist shooting at Vice City Shopping Plaza, Crosstown.");
        hud::prompt("Y", "ACCEPT CALLOUT"), hud::guide("SELECTED CAR", -0.4f, 23.f), e.stage = 3, e.siren = true, panel(e);
        hud::tick(GetTickCount64());
    }
    CLSID png;
    CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png);
    return bmp.Save(wide(a[4]).c_str(), &png) == Ok ? 0 : 1;
}
