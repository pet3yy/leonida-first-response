// The police uniform: an officer's clothes on the player's own head, hair and body, piece by piece.
#pragma once
#include "main.h"

#include <string>
#include <vector>

namespace uniform {

struct Kind {
    const char* label;   // "Patrol"
    const char* suffix;  // of the officer models: s_<m|f>_x_<force>_<suffix>_00
};
// The uniforms the game has for a force (its code, see duty::Station), the everyday one first.
std::vector<Kind> kinds(const std::string& force);

struct Piece {
    uint64_t item;     // kit hash in the low half, its state in the high half
    std::string name;  // "Hat", or "Item 3" when the game's tags don't tell
    bool on;
};
// What the uniform being worn is made of; empty out of uniform.
const std::vector<Piece>& pieces();

// Script fiber only: these wait for the game to load clothes.
// Puts one on. Each officer is dressed a little differently, so asking again can give another version.
bool wear(const std::string& force, int kind);
bool setPiece(int piece, bool on);
// Back to what the player wore before the first wear().
void takeOff();

}  // namespace uniform
