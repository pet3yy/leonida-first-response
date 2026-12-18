// The police radio: alert tones, mic clicks and static, made here from scratch, under the dispatcher's subtitles.
#pragma once
#include <cstdint>
#include <vector>

namespace radio {

enum class Clip { Call, Talk, Key };  // alert and a long message; a message; a short reply
constexpr int kRate = 24000;
// The sound itself, mono, 16 bit.
std::vector<int16_t> samples(Clip c);

// Once, from the script thread: writes the sounds to the temp folder, where ViceHook can play them from.
void init();
void play(Clip c);

}  // namespace radio
