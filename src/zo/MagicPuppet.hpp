#pragma once
#include <unordered_map>
#include "ZeldaOnlineClient.hpp"
extern "C" {
#include "src/overlays/actors/ovl_Magic_Fire/z_magic_fire.h"
}
extern PlayState* gPlayState;

// Another player's Din's Fire / Farore's Wind / Nayru's Love, for show only. The spell actors follow and change
// "the player", so every call into them runs with that player's puppet in the player slot and with our own magic
// state put back afterwards (their destroy would otherwise reset the local magic meter).
namespace ZeldaOnline::MagicPuppet {
struct Copy {
    int netId = 0;
    s16 nayru = 0; // this copy's Nayru's Love clock
    ActorFunc update = nullptr;
    ActorFunc destroy = nullptr;
    ActorFunc draw = nullptr;
};
inline std::unordered_map<Actor*, Copy> sCopies;

inline Actor* Owner(int netId) {
    auto* controller = ZeldaOnlineClient::Instance->GetNetworkController(netId);
    Actor* a = controller ? controller->GetActor() : nullptr;
    return (a != nullptr && a->update != nullptr) ? a : nullptr;
}

struct Guard {
    PlayState* play;
    Actor* head;
    decltype(gSaveContext.magicState) magic;
    decltype(gSaveContext.nayrusLoveTimer) nayru;
    Guard(PlayState* p, Actor* owner, s16 copyNayru)
        : play(p), head(p->actorCtx.actorLists[ACTORCAT_PLAYER].head), magic(gSaveContext.magicState),
          nayru(gSaveContext.nayrusLoveTimer) {
        play->actorCtx.actorLists[ACTORCAT_PLAYER].head = owner;
        gSaveContext.nayrusLoveTimer = copyNayru;
    }
    ~Guard() {
        play->actorCtx.actorLists[ACTORCAT_PLAYER].head = head;
        gSaveContext.magicState = magic;
        gSaveContext.nayrusLoveTimer = nayru;
    }
};

// The draw functions also place the effect on "the player" (Nayru's diamond follows it every frame).
inline void Draw(Actor* actor, PlayState* play) {
    auto it = sCopies.find(actor);
    Actor* owner = it == sCopies.end() ? nullptr : Owner(it->second.netId);
    if (owner == nullptr || it->second.draw == nullptr) return;
    Guard guard(play, owner, it->second.nayru);
    it->second.draw(actor, play);
}

inline void Update(Actor* actor, PlayState* play) {
    auto it = sCopies.find(actor);
    Actor* owner = it == sCopies.end() ? nullptr : Owner(it->second.netId);
    if (owner == nullptr) {
        Actor_Kill(actor);
        return;
    }
    Copy& copy = it->second;
    Guard guard(play, owner, copy.nayru);
    actor->update = copy.update;
    copy.update(actor, play);
    // The spell swaps its own update function between phases: keep ours on top.
    if (actor->update != nullptr) {
        copy.update = actor->update;
        actor->update = Update;
        if (actor->draw != Draw) { // orb -> diamond
            copy.draw = actor->draw;
            actor->draw = Draw;
        }
        copy.nayru = gSaveContext.nayrusLoveTimer; // Nayru's own update advances the clock
    }
}

inline void Destroy(Actor* actor, PlayState* play) {
    auto it = sCopies.find(actor);
    if (it == sCopies.end()) return;
    const Copy copy = it->second;
    sCopies.erase(it);
    if (copy.destroy != nullptr) {
        Guard guard(play, play->actorCtx.actorLists[ACTORCAT_PLAYER].head, 1); // 1: no Magic_Reset for Nayru
        copy.destroy(actor, play);
    }
}

inline bool IsSpell(s16 id) {
    return id == ACTOR_MAGIC_FIRE || id == ACTOR_MAGIC_WIND || id == ACTOR_MAGIC_DARK;
}

inline void Spawn(PlayState* play, int netId, s16 actorId, s16 params) {
    Actor* owner = Owner(netId);
    if (owner == nullptr || !IsSpell(actorId)) return;
    Actor* spell = nullptr;
    {
        Guard guard(play, owner, 0);
        spell = Actor_Spawn(&play->actorCtx, play, actorId, owner->world.pos.x, owner->world.pos.y,
                            owner->world.pos.z, 0, 0, 0, params);
    }
    if (spell == nullptr || spell->update == nullptr) return;
    if (actorId == ACTOR_MAGIC_FIRE)
        reinterpret_cast<MagicFire*>(spell)->collider.base.atFlags &= ~AT_ON; // never hurts anything here
    sCopies[spell] = { netId, 0, spell->update, spell->destroy, spell->draw };
    spell->update = Update;
    spell->destroy = Destroy;
    spell->draw = Draw;
}
} // namespace ZeldaOnline::MagicPuppet
