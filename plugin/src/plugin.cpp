// Leonida First Response: plugin entry, for VISE (its own entry is in host.cpp) and for ViceHook.
// The menu is our own (neonmenu.*), opened with F12 or the pad's View button.
#include "natives.h"  // includes main.h, types.h and nativecaller.h
#include "callout.h"
#include "duty.h"
#include "els.h"
#include "host.h"
#include "hud.h"
#include "neonmenu.h"
#include "pointer.h"
#include "preview.h"
#include "stop.h"
#include "traffic.h"
#include "uniform.h"

#include <string>

static HMODULE g_module;

static nm::Menu g_main{"SHIFT", {}}, g_callouts{"CALLOUTS", {}}, g_uniform{"UNIFORM", {}}, g_lights{"LIGHTS", {}};
static int g_station = 0, g_car = 0, g_kind = 0, g_piece = 0;

// Menu callbacks run inside the menu's input handling; anything that waits (teleport, outfits) runs from the
// script loop instead, after the menu has closed.
enum class Pending { None, OnDuty, OffDuty, SavePos, Dress, Piece, Callout, EndCallout };
static Pending g_pending = Pending::None;

static void note(const std::string& s) { showNotification(s.c_str()); }

// The cars and uniforms of the chosen station's force.
static void fillForce(nm::Item& cars, nm::Item& kinds) {
    cars.opts.clear(), kinds.opts.clear();
    for (const duty::PatrolCar& c : duty::patrolCars(g_station)) cars.opts.push_back(c.name);
    for (const uniform::Kind& k : uniform::kinds(duty::stations()[static_cast<size_t>(g_station)].code)) kinds.opts.push_back(k.label);
    cars.sel = kinds.sel = g_car = g_kind = 0;
}

// Rows 0 and 1 of the uniform menu stay; under them one switch per piece being worn.
static void fillPieces() {
    g_uniform.items.resize(2);
    const std::vector<uniform::Piece>& pieces = uniform::pieces();
    for (size_t i = 0; i < pieces.size(); ++i)
        g_uniform.items.push_back(nm::check(pieces[i].name.c_str(), "Wear this piece, or take it off.", pieces[i].on, [i](nm::Item&) {
            g_piece = static_cast<int>(i);
            g_pending = Pending::Piece;
        }));
    const int n = static_cast<int>(g_uniform.items.size());
    if (g_uniform.cur >= n) g_uniform.cur = g_uniform.top = 0;
}

static void buildMenus() {
    g_callouts.items.push_back(nm::button("Terrorist Shooting", "Dispatch calls it in right away (code 99, all units), at a public place near you. Press Y to accept.", [](nm::Item&) {
        if (!duty::onDuty()) return note("Go on duty first");
        g_pending = Pending::Callout;
        nm::close();
    }));
    g_callouts.items.push_back(nm::button("Cancel Callout", "Leave the callout you are on.", [](nm::Item&) { g_pending = Pending::EndCallout; }));

    std::vector<std::string> names;
    for (const duty::Station& s : duty::stations()) names.push_back(std::string(s.place) + " - " + s.short_);

    g_main.items.push_back(nm::check("On Duty", "Starts your shift at the station, in uniform, beside your patrol car.", false,
                                     [](nm::Item& i) {
                                         g_pending = i.checked ? Pending::OnDuty : Pending::OffDuty;
                                         nm::close();
                                     }));
    g_main.items.push_back(nm::list("Station", duty::stations()[0].agency, names, 0, [](nm::Item& i) {
        g_station = i.sel;
        i.desc = duty::stations()[static_cast<size_t>(i.sel)].agency;
        fillForce(g_main.items[2], g_uniform.items[0]);
    }));
    g_main.items.push_back(nm::list("Patrol Car", "Your agency's cars. The one you pick waits for you at the start of your next shift.", {}, 0,
                                    [](nm::Item& i) { g_car = i.sel; }));
    g_uniform.items.push_back(nm::list("Type", "The uniforms this station's agency has.", {}, 0, [](nm::Item& i) { g_kind = i.sel; }));
    g_uniform.items.push_back(nm::button("Change Into It", "Press again for another version of the same uniform.", [](nm::Item&) {
        if (duty::onDuty()) g_pending = Pending::Dress;
        else note("Go on duty first");
    }));
    fillForce(g_main.items[2], g_uniform.items[0]);
    g_lights.items.push_back(nm::list("Siren", "What your car sounds. Auto swaps wail and phaser by itself. While you drive: 2, 3 and 4.", {"Wail", "Phaser", "Auto"}, els::tone(), [](nm::Item& i) {
        if (!els::setTone(i.sel)) i.sel = 0, note("Only the wail works in this game version");
    }));
    static const char* const kStages[3] = {"Cruise", "Alert", "Code 3"};
    const std::vector<std::string> patterns = {"Pattern 1", "Pattern 2", "Pattern 3", "Pattern 4", "Pattern 5"};
    for (int s = 1; s <= 3; ++s)
        g_lights.items.push_back(nm::list(kStages[s - 1], "The light pattern of this place of the switch. Shown at once if it is on now.", patterns,
                                          els::pattern(s) - 1, [s](nm::Item& i) { els::setPattern(s, i.sel + 1); }));
    g_lights.items.push_back(nm::list("Work Lights", "How strong the alley, take down and spot lights shine.", {"Faint", "Low", "Medium", "Strong", "Blinding"}, els::brightness(),
                                      [](nm::Item& i) { els::setBrightness(i.sel); }));
    g_main.items.push_back(nm::button("Save Position (dev)", "Writes where you stand to LeonidaFR-positions.txt, to fix station spawns.",
                                      [](nm::Item&) { g_pending = Pending::SavePos; }));
}

// The car beside the menu: from the moment the Station or Patrol Car row is chosen until the tab is left.
static void showCar() {
    static bool on = false;
    const nm::Item* const row = nm::chosen();
    const Ped me = PLAYER::PLAYER_PED_ID();
    on = nm::tab() == &g_main && !callout::running() && (on || row == &g_main.items[1] || row == &g_main.items[2]) &&
         !PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE);  // nobody drives blind
    const std::vector<duty::PatrolCar> cars = on ? duty::patrolCars(g_station) : std::vector<duty::PatrolCar>{};
    preview::tick(on ? &cars[static_cast<size_t>(g_car)] : nullptr);
    if (nm::tab())  // looking around, shooting and aiming; the names are Red Dead 2's, which this game shares where known
        for (const Hash control : {0xA987235Fu, 0xD2047988u, 0x07CE1E61u, 0xF84FA74Fu}) PAD::DISABLE_CONTROL_ACTION(0, control, TRUE);
}

static void runPending() {
    const Pending p = g_pending;
    g_pending = Pending::None;
    switch (p) {
        case Pending::OnDuty:
            if (!duty::goOnDuty(g_station, g_car, g_kind)) g_main.items[0].checked = false;
            fillPieces();
            break;
        case Pending::OffDuty: {
            stop::cancel();
            callout::cancel("off duty");
            duty::goOffDuty();
            const std::string stops = stop::takeReport(), callouts = callout::takeReport();
            const std::string report = stops + (stops.empty() || callouts.empty() ? "" : ", ") + callouts;
            if (!report.empty()) note("Shift report: " + report);
            fillPieces();
            break;
        }
        case Pending::Dress:
            if (!uniform::wear(duty::stations()[static_cast<size_t>(g_station)].code, g_kind)) note("That uniform couldn't be loaded");
            fillPieces();
            break;
        case Pending::Piece:
            if (!uniform::setPiece(g_piece, !uniform::pieces()[static_cast<size_t>(g_piece)].on)) note("That piece couldn't be changed");
            fillPieces();
            break;
        case Pending::Callout: callout::summon(); break;
        case Pending::EndCallout:
            if (callout::running()) callout::cancel("by the player"), note("Callout cancelled");
            else note("You aren't on a callout");
            break;
        case Pending::SavePos: duty::savePosition(); break;
        default: break;
    }
}

// What the mod costs per frame, by part, into LeonidaFR.log every minute on duty. Waiting isn't counted.
struct Meter {
    static constexpr int kParts = 7;
    double sum[kParts] = {}, worst = 0.0, frame = 0.0;
    LARGE_INTEGER last{}, perSecond{};
    int frames = 0;
    ULONGLONG since = GetTickCount64();

    Meter() { QueryPerformanceFrequency(&perSecond); }
    void begin() { QueryPerformanceCounter(&last), frame = 0.0; }
    void part(int i) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        const double ms = 1000.0 * static_cast<double>(now.QuadPart - last.QuadPart) / static_cast<double>(perSecond.QuadPart);
        sum[i] += ms, frame += ms, last = now;
    }
    void end() {
        worst = frame > worst ? frame : worst, ++frames;
        if (GetTickCount64() - since < 60000) return;
        if (duty::onDuty()) {
            const auto avg = [this](int i) { return sum[i] / frames; };
            duty::log("cost: %.2f ms a frame, worst %.2f (menu %.2f, duty %.2f, search %.2f, lights %.2f, stops %.2f, callouts %.2f, drawing %.2f), %d frames",
                      avg(0) + avg(1) + avg(2) + avg(3) + avg(4) + avg(5) + avg(6), worst, avg(0), avg(1), avg(2), avg(3), avg(4), avg(5), avg(6), frames);
        }
        for (double& s : sum) s = 0.0;
        worst = 0.0, frames = 0, since = GetTickCount64();
    }
};

static void scriptMain() {
    host::init();
    nm::init();
    duty::init();
    traffic::init();
    els::init(g_module);
    stop::init();
    callout::init();
    buildMenus();  // after els, which knows the patterns
    duty::log("Leonida First Response loaded");
    Meter meter;
    for (;;) {
        meter.begin();
        g_lights.items[0].sel = els::tone();  // R changes it too
        nm::status(duty::onDuty() ? std::string("ON DUTY  ") + duty::stations()[static_cast<size_t>(duty::station())].short_ : "OFF DUTY", duty::onDuty());
        nm::tick({&g_main, &g_callouts, &g_uniform, &g_lights}), showCar(), meter.part(0);
        duty::tick(), meter.part(1);
        traffic::tick(), meter.part(2);
        els::tick(), meter.part(3);
        stop::tick(), meter.part(4);
        callout::tick(), meter.part(5);
        hud::tick(GetTickCount64()), pointer::tick(), meter.part(6);
        meter.end();
        if (g_pending != Pending::None) runPending();
        WAIT(0);
    }
}

void spawnerMain() {
    for (;; WAIT(0)) callout::work(), preview::work();
}

// VISE keeps a plugin that hooked the game in memory, so there it's told to stop; ViceHook unloads it.
void leonidaShutdown() {
    if (!host::ending()) return;
    els::shutdown();
    stop::shutdown();
    callout::shutdown();
    nm::shutdown();
    scriptUnregister(g_module);
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        scriptRegister(module, scriptMain);
        scriptRegister(module, spawnerMain);
    } else if (reason == DLL_PROCESS_DETACH) {
        leonidaShutdown();
    }
    return TRUE;
}
