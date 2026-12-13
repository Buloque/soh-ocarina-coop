#pragma once
#include <unordered_map>
#include "ZeldaOnlineClient.hpp"
#include "ZeldaOnlineRoomWindow.hpp"
#include "PacketTypes.hpp"
#include "Packet.hpp"
#include "ActorControllers/PlayerPuppetController.hpp"
extern "C" {
#include "src/overlays/actors/ovl_En_Blkobj/z_en_blkobj.h"
#include "src/overlays/actors/ovl_Door_Shutter/z_door_shutter.h"
void EnBlkobj_Wait(EnBlkobj*, PlayState*);
void EnBlkobj_SpawnDarkLink(EnBlkobj*, PlayState*);
void DoorShutter_Idle(DoorShutter*, PlayState*);
void DoorShutter_WaitClear(DoorShutter*, PlayState*);
void EnBlkobj_DarkLinkFight(EnBlkobj*, PlayState*);
void EnBlkobj_DoNothing(EnBlkobj*, PlayState*);
}
extern "C" u8* gEnTorch2Alpha;
extern PlayState* gPlayState;

namespace ZeldaOnline::DarkLinkDuel {
enum : u8 { FIGHTING = 1, GHOST = 2, DONE = 3, ARENA = 4 }; // ARENA: inside the illusion, still fighting
struct Peer { u8 state = 0; u32 heard = 0; u32 pose = 0; bool won = false; };
inline std::unordered_map<int, Peer> sPeers;
inline bool sHeld = false;    // I won and the illusion is still waiting for the others
inline u8 sSent = 0;
inline int sWonFile = -1;     // save slot whose Link already beat their Dark Link
inline int sDuelRoom = -1;    // room of the illusion, once seen
constexpr s16 MIRROR = 0x4000; // params of a draw-only Dark Link: MIRROR | netId

inline bool Fresh(u32 f, u32 max) { return gPlayState && gPlayState->gameplayFrames - f <= max; }
// Ghost and arena only exist inside the illusion. Neither depends on the room object updating: it freezes while
// Link drinks a potion or plays the ocarina.
inline bool InDuelRoom() {
    return gPlayState && gPlayState->sceneNum == SCENE_WATER_TEMPLE && gPlayState->roomCtx.curRoom.num == sDuelRoom;
}
// Ghosts only exist in the temple. A player who left it without saying so (Ctrl+R, a warp) sends no more states, so
// the last one heard means nothing anywhere else; back in the temple a new one arrives within a few frames.
inline bool IsPeerGhost(int id) { // no age limit: a paused ghost sends nothing
    if (!gPlayState || gPlayState->sceneNum != SCENE_WATER_TEMPLE) return false;
    auto it = sPeers.find(id);
    return it != sPeers.end() && it->second.state == GHOST;
}
// Soft blue tint for a ghost (the other style, half invisible, is in GhostLook.hpp).
inline void Tint(Actor* actor) {
    if (CVarGetInteger("gZeldaOnline.GhostStyle", 0) == 1) return;
    Actor_SetColorFilter(actor, 0, 255, 0, 40);
    actor->colorFilterTimer = 24;
}
inline bool IWon() { return sWonFile == gSaveContext.fileNum; }
inline void ResetWin() { sWonFile = -1; sHeld = false; }
inline bool IsLocalGhost() { return sHeld && InDuelRoom(); }
inline bool IsInArena() { return !IWon() && InDuelRoom(); }
// Two players still fighting do not see, hear or touch each other. No age limit: a paused peer sends nothing,
// and leaving the room sends another state.
inline bool IsPeerHidden(int id) {
    auto it = sPeers.find(id);
    return it != sPeers.end() && it->second.state == ARENA && IsInArena();
}
// netId 0 = my own (real) Dark Link; otherwise that peer's mirror
inline Actor* Find(PlayState* play, int netId) {
    for (int cat : { ACTORCAT_BOSS, ACTORCAT_ENEMY }) // ENEMY: enemy randomizer / crowd control
        for (Actor* a = play->actorCtx.actorLists[cat].head; a; a = a->next) {
            if (a->id != ACTOR_EN_TORCH2 || !a->update) continue;
            bool mirror = (a->params & MIRROR) != 0;
            if (netId == 0 ? !mirror : (mirror && (a->params & 0x3FFF) == netId)) return a;
        }
    return nullptr;
}
inline void KillMirrors(PlayState* play) {
    for (auto& p : sPeers)
        if (Actor* m = Find(play, p.first)) Actor_Kill(m);
}
// True once every other player of this game (my party, or everyone outside a party) has beaten their Dark Link,
// wherever they are now. Players who left the server stop counting.
inline bool PeersWon() {
    auto* window = ZeldaOnlineRoomWindow::Instance;
    if (window == nullptr) return true;
    auto* client = ZeldaOnlineClient::Instance;
    const bool inParty = client->PartyID() != 0;
    bool all = true;
    std::unordered_map<int, Peer> connected;
    for (const auto& entry : window->Players()) {
        const int id = static_cast<int>(entry.networkID);
        if (id == client->MyNetworkID()) continue;
        auto it = sPeers.find(id);
        if (it != sPeers.end()) connected.insert(*it);
        if (inParty && !entry.isInParty) continue;
        if (it == sPeers.end() || !it->second.won) all = false;
    }
    sPeers.swap(connected); // a reused network id must not inherit a win
    return all;
}
// Called every frame for the local player: tell the others where we stand.
inline void Heartbeat(PlayState* play) {
    // The win goes to the whole server, from any scene: the friend may not have reached the temple yet.
    if (IWon() && play->gameplayFrames % 20 == 0)
        ZeldaOnlineClient::Instance->WritePacket(newPacket(CLIENT_PACKET_DARKLINK_WON));
    if (play->sceneNum != SCENE_WATER_TEMPLE) return;
    const u8 state = IsLocalGhost() ? GHOST : IsInArena() ? ARENA : IWon() ? DONE : FIGHTING;
    if (state != sSent || play->gameplayFrames % 10 == 0) {
        ZeldaOnlineClient::Instance->SendSceneTrigger("dl_state", ByteStream() << PackedUInt1(state));
        sSent = state;
    }
}
// A ghost may walk back out. The back door of the illusion is the one to the lowest-numbered room (6 in the
// vanilla temple, 7 is the way forward), so this also works after teleporting in.
inline void OnShutter(DoorShutter* door, PlayState* play) {
    if (!IsLocalGhost() || door->actionFunc != DoorShutter_WaitClear || play->roomCtx.curRoom.num != sDuelRoom)
        return;
    auto otherRoom = [](const TransitionActorEntry& t) {
        if (t.sides[0].room == sDuelRoom) return (int)t.sides[1].room;
        if (t.sides[1].room == sDuelRoom) return (int)t.sides[0].room;
        return -1;
    };
    int back = -1;
    for (int i = 0; i < play->transiActorCtx.numActors; i++) {
        const int other = otherRoom(play->transiActorCtx.list[i]);
        if (other >= 0 && other != sDuelRoom && (back < 0 || other < back)) back = other;
    }
    if (back >= 0 && otherRoom(play->transiActorCtx.list[(u16)door->dyna.actor.params >> 0xA]) == back) {
        door->barsClosedAmount = 0.0f;
        door->actionFunc = DoorShutter_Idle;
    }
}
// Disconnecting while held: leave the illusion alone until the scene reload recreates it.
inline void ReleaseHeldGate(PlayState* play) {
    const bool ghost = IsLocalGhost();
    sHeld = false;
    if (!ghost) return;
    for (Actor* a = play->actorCtx.actorLists[ACTORCAT_PROP].head; a != nullptr; a = a->next) {
        if (a->id == ACTOR_EN_BLKOBJ && a->update != nullptr)
            reinterpret_cast<EnBlkobj*>(a)->actionFunc = EnBlkobj_DoNothing;
    }
}
// Called instead of letting Blkobj run freely. Returns false to hold the gate.
inline bool OnBlkobj(EnBlkobj* obj, PlayState* play) {
    sDuelRoom = obj->dyna.actor.room;
    // Already won earlier and came back: do not spawn Dark Link again.
    if (IWon() && (obj->actionFunc == EnBlkobj_Wait || obj->actionFunc == EnBlkobj_SpawnDarkLink)) {
        obj->actionFunc = EnBlkobj_DarkLinkFight;
        obj->timer = 0;
    }
    bool shut = obj->actionFunc == EnBlkobj_DarkLinkFight && obj->timer == 0;
    // With enemy randomizer / crowd control the spawn is replaced and vanilla uses the temp clear flag.
    const bool rando = CVarGetInteger(CVAR_ENHANCEMENT("RandomizedEnemies"), 0) ||
                       CVarGetInteger(CVAR_REMOTE_CROWD_CONTROL("Enabled"), 0);
    const bool beaten = shut && (IWon() || (rando ? Flags_GetTempClear(play, sDuelRoom) != 0 : Find(play, 0) == nullptr));
    bool won = obj->actionFunc == EnBlkobj_DoNothing || beaten ||
               (obj->actionFunc == EnBlkobj_DarkLinkFight && obj->timer > 0);
    if (won) sWonFile = gSaveContext.fileNum;
    const bool all = PeersWon();
    const bool wait = shut && won && !all;
    sHeld = wait;
    // With enemy randomizer / crowd control the doors and this actor read the temp clear flag on their own.
    if (wait) {
        if (rando) Flags_UnsetTempClear(play, sDuelRoom);
    } else if (won) {
        KillMirrors(play);
        if (rando && shut) Flags_SetTempClear(play, sDuelRoom);
    }
    return !wait;
}
} // namespace
