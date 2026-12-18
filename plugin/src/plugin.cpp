// A minimal ViceHook plugin: a page "LSPDFR" in ViceMenu > Plugins (or any menu that shows ViceHook's menu pages),
// with one item, "Heal me". ViceHook 0.12.0 or newer.
#include "natives.h"  // includes main.h, types.h and nativecaller.h

static HMODULE g_module;

// Menu callbacks run on the script thread as this plugin's script: natives are fine here, WAIT is not.
static void healMe(int, int, int, void*) {
    Ped me = PLAYER::PLAYER_PED_ID();
    ENTITY::SET_ENTITY_HEALTH(me, ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE), Entity{}, FALSE, FALSE);
    showNotification("LSPDFR: healed");
}

static void scriptMain() {
    const int page = menuPageAdd(g_module, "LSPDFR");
    VhMenuItem heal{sizeof(VhMenuItem)};
    heal.kind = VH_ITEM_ACTION;
    heal.label = "Heal me";
    heal.callback = healMe;
    menuItemAdd(page, &heal);
    for (;;) WAIT(0);  // nothing to do each frame; a plugin's own work goes here
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        scriptRegister(module, scriptMain);
    } else if (reason == DLL_PROCESS_DETACH) {
        scriptUnregister(module);  // its menu page goes with it
    }
    return TRUE;
}
