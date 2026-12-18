// LSPDFR for GTA VI: plugin entry. Only ViceHook's public API is used, so it runs on any layer ViceHook supports.
// The menu is our own (neonmenu.*), opened with F12 or the pad's View button. Items are placeholders until the systems exist.
#include "natives.h"  // includes main.h, types.h and nativecaller.h
#include "neonmenu.h"

static HMODULE g_module;

static void note(const std::string& s) { showNotification(s.c_str()); }

static nm::Menu g_main{"PATROL MENU", {}}, g_callouts{"CALLOUT TYPES", {}}, g_voices{"SELECT YOUR VOICE", {}};

static void buildMenus() {
    for (const char* v : {"White LSPD Male 1", "White LSPD Male 2", "Black LSPD Male 1", "Black LSPD Male 2",
                          "White Sheriff Male 1", "White Sheriff Male 2", "Black Sheriff Male 1", "Black Sheriff Male 2"})
        g_voices.items.push_back(nm::button(v, "Voice used for radio and dialogue. (placeholder)",
                                            [](nm::Item& i) { note("Voice: " + i.label); }));

    for (const char* c : {"Traffic Stop", "Robbery in Progress", "Vehicle Pursuit", "Domestic Disturbance", "Shots Fired"})
        g_callouts.items.push_back(nm::check(c, "Allow this callout type to be dispatched. (placeholder)", true,
                                             [](nm::Item& i) { note(i.label + (i.checked ? ": on" : ": off")); }));

    g_main.items.push_back(nm::check("On Duty", "Start or end your shift. (placeholder)", false,
                                     [](nm::Item& i) { note(i.checked ? "You are on duty" : "You are off duty"); }));
    g_main.items.push_back(nm::list("Agency", "Which department you patrol for.", {"LSPD", "Sheriff", "State Police"}, 0,
                                    [](nm::Item& i) { note("Agency: " + i.opts[static_cast<size_t>(i.sel)]); }));
    g_main.items.push_back(nm::list("Start Location", "Where each shift begins.", {"Station", "Apartment", "Last Position"}));
    g_main.items.push_back(nm::submenu("Callouts", "Choose which callouts can come in.", &g_callouts));
    g_main.items.push_back(nm::submenu("Voice Selector", "Pick the officer voice.", &g_voices));
    g_main.items.push_back(nm::button("Request Backup", "Call nearby units to your position. (placeholder)",
                                      [](nm::Item&) { note("Backup requested (not implemented yet)"); }));
}

static void scriptMain() {
    buildMenus();
    nm::init("LSPDFR");
    for (;;) {
        nm::tick(&g_main);
        WAIT(0);
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        scriptRegister(module, scriptMain);
    } else if (reason == DLL_PROCESS_DETACH) {
        nm::shutdown();
        scriptUnregister(module);
    }
    return TRUE;
}
