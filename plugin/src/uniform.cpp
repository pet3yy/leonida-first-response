#include "uniform.h"

#include "duty.h"
#include "hash64.h"
#include "host.h"
#include "natives.h"

#include <algorithm>
#include <cstring>

namespace uniform {
namespace {

uint32_t g_own = 0;      // the player's look before the uniform
uint32_t g_uniform = 0;  // the whole uniform on the player; held, so its clothes stay loaded and can go back on
std::vector<Piece> g_pieces;

uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) h += static_cast<uint8_t>(*s), h += h << 10, h ^= h >> 6;
    h += h << 3, h ^= h >> 11;
    return h + (h << 15);
}

bool peek(uint64_t at, void* to, size_t n) {  // a bad address fails instead of crashing
    SIZE_T got = 0;
    return at && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), to, n, &got) && got == n;
}

// The clothes in an outfit, without the head, hair and body (flag 0 leaves those out). The native hands back a game
// script array that is only good this frame: count at +0x08, element size at +0x10, elements from +0x28 (layout from
// the notes of VISE and ragetools/vi-natives). It writes 24 bytes; a smaller buffer crashes the game later.
std::vector<uint64_t> clothesIn(uint32_t outfit) {
    alignas(16) uint64_t out[6] = {};
    if (!vh::invoke<BOOL>(0x279EBA5C6B88DD2Full, static_cast<int>(outfit), reinterpret_cast<Any>(out), 0)) return {};
    uint32_t count = 0, size = 0;
    if (!peek(out[0] + 0x08, &count, 4) || !peek(out[0] + 0x10, &size, 4) || size != 8 || count == 0 || count > 255) {
        duty::log("uniform: clothes list not understood (count %u, size %u)", count, size);
        return {};
    }
    std::vector<uint64_t> items(count);
    if (!peek(out[0] + 0x28, items.data(), count * sizeof(uint64_t))) return {};
    return items;
}

bool insert(uint32_t outfit, uint64_t item) {
    return vh::invoke<BOOL>(0x702229C7017811F7ull, static_cast<int>(outfit), item) != FALSE;
}

// The ped as they are, wearing ITEMS in place of their clothes. Gives the outfit, to release; 0 when it failed.
uint32_t dress(Ped p, std::vector<uint64_t> items) {
    const uint32_t look = host::outfitSave(p);
    if (!look) return 0;
    for (const uint64_t worn : clothesIn(look))
        vh::invoke<BOOL>(0x015459341C6A1F83ull, static_cast<int>(look), static_cast<int>(static_cast<uint32_t>(worn)));
    const size_t all = items.size();
    for (const ULONGLONG end = GetTickCount64() + 2000;; WAIT(0)) {  // the game refuses clothes it hasn't loaded yet
        items.erase(std::remove_if(items.begin(), items.end(), [look](uint64_t i) { return insert(look, i); }), items.end());
        if (items.empty() || GetTickCount64() > end) break;
    }
    for (const uint64_t i : items) duty::log("uniform: the game refused piece %016llX", static_cast<unsigned long long>(i));
    if ((all == 0 || items.size() < all) && host::outfitApply(p, look)) return look;
    host::outfitRelease(look);
    return 0;
}

// What a piece is, from the game's own tags. Only some of these names are known to exist; the log shows which hit.
std::string nameOf(uint64_t item) {
    static const struct { const char *tag, *name; } kTags[] = {
        {"helmets", "Helmet"}, {"hats", "Hat"}, {"sunglasses", "Sunglasses"}, {"glasses", "Glasses"}, {"eyewear", "Glasses"},
        {"masks", "Mask"}, {"headphones", "Headset"}, {"gloves", "Gloves"}, {"watches", "Watch"}, {"vests", "Vest"},
        {"armour", "Body Armour"}, {"armor", "Body Armour"}, {"holsters", "Holster"}, {"belts", "Belt"}, {"ties", "Tie"},
        {"badges", "Badge"}, {"jackets", "Jacket"}, {"socks", "Socks"}, {"shoes", "Shoes"}, {"footwear", "Shoes"},
        {"shorts", "Shorts"}, {"pants", "Trousers"}, {"bottoms", "Trousers"}, {"tshirts", "Undershirt"}, {"shirts", "Shirt"},
        {"tops", "Shirt"}, {"accessories", "Accessory"}};
    // The only way to ask: put the piece in an outfit of its own and see if removing by tag takes it out.
    const int probe = vh::invoke<int>(0xF3C87E2F9F2FF6B1ull);
    std::string name;
    if (probe && (probe & 0xFFFF) != 0xFFFF) {
        if (insert(static_cast<uint32_t>(probe), item))
            for (const auto& t : kTags)
                if (vh::invoke<BOOL>(0xE046A2B252AF148Full, probe, static_cast<int>(joaat(t.tag)))) { name = t.name; break; }
        host::outfitRelease(static_cast<uint32_t>(probe));
    }
    return name;
}

void setPieces(const std::vector<uint64_t>& items) {
    g_pieces.clear();
    for (const uint64_t i : items) {
        std::string name = nameOf(i);
        if (name.empty()) name = "Item " + std::to_string(g_pieces.size() + 1);
        const auto same = std::count_if(g_pieces.begin(), g_pieces.end(), [&name](const Piece& p) { return p.name.rfind(name, 0) == 0; });
        if (same && name.rfind("Item ", 0) != 0) name += " " + std::to_string(same + 1);
        duty::log("uniform: piece %016llX %s", static_cast<unsigned long long>(i), name.c_str());
        g_pieces.push_back({i, name, true});
    }
}

bool wearFrom(const std::string& model) {
    const Ped p = PLAYER::PLAYER_PED_ID();
    Vector3 behind;
    behind.x = 0.f, behind.y = -3.f, behind.z = 0.f;
    Ped cop;
    if (!host::spawnPed(vm::name64(model), ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, behind), 0.f, &cop)) {
        if (cop.valid()) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&cop));
        duty::log("uniform %s: no such officer (see the lines above, or ViceHook.log)", model.c_str());
        return false;
    }
    ENTITY::SET_ENTITY_VISIBLE(cop, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(cop, TRUE);

    if (!g_own) g_own = host::outfitSave(p);
    const uint32_t theirs = host::outfitSave(cop);
    const std::vector<uint64_t> items = theirs ? clothesIn(theirs) : std::vector<uint64_t>();
    const uint32_t worn = items.empty() ? 0 : dress(p, items);
    if (worn) setPieces(items);
    if (theirs) host::outfitRelease(theirs);
    ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&cop));  // only now: their clothes are loaded while they are here
    duty::log("uniform %s: %d pieces, %s", model.c_str(), static_cast<int>(items.size()), worn ? "on, own face kept" : "NOT put on");
    if (!worn) return false;
    if (g_uniform) host::outfitRelease(g_uniform);
    g_uniform = worn;
    return true;
}

}  // namespace

// From the game's officer names (Kerosene's peds.txt), those that exist for both men and women.
std::vector<Kind> kinds(const std::string& force) {
    constexpr Kind kPatrol{"Patrol", "policeambient"}, kResponse{"Response", "policedispatch"}, kBike{"Motorcycle", "policebike"},
        kBeach{"Beach", "policebeach"}, kBoat{"Marine", "policeboat"};
    if (force == "vc") return {kResponse, kBike};
    if (force == "vb") return {kPatrol, kResponse, kBike, kBeach};
    if (force == "ab") return {kResponse, kBoat};
    if (force == "ws") return {kResponse};
    if (force == "lc" || force == "ca") return {kPatrol, kResponse, kBoat};
    return {kPatrol, kResponse};
}

const std::vector<Piece>& pieces() { return g_pieces; }

bool wear(const std::string& force, int kind) {
    const char* sex = PED::IS_PED_MALE(PLAYER::PLAYER_PED_ID()) ? "m" : "f";
    const std::vector<Kind> all = kinds(force);
    if (kind < 0 || kind >= static_cast<int>(all.size())) kind = 0;
    for (size_t i = 0; i < all.size(); ++i) {  // the chosen one, else whichever of the force's the game will give
        const Kind& k = all[(static_cast<size_t>(kind) + i) % all.size()];
        if (wearFrom(std::string("s_") + sex + "_x_" + force + "_" + k.suffix + "_00")) return true;
    }
    return false;
}

bool setPiece(int piece, bool on) {
    if (piece < 0 || piece >= static_cast<int>(g_pieces.size())) return false;
    g_pieces[static_cast<size_t>(piece)].on = on;
    std::vector<uint64_t> items;
    for (const Piece& p : g_pieces)
        if (p.on) items.push_back(p.item);
    const uint32_t worn = dress(PLAYER::PLAYER_PED_ID(), items);
    duty::log("uniform: %s %s%s", g_pieces[static_cast<size_t>(piece)].name.c_str(), on ? "on" : "off", worn ? "" : ", FAILED");
    if (!worn) return g_pieces[static_cast<size_t>(piece)].on = !on, false;
    host::outfitRelease(worn);  // g_uniform stays: it keeps the pieces that are off loaded
    return true;
}

void takeOff() {
    if (g_own) {
        if (host::outfitApply(PLAYER::PLAYER_PED_ID(), g_own)) host::outfitRelease(g_own), g_own = 0;
        else duty::log("uniform: own clothes failed to go back on, kept for the next time off duty");
    }
    if (g_uniform) host::outfitRelease(g_uniform), g_uniform = 0;
    g_pieces.clear();
}

}  // namespace uniform
