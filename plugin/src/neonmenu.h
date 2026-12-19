// The mod's own menu, drawn with the overlay calls in the look of the light panel (ui.h). Two forms: a window with tabs,
// the choices on the left and what they mean on the right; and a small card for menus used in the middle of play.
// The window takes the mouse from the camera; the card leaves it, and answers to it only where the cursor is free.
// Keyboard and pad work on both.
#pragma once
#include "main.h"

#include <functional>
#include <string>
#include <vector>

namespace nm {

enum class Kind { Button, Check, List, Sub };
struct Menu;

struct Item {
    Kind kind = Kind::Button;
    std::string label, desc;
    bool checked = false;
    std::vector<std::string> opts;
    int sel = 0;
    Menu* sub = nullptr;
    std::function<void(Item&)> onChange;  // Button: pressed. Check/List: value changed.
};

struct Menu {
    std::string subtitle;  // the tab's name, or the card's title
    std::vector<Item> items;
    int cur = 0, top = 0;
};

inline Item button(const char* label, const char* desc, std::function<void(Item&)> fn = {}) {
    Item i; i.kind = Kind::Button; i.label = label; i.desc = desc; i.onChange = std::move(fn); return i;
}
inline Item check(const char* label, const char* desc, bool on, std::function<void(Item&)> fn = {}) {
    Item i; i.kind = Kind::Check; i.label = label; i.desc = desc; i.checked = on; i.onChange = std::move(fn); return i;
}
inline Item list(const char* label, const char* desc, std::vector<std::string> opts, int sel = 0,
                 std::function<void(Item&)> fn = {}) {
    Item i; i.kind = Kind::List; i.label = label; i.desc = desc; i.opts = std::move(opts); i.sel = sel;
    i.onChange = std::move(fn); return i;
}
inline Item submenu(const char* label, const char* desc, Menu* m) {
    Item i; i.kind = Kind::Sub; i.label = label; i.desc = desc; i.sub = m; return i;
}

// From the script thread, once.
void init();
// Closes the menu (it fades out). Any time on the script thread.
void close();
// Opens M on its own as a card, instead of the window; Back closes it. M has to outlive the menu.
void open(Menu* m);
bool isOpen();
// Of the window: the row the cursor is on, and the tab; null while it is closed.
const Item* chosen();
const Menu* tab();
bool isOpen(const Menu* root);  // M or a submenu of it, opened with open(M)
// At the top right of the window: where the shift stands, in colour while on duty.
void status(const std::string& text, bool onDuty);
// From DllMain on detach.
void shutdown();
// Every frame from the script loop: reads input, draws. Pass the window's tabs.
void tick(const std::vector<Menu*>& tabs);

}  // namespace nm
