# Third-party material

`SDK/` is the SDK folder of the ViceHook 0.15.0 release (MIT, `SDK/LICENSE`, https://github.com/0x000NULL/vicehook).
The project was started from its plugin template, under the same licence.

`SDK/vise/vise.h` is from VISE 0.9.0 (MIT, `SDK/vise/LICENSE`, https://github.com/letilav0/VISE).

`SDK/inc/natives.h` is adapted from the GTA VI NativeDB of
ScriptHook VI (`github.com/modpapi/scripthook-vi`, no longer online), licensed under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/): ViceHook turns each entry
into a C++ wrapper. The licence grants nothing over GTA VI or other Rockstar Games / Take-Two material.

## In our own source
- ViceHook (MIT, `SDK/LICENSE`): `src/hash64.h` is a copy; `src/host.cpp` (making cars and peds, giving weapons,
  outfits), `src/mouse.cpp` (the low-level mouse hook), `src/traffic.cpp` (the game's lists of cars and peds) and the
  ground search in `src/duty.cpp` are adapted from it.
- Kerosene (MIT, `LICENSE-kerosene`, https://github.com/ACDevkit/Kerosene): the police presets, siren parts and
  unlocking in `src/duty.cpp`, the officers' model names in `src/uniform.cpp`.
- `src/places.inc` and the stations in `src/duty.cpp`: from "GTA VI Landmarks Data" by gtadb.org and contributors,
  https://map.gtadb.org, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); selected, shortened and moved to streets.
