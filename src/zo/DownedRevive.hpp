#pragma once
// "Down instead of dying": at 0 health Link lies on the floor until the partner holds A next to them.
// In a party it is the party admin's option and covers the party; without one it is the server host's and covers
// everybody who is not in a party.
#include <cmath>
#include <string>
#include <unordered_map>
#include "DarkLinkDuel.hpp"
#include "CoopCutscene.hpp" // sPartied: who is in some party
extern "C" {
#include "assets/objects/gameplay_keep/gameplay_keep.h"
#include "assets/textures/parameter_static/parameter_static.h"
#include "assets/textures/do_action_static/do_action_static.h"
void func_80853080(Player*, PlayState*);
void func_80832440(PlayState*, Player*);
void func_80832564(PlayState*, Player*); // the same, and lets go of a carried actor
void func_80837B9C(Player*, PlayState*); // start falling
Gfx* Gfx_TextureI8(Gfx*, void*, s16, s16, s16, s16, s16, s16, u16, u16);
void FrameInterpolation_RecordOpenChild(const void*, int);
void FrameInterpolation_RecordCloseChild(void);
float OTRGetAspectRatio(void);
int16_t OTRGetRectDimensionFromLeftEdge(float v);
int16_t OTRGetRectDimensionFromRightEdge(float v);
}

namespace ZeldaOnline::Downed {
enum : u8 { UP = 0, DOWN = 1, DEAD = 2 };          // what the others are told
enum Phase { NONE, PENDING, LYING, RISING };       // PENDING: 0 health in mid air, waiting for the ground
constexpr s32 DOWN_FRAMES = 60 * 20;               // 60 s of game logic
constexpr s32 HOLD_FRAMES = 30;                    // A held for 1.5 s
constexpr s32 MAX_DOWNS = 3;
constexpr u32 SILENT_FRAMES = 100;                 // partner not heard: assume gone
struct Peer { u8 state = UP; u32 heard = 0; u8 seconds = 0; };

inline std::unordered_map<int, Peer> sPeers;
inline u32 sTick = 0;
inline Phase sPhase = NONE;
inline s32 sLeft = 0, sDowns = 0, sHold = 0, sScene = -1, sAirFrames = 0;
inline u32 sFrames = 0; // gameplay frames at the last player update: lower again means a reload
inline Player* sPlayer = nullptr;
inline bool sNear = false;
inline int sTarget = 0; // whom A would lift
inline u8 sSent = UP;
inline bool sTold = false; // this death was already explained in the log
enum HelpPose { STANDING, KNEELING, GETTING_UP };
inline HelpPose sPose = STANDING; // my Link's, while lifting somebody
inline s16 sPoseHealth = 0;
inline bool sNoKneel = false; // hurt while kneeling: not again until A is let go
constexpr f32 KNEEL_FRAME = 4.0f; // the pick up animation's lowest point: there the game grabs the object
constexpr s32 REVIVE_PERCENT = 15;
constexpr f32 ICON_LIFT = 45.0f; // the name reaches 21 above its base; the digits end at 24

inline bool Enabled() {
    auto* window = ZeldaOnlineRoomWindow::Instance;
    auto* client = ZeldaOnlineClient::Instance;
    if (!window || !client || !window->IsConnected()) return false;
    return window->HasParty() ? client->GetPartySettings().downedRevive
                              : CVarGetInteger("gZeldaOnline.HostDownedRevive", 0) != 0;
}
// Who can see me down and lift me: my party, or without one the others without one.
inline bool Mate(int id) {
    auto* window = ZeldaOnlineRoomWindow::Instance;
    if (!window) return false;
    if (!window->HasParty()) return CoopCs::sPartied.find("," + std::to_string(id) + ",") == std::string::npos;
    for (const auto& e : window->Players())
        if ((int)e.networkID == id) return e.isInParty;
    return false;
}
inline bool IsDown() { return sPhase != NONE; }
inline bool Fresh(const Peer& p) { return sTick - p.heard <= SILENT_FRAMES; }
inline bool PeerDown(int id) {
    auto it = sPeers.find(id);
    return it != sPeers.end() && it->second.state == DOWN && Fresh(it->second);
}
// The lying animation carries the body away from the actor's position, where the name, the icon and the reach for
// lifting are. Keeping the root over it centres the body on them; the others get the pose already centred.
inline void CentreBody(Player* p) { p->skelAnime.jointTable[0].x = p->skelAnime.jointTable[0].z = 0; }
inline bool AllyUp() {
    for (auto& e : sPeers)
        if (e.second.state == UP && Fresh(e.second) && !DarkLinkDuel::IsPeerGhost(e.first) &&
            !DarkLinkDuel::IsPeerHidden(e.first))
            return true;
    return false;
}
inline bool AllyDown() {
    for (auto& e : sPeers)
        if (e.second.state == DOWN && Fresh(e.second)) return true;
    return false;
}
inline void Reset() { sPhase = NONE; sDowns = sHold = 0; sNear = false; sPose = STANDING; sPeers.clear(); }

// The normal A prompt says "Save" next to a fallen partner. Only the two label pointers are swapped, and only
// for the draw: Interface_SetDoAction would fight Player_Update and restart the flip every frame.
inline char* sLabelSaved[2] = {};
inline const char* sLabelShown = nullptr;
inline void RestorePrompt(PlayState* play) {
    if (!sLabelShown) return;
    if (play)
        for (int i = 0; i < 2; ++i) // still ours: give the game's label back
            if ((const char*)play->interfaceCtx.doActionSegment[i] == sLabelShown)
                play->interfaceCtx.doActionSegment[i] = sLabelSaved[i];
    sLabelShown = nullptr;
}
inline void ShowPrompt(PlayState* play) {
    RestorePrompt(play);
    // unk_1FA: the second label is the B button's then
    if (!play || !Enabled() || sPhase != NONE || !sNear || play->pauseCtx.state != 0 ||
        play->csCtx.state != CS_STATE_IDLE || play->msgCtx.msgMode != MSGMODE_NONE || play->interfaceCtx.unk_1FA)
        return;
    auto it = sPeers.find(sTarget);
    if (it == sPeers.end() || it->second.state != DOWN || !Fresh(it->second)) return;
    static const char* const save[] = { gSaveDoActionENGTex, gSaveDoActionGERTex, gSaveDoActionFRATex,
                                        gSaveDoActionJPNTex }; // language order; texture packs apply by name
    sLabelShown = save[gSaveContext.language < LANGUAGE_MAX ? gSaveContext.language : LANGUAGE_ENG];
    for (int i = 0; i < 2; ++i) { // 0 is drawn at rest, 1 during the flip
        sLabelSaved[i] = (char*)play->interfaceCtx.doActionSegment[i];
        play->interfaceCtx.doActionSegment[i] = (char*)sLabelShown;
    }
}

// Once per network frame, paused or not.
inline void NetTick(PlayState* play) {
    RestorePrompt(play);
    ++sTick;
    if (gSaveContext.fileNum == 0xFF || gSaveContext.gameMode != GAMEMODE_NORMAL) { // a loaded file starts clean
        sPhase = NONE;
        sDowns = sHold = 0;
        sNear = false;
        return;
    }
    auto* window = ZeldaOnlineRoomWindow::Instance;
    if (!Enabled() || !window || !window->IsConnected() || !play || gSaveContext.fileNum == 0xFF ||
        gSaveContext.gameMode != GAMEMODE_NORMAL)
        return;
    const u8 state = (sPhase == LYING || sPhase == PENDING) ? DOWN : (gSaveContext.health > 0 ? UP : DEAD);
    if (state != sSent || sTick % 20 == 0) {
        sSent = state;
        const u8 seconds = (u8)(sPhase == LYING ? (sLeft + 19) / 20 : DOWN_FRAMES / 20);
        ZeldaOnlineClient::Instance->SendSceneTrigger("rv_state",
                                                      ByteStream() << PackedUInt1(state) << PackedUInt1(seconds));
    }
}
inline void OnState(int id, u8 state, u8 seconds) {
    if (!Mate(id)) {
        sPeers.erase(id);
        return;
    }
    Peer& peer = sPeers[id];
    peer.seconds = seconds;
    peer.state = state;
    peer.heard = sTick;
}

inline void MaskInput(PlayState* play) {
    Input* in = &play->state.input[0];
    in->cur.button &= BTN_START;
    in->press.button &= BTN_START;
    in->cur.stick_x = in->cur.stick_y = 0;
    in->rel.stick_x = in->rel.stick_y = 0;
}

inline void PlayAnim(PlayState* play, Player* p, f32 from, f32 to) {
    LinkAnimation_Change(play, &p->skelAnime, (LinkAnimationHeader*)gPlayerAnim_link_derth_rebirth, 1.0f, from, to,
                         ANIMMODE_ONCE, -6.0f);
}

// Let the vanilla death run.
inline void Die(Player* p, PlayState* play) {
    sPhase = NONE;
    sDowns = MAX_DOWNS; // no second catch on the way down
    gSaveContext.health = 0;
    p->invincibilityTimer = 0;
    func_80853080(p, play);
}

inline void Revive(Player* p, PlayState* play) {
    if (sPhase != LYING) return;
    sPhase = RISING;
    gSaveContext.health = MAX(4, gSaveContext.healthCapacity * REVIVE_PERCENT / 100); // at least a quarter heart
    PlayAnim(play, p, 99.0f, Animation_GetLastFrame((void*)gPlayerAnim_link_derth_rebirth));
}

// Whoever lifts crouches as when picking something up, stays down while A is held and straightens up after. The pose
// travels with the rest of Link, so the others see it.
inline void Kneel(Player* p, PlayState* play, bool want, const Actor* at) {
    constexpr u32 NOT_FREE = PLAYER_STATE1_IN_WATER | PLAYER_STATE1_ON_HORSE | PLAYER_STATE1_HANGING_OFF_LEDGE |
                             PLAYER_STATE1_CLIMBING_LEDGE | PLAYER_STATE1_CLIMBING_LADDER |
                             PLAYER_STATE1_CARRYING_ACTOR | PLAYER_STATE1_DAMAGED | PLAYER_STATE1_IN_ITEM_CS |
                             PLAYER_STATE1_GETTING_ITEM | PLAYER_STATE1_TALKING | PLAYER_STATE1_IN_CUTSCENE |
                             PLAYER_STATE1_LOADING;
    void* anim = (void*)gPlayerAnim_link_normal_carryB_free;
    const bool hit = p->knockbackType != 0 || (p->cylinder.base.acFlags & AC_HIT) ||
                     (sPose != STANDING && gSaveContext.health < sPoseHealth);
    // the game is doing something with him already: pausing or replacing its action would break it
    const bool taken = hit || (p->stateFlags1 & NOT_FREE) || Player_InBlockingCsMode(play, p) ||
                       (p->stateFlags2 & (PLAYER_STATE2_GRABBED_BY_ENEMY | PLAYER_STATE2_CRAWLING));
    const bool free_ = !taken && (p->actor.bgCheckFlags & 1);
    if (!want) sNoKneel = false;
    if (hit && (want || sPose != STANDING)) sNoKneel = true;
    if (sPose != STANDING && !free_) {
        sPose = STANDING;
        if (!taken) func_80853080(p, play); // only the floor went away
        return;
    }
    if (sNoKneel) want = false;
    if (want && at && free_ && sPose != KNEELING) {
        sPose = KNEELING;
        func_80832440(play, p); // puts away whatever he was aiming or swinging
        LinkAnimation_Change(play, &p->skelAnime, (LinkAnimationHeader*)anim, 2.0f / 3.0f, 0.0f, KNEEL_FRAME,
                             ANIMMODE_ONCE, -6.0f);
    } else if (!want && sPose == KNEELING) {
        sPose = GETTING_UP;
        LinkAnimation_Change(play, &p->skelAnime, (LinkAnimationHeader*)anim, -2.0f / 3.0f, KNEEL_FRAME, 0.0f,
                             ANIMMODE_ONCE, -3.0f);
    }
    if (sPose == STANDING) return;
    sPoseHealth = gSaveContext.health;
    if (at) { // face whoever is being lifted
        const s16 yaw = Math_Vec3f_Yaw(&p->actor.world.pos, (Vec3f*)&at->world.pos);
        p->actor.shape.rot.y = p->actor.world.rot.y = p->yaw = yaw;
    }
    p->linearVelocity = 0.0f;
    p->actor.speedXZ = 0.0f;
    p->stateFlags3 |= PLAYER_STATE3_PAUSE_ACTION_FUNC;
    MaskInput(play);
    if (LinkAnimation_Update(play, &p->skelAnime) && sPose == GETTING_UP) {
        sPose = STANDING;
        func_80853080(p, play);
    }
}

inline void Help(Player* p, PlayState* play) {
    sNear = false;
    int target = 0;
    const Actor* at = nullptr;
    const bool able = Enabled() && !DarkLinkDuel::IsLocalGhost() &&
                      !(p->stateFlags2 & PLAYER_STATE2_GRABBED_BY_ENEMY) && // he needs A to get free
                      play->msgCtx.msgMode == MSGMODE_NONE; // with a textbox open A belongs to it
    if (able) {
        for (auto& e : sPeers) {
            if (e.second.state != DOWN || !Fresh(e.second)) continue;
            auto* controller = ZeldaOnlineClient::Instance->GetNetworkController(e.first);
            Actor* a = controller ? controller->GetActor() : nullptr;
            if (!a || !a->update) continue;
            const f32 dx = a->world.pos.x - p->actor.world.pos.x;
            const f32 dz = a->world.pos.z - p->actor.world.pos.z;
            if (dx * dx + dz * dz < 90.0f * 90.0f && std::fabs(a->world.pos.y - p->actor.world.pos.y) < 60.0f) {
                target = e.first;
                at = a;
            }
        }
    }
    bool holding = false;
    if (!target) {
        sHold = 0;
    } else {
        sNear = true;
        sTarget = target;
        Input* in = &play->state.input[0];
        holding = (in->cur.button & BTN_A) != 0;
        sHold = holding ? sHold + 1 : 0;
        in->cur.button &= ~BTN_A; // A belongs to the revive here, not to a roll
        in->press.button &= ~BTN_A;
        if (sHold >= HOLD_FRAMES) {
            sHold = 0;
            ZeldaOnlineClient::Instance->SendSceneTrigger("rv_revive", ByteStream() << PackedUInt2(target));
        }
    }
    Kneel(p, play, holding, at);
}

// Before the local player updates (so: not while paused).
inline void OnPlayer(Player* p, PlayState* play) {
    const bool reloaded = play->gameplayFrames < sFrames;
    sFrames = play->gameplayFrames;
    sNear = false;
    if (reloaded || p != sPlayer || play->sceneNum != sScene) sPose = STANDING; // a new Link stands
    if (p->stateFlags1 & PLAYER_STATE1_DEAD) {
        sPose = STANDING;
        sPhase = NONE;
        sDowns = 0;
        return;
    }
    if (sPhase != NONE && (reloaded || p != sPlayer || play->sceneNum != sScene)) { // left the place while down
        sPhase = NONE;
        sDowns = MAX_DOWNS;
        gSaveContext.health = 0;
        return;
    }
    constexpr u32 OFF_GROUND =
        PLAYER_STATE1_HANGING_OFF_LEDGE | PLAYER_STATE1_CLIMBING_LEDGE | PLAYER_STATE1_CLIMBING_LADDER;
    if (sPhase == NONE) {
        const bool eligible = Enabled() && sDowns < MAX_DOWNS && AllyUp() && p->csAction == 0 &&
                              !Inventory_HasSpecificBottle(ITEM_FAIRY) &&
                              play->gameOverCtx.state == GAMEOVER_INACTIVE &&
                              play->transitionTrigger == TRANS_TRIGGER_OFF &&
                              !(p->stateFlags1 & (PLAYER_STATE1_IN_WATER | PLAYER_STATE1_ON_HORSE | OFF_GROUND));
        // burning on the last health: the damage and the death would both happen inside this update
        const bool burningOut = eligible && p->bodyIsBurning && gSaveContext.health > 0 &&
                                gSaveContext.health <= (1 << CVarGetInteger("gEnhancements.DamageMult", 0));
        if (gSaveContext.health > 0 && !burningOut) {
            sTold = false;
            sPlayer = p;
            sScene = play->sceneNum;
            Help(p, play);
            return;
        }
        if (!eligible) {
            if (!sTold && ZeldaOnlineRoomWindow::Instance) {
                sTold = true;
                const std::string why = "downed: died without falling, option=" + std::to_string(Enabled()) +
                                        " allyUp=" + std::to_string(AllyUp()) + " downs=" + std::to_string(sDowns) +
                                        " csAction=" + std::to_string(p->csAction) +
                                        " flags=" + std::to_string(p->stateFlags1);
                ZeldaOnlineRoomWindow::Instance->EmitEvent(ZO_EVT_LOG, why.c_str(), 0);
            }
            return;
        }
        p->bodyIsBurning = false;
        sAirFrames = 0;
        sPose = STANDING;
        sPhase = PENDING;
        sPlayer = p;
        sScene = play->sceneNum;
    }

    // drop hits that already landed: they would replace the lying pose and could push him off a ledge
    p->cylinder.base.acFlags &= ~AC_HIT;
    p->shieldQuad.base.acFlags &= ~AC_BOUNCED;
    p->knockbackType = 0;

    if (sPhase == RISING) {
        p->linearVelocity = 0.0f;
        p->actor.speedXZ = 0.0f;
        p->stateFlags3 |= PLAYER_STATE3_PAUSE_ACTION_FUNC;
        p->invincibilityTimer = -2;
        MaskInput(play);
        const bool risen = LinkAnimation_Update(play, &p->skelAnime);
        CentreBody(p);
        if (risen) {
            sPhase = NONE;
            func_80853080(p, play);
            p->invincibilityTimer = -40; // two seconds to get away
        }
        return;
    }

    gSaveContext.health = 1; // 0 would start the death
    gSaveContext.healthAccumulator = 0;
    p->invincibilityTimer = -2; // no damage, no grabs
    MaskInput(play);

    if (sPhase == PENDING) {
        p->linearVelocity = 0.0f; // no forward speed, so no ledge grab
        if (p->stateFlags1 & PLAYER_STATE1_IN_WATER) {
            sPhase = NONE;
            gSaveContext.health = 0;
        } else if (p->stateFlags1 & OFF_GROUND) { // hanging or on a ladder: he cannot press anything, let go
            func_80832440(play, p);
            func_80837B9C(p, play);
        } else if (p->actor.bgCheckFlags & 1) {
            sPhase = LYING;
            sLeft = DOWN_FRAMES;
            ++sDowns;
            func_80832564(play, p); // drop whatever is held
            func_80853080(p, play);
            p->bodyIsBurning = false;
            PlayAnim(play, p, 0.0f, 84.0f);
        } else if (!AllyUp() || ++sAirFrames > 20 * 5) { // never stuck between standing and lying
            Die(p, play);
        }
        return;
    }

    p->stateFlags3 |= PLAYER_STATE3_PAUSE_ACTION_FUNC; // the game clears it every update
    p->linearVelocity = 0.0f;
    p->actor.speedXZ = 0.0f;
    LinkAnimation_Update(play, &p->skelAnime);
    CentreBody(p);
    if (--sLeft <= 0 || !AllyUp()) Die(p, play);
}

// Icon over whoever is down, made of HUD pieces: the heart that fills while A is held, the seconds left in the
// counter digits.
inline const char* HeartTexture(s32 seconds, s32 quarters) {
    static const char* const hearts[] = { gHeartEmptyTex, gHeartQuarterTex, gHeartHalfTex, gHeartThreeQuarterTex,
                                          gHeartFullTex };
    if (CVarGetInteger("gZeldaOnline.DownedStyle", 0) != 1) return hearts[CLAMP(quarters, 0, 4)];
    // other style: the one heart runs out with the time, through the life meter's quarters
    s32 left = CLAMP((seconds * 4 + DOWN_FRAMES / 20 - 1) / (DOWN_FRAMES / 20), 0, 4);
    left += (4 - left) * CLAMP(quarters, 0, 4) / 4; // being lifted: it fills back while A is held
    return hearts[left];
}
inline const char* DigitTexture(s32 digit) {
    static const char* const digits[] = { gCounterDigit0Tex, gCounterDigit1Tex, gCounterDigit2Tex,
                                          gCounterDigit3Tex, gCounterDigit4Tex, gCounterDigit5Tex,
                                          gCounterDigit6Tex, gCounterDigit7Tex, gCounterDigit8Tex,
                                          gCounterDigit9Tex };
    return digits[digit];
}
// local units, y downwards; texture of texW x texH
inline void SetQuad(Vtx* v, s16 x, s16 y, s16 w, s16 h, s16 texW, s16 texH) {
    for (int i = 0; i < 4; ++i) {
        v[i] = {};
        v[i].v.ob[0] = x + ((i == 1 || i == 2) ? w : 0);
        v[i].v.ob[1] = y + (i >= 2 ? h : 0);
        v[i].v.tc[0] = (i == 1 || i == 2) ? texW << 5 : 0;
        v[i].v.tc[1] = i >= 2 ? texH << 5 : 0;
        v[i].v.cn[0] = v[i].v.cn[1] = v[i].v.cn[2] = v[i].v.cn[3] = 255;
    }
}
// Drawn like the game's name tags, centred LIFT above the name's base line, through walls.
inline void DrawBillboard(PlayState* play, const void* key, const Vec3f& base, s32 seconds, s32 quarters) {
    GraphicsContext* gfx = play->state.gfxCtx;
    const bool draining = CVarGetInteger("gZeldaOnline.DownedStyle", 0) == 1;
    const f32 mirror = CVarGetInteger("gEnhancements.MirroredWorld", 0) ? -1.0f : 1.0f;
    const f32 dx = base.x - play->view.eye.x, dy = base.y - play->view.eye.y, dz = base.z - play->view.eye.z;
    const f32 dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    const f32 far_ = dist > 600.0f ? dist / 600.0f : 1.0f; // very far: stop shrinking, it must still be found

    static Vtx heartVtx[4], digitVtx[3][2][4]; // [left, right, single][shadow, white]
    static bool sBuilt = false;
    if (!sBuilt) {
        sBuilt = true;
        SetQuad(heartVtx, -8, -8, 16, 16, 16, 16);
        const s16 xs[] = { -8, 0, -4 };
        for (int slot = 0; slot < 3; ++slot) {
            SetQuad(digitVtx[slot][0], xs[slot] + 1, 10, 8, 12, 8, 16);
            SetQuad(digitVtx[slot][1], xs[slot], 9, 8, 12, 8, 16);
        }
    }

    FrameInterpolation_RecordOpenChild(key, 0x0C00);
    Gfx*& xlu = gfx->polyXlu.p;
    xlu = Gfx_SetupDL_39(xlu);
    gSPClearGeometryMode(xlu++, G_ZBUFFER | G_CULL_BOTH | G_LIGHTING | G_FOG);
    gDPSetRenderMode(xlu++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
    gDPSetAlphaCompare(xlu++, G_AC_NONE);
    gSPTexture(xlu++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);

    auto place = [&](f32 scale) {
        Matrix_Translate(base.x, base.y + ICON_LIFT * far_, base.z, MTXMODE_NEW);
        Matrix_ReplaceRotation(&play->billboardMtxF);
        Matrix_Scale(scale * mirror, -scale, 1.0f, MTXMODE_APPLY);
        Mtx* mtx = (Mtx*)Graph_Alloc(gfx, sizeof(Mtx));
        Matrix_ToMtx(mtx, (char*)__FILE__, __LINE__);
        gSPMatrix(xlu++, mtx, G_MTX_PUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    };

    // beats like the low health heart, faster near the end
    const s32 beat = seconds <= 15 ? 6 : 12;
    place(far_ * (((s32)(sTick % beat) < beat / 2) ? 1.2f : 1.0f));
    gDPPipeSync(xlu++);
    gDPSetCombineLERP(xlu++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0, PRIMITIVE,
                      ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);
    gDPSetPrimColor(xlu++, 0, 0, 255, 70, 50, 255); // the life meter's colors
    gDPSetEnvColor(xlu++, 50, 40, 60, 255);
    gDPLoadTextureBlock(xlu++, HeartTexture(seconds, quarters), G_IM_FMT_IA, G_IM_SIZ_8b, 16, 16, 0,
                        G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK,
                        G_TX_NOLOD, G_TX_NOLOD);
    gSPVertex(xlu++, (uintptr_t)heartVtx, 4, 0);
    gSP2Triangles(xlu++, 0, 1, 2, 0, 0, 2, 3, 0);
    gSPPopMatrix(xlu++, G_MTX_MODELVIEW);

    if (!draining) { // seconds under the heart, with a shadow like the rupee counter
        place(far_);
        gDPPipeSync(xlu++);
        gDPSetCombineLERP(xlu++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, TEXEL0, 0,
                          PRIMITIVE, 0);
        const s32 value = CLAMP(seconds, 0, 99);
        const s32 count = value >= 10 ? 2 : 1;
        for (s32 white = 0; white < 2; ++white) {
            const u8 c = white ? 255 : 0;
            gDPPipeSync(xlu++);
            gDPSetPrimColor(xlu++, 0, 0, c, c, c, 255);
            for (s32 i = 0; i < count; ++i) {
                const s32 digit = count == 2 && i == 0 ? value / 10 : value % 10;
                gDPLoadTextureBlock(xlu++, DigitTexture(digit), G_IM_FMT_I, G_IM_SIZ_8b, 8, 16, 0,
                                    G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK,
                                    G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
                gSPVertex(xlu++, (uintptr_t)digitVtx[count == 1 ? 2 : i][white], 4, 0);
                gSP2Triangles(xlu++, 0, 1, 2, 0, 0, 2, 3, 0);
            }
        }
        gSPPopMatrix(xlu++, G_MTX_MODELVIEW);
    }
    gDPPipeSync(xlu++);
    FrameInterpolation_RecordCloseChild();
}

inline void DrawIcon(PlayState* play, const void* key, const Vec3f& world, f32 nameBase, s32 seconds, s32 quarters) {
    Vec3f pos = world, proj;
    const f32 ex = world.x - play->view.eye.x, ey = nameBase - play->view.eye.y, ez = world.z - play->view.eye.z;
    const f32 far_ = MAX(1.0f, std::sqrt(ex * ex + ey * ey + ez * ez) / 600.0f); // as DrawBillboard
    pos.y = nameBase + ICON_LIFT * far_;
    const f32 wide = OTRGetAspectRatio() / (4.0f / 3.0f); // the view is this much wider than the HUD's 4:3
    f32 invW = 1.0f;
    Actor_ProjectPos(play, &pos, &proj, &invW);
    const f32 mirror = CVarGetInteger("gEnhancements.MirroredWorld", 0) ? -1.0f : 1.0f;
    s32 x = (s32)(SCREEN_WIDTH / 2 + mirror * proj.x * invW * (SCREEN_WIDTH / 2));
    s32 y = (s32)(SCREEN_HEIGHT / 2 - proj.y * invW * (SCREEN_HEIGHT / 2));
    const f32 depth = (pos.x - play->view.eye.x) * (play->view.lookAt.x - play->view.eye.x) +
                      (pos.y - play->view.eye.y) * (play->view.lookAt.y - play->view.eye.y) +
                      (pos.z - play->view.eye.z) * (play->view.lookAt.z - play->view.eye.z);
    if (depth > 0.0f && std::fabs(proj.x * invW) < 0.95f * wide && std::fabs(proj.y * invW) < 0.93f) {
        DrawBillboard(play, key, { world.x, nameBase, world.z }, seconds, quarters);
        return;
    }
    if (depth <= 0.0f) { // behind the camera: point from the bottom edge
        x = proj.x * mirror > 0.0f ? SCREEN_WIDTH * 2 : -SCREEN_WIDTH;
        y = SCREEN_HEIGHT - 40;
    }
    // off screen: stays on the edge, on the side to walk to
    x = CLAMP(x, (s32)OTRGetRectDimensionFromLeftEdge(24.0f), (s32)OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH - 24));
    y = CLAMP(y, 40, SCREEN_HEIGHT - 40);

    // beats like the low health heart, faster near the end
    const s32 beat = seconds <= 15 ? 6 : 12;
    const s32 size = 18 + (((s32)(sTick % beat) < beat / 2) ? 4 : 0);

    // not OPEN_DISPS: its interpolation calls do not link from the mod
    Gfx*& overlay = play->state.gfxCtx->overlay.p;
    Gfx_SetupDL_39Overlay(play->state.gfxCtx);
    gDPSetCombineLERP(overlay++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0, PRIMITIVE,
                      ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);
    gDPSetPrimColor(overlay++, 0, 0, 255, 70, 50, 255); // the life meter's colors
    gDPSetEnvColor(overlay++, 50, 40, 60, 255);
    auto heart = [&](const char* texture, s32 cx, s32 cy, s32 width) {
        gDPLoadTextureBlock(overlay++, texture, G_IM_FMT_IA, G_IM_SIZ_8b, 16, 16, 0, G_TX_NOMIRROR | G_TX_CLAMP,
                            G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
        const s32 hx = cx - width / 2, hy = cy - width / 2;
        gSPWideTextureRectangle(overlay++, hx << 2, hy << 2, (hx + width) << 2, (hy + width) << 2, G_TX_RENDERTILE, 0,
                                0, (16 << 10) / width, (16 << 10) / width);
    };

    const bool draining = CVarGetInteger("gZeldaOnline.DownedStyle", 0) == 1;
    heart(HeartTexture(seconds, quarters), x, y, size);

    if (draining) return;

    // seconds under the heart, with a one pixel shadow like the rupee counter
    gDPPipeSync(overlay++);
    gDPSetCombineLERP(overlay++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, TEXEL0, 0,
                      PRIMITIVE, 0);
    const s32 count = seconds >= 10 ? 2 : 1;
    const s32 value = CLAMP(seconds, 0, 99);
    for (s32 shadow = 1; shadow >= 0; --shadow) {
        const u8 c = shadow ? 0 : 255;
        gDPPipeSync(overlay++);
        gDPSetPrimColor(overlay++, 0, 0, c, c, c, 255);
        for (s32 i = 0; i < count; ++i) {
            const s32 digit = count == 2 && i == 0 ? value / 10 : value % 10;
            gDPLoadTextureBlock(overlay++, DigitTexture(digit), G_IM_FMT_I, G_IM_SIZ_8b, 8, 16, 0,
                                G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK,
                                G_TX_NOLOD, G_TX_NOLOD);
            const s32 left = x - count * 4 + i * 8 + shadow, top = y + 12 + shadow;
            gSPWideTextureRectangle(overlay++, left << 2, top << 2, (left + 8) << 2, (top + 16) << 2, G_TX_RENDERTILE,
                                    0, 0, 1 << 10, 1 << 10);
        }
    }
}

// After the world and the HUD are drawn.
inline void Draw(PlayState* play) {
    if (!play || play->pauseCtx.state != 0) return;
    if (sPhase == LYING) {
        const Vec3f at = GET_PLAYER(play)->actor.world.pos;
        DrawIcon(play, &sPhase, at, at.y + 26.0f, (sLeft + 19) / 20, 0);
        return;
    }
    if (!Enabled() || sPhase != NONE) return;
    for (auto& e : sPeers) {
        if (e.second.state != DOWN || !Fresh(e.second)) continue;
        auto* controller = ZeldaOnlineClient::Instance->GetNetworkController(e.first);
        Actor* a = controller ? controller->GetActor() : nullptr;
        if (!a || !a->update) continue;
        const bool mine = sNear && e.first == sTarget;
        DrawIcon(play, &e.second, a->world.pos, MAX(a->world.pos.y, a->focus.pos.y) + 16.0f, e.second.seconds, // as the name tag
                 mine ? sHold * 4 / HOLD_FRAMES : 0);
    }
}
} // namespace ZeldaOnline::Downed
