// Everything the mod draws during play besides the menu: the emergency light controller, spoken lines, key prompts and
// the result card. Drawing only, no game calls, so it can be rendered outside the game (tests/hud_preview.cpp).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace hud {

struct Els {
    int stage;     // 0 off, 1-3
    bool siren;    // sounding at stage 3
    bool burst;    // held down by hand
    int pattern;   // of this stage, 1-5
};
// Every frame it should show, bottom right.
void elsPanel(const Els& e, uint64_t ms);

// Every frame it should show, bottom centre: "E  TALK TO THE DRIVER".
void prompt(const char* key, const std::string& text);

// A spoken line, shown for a few seconds.
void say(const std::string& who, const std::string& line);

struct Row {
    std::string name, value;
    bool bad = false;  // in red
};
// A card of results, top right; stays until clearCard().
void card(const std::string& title, const std::vector<Row>& rows);
void clearCard();

// Every frame: draws the line and the card that are up.
void tick(uint64_t ms);

}  // namespace hud
