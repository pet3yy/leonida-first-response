// Everything the mod draws during play besides the menu: the emergency light panel, spoken lines, key prompts and
// the result card. Drawing only, no game calls, so it can be rendered outside the game (tests/hud_preview.cpp).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace hud {

// Every button of the panel. The order matters: els.cpp maps the number row onto Man..ArrowWarn and Front..Clear.
enum class Btn {
    None, Man, Auto, Wail, Phaser, LeftAlley, RightAlley, TakeDown, Spot, ArrowLeft, ArrowBoth, ArrowRight, ArrowWarn,
    Front, Rear, Lock, Clear, TabLights, TabRadar, Stage0, Stage1, Stage2, Stage3
};
struct Els {
    int stage = 0;           // 0 off, 1-3
    bool siren = false;      // sounding
    bool manual = false;     // sounding for as long as it's held
    Btn tone = Btn::Wail;    // Auto, Wail or Phaser: the chosen one
    Btn now = Btn::Wail;     // Wail or Phaser: the one heard at this moment
    unsigned scene = 0;      // bit 0 left alley, 1 right alley, 2 take down, 3 spot
    Btn arrows = Btn::None;  // ArrowLeft..ArrowWarn
    bool radar = false;      // the radar page
    bool rear = false, locked = false;
    int own = 0, target = -1, fastest = -1;  // miles an hour, -1: nothing
};
// Every frame it should show, bottom right. The button under the mouse while it is held down (None: none); CLICK: it
// went down this frame.
Btn elsPanel(const Els& e, uint64_t ms, bool* click);

// Every frame it should show, bottom centre: "E  TALK TO THE DRIVER".
void prompt(const char* key, const std::string& text);

// Every frame it should show, at the top: which way something is and how far. Its place on the screen is fixed and only
// the arrow turns (radians, 0 ahead, clockwise): a marker drawn over a moving thing trails behind the picture, since
// we draw once per real frame and frame generation shows several in between.
void guide(const std::string& text, float angle, float metres);

// A spoken line, shown for a few seconds.
void say(const std::string& who, const std::string& line);

struct Row {
    std::string name, value;
    bool bad = false;  // in red
};
// A card of results, top right; for 15 seconds or until clearCard().
void card(const std::string& title, const std::vector<Row>& rows);
void clearCard();

// Every frame: draws the line and the card that are up.
void tick(uint64_t ms);

}  // namespace hud
