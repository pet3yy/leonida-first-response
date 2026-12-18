// The sounds of the player's own siren, made here: the game has one siren sound per car, and its other siren parts
// didn't audibly change it (user, Dec 18). Other police cars keep the game's.
#pragma once
#include <cstdint>
#include <vector>

namespace siren {

enum class Sound { Wail, Yelp, HiLo, Phaser };
constexpr int kSounds = 4;
const char* name(Sound s);
std::vector<int16_t> samples(Sound s);  // one pass, mono, radio::kRate

// From the script thread, once: writes them where ViceHook can play them from.
void init();
// Every frame. ON: they follow each other by themselves, from the wail; BURST: the phaser, at once.
void tick(bool on, bool burst, uint64_t now);
// The one sounding now.
Sound current();

// 0 quiet, 1 normal, 2 loud, remembered in LeonidaFR.ini. The game's own volume settings don't reach it.
int volume();
void setVolume(int v);

}  // namespace siren
