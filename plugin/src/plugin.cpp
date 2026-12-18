// Leonida First Response: plugin entry. Only ViceHook's public API is used, so it runs on any layer ViceHook supports.
// The menu is our own (neonmenu.*), opened with F12 or the pad's View button.
#include "natives.h"  // includes main.h, types.h and nativecaller.h
#include "duty.h"
#include "els.h"
#include "neonmenu.h"
#include "pointer.h"

#include <string>

static HMODULE g_module;

static nm::Menu g_main{"PATROL MENU", {}}, g_callouts{"CALLOUT TYPES", {}};
static int g_station = 0, g_car = 0;

// Menu callbacks run inside the menu's input handling; anything that waits (teleport, outfits) runs from the
// script loop instead, after the menu has closed.
enum class Pending { None, OnDuty, OffDuty, SavePos };
static Pending g_pending = Pending::None;

static void note(const std::string& s) { showNotification(s.c_str()); }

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
    }));
    std::vector<std::string> cars;
    for (const duty::PatrolCar& c : duty::patrolCars()) cars.push_back(c.name);
    g_main.items.push_back(nm::list("Patrol Car", "The car waiting for you at the start of your next shift.", cars, 0,
                                    [](nm::Item& i) { g_car = i.sel; }));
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
            if (!duty::goOnDuty(g_station, g_car)) g_main.items[0].checked = false;
            break;
        case Pending::OffDuty: duty::goOffDuty(); break;
        case Pending::SavePos: duty::savePosition(); break;
        default: break;
    }
}

static void scriptMain() {
    buildMenus();
    nm::init("Leonida", "FIRST RESPONSE");
    duty::init();
    els::init();
    duty::log("Leonida First Response loaded");
    for (;;) {
        nm::tick(&g_main);
        duty::tick();
        els::tick();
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
        nm::shutdown();
        scriptUnregister(module);
    }
    return TRUE;
}
