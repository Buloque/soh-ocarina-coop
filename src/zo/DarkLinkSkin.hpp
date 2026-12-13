#pragma once

// Each Dark Link is drawn with the model of the skin of whoever fights it: mine with the skin of my Link, a friend's
// mirror (see DarkLinkDuel.hpp) with the friend's skin. Sword, shield and sheath are limbs of that skeleton, so
// swapping the skeleton is enough. Skins without a Dark Link keep the game's own.

#include <unordered_map>

#include "PlayerSkin/PlayerSkin.h"
#include "soh/ResourceManagerHelpers.h"

namespace ZeldaOnline::DarkLinkSkin {

inline void Apply(Actor* actor, PlayState* play, const PlayerSkin* skin) {
    struct Swap {
        FlexSkeletonHeader* header;
        void** skeleton;
    };
    static std::unordered_map<const Actor*, Swap> sSwapped;

    Player* dark = reinterpret_cast<Player*>(actor);
    if (skin == nullptr || actor->init != nullptr || dark->skelAnime.animation == nullptr) return;

    // A new Dark Link may reuse the address of a dead one: only trust the entry while its skeleton is still ours.
    auto it = sSwapped.find(actor);
    const bool swapped = it != sSwapped.end() && it->second.skeleton == dark->skelAnime.skeleton;
    FlexSkeletonHeader* current = swapped ? it->second.header : PlayerSkin_GetVanilla()->darkSkel;
    if (current == skin->darkSkel) return;

    // Loaded without a SkelAnime so the game's skeleton patcher keeps no entry for it: the game only drops one entry
    // when the actor dies, and a second one would point at freed memory. A skeleton of another size would write past
    // the joint tables, and a skin may come from another player.
    SkeletonHeader* header = ResourceMgr_LoadSkeletonByName((const char*)skin->darkSkel, nullptr);
    if (header == nullptr || header->limbCount != PLAYER_LIMB_MAX - 1) return;

    // SkelAnime_InitLink restarts the animation: keep its whole state and take only the new skeleton.
    const SkelAnime saved = dark->skelAnime;
    SkelAnime_InitLink(play, &dark->skelAnime, (FlexSkeletonHeader*)header, (LinkAnimationHeader*)saved.animation, 9,
                       dark->jointTable, dark->morphTable, PLAYER_LIMB_MAX);
    void** skeleton = dark->skelAnime.skeleton;
    const u8 dListCount = dark->skelAnime.dListCount;
    dark->skelAnime = saved;
    dark->skelAnime.skeleton = skeleton;
    dark->skelAnime.dListCount = dListCount;
    sSwapped[actor] = { skin->darkSkel, skeleton };
}

} // namespace ZeldaOnline::DarkLinkSkin
