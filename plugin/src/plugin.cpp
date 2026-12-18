// Leonida First Response: plugin entry. Only ViceHook's public API is used, so it runs on any layer ViceHook supports.
// The menu is our own (neonmenu.*), opened with F12 or the pad's View button.
#include "natives.h"  // includes main.h, types.h and nativecaller.h
#include "duty.h"
#include "els.h"
#include "hud.h"
#include "neonmenu.h"
#include "pointer.h"
#include "stop.h"
#include "uniform.h"

#include <string>

static HMODULE g_module;

static nm::Menu g_main{"PATROL MENU", {}}, g_callouts{"CALLOUT TYPES", {}}, g_uniform{"UNIFORM", {}}, g_lights{"EMERGENCY LIGHTS", {}};
static int g_station = 0, g_car = 0, g_kind = 0, g_piece = 0;

// Menu callbacks run inside the menu's input handling; anything that waits (teleport, outfits) runs from the
// script loop instead, after the menu has closed.
enum class Pending { None, OnDuty, OffDuty, SavePos, Dress, Piece };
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
    for (const char* c : {"Traffic Stop", "Robbery in Progress", "Vehicle Pursuit", "Domestic Disturbance", "Shots Fired"})
        g_callouts.items.push_back(nm::check(c, "Allow this callout type to be dispatched. (coming soon)", true,
                                             [](nm::Item& i) { note(i.label + (i.checked ? ": on" : ": off")); }));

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
    g_main.items.push_back(nm::submenu("Emergency Lights", "Choose the light pattern of each stage.", &g_lights));
    g_main.items.push_back(nm::submenu("Callouts", "Choose which callouts can come in.", &g_callouts));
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
            duty::goOffDuty();
            const std::string report = stop::takeReport();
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
        case Pending::SavePos: duty::savePosition(); break;
        default: break;
    }
}

static void scriptMain() {
    nm::init("Leonida", "FIRST RESPONSE");
    duty::init();
    els::init();
    stop::init();
    buildMenus();  // after els, which knows the patterns
    duty::log("Leonida First Response loaded");
    for (;;) {
        nm::tick(&g_main);
        duty::tick();
        els::tick();
        stop::tick();
        hud::tick(GetTickCount64());
        pointer::tick();
        if (g_pending != Pending::None) runPending();
        WAIT(0);
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        scriptRegister(module, scriptMain);
    } else if (reason == DLL_PROCESS_DETACH) {
        els::shutdown();
        stop::shutdown();
        nm::shutdown();
        scriptUnregister(module);
    }
    return TRUE;
}
