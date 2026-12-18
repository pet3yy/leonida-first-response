// Leonida First Response: plugin entry. Only ViceHook's public API is used, so it runs on any layer ViceHook supports.
// The menu is our own (neonmenu.*), opened with F12 or the pad's View button.
#include "natives.h"  // includes main.h, types.h and nativecaller.h
#include "callout.h"
#include "duty.h"
#include "els.h"
#include "hud.h"
#include "neonmenu.h"
#include "pointer.h"
#include "siren.h"
#include "stop.h"
#include "traffic.h"
#include "uniform.h"

#include <string>

static HMODULE g_module;

static nm::Menu g_main{"PATROL MENU", {}}, g_callouts{"CALLOUTS", {}}, g_uniform{"UNIFORM", {}}, g_lights{"EMERGENCY LIGHTS", {}};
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
    g_callouts.items.push_back(nm::button("Active Shooter", "Dispatch calls it in right away, at a public place near you. Press Y to accept.", [](nm::Item&) {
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
    g_main.items.push_back(nm::submenu("Uniform", "Choose the uniform and which pieces of it you wear.", &g_uniform));
    const std::vector<std::string> patterns = {"Pattern 1", "Pattern 2", "Pattern 3", "Pattern 4", "Pattern 5"};
    for (int s = 1; s <= 3; ++s)
        g_lights.items.push_back(nm::list(("Stage " + std::to_string(s)).c_str(), "The light pattern of this stage. Shown at once if it is on now.", patterns,
                                          els::pattern(s) - 1, [s](nm::Item& i) { els::setPattern(s, i.sel + 1); }));
    g_lights.items.push_back(nm::list("Siren Volume", "The siren of your own car. The game's volume settings don't change it.", {"Quiet", "Normal", "Loud"}, siren::volume(),
                                      [](nm::Item& i) { siren::setVolume(i.sel); }));
    g_main.items.push_back(nm::submenu("Emergency Lights", "The light pattern of each stage, and the siren's volume.", &g_lights));
    g_main.items.push_back(nm::submenu("Callouts", "Have dispatch call one in.", &g_callouts));
    g_main.items.push_back(nm::button("Request Backup", "Call nearby units to your position. (coming soon)",
                                      [](nm::Item&) { note("Backup isn't in yet"); }));
    g_main.items.push_back(nm::button("Save Position (dev)", "Writes where you stand to LeonidaFR-positions.txt, to fix station spawns.",
                                      [](nm::Item&) { g_pending = Pending::SavePos; }));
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
    nm::init("Leonida", "FIRST RESPONSE");
    duty::init();
    traffic::init();
    els::init();
    stop::init();
    callout::init();
    buildMenus();  // after els, which knows the patterns
    duty::log("Leonida First Response loaded");
    Meter meter;
    for (;;) {
        meter.begin();
        nm::tick(&g_main), meter.part(0);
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
    for (;; WAIT(0)) callout::work();
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        scriptRegister(module, scriptMain);
        scriptRegister(module, spawnerMain);
    } else if (reason == DLL_PROCESS_DETACH) {
        els::shutdown();
        stop::shutdown();
        callout::shutdown();
        nm::shutdown();
        scriptUnregister(module);
    }
    return TRUE;
}
