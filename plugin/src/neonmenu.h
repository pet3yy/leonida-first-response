// NeonMenu: the plugin's own menu, drawn with ViceHook's overlay calls (no ViceMenu/Kerosene involved).
// Look: Vice City night, slanted neon rows, synthwave banner. Layout idea (banner / subtitle / list / description)
// follows the familiar police-mod menus; all art is drawn from rects, polys and lines, so there are no assets.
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
    std::string subtitle;
    std::vector<Item> items;
    int cur = 0, top = 0;
    bool compact = false;  // no banner: for menus used in the middle of play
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
void init(const char* bannerTitle, const char* tagline);
// Closes the menu (it fades out). Any time on the script thread.
void close();
// Opens M on its own instead of the root menu; Back closes it. M has to outlive the menu.
void open(Menu* m);
bool isOpen();
bool isOpen(const Menu* root);  // M or a submenu of it, opened with open(M)
// The game window's width / height, for anything else that draws.
float aspect();
// Width of a text in window heights. Measured once and remembered: measuring is the slow part of drawing.
float textWidth(const std::string& s, float size, int font);
// From DllMain on detach.
void shutdown();
// Every frame from the script loop: reads input, draws. Pass the root menu.
void tick(Menu* root);

}  // namespace nm
