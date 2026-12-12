#pragma once
// "Boss intro together": Gohma's and King Dodongo's intros wait until the partners are in the boss room, loaded and
// free; then every Link is put on the trigger and each game plays the whole vanilla intro by itself (only the boss
// leader can run it otherwise), so it is the same from the first frame. Whoever waits pulls a partner who is
// elsewhere. Intros already seen (or skipped by the Skip Boss Intro option) count too.
// In a party it is the party admin's option and covers the party; without one it is the server host's and
// covers everybody.
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "ZeldaOnlineClient.hpp"
#include "ZeldaOnlineRoomWindow.hpp"
#include "PacketTypes.hpp"
#include "Packet.hpp"
extern "C" {
#include "src/overlays/actors/ovl_Boss_Goma/z_boss_goma.h"
#include "src/overlays/actors/ovl_Boss_Dodongo/z_boss_dodongo.h"
#include "src/overlays/actors/ovl_Door_Shutter/z_door_shutter.h"
void BossGoma_Encounter(BossGoma*, PlayState*);
void BossGoma_SetupEncounterState4(BossGoma*, PlayState*);
void BossDodongo_IntroCutscene(BossDodongo*, PlayState*);
}

namespace ZeldaOnline::CoopCs {
constexpr s32 LIMIT_FRAMES = 60 * 20; // never hold the fight for more than 60 s
constexpr u32 SILENT_FRAMES = 40;
constexpr u32 RESEND_FRAMES = 100;    // the start is repeated this long, a single packet may find the partner not ready
constexpr int MAX_PULLS = 6;          // one every 10 s, the whole wait
enum : u8 { AT_START = 0, IN_INTRO = 1, PAST = 2 }; // where my boss is, told to the others
struct Peer { u32 heard = 0; bool busy = false; u8 phase = AT_START; bool seen = false; };

inline std::unordered_map<int, Peer> sPeers;
inline std::unordered_set<int> sKnown; // seen in the game during this wait, so a loading screen keeps counting
inline std::string sPartied;           // from the server: who is in some party, ",3,7,"
inline u32 sTick = 0, sFrames = 0, sStartTick = 0;
inline s32 sWaited = 0, sPulls = 0, sLastState = 0;
inline s16 sScene = -1;
inline bool sGo = false;       // the wait is over, do not hold the boss
inline bool sLocal = false;    // my game plays the intro by itself
inline bool sInitiator = false, sLookAsked = false;
// Gohma's intro starts on a spot; once Link stepped on it, keep asking even if he walks away
inline bool sLatched = false;
inline Vec3f sLatchPos, sStartSpot;

inline bool Enabled() {
    auto* window = ZeldaOnlineRoomWindow::Instance;
    auto* client = ZeldaOnlineClient::Instance;
    if (!window || !client || !window->IsConnected()) return false;
    return window->HasParty() ? client->GetPartySettings().coopCutscene
                              : CVarGetInteger("gZeldaOnline.HostCoopCutscene", 0) != 0;
}
inline bool GatedScene(s16 scene) { return scene == SCENE_DEKU_TREE_BOSS || scene == SCENE_DODONGOS_CAVERN_BOSS; }
inline void Reset() {
    sPeers.clear();
    sKnown.clear();
    sPartied.clear();
    sScene = -1;
    sLatched = sLocal = false;
}
// Fully in the scene: no transition running and the room loaded.
inline bool Loaded(PlayState* play) {
    return play->transitionTrigger == TRANS_TRIGGER_OFF && play->transitionMode == TRANS_MODE_OFF &&
           play->roomCtx.status == 0;
}

inline bool IntroRunning(Actor* a) {
    return (a->id == ACTOR_BOSS_GOMA && reinterpret_cast<BossGoma*>(a)->actionFunc == BossGoma_Encounter) ||
           (a->id == ACTOR_BOSS_DODONGO &&
            reinterpret_cast<BossDodongo*>(a)->actionFunc == BossDodongo_IntroCutscene);
}
inline bool AtStart(Actor* a) {
    if (!IntroRunning(a)) return false;
    return a->id == ACTOR_BOSS_GOMA ? reinterpret_cast<BossGoma*>(a)->actionState == 0
                                    : reinterpret_cast<BossDodongo*>(a)->csState == 0;
}
// The network controller of this boss asks: run the vanilla update here and ignore the leader for now?
inline bool LocalIntro(Actor* a) { return sLocal && IntroRunning(a); }
inline Actor* FindBoss(PlayState* play) {
    for (Actor* a = play->actorCtx.actorLists[ACTORCAT_BOSS].head; a; a = a->next)
        if (a->id == ACTOR_BOSS_GOMA || a->id == ACTOR_BOSS_DODONGO) return a;
    return nullptr;
}
inline bool Seen(s16 scene) {
    return Flags_GetEventChkInf(scene == SCENE_DEKU_TREE_BOSS ? EVENTCHKINF_BEGAN_GOHMA_BATTLE
                                                              : EVENTCHKINF_BEGAN_KING_DODONGO_BATTLE) != 0;
}
// One of us saw the long intro already: everybody gets the short one, so both take the same time.
inline void MarkSeen(s16 scene) {
    Flags_SetEventChkInf(scene == SCENE_DEKU_TREE_BOSS ? EVENTCHKINF_BEGAN_GOHMA_BATTLE
                                                       : EVENTCHKINF_BEGAN_KING_DODONGO_BATTLE);
}
inline void SendStart(PlayState* play) {
    ZeldaOnlineClient::Instance->SendSceneTrigger(
        "cs_start", ByteStream() << PackedFloat4(sStartSpot.x) << PackedFloat4(sStartSpot.y)
                                 << PackedFloat4(sStartSpot.z) << PackedUInt1(Seen(play->sceneNum) ? 1 : 0));
}

// Once per network frame, paused or not.
inline void NetTick(PlayState* play) {
    ++sTick;
    auto* window = ZeldaOnlineRoomWindow::Instance;
    if (!window || !window->IsConnected() || !play || gSaveContext.fileNum == 0xFF ||
        gSaveContext.gameMode != GAMEMODE_NORMAL)
        return;
    if (play->sceneNum != sScene || play->gameplayFrames < sFrames) { // another scene, or the same one reloaded
        sScene = play->sceneNum;
        sWaited = sPulls = sLastState = 0;
        sGo = sLocal = sInitiator = sLookAsked = false;
        sLatched = false;
        sKnown.clear();
    }
    sFrames = play->gameplayFrames;
    if (!Enabled() || !GatedScene(play->sceneNum) || !Loaded(play)) return;
    if (sLocal && sInitiator && sTick - sStartTick < RESEND_FRAMES && sTick % 5 == 0) SendStart(play);
    if (sTick % 10 != 0) return;
    const bool busy = play->pauseCtx.state != 0 || play->msgCtx.msgMode != MSGMODE_NONE ||
                      play->csCtx.state != CS_STATE_IDLE;
    Actor* boss = FindBoss(play);
    const u8 phase = !boss ? PAST : LocalIntro(boss) ? IN_INTRO : AtStart(boss) ? AT_START : PAST;
    ZeldaOnlineClient::Instance->SendSceneTrigger(
        "cs_here", ByteStream() << PackedUInt1(busy ? 1 : 0) << PackedUInt1(phase)
                                << PackedUInt1(Seen(play->sceneNum) ? 1 : 0));
}
inline void OnHere(int id, bool busy, u8 phase, bool seen) { sPeers[id] = { sTick, busy, phase, seen }; }

// May my boss start its intro now? (spot: where the partner has to stand to start theirs)
inline bool Allow(PlayState* play, const Vec3f& spot) {
    if (!Enabled() || sGo || sWaited >= LIMIT_FRAMES) return true;
    auto* window = ZeldaOnlineRoomWindow::Instance;
    auto* client = ZeldaOnlineClient::Instance;
    const u8 myAge = LINK_IS_ADULT ? 0 : 1;
    const bool inParty = window->HasParty();
    int partners = 0;
    bool ready = true, running = false, seen = false;
    std::vector<int> missing;
    for (const auto& e : window->Players()) {
        const int id = (int)e.networkID;
        if (id == client->MyNetworkID() || e.age != myAge) continue;
        if (inParty ? !e.isInParty : sPartied.find("," + std::to_string(id) + ",") != std::string::npos) continue;
        if (e.sceneNum < 0 && !sKnown.count(id)) continue; // title screen or file select
        sKnown.insert(id);
        ++partners;
        auto it = sPeers.find((int)e.networkID);
        if (it == sPeers.end() || sTick - it->second.heard > SILENT_FRAMES) {
            missing.push_back((int)e.networkID);
            ready = false;
            continue;
        }
        if (it->second.phase == PAST) running = true;
        if (it->second.phase != AT_START || it->second.busy) ready = false;
        seen = seen || it->second.seen;
    }
    if (!partners) return true; // alone
    if (running) {              // the fight is on already (late join, respawn): join it the normal way
        sGo = true;
        return true;
    }
    if (ready) {
        if (seen) MarkSeen(play->sceneNum);
        sGo = sLocal = sInitiator = true;
        sStartTick = sTick;
        sStartSpot = spot;
        SendStart(play);
        return true;
    }
    ++sWaited;
    // bring whoever is missing (their game refuses while busy, so try a few times)
    if (!missing.empty() && sPulls < MAX_PULLS && sWaited % (10 * 20) == 40) {
        const int first = sPulls++ == 0 ? 0x4000 : 0; // one notice on each side
        if (first)
            window->EmitEvent(ZO_EVT_INFO, missing.size() > 1 ? "Puxando os jogadores para a cutscene"
                                                              : "Puxando o jogador para a cutscene", 0);
        for (int id : missing)
            client->WritePacket(newPacket(CLIENT_PACKET_TELEPORT_TO_PARTY_MEMBER) << PackedUInt2(id | 0x8000 | first));
    }
    return false;
}

// false: keep the boss still this frame
inline bool GateGoma(BossGoma* g, PlayState* play) {
    Player* p = GET_PLAYER(play);
    if (g->actionFunc != BossGoma_Encounter || g->actionState != 0) {
        sLatched = false;
        return true;
    }
    const bool onSpot =
        fabsf(p->actor.world.pos.x - 150.0f) < 60.0f && fabsf(p->actor.world.pos.z - 350.0f) < 60.0f;
    if (onSpot) {
        sLatched = true;
        sLatchPos = p->actor.world.pos;
    }
    if (!sLatched) return true;
    if (!Allow(play, sLatchPos)) return false;
    if (!onSpot) { // walked away while waiting: put him back so the intro starts
        if (!(p->actor.bgCheckFlags & 1) || (p->stateFlags1 & (PLAYER_STATE1_HANGING_OFF_LEDGE |
                                             PLAYER_STATE1_CLIMBING_LEDGE | PLAYER_STATE1_CLIMBING_LADDER)))
            return false; // wait until he stands on the ground
        p->actor.world.pos = p->actor.prevPos = sLatchPos;
        p->actor.velocity = { 0.0f, 0.0f, 0.0f };
        p->linearVelocity = 0.0f;
        p->fallStartHeight = (s32)sLatchPos.y;
    }
    return true;
}
// The stone block behind Link in Gohma's room is spawned by BossGoma_Encounter, which only the boss leader runs
// (and it is not a networked actor): the other player makes his own.
inline void EnsureGomaDoor(BossGoma* g, PlayState* play) {
    if (g->actor.colChkInfo.health == 0) return;
    // vanilla spawns it in state 2 at frame 176; states 0 and 1 still carry the frame count since the room loaded
    if (g->actionFunc == BossGoma_Encounter &&
        (g->actionState <= 1 || (g->actionState == 2 && g->frameCount < 178)))
        return;
    for (Actor* a = play->actorCtx.actorLists[ACTORCAT_DOOR].head; a; a = a->next)
        if (a->id == ACTOR_DOOR_SHUTTER && ((a->params >> 6) & 0xF) == SHUTTER_GOHMA_BLOCK) return;
    Player* p = GET_PLAYER(play);
    if (p->actor.world.pos.z > 370.0f) { // never leave Link behind the block (the spot the vanilla intro uses)
        p->actor.world.pos.x = p->actor.prevPos.x = 150.0f;
        p->actor.world.pos.z = p->actor.prevPos.z = 300.0f;
        p->actor.velocity = { 0.0f, 0.0f, 0.0f };
        p->linearVelocity = 0.0f;
    }
    // the block shakes this camera when it lands: it must exist on this screen
    if (g->subCameraId < 0 || g->subCameraId >= NUM_CAMS || !play->cameraPtrs[g->subCameraId]) g->subCameraId = 0;
    Actor_SpawnAsChild(&play->actorCtx, &g->actor, play, ACTOR_DOOR_SHUTTER, 164.72f, -480.0f, 397.68002f, 0,
                       -0x705C, 0, SHUTTER_GOHMA_BLOCK << 6);
}
inline bool GateDodongo(BossDodongo* d, PlayState* play) {
    if (d->actionFunc != BossDodongo_IntroCutscene || d->csState != 0 ||
        GET_PLAYER(play)->actor.world.pos.y >= -1223.76f)
        return true;
    return Allow(play, GET_PLAYER(play)->actor.world.pos);
}

// A partner is starting: put my Link where theirs is (same room, nothing to load) so my intro runs too.
inline void OnStart(PlayState* play, f32 x, f32 y, f32 z, bool seen) {
    if (!Enabled() || !play || !GatedScene(play->sceneNum) || !Loaded(play) || play->csCtx.state != CS_STATE_IDLE)
        return;
    Actor* boss = FindBoss(play);
    if (!boss || !AtStart(boss)) return;
    if (seen) MarkSeen(play->sceneNum);
    sGo = sLocal = true;
    Player* p = GET_PLAYER(play);
    p->actor.world.pos = p->actor.prevPos = { x, y, z };
    p->actor.velocity = { 0.0f, 0.0f, 0.0f };
    p->linearVelocity = 0.0f;
    p->fallStartHeight = (s32)y; // no fall damage
}

// Every frame, before the boss updates.
inline void Track(Actor* a, PlayState* play) {
    if (!sLocal) return;
    if (!IntroRunning(a)) {
        sLocal = false;
        return;
    }
    if (a->id != ACTOR_BOSS_GOMA) return;
    // the unseen intro waits for Link to look up at Gohma: the first who does it starts that part for everybody
    BossGoma* g = reinterpret_cast<BossGoma*>(a);
    if (sLookAsked && g->actionState == 3 && play->csCtx.state == CS_STATE_IDLE && play->pauseCtx.state == 0 &&
        play->msgCtx.msgMode == MSGMODE_NONE) {
        sLookAsked = false;
        BossGoma_SetupEncounterState4(g, play);
    } else if (sLastState == 3 && g->actionState == 4) {
        ZeldaOnlineClient::Instance->SendSceneTrigger("cs_look", ByteStream());
    }
    sLastState = g->actionState;
}
inline void OnLook() {
    if (sLocal) sLookAsked = true;
}
} // namespace ZeldaOnline::CoopCs
