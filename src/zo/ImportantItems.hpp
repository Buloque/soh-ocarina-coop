#pragma once
// Which pickups are worth a notification to the others: equipment, main items, map and keys.
// (Songs, medallions and stones arrive through the team progress and are announced there.)
#include <chrono>
#include <map>
#include <tuple>

namespace ZeldaOnline {
// A shared chest arrives twice (chest flag and shared item): announce it once.
inline bool FirstNotice(int sender, int modIndex, int getItemId) {
    static std::map<std::tuple<int, int, int>, std::chrono::steady_clock::time_point> seen;
    const auto now = std::chrono::steady_clock::now();
    auto& last = seen[std::make_tuple(sender, modIndex, getItemId)];
    const bool first = last.time_since_epoch().count() == 0 || now - last > std::chrono::seconds(2);
    if (first) last = now;
    return first;
}

inline bool IsImportantItem(const GetItemEntry& entry) {
    if (entry.modIndex != MOD_NONE)
        return entry.getItemCategory == ITEM_CATEGORY_MAJOR || entry.getItemCategory == ITEM_CATEGORY_SMALL_KEY ||
               entry.getItemCategory == ITEM_CATEGORY_BOSS_KEY;
    switch (entry.getItemId) {
        case GI_SWORD_KOKIRI: case GI_SWORD_BGS: case GI_SWORD_KNIFE:
        case GI_SHIELD_DEKU: case GI_SHIELD_HYLIAN: case GI_SHIELD_MIRROR:
        case GI_TUNIC_GORON: case GI_TUNIC_ZORA: case GI_BOOTS_IRON: case GI_BOOTS_HOVER:
        case GI_BRACELET: case GI_GAUNTLETS_SILVER: case GI_GAUNTLETS_GOLD:
        case GI_SCALE_SILVER: case GI_SCALE_GOLDEN: case GI_WALLET_ADULT: case GI_WALLET_GIANT:
        case GI_QUIVER_40: case GI_QUIVER_50: case GI_BULLET_BAG_40: case GI_BULLET_BAG_50:
        case GI_BOMB_BAG_20: case GI_BOMB_BAG_30: case GI_BOMB_BAG_40:
        case GI_SLINGSHOT: case GI_BOW: case GI_BOOMERANG: case GI_HOOKSHOT: case GI_LONGSHOT:
        case GI_HAMMER: case GI_LENS: case GI_OCARINA_FAIRY: case GI_OCARINA_OOT:
        case GI_KEY_SMALL: case GI_KEY_BOSS: case GI_MAP:
            return true;
        default:
            return false;
    }
}

// Quest status bit -> name, only songs, medallions and spiritual stones.
inline const char* QuestItemName(int bit) {
    static const char* const names[] = {
        "Medalhao da Floresta", "Medalhao do Fogo", "Medalhao da Agua", "Medalhao do Espirito",
        "Medalhao das Sombras", "Medalhao da Luz", "Minueto da Floresta", "Bolero do Fogo",
        "Serenata da Agua", "Requiem do Espirito", "Noturno das Sombras", "Preludio da Luz",
        "Cancao de Ninar da Zelda", "Cancao da Epona", "Cancao da Saria", "Cancao do Sol",
        "Cancao do Tempo", "Cancao das Tempestades", "Esmeralda Kokiri", "Rubi Goron", "Safira Zora"
    };
    return bit >= 0 && bit < 21 ? names[bit] : nullptr;
}
} // namespace ZeldaOnline
