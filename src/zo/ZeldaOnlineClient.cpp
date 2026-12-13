#include "AbiSideTables.hpp"
#include "ZeldaOnlineClient.hpp"
#include "../skins/skin_pack.h"
#include <ship/window/Window.h>
#include <ship/Context.h>
#include "soh/Enhancements/cosmetics/cosmeticsTypes.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Notification/Notification.h"
#include "soh/frame_interpolation.h"
#include "soh/OTRGlobals.h"
#include <soh/SohGui/ImGuiUtils.h>
#include <soh/Enhancements/item-tables/ItemTableManager.h>
#include "ship/resource/ResourceManager.h"
#include "Packet.hpp"
#include "PacketTypes.hpp"
#include "ActorControllerFactory.hpp"
#include "ActorControllers/PlayerPuppetController.hpp"
#include "z64actor_enum.h"
#include "soh/Enhancements/nametag.h"
#include "soh/ObjectExtension/ObjectExtension.h"
#include "soh/Enhancements/randomizer/randomizer.h"
#include <spdlog/spdlog.h>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include "HorsePuppet.hpp"
#include "PacketStrings.hpp"
#include "assets/objects/gameplay_keep/gameplay_keep.h"
#include <soh/Extractor/Extract.h>
#include <soh/Enhancements/randomizer/logic.h>
#include <soh/ActorDB.h>
#include "soh/Enhancements/PlayerSkin/PlayerSkin.h"
#include <ship/utils/StringHelper.h>

#include "ZeldaOnlineRoomWindow.hpp"
#include "VoicePack.h"
#include "DarkLinkDuel.hpp"
#include "DownedRevive.hpp"
#include "CoopCutscene.hpp"
namespace {
struct PendingTeleport {
    bool active;
    int frames;
    s32 entrance, scene;
    s8 room;
    Vec3f pos;
    s32 fromScene, fromAge; // where I was when it was asked for (fromScene -1: not in game yet)
    int freeFrames;         // consecutive frames without anything that a warp would cut
};
PendingTeleport sPendingTp{};
s32 sArrivalCardScene = -1; // teleported to another scene: its name is still to be shown

// A teleport arrives like a respawn, for which the game shows no place name. Shown here under the game's own rules.
void ShowArrivalTitleCard() {
    PlayState* play = gPlayState;
    if (sArrivalCardScene < 0 || !play || play->sceneNum != sArrivalCardScene ||
        play->transitionTrigger == TRANS_TRIGGER_START || play->roomCtx.status != 0 || !GET_PLAYER(play))
        return;
    sArrivalCardScene = -1;
    if (!GameInteractor_Should(VB_SHOW_TITLE_CARD, true) || gSaveContext.sceneLayer >= 4 ||
        !(gEntranceTable[gSaveContext.entranceIndex + gSaveContext.sceneLayer].field &
          ENTRANCE_INFO_DISPLAY_TITLE_CARD_FLAG) ||
        (play->sceneNum == SCENE_DODONGOS_CAVERN && !Flags_GetEventChkInf(EVENTCHKINF_ENTERED_DODONGOS_CAVERN)) ||
        (play->sceneNum == SCENE_BOMBCHU_SHOP && !Flags_GetEventChkInf(EVENTCHKINF_USED_DODONGOS_CAVERN_BLUE_WARP)))
        return;
    TitleCard_InitPlaceName(play, &play->actorCtx.titleCtx, GET_PLAYER(play)->giObjectSegment, 160, 120, 144, 24, 20);
}
}

extern "C" void (*sKaleidoScopeDrawFunc)(PlayState* play);

// Live background in the pause menu: the game shows a frozen copy of the frame while R_PAUSE_MENU_MODE is 3.
// Pretend it is 0 just for the world draw, so the scene (and the partner) is drawn again; no logic runs.
namespace {
bool sLivePause = false;
Gfx* sLiveSlot = nullptr;              // reserved in POLY_XLU before the world is drawn
KaleidoMgrOverlay* sLiveOvl = nullptr; // the overlay loaded before the world draw
KaleidoMgrOverlay sLiveOvlCopy{};
void (*sRealKaleidoDraw)(PlayState*) = nullptr;

// Drawing Link swaps in the player overlay; without this the pause menu is never drawn (and then crashes).
void LiveRestoreOverlay() {
    if (gKaleidoMgrCurOvl == sLiveOvl) return;
    if (gKaleidoMgrCurOvl != nullptr) {
        gKaleidoMgrCurOvl->loadedRamAddr = nullptr;
        gKaleidoMgrCurOvl->offset = 0;
    }
    if (sLiveOvl != nullptr) *sLiveOvl = sLiveOvlCopy;
    gKaleidoMgrCurOvl = sLiveOvl;
}

// The game runs the whole opaque list (menu included) before the translucent one, which would put water and
// flames on top of the menu: run the world's translucent part now, from inside the opaque list.
void LiveSpliceWorld(GraphicsContext* gfx) {
    if (sLiveSlot == nullptr) return;
    gSPEndDisplayList(gfx->polyXlu.p++);
    gSPBranchList(sLiveSlot, gfx->polyXlu.p);
    gSPDisplayList(gfx->polyOpa.p++, sLiveSlot + 1);
    gSPClearExtraGeometryMode(gfx->polyOpa.p++, G_EX_INVERT_CULLING); // mirrored world
    Environment_FillScreen(gfx, 0, 0, 0, 90, FILL_SCREEN_OPA);        // dim, so the menu stays readable
    sLiveSlot = nullptr;
}

void LiveKaleidoDraw(PlayState* play) {
    LiveSpliceWorld(play->state.gfxCtx);
    sRealKaleidoDraw(play);
}
} // namespace
#ifdef COOP_TEST_HARNESS
#include "TestHarness.hpp"
#endif
#include "ImportantItems.hpp"

extern int (*g_zoPackSaver)(const char*, size_t, const char*, const char*); // ZeldaOnlineBridge.cpp

#ifdef _WIN32
static void DbgPrintf(const char* fmt, ...) {
    char buf[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    std::fprintf(stderr, "%s", buf);
}
#else
static void DbgPrintf(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
}
#endif


extern "C" {
#include "variables.h"
#include "z64.h"
#include "functions.h"
#include "src/overlays/actors/ovl_Obj_Switch/z_obj_switch.h"
#include "src/overlays/actors/ovl_Door_Shutter/z_door_shutter.h"
#include "src/overlays/actors/ovl_En_Door/z_en_door.h"
#include "src/overlays/actors/ovl_En_Box/z_en_box.h"

 extern f32 D_80130F28;
extern PlayState* gPlayState;
extern SaveContext gSaveContext;
extern MapData* gMapData;
extern int gMapLoading;
u8 gZeldaOnlineEngineCleanup = 0;
float OTRGetDimensionFromLeftEdge(float v);
float OTRGetDimensionFromRightEdge(float v);
int16_t OTRGetRectDimensionFromLeftEdge(float v);

void Player_ReapplySkeleton(Player* thisx, PlayState* play);
GetItemEntry ItemTable_Retrieve(int16_t getItemID);
Actor* Actor_SpawnDirect(ActorContext* actorCtx, PlayState* play, s16 actorId, f32 posX, f32 posY, f32 posZ,
                         s16 rotX, s16 rotY, s16 rotZ, f32 homeposX, f32 homeposY, f32 homeposZ,
                         s16 homerotX, s16 homerotY, s16 homerotZ, s16 params, int delayInit);
Actor* Actor_SpawnAsChildDirect(ActorContext* actorCtx, Actor* parent, PlayState* play, s16 actorId, f32 posX, f32 posY,
                                f32 posZ, s16 rotX, s16 rotY, s16 rotZ, f32 homeposX, f32 homeposY, f32 homeposZ,
                                s16 homerotX, s16 homerotY, s16 homerotZ, s16 params, int delayInit);
}

static void Messagebox_ShowErrorBox(const char* title, const char* body) {
    Extractor::ShowErrorBox(title, body);
}

static void DrawScreenText(GraphicsContext* gfxCtx, const char* text, s16 x, s16 y, Color_RGBA8 color, f32 scale) {
    if (text == nullptr || scale <= 0.0f) {
        return;
    }

    std::string processed = text;
    processed.erase(std::remove_if(processed.begin(), processed.end(),
                                   [](const char& c) { return (uint8_t)c > 172 || (c < ' ' && c != '\0'); }),
                    processed.end());

    if (processed.empty()) {
        return;
    }

    Gfx_SetupDL_39Overlay(gfxCtx);

    GraphicsContext* __gfxCtx = gfxCtx;

    gDPSetAlphaCompare(OVERLAY_DISP++, G_AC_NONE);
    gDPSetCombineLERP(OVERLAY_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, TEXEL0, 0,
                      PRIMITIVE, 0);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, color.r, color.g, color.b, color.a);

    s16 dsdx = (s16)((1 << 10) / scale);
    s16 charW = (s16)(FONT_CHAR_TEX_WIDTH * scale);
    s16 charH = (s16)(FONT_CHAR_TEX_HEIGHT * scale);
    s16 lineH = (s16)(16.0f * scale);

    s16 originX = (s16)(OTRGetRectDimensionFromLeftEdge((f32)(x)));
    s16 penX = originX;
    s16 penY = y;

    for (size_t i = 0; i < processed.length(); i++) {
        if (processed[i] == '\n') {
            penX = originX;
            penY += lineH;
            continue;
        }

        uintptr_t texture = (uintptr_t)Ship_GetCharFontTexture(processed[i]);

        gDPLoadTextureBlock_4b(OVERLAY_DISP++, texture, G_IM_FMT_I, FONT_CHAR_TEX_WIDTH, FONT_CHAR_TEX_HEIGHT, 0,
                               G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK,
                               G_TX_NOLOD, G_TX_NOLOD);

        gSPWideTextureRectangle(OVERLAY_DISP++, penX << 2, penY << 2, (penX + charW) << 2, (penY + charH) << 2,
                                G_TX_RENDERTILE, 0, 0, dsdx, dsdx);

        penX += (s16)(Ship_GetCharFontWidth(processed[i]) * scale);
    }
}

namespace ZeldaOnline {

#ifdef _WIN32
#include <windows.h>
#include <cstdio>
#endif


// Some locations are using the same scene. We can make these locations unique based on some other data
// Grttos/Fairy locations
static int GetSceneVariant(int sceneNum) {
    switch (sceneNum) {
        case SCENE_GROTTOS:
            return gSaveContext.respawn[RESPAWN_MODE_RETURN].data & 0xFF;

        case SCENE_GREAT_FAIRYS_FOUNTAIN_MAGIC:
        case SCENE_FAIRYS_FOUNTAIN:
        case SCENE_GREAT_FAIRYS_FOUNTAIN_SPELLS:
        case SCENE_GRAVE_WITH_FAIRYS_FOUNTAIN:
            return gSaveContext.entranceIndex & 0xFFFF;
        case SCENE_LON_LON_RANCH: {
            if (!Flags_GetEventChkInf(EVENTCHKINF_EPONA_OBTAINED)) {
                s32 ingoState = gSaveContext.eventInf[0] & 0xF;

                if (ingoState == 5 || ingoState == 6)
                    return 2;

                if (ingoState == 1 || ingoState == 3 || ingoState == 4 || ingoState == 7)
                    return 1;
            }
            return IS_CUTSCENE_LAYER;
        }
        default:
            return IS_CUTSCENE_LAYER;
    }
}


static bool IsDungeonScene(int sceneNum) {
    return sceneNum == SCENE_DEKU_TREE || sceneNum == SCENE_DODONGOS_CAVERN || sceneNum == SCENE_JABU_JABU ||
           sceneNum == SCENE_FOREST_TEMPLE || sceneNum == SCENE_FIRE_TEMPLE || sceneNum == SCENE_WATER_TEMPLE ||
           sceneNum == SCENE_SPIRIT_TEMPLE || sceneNum == SCENE_SHADOW_TEMPLE || sceneNum == SCENE_BOTTOM_OF_THE_WELL ||
           sceneNum == SCENE_ICE_CAVERN || sceneNum == SCENE_THIEVES_HIDEOUT || sceneNum == SCENE_INSIDE_GANONS_CASTLE;
}

static bool IsBossScene(int sceneNum) {
    return sceneNum == SCENE_DEKU_TREE_BOSS || sceneNum == SCENE_DODONGOS_CAVERN_BOSS ||
           sceneNum == SCENE_JABU_JABU_BOSS || sceneNum == SCENE_FOREST_TEMPLE_BOSS ||
           sceneNum == SCENE_FIRE_TEMPLE_BOSS || sceneNum == SCENE_WATER_TEMPLE_BOSS ||
           sceneNum == SCENE_SPIRIT_TEMPLE_BOSS || sceneNum == SCENE_SHADOW_TEMPLE_BOSS ||
           sceneNum == SCENE_GANONDORF_BOSS || sceneNum == SCENE_GANON_BOSS;
}

static bool IsPartyScene(int sceneNum) {
    return IsDungeonScene(sceneNum) || IsBossScene(sceneNum);
}
// Can we call ReloadSceneInPlace? Not while paused or in a cutscene
static bool CanReloadSceneNow(PlayState* play) {
    Player* player = GET_PLAYER(play);
    return play->transitionTrigger == TRANS_TRIGGER_OFF && play->transitionMode == TRANS_MODE_OFF &&
           play->msgCtx.msgMode == MSGMODE_NONE && play->pauseCtx.state == 0 && play->csCtx.state == CS_STATE_IDLE &&
           player != NULL && !(player->stateFlags1 & (PLAYER_STATE1_IN_ITEM_CS | PLAYER_STATE1_IN_CUTSCENE));
}

// Reload the current scene and keep the same position.
// Used for day/night transitions and disconnects/reconnects
static void ReloadSceneInPlace(PlayState* play) {
    if (play == nullptr)
        return;

    Player* player = GET_PLAYER(play);
    if (player == NULL)
        return;

    if ((player->stateFlags1 & PLAYER_STATE1_ON_HORSE) && player->rideActor != NULL) {
        gSaveContext.horseData.scene = play->sceneNum;
        gSaveContext.horseData.pos.x = (int16_t)player->rideActor->world.pos.x;
        gSaveContext.horseData.pos.y = (int16_t)player->rideActor->world.pos.y;
        gSaveContext.horseData.pos.z = (int16_t)player->rideActor->world.pos.z;
        gSaveContext.horseData.angle = player->rideActor->world.rot.y;
    }
    
    gSaveContext.respawnFlag = 1;
    play->nextEntranceIndex = gSaveContext.entranceIndex;
    gSaveContext.respawn[RESPAWN_MODE_DOWN].entranceIndex = play->nextEntranceIndex;
    gSaveContext.respawn[RESPAWN_MODE_DOWN].roomIndex = play->roomCtx.curRoom.num;
    gSaveContext.respawn[RESPAWN_MODE_DOWN].pos = player->actor.world.pos;
    gSaveContext.respawn[RESPAWN_MODE_DOWN].yaw = player->actor.shape.rot.y;
    if (play->roomCtx.curRoom.behaviorType2 < 4) {
        gSaveContext.respawn[RESPAWN_MODE_DOWN].playerParams = 0x0DFF;
    } else {
        Camera* camera = GET_ACTIVE_CAM(play);
        gSaveContext.respawn[RESPAWN_MODE_DOWN].playerParams = 0x0D00 | camera->camDataIdx;
    }
    play->transitionTrigger = TRANS_TRIGGER_START;
    play->transitionType = TRANS_TYPE_INSTANT;
    gSaveContext.nextTransitionType = TRANS_TYPE_FADE_BLACK_FAST;

    static int hookId = 0;
    // A second reload before the first respawn (disconnect + reconnect) must not leave the first hook behind,
    // or void damage stays disabled.
    if (hookId != 0) {
        GameInteractor::Instance->UnregisterGameHookForID<GameInteractor::OnVanillaBehavior>(hookId);
    }
    hookId = REGISTER_VB_SHOULD(VB_INFLICT_VOID_DAMAGE, {
        *should = false;
        GameInteractor::Instance->UnregisterGameHookForID<GameInteractor::OnVanillaBehavior>(hookId);
    });
}


// Must be 10 characters
static const std::string CURRENT_VERSION = "BETA000003";
// Player_ReapplySkeleton picks the skeleton by gSaveContext.linkAge, so a puppet needs its own player's age.
static void ReapplySkinSkeleton(Player* p) {
    const s32 localAge = gSaveContext.linkAge;
    if (p != GET_PLAYER(gPlayState)) {
        auto* ctl = static_cast<AbstractActorController*>(ZO_GetActorController(&p->actor));
        if (ctl != nullptr) {
            gSaveContext.linkAge = static_cast<PlayerPuppetController*>(ctl)->LinkAge();
        }
    }
    Player_ReapplySkeleton(p, gPlayState);
    gSaveContext.linkAge = localAge;
}

ZeldaOnlineClient::ZeldaOnlineClient() {
    m_blockedParentSpawners.insert(ACTOR_BG_SPOT01_OBJECTS2);
    StoryRegisterSave();
}

void ZeldaOnlineClient::Connect() {
    m_host = ZeldaOnline::SavedHost();
    m_port = CVarGetInteger("gZeldaOnline.Port", 21050);
    m_nickName = CVarGetString("gZeldaOnline.Nickname", "Player");
    // OOTSteamLink (tools/steamlink) starts the game with OOT_SERVER=host:port to route the connection through its
    // local relay. Unset in normal play.
    if (const char* serverOverride = std::getenv("OOT_SERVER")) {
        const std::string over = serverOverride;
        const size_t colon = over.rfind(':');
        if (colon != std::string::npos && colon > 0 && colon + 1 < over.size()) {
            m_host = over.substr(0, colon);
            m_port = atoi(over.c_str() + colon + 1);
        }
    }


    std::vector<std::string> archives;
    SplitSkinRef(m_skinRef, m_skinName, archives);
    // Enable() does nothing while a connection is still open. Hosting again or switching rooms would keep the
    // old (possibly dead) socket and then end up disconnected, so always drop it first.
    m_restartingConnection = true;
    ZNetworking::Disable();
    m_restartingConnection = false;
    ZeldaOnlineRoomWindow::Instance->SetConnecting(true);
    ZNetworking::Enable(m_host.c_str(), m_port);

    m_fileServerUrl = CVarGetString("gZeldaOnline.FileServer", "http://awu.fks.mybluehost.me/");
    RegisterNetworkingHook(true);

    auto missingArchives = MissingArchives(archives);
    if (missingArchives.size()) {
        RequestSkinDownload(archives, m_skinName);
    }
    m_autoReconnect = true;

}

void ZeldaOnlineClient::Disconnect() {
    m_autoReconnect = false;
    
    ZNetworking::Disable();
    ReloadSceneInPlace(gPlayState);


}

extern "C" {
void Save_SaveFile(void);
}

void ZeldaOnlineClient::Enable() {
    m_skinRef = CVarGetString("gZeldaOnline.Skin", "");
    LoadPartySettings();

    ZeldaOnlineRoomWindow::Instance->CenterAndExpand();

    ZeldaOnlineRoomWindow::Instance->Show();


#ifdef COOP_TEST_HARNESS
    COND_HOOK(OnGameStateMainStart, true, [] { TestHarness::Tick(); });
#endif

    ZeldaOnlineRoomWindow::Instance->SetActionHandler([this](const PlayerListActionEvent* e) {
        switch (e->action) {
            case PlayerListAction::Invite: {
                auto* inviteAction = reinterpret_cast<const PlayerListActionEventInvite*>(e);

                WritePacket(newPacket(CLIENT_PACKET_PARTY_INVITE) << PackedUInt2((uint16_t)inviteAction->networkID));
                break;
            }

            case PlayerListAction::ChangeName: {
                auto* textAction = reinterpret_cast<const PlayerListActionEventText*>(e);
                m_nickName = textAction->text;

                if (gPlayState) {
                    NameTag_RemoveAllByActorTag(&GET_PLAYER(gPlayState)->actor, "name");
                }
                m_removeNametagTimer = 0;
                ZeldaOnlineRoomWindow::Instance->SetDisplayName("");
                CVarSetString("gZeldaOnline.Nickname", m_nickName.c_str());
                Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
                break;
            }

            /* case PlayerListAction::SetPartyScenes: {
                auto* toggle = reinterpret_cast<const PlayerListActionEventToggle*>(e);
                WritePacket(newPacket(CLIENT_PACKET_PARTY_ENABLE_SCENES) << PackedUInt1(toggle->enabled ? 1 : 0));

                if (gPlayState && IsPartyScene(gPlayState->sceneNum))
                    ReloadSceneInPlace(gPlayState);
                break;
            }*/

            case PlayerListAction::CreateParty: {
                // I will be the admin: my own choices, not those of a party I was in before
                m_partySettings.downedRevive = CVarGetInteger("gZeldaOnline.DownedRevive", 0) != 0;
                m_partySettings.coopCutscene = CVarGetInteger("gZeldaOnline.CoopCutscene", 0) != 0;
                ZeldaOnlineRoomWindow::Instance->GetPartySettings() = m_partySettings;
                WritePacket(newPacket(CLIENT_PACKET_PARTY_CREATE) << BuildPartySettingsJSON(m_partySettings));
                break;
            }

            case PlayerListAction::LeaveParty: {
                WritePacket(newPacket(CLIENT_PACKET_PARTY_LEAVE));
                break;
            }

            case PlayerListAction::TeleportTo: {
                auto* target = reinterpret_cast<const PlayerListActionEventInvite*>(e);
                WritePacket(newPacket(CLIENT_PACKET_TELEPORT_TO_PARTY_MEMBER) << PackedUInt2(target->networkID));
                break;
            }

            case PlayerListAction::Connect: {
                this->Connect();
                break;
            }

            case PlayerListAction::Disconnect: {
                this->Disconnect();
                break;
            }
            case PlayerListAction::AcceptInvite: {
                auto* inviteAction = reinterpret_cast<const PlayerListActionEventInvite*>(e);

                WritePacket(newPacket(CLIENT_PACKET_PARTY_JOIN)
                            << PackedUInt2((uint16_t)inviteAction->networkID) << PackedUInt4(inviteAction->partyID));
                break;
            }

            case PlayerListAction::DeclineInvite: {
                auto* inviteAction = reinterpret_cast<const PlayerListActionEventInvite*>(e);

                WritePacket(newPacket(CLIENT_PACKET_PARTY_DECLINE)
                            << PackedUInt2((uint16_t)inviteAction->networkID) << PackedUInt4(inviteAction->partyID));

                ZeldaOnlineRoomWindow::Instance->SetPendingPartyInvite(inviteAction->networkID, 0);
                break;
            }

            case PlayerListAction::ToggleSkinPitch: {
                auto* multiVar = reinterpret_cast<const PlayerListActionEventMultiVar*>(e);

                if (multiVar->intValue)
                    CVarSetFloat(CVAR_AUDIO("LinkVoiceFreqMultiplier"), multiVar->floatValue);
                break;
            
            }
            case PlayerListAction::ChangeSkin: {
                auto* multiVar = reinterpret_cast<const PlayerListActionEventMultiVar*>(e);
                m_skinRef = multiVar->text;

                // Voice pitch of the local player, for every skin and also before a save is loaded. Others receive
                // it through PPROP_SOUND_FREQUENCY. Turned off, it is only reset if the co-op menu had turned it on.
                if (multiVar->intValue) {
                    CVarSetFloat(CVAR_AUDIO("LinkVoiceFreqMultiplier"), multiVar->floatValue);
                    CVarSetInteger("gZeldaOnline.PitchApplied", 1);
                } else if (CVarGetInteger("gZeldaOnline.PitchApplied", 0) != 0) {
                    CVarSetFloat(CVAR_AUDIO("LinkVoiceFreqMultiplier"), 1.0f);
                    CVarSetInteger("gZeldaOnline.PitchApplied", 0);
                }

                std::vector<std::string> archives;
                SplitSkinRef(m_skinRef, m_skinName, archives);

                if (gPlayState != nullptr) {
                    Player* player = GET_PLAYER(gPlayState);

                    if (m_skinName == "") {
                        Player_SetSkin(player, nullptr);
                        Player_ReapplySkeleton(player, gPlayState);
                        ZeldaOnlineRoomWindow::Instance->SetCurrentSkin("link");
                        break;
                    }

                    Player_SetSkin(player, PlayerSkin_Get(m_skinName.c_str()));
                }

                auto missingArchives = MissingArchives(archives);
                if (missingArchives.size()) {
                    RequestSkinDownload(archives, m_skinName);
                }
                if (gPlayState != nullptr) {
                    if (!m_skinName.empty()) {
                        Player_SetSkin(GET_PLAYER(gPlayState), PlayerSkin_Reload(m_skinName.c_str()));
                    }
                    Player_ReapplySkeleton(GET_PLAYER(gPlayState), gPlayState);
                }

                ZeldaOnlineRoomWindow::Instance->SetCurrentSkin(m_skinRef);

                break;
            }

            case PlayerListAction::Chat: {
                auto* messageEvent = reinterpret_cast<const PlayerListActionEventText*>(e);

                if (!isConnected)
                    break;

                WritePacket(newPacket(CLIENT_PACKET_CHAT_MESSAGE) << messageEvent->text);

                m_chatVisibleTimer = 8 * 20;
                
                if (gPlayState) {
                    auto playerActor = &GET_PLAYER(gPlayState)->actor;
                    NameTagOptions options{};
                    options.tag = "chat";
                    options.textColor = { 255, 255, 0, 255 };
                    options.yOffset = -10;
                                        NameTag_RemoveAllByActorTag(playerActor, "chat");
                    NameTag_RegisterForActorWithOptions(playerActor, messageEvent->text.c_str(), options);
                }

                break;
            }

            case PlayerListAction::UnstuckMe: {
                if (gPlayState == nullptr)
                    break;

                Player_SetCsActionWithHaltedActors(gPlayState, NULL, 7);
                gPlayState->nextEntranceIndex = gSaveContext.entranceIndex;
                gPlayState->transitionTrigger = TRANS_TRIGGER_START;
                gPlayState->transitionType = TRANS_TYPE_FADE_BLACK;
            } break;
           
            case PlayerListAction::PartySettingChanged: {
                PartySettings& partySettings = ZeldaOnlineRoomWindow::Instance->GetPartySettings();

                WritePacket(newPacket(CLIENT_PACKET_UPDATE_PARTY_SETTINGS) << BuildPartySettingsJSON(partySettings));
                SetPartySettings(partySettings);

                CVarSetInteger("gZeldaOnline.Party.PrivateDungeons", m_partySettings.privateDungeons ? 1 : 0);
                CVarSetInteger("gZeldaOnline.Party.ExtraEnemies", m_partySettings.extraEnemies ? 1 : 0);
                CVarSetFloat("gZeldaOnline.Party.ExtraEnemyWeight", m_partySettings.extraEnemyWeight);
                CVarSetInteger("gZeldaOnline.Party.HealthMultiplier", m_partySettings.healthMultiplier ? 1 : 0);
                CVarSetFloat("gZeldaOnline.Party.EnemyHealthWeight", m_partySettings.enemyHealthWeight);
                CVarSetFloat("gZeldaOnline.Party.BossHealthWeight", m_partySettings.bossHealthWeight);
                CVarSetInteger("gZeldaOnline.Party.StoryCoop", m_partySettings.storyCoop ? 1 : 0);
                CVarSetInteger("gZeldaOnline.Party.ShareAmmoRupeesHp", m_partySettings.shareAmmoRupeesHp ? 1 : 0);
                CVarSetString("gZeldaOnline.Party.StoryCode", m_partySettings.storyCode.c_str());

                Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
            } break;

            default:
                break;
        }
    });
    /*
    ZeldaOnlineRoomWindow::Instance->SetAvailableSkins({
        { "Link", "link" },
        { "Amara64 by Jameriquiah", "amara64" },
        { "Christmas Malon by MalonRose", "christmalon" },
        { "Linkle by DanatheElf", "linkle" },
        { "Kris by BanzMarten", "kris" },
        { "Malon by MalonRose", "malon1" },
        { "Mario by cy888", "mario" },
        { "Turezi by Emkay", "turezi" },
        { "Malon (alt) by ascendantlight", "malon2" },
        { "Zelda by BungleTavern", "zelda" },
    });*/

    ZeldaOnlineRoomWindow::Instance->SetCurrentSkin(m_skinRef);

    static bool s_saveHookRegistered = false;
    if (!s_saveHookRegistered) {
        s_saveHookRegistered = true;
        GameInteractor::Instance->RegisterGameHook<GameInteractor::OnSaveFile>([this](int32_t, int32_t) {
            if (!isConnected || m_remoteSaving) {
                return;
            }
            const auto nowMs = static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count());
            if (nowMs - m_lastSaveNotifyMs < 1500) {
                return;
            }
            m_lastSaveNotifyMs = nowMs;
            WritePacket(newPacket(CLIENT_PACKET_SAVE_NOTIFY));
        });
    }

    if (CVarGetInteger("gZeldaOnline.AutoConnect", 0) != 0 || std::getenv("OOT_SERVER") != nullptr)
    {
        ZeldaOnlineRoomWindow::Instance->BeginAutoConnect();
    }
}

std::string ZeldaOnlineClient::BuildPartySettingsJSON(const PartySettings& partySettings) {
    nlohmann::json settings;
    settings["privateDungeons"] = partySettings.privateDungeons;
    settings["extraEnemies"] = partySettings.extraEnemies;
    settings["extraEnemyWeight"] = partySettings.extraEnemyWeight;
    settings["healthMultiplier"] = partySettings.healthMultiplier;
    settings["enemyHealthWeight"] = partySettings.enemyHealthWeight;
    settings["bossHealthWeight"] = partySettings.bossHealthWeight;
    settings["storyCoop"] = partySettings.storyCoop;
    settings["shareItemsAndChests"] = partySettings.shareItemsAndChests;
    settings["shareAmmoRupeesHp"] = partySettings.shareAmmoRupeesHp;
    settings["downedRevive"] = partySettings.downedRevive;
    settings["coopCutscene"] = partySettings.coopCutscene;
    settings["storyCode"] = partySettings.storyCode;

    return settings.dump();
}

bool ZeldaOnlineClient::ParsePartySettingsJSON(const std::string& partySettings, PartySettings& out) {
    auto settings = nlohmann::json::parse(partySettings);

    if (!settings.is_object())
        return false;

    out.privateDungeons = settings.value("privateDungeons", false);
    out.extraEnemies = settings.value("extraEnemies", false);
    out.extraEnemyWeight = settings.value("extraEnemyWeight", 1.0f);
    out.healthMultiplier = settings.value("healthMultiplier", false);
    out.enemyHealthWeight = settings.value("enemyHealthWeight", 1.0f);
    out.bossHealthWeight = settings.value("bossHealthWeight", 1.0f);
    out.storyCoop = settings.value("storyCoop", true);
    out.shareItemsAndChests = settings.value("shareItemsAndChests", true);
    out.shareAmmoRupeesHp = settings.value("shareAmmoRupeesHp", false);
    out.downedRevive = settings.value("downedRevive", false);
    out.coopCutscene = settings.value("coopCutscene", false);
    out.storyCode = settings.value("storyCode", std::string());
    if (out.storyCode.size() > 32)
        out.storyCode.resize(32);

    if (out.extraEnemyWeight < 0.0f)
        out.extraEnemyWeight = 0.0f;
    if (out.extraEnemyWeight > 5.0f)
        out.extraEnemyWeight = 5.0f;

    if (out.enemyHealthWeight < 0.0f)
        out.enemyHealthWeight = 0.0f;
    if (out.enemyHealthWeight > 5.0f)
        out.enemyHealthWeight = 5.0f;

    if (out.bossHealthWeight < 0.0f)
        out.bossHealthWeight = 0.0f;
    if (out.bossHealthWeight > 5.0f)
        out.bossHealthWeight = 5.0f;
    return true;

}

void ZeldaOnlineClient::SetPartySettings(const PartySettings& settings) {
    if (m_partySettings.privateDungeons != settings.privateDungeons) {
        if (gPlayState && IsPartyScene(gPlayState->sceneNum))
            ReloadSceneInPlace(gPlayState);
    }
    m_partySettings = settings;
    // the server hands out a code when none was sent, keep it so the next party of this admin resumes the same save
    if (settings.storyCoop && !settings.storyCode.empty())
        CVarSetString("gZeldaOnline.Party.StoryCode", settings.storyCode.c_str());
    StoryRefreshState();
}

void ZeldaOnlineClient::LoadPartySettings() {
    m_partySettings.privateDungeons = CVarGetInteger("gZeldaOnline.Party.PrivateDungeons", 0) != 0;
    m_partySettings.extraEnemies = CVarGetInteger("gZeldaOnline.Party.ExtraEnemies", 0) != 0;
    m_partySettings.extraEnemyWeight = CVarGetFloat("gZeldaOnline.Party.ExtraEnemyWeight", 1.0f);
    m_partySettings.healthMultiplier = CVarGetInteger("gZeldaOnline.Party.HealthMultiplier", 0) != 0;
    m_partySettings.enemyHealthWeight = CVarGetFloat("gZeldaOnline.Party.EnemyHealthWeight", 1.0f);
    m_partySettings.bossHealthWeight = CVarGetFloat("gZeldaOnline.Party.BossHealthWeight", 1.0f);
    m_partySettings.storyCoop = CVarGetInteger("gZeldaOnline.Party.StoryCoop", 0) != 0;
    m_partySettings.shareAmmoRupeesHp = CVarGetInteger("gZeldaOnline.Party.ShareAmmoRupeesHp", 0) != 0;
    m_partySettings.storyCode = CVarGetString("gZeldaOnline.Party.StoryCode", "");
    m_partySettings.downedRevive = CVarGetInteger("gZeldaOnline.DownedRevive", 0) != 0;
    m_partySettings.coopCutscene = CVarGetInteger("gZeldaOnline.CoopCutscene", 0) != 0;

    if (ZeldaOnlineRoomWindow::Instance != nullptr)
        ZeldaOnlineRoomWindow::Instance->GetPartySettings() = m_partySettings;
}

void ZeldaOnlineClient::OnConnected() {
    CVarSetInteger("gZeldaOnline.HostCoopCutscene", 0); // the server says it again
    CVarSetInteger("gZeldaOnline.HostDownedRevive", 0);
    DbgPrintf("OnConnected()\n");
    m_sendFullPlayerProps = true;
    m_lastAppearanceBlob.Clear();
    m_lastPlayerProps.Clear();
    RegisterHooks(true);
    ActorControllerFactory::Instance().RegisterActorHooks(true);
    ZeldaOnlineRoomWindow::Instance->SetConnected(true);
    ZeldaOnlineRoomWindow::Instance->SetCurrentSkin(m_skinRef);
    recvBuffer.Clear();

    outgoingBuffer.Clear();
    m_myNetworkID = 0;
    WritePacket(newPacket(CLIENT_PACKET_AUTH) << CURRENT_VERSION << PackedUInt1(m_didDisconnect) << PackedUInt8(m_clientGUID));

    //We reconnected after a disconnect. Reload the scene
    if (m_didDisconnect)
        ReloadSceneInPlace(gPlayState);
    m_showConnectionStatusTimer = 5 * 20;

    
}

void ZeldaOnlineClient::OnDisconnected() {
    CVarSetInteger("gZeldaOnline.HostCoopCutscene", 0);
    CVarSetInteger("gZeldaOnline.HostDownedRevive", 0);
    if (gPlayState != nullptr) {
        // The hooks go away before the scene reloads: a held gate must not see "no Dark Link" and open.
        DarkLinkDuel::ReleaseHeldGate(gPlayState);
        DarkLinkDuel::KillMirrors(gPlayState);
    }
    DarkLinkDuel::sPeers.clear();
    ZeldaOnlineRoomWindow::Instance->Reset();
    DbgPrintf("OnDisconnected()\n");
    m_autoReconnect = false;
    m_didDisconnect = true;
    m_hasWorldTime = false;
    m_partyID = 0U;
    m_blockSceneSetupActors = -1;
    while (!m_networkedActors.empty()) {
        DetachAndKill(m_networkedActors.begin()->second);
    }
    StoryRefreshState();
    printf("PLAYER DISCONNECTED\n");
    RegisterNetworkingHook(false);
    RegisterHooks(false);
    ActorControllerFactory::Instance().RegisterActorHooks(false);

    if (gPlayState != nullptr) {
        ReloadSceneInPlace(gPlayState);
    }
}

void ZeldaOnlineClient::OnConnectionClosedBeforeConnect() {
    // A pending attempt replaced by a new one is not a disconnect.
    if (m_restartingConnection) {
        return;
    }
    OnDisconnected();
}


extern "C" {
void ObjSwitch_FloorPressInit(ObjSwitch* objSwitch);
void ObjSwitch_FloorReleaseInit(ObjSwitch* objSwitch);
}
static void NudgeFloorSwitches(int flag, u8 pressed) {
    Actor* actor = gPlayState->actorCtx.actorLists[ACTORCAT_SWITCH].head;
    for (; actor != NULL; actor = actor->next) {
        if (actor->id != ACTOR_OBJ_SWITCH)
            continue;
        ObjSwitch* sw = (ObjSwitch*)actor;
        s32 type = sw->dyna.actor.params & 7;
        if (type != OBJSWITCH_TYPE_FLOOR && type != OBJSWITCH_TYPE_FLOOR_RUSTY)
            continue;
        if (((sw->dyna.actor.params >> 8) & 0x3F) != flag)
            continue;
        if (pressed && sw->dyna.actor.scale.y >= (33.0f / 200.0f))
            ObjSwitch_FloorPressInit(sw);
        else if (!pressed && sw->dyna.actor.scale.y <= (33.0f / 2000.0f))
            ObjSwitch_FloorReleaseInit(sw);
    }
}

// Anchor put puppet players into a different category. This caused problems when holding objects (the object would lag
// behind) We are going to correctly put them in the player category but fix the ordering so the local player is always
// at head
static void RelinkPuppetBehindPlayer(Actor* actor) {
    ActorListEntry* list = &gPlayState->actorCtx.actorLists[ACTORCAT_PLAYER];
    if (list->head == actor && actor->next != NULL) {
        Actor* realPlayer = actor->next;

        list->head = realPlayer;
        realPlayer->prev = NULL;

        actor->next = realPlayer->next;
        actor->prev = realPlayer;

        if (realPlayer->next != NULL) {
            realPlayer->next->prev = actor;
        }
        realPlayer->next = actor;
    }
}

void ZeldaOnlineClient::OnIncomingPacket(ByteStream& packet) {
    auto serverPacketID = packet.Read<PackedUInt1>().value();

    switch (serverPacketID) {

        case SERVER_PACKET_DARKLINK_WON: {
            if (packet.BytesLeft() >= 2)
                DarkLinkDuel::sPeers[(int)packet.Read<PackedUInt2>().value()].won = true;
        } break;
        case SERVER_PACKET_DISCONNECT: {
            auto reason = packet.ReadString();
            m_autoReconnect = false;
            if (reason.rfind("Invalid client version", 0) == 0) {
                // A ShipwrightOnline server, or a Story Co-op server from another release
                Messagebox_ShowErrorBox(
                    "Wrong server version",
                    ("This server runs a different version of the online mode (" + reason +
                     ", this game is " + CURRENT_VERSION +
                     ").\n\nStory Co-op only works with the server from the same Story Co-op download. Use Host over "
                     "Steam / Join over Steam, or start OOTServer from this download and connect to its address. "
                     "Everyone needs the same release.")
                        .c_str());
                break;
            }
            Messagebox_ShowErrorBox("Disconnected",
                                    ("You have been disconnected from the server. Reason:" + reason).c_str());
        } break;


        // new code
        case SERVER_PACKET_ACTOR_PROPERTIES: {
            if (packet.BytesLeft() < 2)
                break;

            int networkID = (int)(packet.Read<PackedUInt2>().value());

            auto it = m_networkedActors.find(networkID);
            if (it == m_networkedActors.end())
                break;

            AbstractActorController* controller = it->second;
            if (controller->IsLeader())
                return;
            ByteStream props = packet.Read(packet.BytesLeft());
            if (controller->GetActor()) {
                controller->AppendPendingProperties(props);

                //Paused, just apply the properties now
                if (gPlayState->pauseCtx.state != 0)
                    controller->ApplyPendingProperties();
            }

        } break;

        case SERVER_PACKET_ACTOR_SPAWN:
        case SERVER_PACKET_ACTOR_SPAWN_AS_CHILD: {

            int parentID =
                serverPacketID == SERVER_PACKET_ACTOR_SPAWN_AS_CHILD ? (s16)(packet.Read<PackedUInt2>().value()) : 0;

            auto sceneKey = (int)(packet.Read<PackedUInt4>().value());
            int roomIndex = (int)(packet.Read<PackedInt1>().value());
            int networkID = (int)(packet.Read<PackedUInt2>().value());
            s16 actorId = (s16)(packet.Read<PackedUInt2>().value());

            printf("SERVER_PACKET_SPAWN_ACTOR ACTOR: %i(%i) PARENT ID: %i\n", int(actorId), networkID, parentID);
            s16 params = (s16)(packet.Read<PackedInt2>().value());

            PosRot posRot = { { packet.Read<PackedFloat4>().value(), packet.Read<PackedFloat4>().value(),
                                packet.Read<PackedFloat4>().value() },
                              { (s16)(packet.Read<PackedInt2>().value()), (s16)(packet.Read<PackedInt2>().value()),
                                (s16)(packet.Read<PackedInt2>().value()) } };

            PosRot home = { { packet.Read<PackedFloat4>().value(), packet.Read<PackedFloat4>().value(),
                              packet.Read<PackedFloat4>().value() },
                            { (s16)(packet.Read<PackedInt2>().value()), (s16)(packet.Read<PackedInt2>().value()),
                              (s16)(packet.Read<PackedInt2>().value())

                            } };

            if (gPlayState == NULL) {
                break;
            }

            auto existing = m_networkedActors.find(networkID);
            if (existing != m_networkedActors.end()) {
                SPDLOG_INFO("[ZeldaOnline] re-introduction of netID {}: replacing predecessor", networkID);
                DetachAndKill(existing->second);
            }

            auto localKey =
                MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));

            int leaderID = packet.Read<PackedUInt2>().value();

            int isActorLeader = leaderID == m_myNetworkID;

            if (sceneKey != localKey) {
                printf("MISMATCH SCENE KEY %i:%i\n", localKey, sceneKey);
                if (actorId == ACTOR_PLAYER)
                    ZeldaOnlineRoomWindow::Instance->EmitEvent(ZO_EVT_LOG, ("puppet " + std::to_string(networkID) +
                        " dropped: scene key " + std::to_string(sceneKey) + " != " + std::to_string(localKey)).c_str());
                break;
            }

            if (actorId == ACTOR_PLAYER) {


                auto appearanceLen = packet.ReadVarUInt();
                ByteStream appearance = packet.Read(appearanceLen);
                auto propertiesLen = packet.BytesLeft();
                ByteStream properties = packet.Read(propertiesLen);

                Actor* actor =
                    Actor_SpawnDirect(&gPlayState->actorCtx, gPlayState, ACTOR_PLAYER, posRot.pos.x, posRot.pos.y,
                                      posRot.pos.z, posRot.rot.x, posRot.rot.y, posRot.rot.z, home.pos.x, home.pos.y,
                                      home.pos.z, home.rot.x, home.rot.y, home.rot.z, 0, 1);

                ZeldaOnlineRoomWindow::Instance->EmitEvent(ZO_EVT_LOG, ("puppet " + std::to_string(networkID) +
                    (actor && actor->update ? " spawned in scene " : " FAILED to spawn in scene ") +
                    std::to_string(gPlayState->sceneNum)).c_str());
                if (actor == NULL || actor->update == NULL) {
                    break;
                }
                InitPuppetPlayer(actor);
                 
                actor->world = posRot;
                Math_Vec3f_Copy(&actor->prevPos, &actor->world.pos);
                actor->room = -1;

                auto controller = new PlayerPuppetController(actor, networkID, sceneKey, appearance);
                m_networkedActors[networkID] = controller;
                controller->AppendPendingProperties(properties);
                break;
            }

            if (sceneKey != localKey || (roomIndex != -1 && roomIndex != gPlayState->roomCtx.curRoom.num)) {
                break;
            }

            const bool movedFromHome =
                posRot.pos.x != home.pos.x || posRot.pos.y != home.pos.y || posRot.pos.z != home.pos.z;
            Actor* actor = nullptr;

            if (parentID != 0 && DarkLinkDuel::IsPeerHidden(parentID)) {
                break; // bombs and the like of a player fighting in their own arena
            }

            //Our own clear flags should not interfere in this spawn
            auto oldClearFlags = gPlayState->actorCtx.flags.clear;
            gPlayState->actorCtx.flags.clear = 0U;
            if (parentID == 0) {
                printf("Actor_SpawnDirect\n");
                actor = Actor_SpawnDirect(&gPlayState->actorCtx, gPlayState, actorId, home.pos.x, home.pos.y,
                                          home.pos.z, home.rot.x, home.rot.y, home.rot.z, home.pos.x, home.pos.y,
                                          home.pos.z, home.rot.x, home.rot.y, home.rot.z, params, 1);
            }
            else {
                auto it = m_networkedActors.find(parentID);
                if (it != m_networkedActors.end()) {
                    auto parentActor = it->second->GetActor();

                    if (parentActor != nullptr) {
                        printf("Actor_SpawnAsChildDirect\n");
                        actor = Actor_SpawnAsChildDirect(&gPlayState->actorCtx, parentActor, gPlayState, actorId,
                                                         home.pos.x, home.pos.y, home.pos.z, home.rot.x, home.rot.y,
                                                         home.rot.z, home.pos.x, home.pos.y, home.pos.z, home.rot.x,
                                                         home.rot.y, home.rot.z, params, 1);
                    } else {
                        SPDLOG_WARN("[ZeldaOnline] parent {} missing for child spawn, degrading", parentID);
                        printf("Actor_SpawnDirect\n");
                        actor =
                            Actor_SpawnDirect(&gPlayState->actorCtx, gPlayState, actorId, home.pos.x, home.pos.y,
                                              home.pos.z, home.rot.x, home.rot.y, home.rot.z, home.pos.x, home.pos.y,
                                              home.pos.z, home.rot.x, home.rot.y, home.rot.z, params, 1);
                    }
                }
            }
            //Restore old flags
            gPlayState->actorCtx.flags.clear = oldClearFlags;

            if (actor == NULL || actor->update == NULL) {
                break;
            }
            actor->room = roomIndex;

            AbstractActorController* controller = ActorControllerFactory::Instance().Create(
                actorId, actor, networkID, sceneKey, roomIndex, isActorLeader);

            if (controller == nullptr) {
                SPDLOG_ERROR("[ZeldaOnline] no controller registered for actor {:#06x}", actor->id);
                break;
            }
            controller->SetSpawnPosRot(posRot);

            auto isLocked = packet.Read<PackedUInt1>().value();
            auto isCreator = packet.Read<PackedUInt1>().value();
            printf("IS CREATOR: %i\n", int(isCreator));
            controller->SetCreator(isCreator);
            ByteStream statePacket = packet.Read(packet.BytesLeft());

            controller->AppendPendingProperties(statePacket);
            controller->SetLocked(isLocked);

            m_networkedActors[networkID] = controller;

            if (!ZeldaOnline_ShouldActorDelayInit(actor))
            {
                if (Object_IsLoaded(&gPlayState->objectCtx, actor->objBankIndex)) {
                    Actor_SetObjectDependency(gPlayState, actor);

                    if (GameInteractor_ShouldActorInit(actor)) {
                        actor->init(actor, gPlayState);
                        actor->init = NULL;

                        GameInteractor_ExecuteOnActorInit(actor);
                    } else {
                        actor->init = NULL;
                        Actor_Kill(actor);
                    }
                }
            }

        } break; 

        case SERVER_PACKET_UPDATE_APPEARANCE: {
            if (packet.BytesLeft() < 2)
                break;
            int networkID = (int)(packet.Read<PackedUInt2>().value());
            auto it = m_networkedActors.find(networkID);
            if (it == m_networkedActors.end())
                break;
            if (!it->second->IsPlayer())
                break;
            static_cast<PlayerPuppetController*>(it->second)->ApplyAppearance(packet.Read(packet.BytesLeft()));
        } break;

        case SERVER_PACKET_AUTH_RESPONSE: {
            if (packet.BytesLeft() < 2)
                break;
            m_myNetworkID = (int)(packet.Read<PackedUInt2>().value());

            UpdateAppearance();
            printf("MY NETWORK ID SET TO %i\n", int(m_myNetworkID));

            WritePacket(newPacket(CLIENT_PACKET_INIT_PLAYER_LIST));
            if (gPlayState != nullptr && !m_didDisconnect) {
                ReloadSceneInPlace(gPlayState);
            }
        } break;

        case SERVER_PACKET_DESTROY_ACTOR: {
            if (packet.BytesLeft() < 2)
                break;
            int networkID = (int)(packet.Read<PackedUInt2>().value());

            auto it = m_networkedActors.find(networkID);
            if (it == m_networkedActors.end())
                break;

            AbstractActorController* controller = it->second;

            if (controller->IsRunningLocally()) {
                DetachAndKill(controller);
                break;
            }

            controller->ApplyPendingProperties();
            {
                AbstractActorController::ReplayScope replay(controller, true);
                controller->OnServerDestroy();
            }
            DetachAndKill(controller);
        } break;

                case SERVER_PACKET_ACTOR_TRIGGER: {
            if (packet.BytesLeft() < 3)
                break;

            int networkID = (int)(packet.Read<PackedUInt2>().value());
            bool fromPuppet = packet.Read<PackedUInt1>().value() == 1;

            auto it = m_networkedActors.find(networkID);
            if (it == m_networkedActors.end())
                break;

            AbstractActorController* controller = it->second;

            if (controller == nullptr)
                break;

            if (fromPuppet && !controller->IsLeader())
                break;

            else if (!fromPuppet && controller->IsLeader())
                break;

            unsigned int nameLen = packet.Read<PackedUInt1>().value();
            if (packet.BytesLeft() < nameLen)
                break;
            std::string name = packet.ReadString(nameLen);

            controller->ApplyPendingProperties();
            controller->OnTrigger(name, packet);
        } break;

        case SERVER_PACKET_SET_ACTOR_LEADER: {
            if (packet.BytesLeft() < 4)
                break;
            int networkID = (int)(packet.Read<PackedUInt2>().value());
            int ownerID = (int)(packet.Read<PackedUInt2>().value());
            auto it = m_networkedActors.find(networkID);
            if (it == m_networkedActors.end()) {
                printf("SERVER_PACKET_SET_ACTOR_LEADER: Invalid network ID: %i:%i\n", networkID, int(ownerID == m_myNetworkID));
                if (ownerID == m_myNetworkID) {
                    SendDeclineActorLeader(networkID);
                }

                break;
            }

            auto controller = it->second;

            if (ownerID == m_myNetworkID && !controller->CanAcceptLeadership()) {
                SendDeclineActorLeader(networkID);
                break;
            }

            controller->ApplyPendingProperties();
            controller->SetLeader(ownerID != 0 && ownerID == m_myNetworkID);
        } break;

        case SERVER_PACKET_SCENE_FLAG: {
            if (packet.BytesLeft() < 2)
                break;

            u8 flagType = packet.Read<PackedUInt1>().value();
            u16 flag = packet.Read<PackedUInt2>().value();
            if (gPlayState == NULL)
                break;

            u8 setFlag = 1;
            if (packet.BytesLeft() >= 1)
                setFlag = packet.Read<PackedUInt1>().value();

            printf("SCENE FLAG PACKET: %i:%i\n", int(flagType), int(setFlag));

           
            if (setFlag) {
                if (flagType == FLAG_SCENE_SWITCH || flagType == FLAG_SCENE_CLEAR) {
                    GameInteractionEffect::SetSceneFlag effect;
                    effect.parameters[0] = gPlayState->sceneNum;
                    effect.parameters[1] = flagType;
                    effect.parameters[2] = flag;
                    effect.Apply();

                    if (flagType == FLAG_SCENE_SWITCH)
                        NudgeFloorSwitches(flag, setFlag);

                }

                else if (flagType == FLAG_INF_TABLE || flagType == FLAG_EVENT_CHECK_INF) {
                    GameInteractionEffect::SetFlag effect;
                    effect.parameters[0] = flagType;
                    effect.parameters[1] = flag;
                    effect.Apply();
                }

            } else {
                if (flagType == FLAG_SCENE_SWITCH || flagType == FLAG_SCENE_CLEAR) {
                    GameInteractionEffect::UnsetSceneFlag effect;
                    effect.parameters[0] = gPlayState->sceneNum;
                    effect.parameters[1] = flagType;
                    effect.parameters[2] = flag;
                    effect.Apply();
                }

                else if (flagType == FLAG_INF_TABLE || flagType == FLAG_EVENT_CHECK_INF) {
                    GameInteractionEffect::UnsetFlag effect;
                    effect.parameters[0] = flagType;
                    effect.parameters[1] = flag;
                    effect.Apply();
                }
            }

        } break;

        case SERVER_PACKET_WORLD_TIME: {
            if (packet.BytesLeft() < 2)
                break;

            m_serverDayTime = (u16)(packet.Read<PackedUInt2>().value());

            u8 crossed = 0;
            if (packet.BytesLeft() >= 1)
                crossed = (u8)(packet.Read<PackedUInt1>().value());
            if (packet.BytesLeft() >= 2)
                m_serverTimeRate = (u16)(packet.Read<PackedUInt2>().value());

            if (gPlayState == nullptr || !ShouldFreezeTime(gPlayState->sceneNum, GetSceneVariant(gPlayState->sceneNum))) {
                s16 drift = (s16)(m_serverDayTime - gSaveContext.dayTime);
                if (!m_hasWorldTime || crossed || drift > 600 || drift < -600) {
                    gSaveContext.skyboxTime = gSaveContext.dayTime = m_serverDayTime;
                }
            }
            m_hasWorldTime = true;

        } break;

        case SERVER_PACKET_SCENE_TRIGGER: {
            if (packet.BytesLeft() < 6 || gPlayState == NULL) {
                break;
            }

            auto sceneKey = packet.Read<PackedUInt4>().value();
            auto localKey = MakeSceneKey(gPlayState->sceneNum, !LINK_IS_ADULT ? 0 : 1, GetSceneVariant(gPlayState->sceneNum));
            if (localKey != sceneKey) {
                break;
            }

            auto fromID = packet.Read<PackedUInt2>().value();

            auto fromPlayer = fromID != 0 ? GetNetworkController(fromID) : nullptr;

            u8 nameLen = packet.Read<PackedUInt1>().value();
            if (packet.BytesLeft() < nameLen) {
                break;
            }
            std::string name = packet.ReadString(nameLen);
            OnSceneTrigger(fromPlayer, name, packet);
        } break;

        case SERVER_PACKET_ROOM_TEMP_FLAGS: {
            if (packet.BytesLeft() < 9 || gPlayState == NULL) {
                break;
            }
            auto sceneKey = packet.Read<PackedUInt4>().value();
            s8 roomIndex = (packet.Read<PackedInt1>().value());
            u32 mask = packet.Read<PackedUInt4>().value();

            auto localKey =
                MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));
            if (localKey != sceneKey || roomIndex != (gPlayState->roomCtx.curRoom.num)) {
                break;
            }

            gPlayState->actorCtx.flags.tempSwch = (gPlayState->actorCtx.flags.tempSwch & 0x00FFFFFF) | (mask & 0xFF000000);
        } break;

        case SERVER_PACKET_SET_ACTOR_LOCKED: {
            if (packet.BytesLeft() < 3)
                break;
            int networkID = (int)(packet.Read<PackedUInt2>().value());
            bool locked = packet.Read<PackedUInt1>().value() != 0;
            auto it = m_networkedActors.find(networkID);
            if (it != m_networkedActors.end())
                it->second->SetLocked(locked);
        } break;

        case SERVER_PACKET_ASSIGN_ACTOR_ID: {
            auto sceneKey = packet.Read<PackedUInt4>().value();
            s8 roomIndex = (packet.Read<PackedInt1>().value());
            unsigned int localID = packet.Read<PackedUInt4>().value();
            int networkID = (int)(packet.Read<PackedUInt2>().value());

            if (gPlayState == NULL) {
                break;
            }
            if (localID == 0)
                break;

            Actor* match = nullptr;
            for (int cat = 0; cat < ACTORCAT_MAX && match == nullptr; cat++) {
                for (Actor* a = gPlayState->actorCtx.actorLists[cat].head; a != NULL; a = a->next) {
                    if (ZO_GetActorLocalId(a) == localID) {
                        match = a;
                        break;
                    }
                }
            }

            if (match == nullptr || match->update == nullptr) {
                SPDLOG_DEBUG("[ZeldaOnline] ASSIGN_ACTOR_ID: no local actor for localID {}", localID);
                break;
            }

            if (networkID == 0) {
                DetachAndKill(static_cast<AbstractActorController*>(ZO_GetActorController((const Actor*)(match))));
                break;
            }

            if (ZO_GetActorController(match) == nullptr) {
                AbstractActorController* controller = ActorControllerFactory::Instance().Create(
                    match->id, match, networkID, (int)(sceneKey), gPlayState->roomCtx.curRoom.num, true);
                if (controller) {
                    controller->SetCreator(true);

                    auto existing = m_networkedActors.find(networkID);
                    if (existing != m_networkedActors.end()) {
                        SPDLOG_INFO("[ZeldaOnline] re-introduction of netID {}: replacing predecessor", networkID);
                        DetachAndKill(existing->second);
                    }

                    m_networkedActors[networkID] = controller;
                }
                break;
            }

            auto existing = m_networkedActors.find(networkID);
            if (existing != m_networkedActors.end()) {
                SPDLOG_INFO("[ZeldaOnline] re-introduction of netID {}: replacing predecessor", networkID);
                DetachAndKill(existing->second);
            }


            AbstractActorController* controller = static_cast<AbstractActorController*>(ZO_GetActorController((const Actor*)(match)));
            controller->SetNetworkID(networkID);

            m_networkedActors[networkID] = controller;


        } break;

        case SERVER_PACKET_ACTOR_SOUND: {
            int networkID = (int)(packet.Read<PackedUInt2>().value());
            u16 sfxId = (u16)(packet.Read<PackedUInt2>().value());

            if (gPlayState == nullptr) {
                break;
            }
            AbstractActorController* ctl = GetNetworkController(networkID);

            if (ctl && ctl->GetActor() && !DarkLinkDuel::IsPeerHidden(networkID)) {

                if (ctl->IsPlayer()) {
                    static int sFrequenciesIndex = 0;
                    static float sFrequencies[10];


                    auto playerController = static_cast<PlayerPuppetController*>(ctl);
                    sFrequencies[sFrequenciesIndex] = playerController->SoundFrequencyMultiplier();

                    const bool voice = (sfxId & 0xFF00) == 0x6800;
                    Audio_PlaySfxGeneral(sfxId, &ctl->GetActor()->projectedPos, 4,
                                         voice ? &sFrequencies[sFrequenciesIndex] : &gSfxDefaultFreqAndVolScale,
                                         &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
                    sFrequenciesIndex = (sFrequenciesIndex + 1) % 10;

                }
                else Audio_PlaySfxGeneral(sfxId, &ctl->GetActor()->projectedPos, 4, &gSfxDefaultFreqAndVolScale, &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
            }
            break;
        }

        // Anchor
        case SERVER_PACKET_OCARINA_SFX: {
            int networkID = packet.Read<PackedUInt2>().value();
            u8 note = packet.Read<PackedUInt1>().value();
            f32 modulator = packet.Read<PackedFloat4>().value();
            s8 bend = (s8)(packet.Read<PackedInt1>().value());

            AbstractActorController* ctl = GetNetworkController(networkID);
            if (ctl != nullptr && ctl->IsPlayer() && ctl->GetActor() &&
                (note == 0xFF || !DarkLinkDuel::IsPeerHidden(networkID))) { // always let a note stop
                PlayerPuppetController* puppet = static_cast<PlayerPuppetController*>(ctl);
                puppet->m_ocarinaModulator = modulator;
                puppet->m_ocarinaBend = bend;

                if (note != 0xFF && puppet->m_ocarinaNote != note) {
                    Audio_QueueCmdS8(0x6 << 24 | SEQ_PLAYER_SFX << 16 | 0xD07, puppet->m_ocarinaBend - 1);
                    Audio_QueueCmdS8(0x6 << 24 | SEQ_PLAYER_SFX << 16 | 0xD05, note);

                    Audio_PlaySfxGeneral(NA_SE_OC_OCARINA, &ctl->GetActor()->projectedPos, 4,
                                           &puppet->m_ocarinaModulator, &D_80130F28, &gSfxDefaultReverb);
                } else if (puppet->m_ocarinaNote != 0xFF && note == 0xFF) {
                    Audio_StopSfxById(NA_SE_OC_OCARINA);
                }
                puppet->m_ocarinaNote = note;
            }
            break;
        }

        case SERVER_PACKET_ROOM_LOADED: {
            if (gPlayState == nullptr)
                break;

            auto sceneKey = packet.Read<PackedUInt4>().value();
            auto roomIndex = (s8)packet.Read<PackedInt1>().value();
            auto localKey =
                MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));
            if (sceneKey == localKey) {
                m_blockSceneSetupActors = -1;
                m_blockSetupActorsFrames = 0;
                printf("[room] SERVER_PACKET_ROOM_LOADED scene=%d room=%d -> unblocked setup actors immediately\n",
                       gPlayState->sceneNum, (int)roomIndex);
            }
            break;
        }

        case SERVER_PACKET_SCENE_FLAGS: {
            if (gPlayState == nullptr)
                break;

            auto sceneKey = packet.Read<PackedUInt4>().value();
            auto localKey =
                MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));
            m_blockSceneSetupActors = -1;
            m_blockSetupActorsFrames = 0;
            printf("UNBLOCKING SETUP ACTORS\n");

            if (sceneKey == localKey) {
                
                auto sceneFlags = packet.Read<PackedUInt4>().value();
                auto clearFlags = packet.Read<PackedUInt4>().value();
                auto tempSceneFlags = packet.Read<PackedUInt4>().value();
                auto doorMask = packet.Read<PackedUInt4>().value();
                auto sessionID = packet.Read<PackedUInt8>().value();
                auto keyCount = packet.Read<PackedUInt1>().value();

                if (IsDungeonScene(gPlayState->sceneNum) || IsBossScene(gPlayState->sceneNum)) {
                    // Preserve saved chests, switches and keys across reloads
                    if (sessionID != m_dungeonSessions[sceneKey]) {
                        gPlayState->actorCtx.flags.chest |= m_savedChests[gPlayState->sceneNum];
                        if (gSaveContext.inventory.dungeonKeys[gSaveContext.mapIndex] < keyCount) {
                            gSaveContext.inventory.dungeonKeys[gSaveContext.mapIndex] = keyCount;
                        }
                        m_dungeonSessions[sceneKey] = sessionID;
                    }

                    // Merge server scene flags with local saved progress
                    gPlayState->actorCtx.flags.swch |= sceneFlags | m_savedSwch;
                    gPlayState->actorCtx.flags.clear |= clearFlags;
                    StoryApplyDungeonFlags(gPlayState);
                    gPlayState->actorCtx.flags.tempSwch = (gPlayState->actorCtx.flags.tempSwch & 0xFF000000) | (tempSceneFlags & 0x00FFFFFF);
                } else {
                    //Not a dungeon, just OR the flags
                    gPlayState->actorCtx.flags.swch |= sceneFlags;
                    gPlayState->actorCtx.flags.clear |= clearFlags;
                    gPlayState->actorCtx.flags.tempSwch |= (tempSceneFlags & 0x00FFFFFF);
                }
                
            }
            break;
        }

        case SERVER_PACKET_INF_FLAGS_LIST: {
            auto sceneKey = packet.Read<PackedUInt4>().value();
            auto localKey =
                MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));

            if (sceneKey == localKey) {

                auto count = packet.ReadVarUInt();

                for (auto i = 0U; i < count; ++i) {
                    auto flagType = packet.Read<PackedUInt1>().value();
                    auto flag = packet.Read<PackedUInt2>().value();
                    auto value = packet.Read<PackedUInt1>().value();

                    if (value) {
                        GameInteractionEffect::SetFlag effect;
                        effect.parameters[0] = flagType;
                        effect.parameters[1] = flag;
                        effect.Apply();
                    } else {
                        GameInteractionEffect::UnsetFlag effect;
                        effect.parameters[0] = flagType;
                        effect.parameters[1] = flag;
                        effect.Apply();
                    }
                }
            }
            break;
        }

        case SERVER_PACKET_PLAYER_LIST_APPEND:
        {
            if (packet.BytesLeft() < 1)
                break;

            auto* window = ZeldaOnlineRoomWindow::Instance;
            int count = packet.Read<PackedInt4>().value();

            for (int i = 0; i < count; i++) {
                if (packet.BytesLeft() < 3)
                    break;

                PlayerEntry entry;
                entry.networkID = (uint32_t)(packet.Read<PackedUInt2>().value());

                unsigned int nameLen = packet.Read<PackedUInt2>().value();
                if (packet.BytesLeft() < nameLen)
                    break;

                entry.name = packet.ReadString(nameLen);
                entry.sceneNum = packet.Read<PackedInt2>().value();
                entry.roomIndex = packet.Read<PackedUInt1>().value();
                entry.age = packet.Read<PackedUInt1>().value();

                if (entry.name.empty())
                    entry.name = "Player " + std::to_string(entry.networkID);

                if (window != nullptr)
                    window->AddPlayer(entry);

            }
        } break;

        case SERVER_PACKET_PLAYER_LIST_REMOVE: {
            if (packet.BytesLeft() < 2)
                break;

            uint32_t networkID = (uint32_t)(packet.Read<PackedUInt2>().value());

            if (ZeldaOnlineRoomWindow::Instance != nullptr)
                ZeldaOnlineRoomWindow::Instance->RemovePlayer(networkID);

            
        } break;

        case SERVER_PACKET_PLAYER_LIST_UPDATE: {
            uint32_t networkID = (uint32_t)(packet.Read<PackedUInt2>().value());
            auto newName = packet.ReadString(packet.Read<PackedUInt2>().value());

            auto sceneNum = packet.Read<PackedInt2>().value();
            auto roomIndex = packet.Read<PackedUInt1>().value();
            uint8_t age = packet.Read<PackedUInt1>().value();
            if (ZeldaOnlineRoomWindow::Instance != nullptr)
                ZeldaOnlineRoomWindow::Instance->UpdateEntry(networkID, newName, sceneNum, roomIndex, age);
        } break;

        case SERVER_PACKET_PARTY_JOIN: {
            if (packet.BytesLeft() < 5)
                break;

            uint32_t previousPartyID = m_partyID;

            m_partyID = (uint32_t)(packet.Read<PackedUInt4>().value());
            auto partyAdmin = packet.Read<PackedUInt2>().value();

            std::string partySettingsJSON = packet.ReadString(packet.BytesLeft());

            bool isAdmin = partyAdmin == m_myNetworkID;

            if (m_partyID == previousPartyID)
                break;

            if (ZeldaOnlineRoomWindow::Instance != nullptr) {
                ZeldaOnlineRoomWindow::Instance->SetHasParty(m_partyID != 0);
                ZeldaOnlineRoomWindow::Instance->ClearPendingInvites();

                if (m_partyID == 0 || isAdmin)
                    ZeldaOnlineRoomWindow::Instance->ClearPartyFlags();

                ZeldaOnlineRoomWindow::Instance->SetPartyAdmin(isAdmin);
                ZeldaOnlineRoomWindow::Instance->SetPartyAdminID(partyAdmin);
                m_partySize = ZeldaOnlineRoomWindow::Instance->GetPartySize();

                if (partySettingsJSON.length() > 0) {
                    PartySettings& partySettings = ZeldaOnlineRoomWindow::Instance->GetPartySettings();

                    if (ParsePartySettingsJSON(partySettingsJSON, partySettings))
                        SetPartySettings(partySettings);
                }
            } else
                m_partySize = 1;

            StoryRefreshState();

            if (gPlayState && (IsDungeonScene(gPlayState->sceneNum) || IsBossScene(gPlayState->sceneNum)))
                ReloadSceneInPlace(gPlayState);

            
        } break;

        case SERVER_PACKET_PARTY_INVITE: {
            if (packet.BytesLeft() < 6)
                break;

            uint32_t fromNetworkID = (uint32_t)(packet.Read<PackedUInt2>().value());
            uint32_t partyID = (uint32_t)(packet.Read<PackedUInt4>().value());

            if (partyID == 0 || partyID == m_partyID)
                break;

            if (ZeldaOnlineRoomWindow::Instance != nullptr)
                ZeldaOnlineRoomWindow::Instance->SetPendingPartyInvite(fromNetworkID, partyID);
        } break;

        case SERVER_PACKET_PARTY_MEMBER_ADD: {
            if (packet.BytesLeft() < 2)
                break;

            uint32_t memberNetworkID = (uint32_t)(packet.Read<PackedUInt2>().value());
            

            if (ZeldaOnlineRoomWindow::Instance != nullptr)
                ZeldaOnlineRoomWindow::Instance->SetInParty(memberNetworkID, true);

            m_partySize = ZeldaOnlineRoomWindow::Instance->GetPartySize();
        } break;

        case SERVER_PACKET_PARTY_MEMBER_REMOVE: {
            if (packet.BytesLeft() < 2)
                break;

            uint32_t memberNetworkID = (uint32_t)(packet.Read<PackedUInt2>().value());
            auto partyAdmin = packet.Read<PackedUInt2>().value(); 
            bool isAdmin = partyAdmin == m_myNetworkID;

            if (ZeldaOnlineRoomWindow::Instance != nullptr) {
                ZeldaOnlineRoomWindow::Instance->SetInParty(memberNetworkID, false);
                ZeldaOnlineRoomWindow::Instance->SetPartyAdmin(isAdmin);
                ZeldaOnlineRoomWindow::Instance->SetPartyAdminID(partyAdmin);
                m_partySize = ZeldaOnlineRoomWindow::Instance->GetPartySize();
            } else
                m_partySize = 1;

            
        } break;


        case SERVER_PACKET_TELEPORT_PLAYER: {
            auto entranceID = packet.Read<PackedInt4>().value();
            auto sceneNum = packet.Read<PackedUInt2>().value();
            auto roomIndex = packet.Read<PackedUInt1>().value();

            auto x = packet.Read<PackedFloat4>().value();
            auto y = packet.Read<PackedFloat4>().value();
            auto z = packet.Read<PackedFloat4>().value();
            
            sPendingTp = { true, 10 * 20, (s32)entranceID, (s32)sceneNum, (s8)roomIndex, { x, y, z },
                           gPlayState ? (s32)gPlayState->sceneNum : -1, (s32)gSaveContext.linkAge, 0 };
            TryTeleport();
        } break;

        case SERVER_PACKET_LEFT_GAME:
        {
            auto id = packet.Read<PackedUInt2>().value();
            std::string text = ZeldaOnlineRoomWindow::Instance->NameOf(id) + " foi para a tela de inicio";
            ZeldaOnlineRoomWindow::Instance->EmitEvent(ZO_EVT_INFO, text.c_str(), 0);
        }
        break;
        case SERVER_PACKET_SET_PLAYERLIST_STATUS:
        {
            auto red = packet.Read<PackedUInt1>().value();
            auto green = packet.Read<PackedUInt1>().value();
            auto blue = packet.Read<PackedUInt1>().value();
            auto text = packet.ReadString();

            if (red == 1 && green == 2) { // not a status: the server host's options, for players without a party
                CVarSetInteger("gZeldaOnline.HostCoopCutscene", (blue & 1) ? 1 : 0);
                CVarSetInteger("gZeldaOnline.HostDownedRevive", (blue & 2) ? 1 : 0);
                CoopCs::sPartied = text;
                break;
            }
            if (red == 255 && green == 200) { // being pulled into a scene
                ZeldaOnlineRoomWindow::Instance->EmitEvent(ZO_EVT_INFO, text.c_str(), 0);
                break;
            }

            ZeldaOnlineRoomWindow::Instance->SetStatus(text, ImVec4{red / 255.0f, green / 255.0f, blue / 255.0f, 1.0f});
            if (red == 255 && green == 0 && !text.empty())
                ZeldaOnlineRoomWindow::Instance->EmitEvent(ZO_EVT_ERROR, text.c_str(), 0);
            m_clearPlayerListStatusTimer = 5 * 20;

        }
        break;

        case SERVER_PACKET_ACTOR_STATIC_SPAWN:
        {
            if (gPlayState == nullptr)
                break;

            auto sceneKey = packet.Read<PackedUInt4>().value();
            auto localKey = MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));
            auto roomIndex = packet.Read<PackedInt1>().value();

            if (sceneKey == localKey && roomIndex == gPlayState->roomCtx.curRoom.num) {
                auto actorID = (int16_t)packet.Read<PackedUInt2>().value();
                auto x = packet.Read<PackedFloat4>().value();
                auto y = packet.Read<PackedFloat4>().value();
                auto z = packet.Read<PackedFloat4>().value();
                auto rotX = packet.Read<PackedInt2>().value();
                auto rotY = packet.Read<PackedInt2>().value();
                auto rotZ = packet.Read<PackedInt2>().value();
                int16_t params = packet.Read<PackedInt2>().value();

                Actor_SpawnDirect(&gPlayState->actorCtx, gPlayState, actorID, x, y, z, rotX, rotY, rotZ, x, y, z, rotX, rotY, rotZ, params, false);
            }
            
            break;
        }

        case SERVER_PACKET_POPULATE_SKINS: {
            if (packet.BytesLeft() < 2)
                break;

            unsigned int count = packet.Read<PackedUInt2>().value();
            std::vector<SkinOption> skins;

            for (unsigned int i = 0; i < count; i++) {
                if (packet.BytesLeft() < 2) {
                    break;
                }

                unsigned int displayLen = packet.Read<PackedUInt2>().value();
                std::string displayName = packet.ReadString(displayLen);


                unsigned int referenceLen = packet.Read<PackedUInt2>().value();
                std::string reference = packet.ReadString(referenceLen);

                float pitch = packet.Read<PackedFloat4>().value();
                skins.push_back(SkinOption{ displayName, reference, pitch });
            }

            if (ZeldaOnlineRoomWindow::Instance != nullptr)
                ZeldaOnlineRoomWindow::Instance->SetAvailableSkins(skins);
        } break;

        //Anchor
        case SERVER_PACKET_CHEST_OPENED: {
            u16 networkID = (u16)(packet.Read<PackedUInt2>().value());
            u32 sceneNum = packet.Read<PackedUInt4>().value();
            s8 roomIndex = (s8)(packet.Read<PackedInt1>().value());
            u16 mapIndex = packet.Read<PackedUInt2>().value();
            u8 flag = packet.Read<PackedUInt1>().value();
            u16 modId = (u16)(packet.Read<PackedUInt2>().value());
            u16 getItemId = (u16)(packet.Read<PackedUInt2>().value());

            if (gPlayState == NULL)
                break;

            GetItemEntry getItemEntry;
            if (modId == MOD_NONE) {
                getItemEntry = ItemTableManager::Instance->RetrieveItemEntry(MOD_NONE, getItemId);
            } else {
                getItemEntry = Rando::StaticData::RetrieveItem(static_cast<RandomizerGet>(getItemId)).GetGIEntry_Copy();
            }

            if (getItemEntry.getItemId == GI_NONE)
                break;

            if (networkID != m_myNetworkID && CVarGetInteger("gZeldaOnline.NotifyImportantItems", 1) != 0 &&
                IsImportantItem(getItemEntry) && ZeldaOnlineRoomWindow::Instance != nullptr &&
                FirstNotice((int)networkID, getItemEntry.modIndex, getItemEntry.getItemId)) {
                std::string who = "Jogador";
                for (const auto& pe : ZeldaOnlineRoomWindow::Instance->Players()) {
                    if (pe.networkID == networkID && !pe.name.empty()) {
                        who = pe.name;
                        break;
                    }
                }
                std::string itemLabel;
                if (modId == MOD_RANDOMIZER) {
                    itemLabel = Rando::StaticData::RetrieveItem(static_cast<RandomizerGet>(getItemId)).GetName().english;
                }
                if (itemLabel.empty()) {
                    switch (getItemEntry.getItemId) {
                        case GI_SWORD_KOKIRI: itemLabel = "Espada Kokiri"; break;
                        case GI_SWORD_BGS: itemLabel = "Espada Biggoron"; break;
                        case GI_SWORD_KNIFE: itemLabel = "Espada Giant's Knife"; break;
                        case GI_SHIELD_DEKU: itemLabel = "Escudo Deku"; break;
                        case GI_SHIELD_HYLIAN: itemLabel = "Escudo Hylian"; break;
                        case GI_SHIELD_MIRROR: itemLabel = "Escudo Espelho"; break;
                        case GI_SLINGSHOT: itemLabel = "Estilingue"; break;
                        case GI_BOW: itemLabel = "Arco das Fadas"; break;
                        case GI_BOMB_BAG_20:
                        case GI_BOMB_BAG_30:
                        case GI_BOMB_BAG_40: itemLabel = "Bolsa de Bombas"; break;
                        case GI_BOOMERANG: itemLabel = "Bumerangue"; break;
                        case GI_HOOKSHOT: itemLabel = "Hookshot"; break;
                        case GI_LONGSHOT: itemLabel = "Longshot"; break;
                        case GI_HAMMER: itemLabel = "Martelo Megaton"; break;
                        case GI_LENS: itemLabel = "Lente da Verdade"; break;
                        case GI_OCARINA_OOT: itemLabel = "Ocarina do Tempo"; break;
                        case GI_TUNIC_GORON: itemLabel = "Tunica Goron"; break;
                        case GI_TUNIC_ZORA: itemLabel = "Tunica Zora"; break;
                        case GI_BOOTS_IRON: itemLabel = "Botas de Ferro"; break;
                        case GI_BOOTS_HOVER: itemLabel = "Botas Flutuantes"; break;
                        case GI_HEART_CONTAINER: itemLabel = "Heart Container"; break;
                        case GI_HEART_PIECE: itemLabel = "Pedaco de Coracao"; break;
                        case GI_KEY_SMALL: itemLabel = "Chave Pequena"; break;
                        case GI_KEY_BOSS: itemLabel = "Chave do Chefe"; break;
                        case GI_COMPASS: itemLabel = "Bussola"; break;
                        case GI_MAP: itemLabel = "Mapa da Masmorra"; break;
                        case GI_BOTTLE: itemLabel = "Garrafa"; break;
                        default: itemLabel = "Item #" + std::to_string(getItemEntry.getItemId); break;
                    }
                }
                ZeldaOnlineRoomWindow::Instance->EmitEvent(
                    ZO_EVT_IMPORTANT_ITEM, (who + " abriu bau: " + itemLabel).c_str(), networkID);
            }

            if (!m_partySettings.shareItemsAndChests)
                break;

            bool isTreasureSet = false;
            if (sceneNum == gPlayState->sceneNum)
                isTreasureSet = gPlayState->actorCtx.flags.chest & (1 << flag);
            else
                isTreasureSet = gSaveContext.sceneFlags[sceneNum].chest & (1 << flag);

            if (!isTreasureSet)
            {
                // Story Co-op shares the item through the progress snapshot, so consumables in a chest stay with the
                // opener and shared items are not applied twice
                if (!StoryCoopActive()) {
                if (getItemEntry.modIndex == MOD_NONE) {
                    if (getItemEntry.getItemId == GI_SWORD_BGS) {
                        gSaveContext.bgsFlag = true;
                        gSaveContext.swordHealth = 8;
                    }

                    auto oldMapIndex = gSaveContext.mapIndex;
                    gSaveContext.mapIndex = mapIndex;
                    m_skipItemGive = true;
                    Item_Give(gPlayState, static_cast<u8>(getItemEntry.itemId));
                    m_skipItemGive = false;
                    gSaveContext.mapIndex = oldMapIndex;

                } else if (getItemEntry.modIndex == MOD_RANDOMIZER) {
                    if (getItemEntry.getItemId == RG_ICE_TRAP) {
                        gSaveContext.ship.pendingIceTrapCount++;
                    } else {
                        m_skipItemGive = true;
                        Randomizer_Item_Give(gPlayState, getItemEntry);
                        m_skipItemGive = false;
                    }
                }

                if (getItemEntry.gid == GID_HEART_CONTAINER || getItemEntry.gid == GID_HEART_PIECE) {
                    gSaveContext.healthAccumulator = 0x140;
                }

                s32 heartPieces = (s32)(gSaveContext.inventory.questItems & 0xF0000000) >> (QUEST_HEART_PIECE + 4);
                if (heartPieces >= 4) {
                    gSaveContext.inventory.questItems &= ~0xF0000000;
                    gSaveContext.inventory.questItems += (heartPieces % 4) << (QUEST_HEART_PIECE + 4);
                    gSaveContext.healthCapacity += 0x10 * (heartPieces / 4);
                    gSaveContext.health += 0x10 * (heartPieces / 4);
                }
                }

                GameInteractionEffect::SetSceneFlag effect;
                effect.parameters[0] = sceneNum;
                effect.parameters[1] = FLAG_SCENE_TREASURE;
                effect.parameters[2] = flag;
                effect.Apply();

                m_savedChests[sceneNum] |= (1U << flag);
            }

            if (getItemEntry.getItemCategory != ITEM_CATEGORY_JUNK) {
                std::string opener = ZeldaOnlineRoomWindow::Instance != nullptr
                                         ? ZeldaOnlineRoomWindow::Instance->NameOf(networkID)
                                         : std::string();

                if (getItemEntry.modIndex == MOD_NONE) {
                    Notification::Emit({
                        .itemIcon = GetTextureForItemId(getItemEntry.itemId),
                        .prefix = opener,
                        .message = "found",
                        .suffix = SohUtils::GetItemName(getItemEntry.itemId),
                    });
                } else if (getItemEntry.modIndex == MOD_RANDOMIZER) {
                    Notification::Emit({
                        .prefix = opener, .message = "found",
                        .suffix = Rando::StaticData::RetrieveItem((RandomizerGet)(getItemEntry.getItemId))
                                      .GetName()
                                      .GetEnglish()
                    });
                }
            }
        } break;


        case SERVER_PACKET_CHAT_MESSAGE: {
            u16 fromNetworkID = (u16)(packet.Read<PackedUInt2>().value());
            std::string text = packet.ReadString(packet.BytesLeft());

            if (text.empty())
                break;

            AbstractActorController* ctl = GetNetworkController(fromNetworkID);
            if (ctl == nullptr || !ctl->IsPlayer())
                break;

            static_cast<PlayerPuppetController*>(ctl)->SetChatText(text, { 255, 255, 0, 255 });

            break;
        }

        case SERVER_PACKET_UPDATE_PARTY_SETTINGS: {
            std::string jsonSettings = packet.ReadString(packet.BytesLeft());

            if (jsonSettings.empty())
                break;

            if (ZeldaOnlineRoomWindow::Instance == nullptr)
                break;

            try {


                PartySettings& partySettings = ZeldaOnlineRoomWindow::Instance->GetPartySettings();

                if (ParsePartySettingsJSON(jsonSettings, partySettings))
                    SetPartySettings(partySettings);

            } catch (const std::exception& e) { printf("ZeldaOnline: bad party settings (%s)\n", e.what()); }
        } break;

        // (a client packet id used to be handled here by mistake, its value 37 is now SERVER_PACKET_STORY_VOTE_STATUS)

        case SERVER_PACKET_UPDATE_DUNGEON_KEYS: {
            auto mapIndex = packet.Read<PackedUInt1>().value();
            auto count = packet.Read<PackedUInt1>().value();

            if (m_partySettings.shareItemsAndChests && mapIndex < 19)
                gSaveContext.inventory.dungeonKeys[mapIndex] = count;
        } break;
        case SERVER_PACKET_STORY_STATE:
            OnStoryState(packet);
            break;

        case SERVER_PACKET_STORY_SHARE_ITEM:
            OnStoryShareItem(packet);
            break;

        case SERVER_PACKET_STORY_DUNGEON_CLEAR:
            OnStoryDungeonClear(packet);
            break;

        case SERVER_PACKET_STORY_CUTSCENE:
            OnStoryCutscene(packet);
            break;

        case SERVER_PACKET_STORY_DIALOGUE:
            OnStoryDialogue(packet);
            break;

        case SERVER_PACKET_STORY_VOTE_STATUS:
            OnStoryVoteStatus(packet);
            break;

        case SERVER_PACKET_STORY_TRAVEL:
            OnStoryTravel(packet);
            break;

        case SERVER_PACKET_STORY_SET_ERA:
            OnStorySetEra(packet);
            break;

        case SERVER_PACKET_SKIN_REQUEST: {
            uint16_t requesterNetId = (uint16_t)packet.Read<PackedUInt2>().value();
            std::string reqSkin = ReadString1(packet);
            std::string reqFile = ReadString1(packet);
            if (!ResourceDownloader::IsSafeFileName(reqSkin) || !ResourceDownloader::IsSafeFileName(reqFile)) {
                break;
            }
            const std::string localPath = FindLocalSkinFile(reqFile);
            if (localPath.empty()) {
                break;
            }
            std::ifstream in(localPath, std::ios::binary | std::ios::ate);
            if (!in.is_open()) {
                break;
            }
            const std::streamsize sz = in.tellg();
            if (sz <= 0 || sz > 32 * 1024 * 1024) {
                break;
            }
            in.seekg(0, std::ios::beg);
            std::vector<uint8_t> bytes(static_cast<size_t>(sz));
            if (!in.read(reinterpret_cast<char*>(bytes.data()), sz)) {
                break;
            }
            constexpr uint32_t kChunk = 16384;
            for (uint32_t offset = 0; offset < static_cast<uint32_t>(bytes.size()); offset += kChunk) {
                const uint16_t len = static_cast<uint16_t>(
                    std::min<uint32_t>(kChunk, static_cast<uint32_t>(bytes.size()) - offset));
                ByteStream pkt = newPacket(CLIENT_PACKET_SKIN_CHUNK);
                pkt << PackedUInt2(requesterNetId);
                pkt << PackedUInt1((unsigned int)reqSkin.size()) << reqSkin;
                pkt << PackedUInt1((unsigned int)reqFile.size()) << reqFile;
                pkt << PackedUInt4(static_cast<uint32_t>(bytes.size()));
                pkt << PackedUInt4(offset);
                pkt << PackedUInt2(len);
                pkt.Write(reinterpret_cast<const char*>(bytes.data() + offset), len);
                WritePacket(pkt);
            }
        } break;

        case SERVER_PACKET_SKIN_CHUNK: {
            const int skinSender = (int)packet.Read<PackedUInt2>().value();
            std::string skinName = ReadString1(packet);
            std::string fileName = ReadString1(packet);
            uint32_t totalSize = (uint32_t)packet.Read<PackedUInt4>().value();
            uint32_t offset = (uint32_t)packet.Read<PackedUInt4>().value();
            uint16_t chunkLen = (uint16_t)packet.Read<PackedUInt2>().value();
            if (!ResourceDownloader::IsSafeFileName(skinName) || !ResourceDownloader::IsSafeFileName(fileName) ||
                totalSize == 0 || totalSize > 32 * 1024 * 1024 || offset > totalSize || chunkLen > totalSize - offset ||
                packet.BytesLeft() < chunkLen || !m_requestedSkins.count(fileName)) { // only what we asked for
                break;
            }
            auto& buf = m_incomingSkins[fileName];
            if (buf.totalSize != 0 && buf.sender != skinSender && offset != 0) {
                break;
            }
            if (buf.totalSize != totalSize || buf.sender != skinSender) {
                if (buf.totalSize != 0 && buf.sender != skinSender && buf.received > chunkLen) {
                    break;
                }
                buf.sender = skinSender;
                buf.totalSize = totalSize;
                buf.received = 0;
                buf.data.assign(totalSize, 0);
            }
            std::string chunkData = packet.ReadString(chunkLen);
            std::memcpy(buf.data.data() + offset, chunkData.data(), chunkLen);
            buf.received += chunkLen;
            if (ZeldaOnlineRoomWindow::Instance != nullptr) {
                const int percent = (int)(100ULL * buf.received / buf.totalSize);
                if (percent >= 100 || percent / 5 != (int)(100ULL * (buf.received - chunkLen) / buf.totalSize) / 5 ||
                    buf.received == chunkLen) {
                    ZeldaOnlineRoomWindow::Instance->EmitEvent(ZO_EVT_SKIN_PROGRESS, fileName.c_str(), percent);
                }
            }
            if (buf.received >= buf.totalSize) {
                std::error_code ec;
                const std::filesystem::path gameRoot =
                    m_gameDir.empty() ? std::filesystem::path(".") : std::filesystem::path(m_gameDir);
                std::filesystem::path skinsDir = coop::SkinReceivedDir(gameRoot);
                if (fileName.ends_with(coop::kSkinZipSuffix)) {
                    // Asked for with the download button. Named after the pack so the rebuilt pack matches.
                    const std::string resource = fileName.substr(0, fileName.size() - std::strlen(coop::kSkinZipSuffix));
                    const std::filesystem::path zipDir = gameRoot / "mods" / "Skins";
                    std::filesystem::create_directories(zipDir, ec);
                    const std::filesystem::path zipPath = zipDir / (resource.substr(0, resource.rfind('_')) + ".zip");
                    bool saved = false;
                    if (!std::filesystem::exists(zipPath, ec)) { // never overwrite a zip the player already has
                        std::ofstream out(zipPath, std::ios::binary | std::ios::trunc);
                        saved = static_cast<bool>(out.write(reinterpret_cast<const char*>(buf.data.data()), buf.data.size()));
                    }
                    m_incomingSkins.erase(fileName);
                    m_requestedSkins.erase(fileName);
                    if (saved && ZeldaOnlineRoomWindow::Instance != nullptr) {
                        ZeldaOnlineRoomWindow::Instance->EmitEvent(ZO_EVT_SKIN_ZIP, resource.c_str(), 0);
                    }
                    break;
                }
                // A pack stays out of mods/, so the game never mounts it by itself.
                std::string lowerName = fileName;
                for (char& c : lowerName) {
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                }
                const bool isPack = lowerName.ends_with(coop::kSkinPackSuffix);
                std::filesystem::create_directories(skinsDir, ec);
                std::filesystem::path finalPath = skinsDir / fileName;
                if (isPack) {
                    // Another player's pack is mounted only after the host plugin checked what is inside.
                    if (g_zoPackSaver == nullptr ||
                        !g_zoPackSaver(reinterpret_cast<const char*>(buf.data.data()), buf.data.size(),
                                       fileName.c_str(), finalPath.string().c_str())) {
                        SPDLOG_WARN("[ZeldaOnline] skin pack refused: {}", fileName);
                        m_incomingSkins.erase(fileName); // stays in m_requestedSkins: not asked again
                        break;
                    }
                    ec.clear();
                } else {
                    std::filesystem::path tmpPath = finalPath;
                    tmpPath += ".part";
                    {
                        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
                        out.write(reinterpret_cast<const char*>(buf.data.data()), buf.data.size());
                    }
                    std::filesystem::rename(tmpPath, finalPath, ec);
                }
                m_incomingSkins.erase(fileName);
                m_requestedSkins.erase(fileName);

                if (!ec && MountSkinArchive(finalPath.string())) {
                    PlayerSkin* reloaded = PlayerSkin_Reload(skinName.c_str());
                    if (gPlayState != nullptr) {
                        for (Actor* it = gPlayState->actorCtx.actorLists[ACTORCAT_PLAYER].head; it != nullptr; it = it->next) {
                            Player* p = (Player*)it;
                            if (Player_GetSkin(p) == reloaded || strcmp(Player_GetSkin(p)->name, skinName.c_str()) == 0) {
                                Player_SetSkin(p, reloaded);
                                ReapplySkinSkeleton(p);
                            }
                        }
                    }
                    if (ZeldaOnlineRoomWindow::Instance != nullptr) {
                        ZeldaOnlineRoomWindow::Instance->EmitEvent(ZO_EVT_SKIN_APPLIED, skinName.c_str(), 0);
                    }
                }
            }
        } break;

        case SERVER_PACKET_SAVE_NOTIFY: {
            auto senderNetId = packet.Read<PackedUInt2>().value();
            std::string senderName = ReadString1(packet);
            if (senderName.empty() && ZeldaOnlineRoomWindow::Instance != nullptr) {
                senderName = ZeldaOnlineRoomWindow::Instance->NameOf(senderNetId);
            }
            if (senderName.empty()) {
                senderName = "Jogador";
            }
            if (ZeldaOnlineRoomWindow::Instance != nullptr) {
                ZeldaOnlineRoomWindow::Instance->EmitEvent(
                    ZO_EVT_INFO, (senderName + " salvou o jogo").c_str(), senderNetId);
            }
            if (CVarGetInteger("gZeldaOnline.SharedSave", 0) != 0 && gPlayState != nullptr) {
                m_remoteSaving = true;
                Save_SaveFile();
                m_remoteSaving = false;
                if (ZeldaOnlineRoomWindow::Instance != nullptr) {
                    ZeldaOnlineRoomWindow::Instance->EmitEvent(ZO_EVT_INFO, "Jogo salvo em conjunto!", 0);
                }
            }
        } break;

        default:
            SPDLOG_DEBUG("[ZeldaOnline] unhandled server packet id {}", serverPacketID);
            break;
    }
}

std::string ZeldaOnlineClient::FindLocalSkinFile(const std::string& fileName) const {
    if (!ResourceDownloader::IsSafeFileName(fileName)) {
        return "";
    }
    std::error_code ec;
    const std::filesystem::path root = m_gameDir.empty() ? std::filesystem::path(".") : std::filesystem::path(m_gameDir);
    if (fileName.ends_with(coop::kSkinZipSuffix)) {
        const std::string resource = fileName.substr(0, fileName.size() - std::strlen(coop::kSkinZipSuffix));
        std::ifstream source(coop::SkinPackCacheDir(root) / (resource + ".src"), std::ios::binary);
        std::string zip;
        std::getline(source, zip);
        const auto path = std::filesystem::u8path(zip);
        return (!zip.empty() && std::filesystem::is_regular_file(path, ec)) ? path.string() : "";
    }
    std::vector<std::filesystem::path> candidates;
    if (!m_gameDir.empty()) {
        candidates.push_back(std::filesystem::path(m_gameDir) / "mods" / "skins" / fileName);
        candidates.push_back(std::filesystem::path(m_gameDir) / "mods" / fileName);
        candidates.push_back(coop::SkinPackCacheDir(std::filesystem::path(m_gameDir)) / fileName);
        candidates.push_back(coop::SkinReceivedDir(std::filesystem::path(m_gameDir)) / fileName);
    }
    candidates.push_back(std::filesystem::path("mods") / "skins" / fileName);
    candidates.push_back(std::filesystem::path("mods") / fileName);
    for (const auto& p : candidates) {
        if (std::filesystem::exists(p, ec) && std::filesystem::is_regular_file(p, ec)) {
            return p.string();
        }
    }
    return "";
}

bool ZeldaOnlineClient::MountSkinArchive(const std::string& filePath) {
    auto ctx = Ship::Context::GetRawInstance();
    if (!ctx || !ctx->GetResourceManager() || !ctx->GetResourceManager()->GetArchiveManager()) {
        return false;
    }
    auto archive = ctx->GetResourceManager()->GetArchiveManager()->AddArchive(filePath);
    if (archive == nullptr) {
        return false;
    }
    for (const auto& entry : *archive->ListFiles()) {
        const std::string& rPath = entry.second;
        std::vector<std::string> raw = StringHelper::Split(rPath, ".");
        if (raw.empty()) {
            continue;
        }
        std::string ext = raw[raw.size() - 1];
        std::string nPath = rPath.substr(0, rPath.size() - (ext.size() + 1));
        std::replace(nPath.begin(), nPath.end(), '\\', '/');
        ExtensionCache[nPath] = { rPath, ext };
    }
    for (const auto& entry : *archive->ListFiles()) {
        VoicePack_Register(entry.second.c_str());
    }
    return true;
}

void ZeldaOnlineClient::RequestSkinDownload(const std::vector<std::string>& archiveNames, const std::string& skinName) {
    if (archiveNames.empty() || !ResourceDownloader::IsSafeFileName(skinName)) {
        return;
    }

    bool mountedLocal = false;
    std::vector<std::string> stillMissing;
    for (const std::string& archiveName : archiveNames) {
        // Only .o2r is ever asked from another player: a .zip written to mods/Skins would be taken as a local pack.
        std::string lowerName = archiveName;
        for (char& c : lowerName) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        if (!ResourceDownloader::IsSafeFileName(archiveName) || !lowerName.ends_with(".o2r")) {
            continue;
        }
        const std::string localPath = FindLocalSkinFile(archiveName);
        if (!localPath.empty() && MountSkinArchive(localPath)) {
            mountedLocal = true;
        } else {
            stillMissing.push_back(archiveName);
        }
    }

    if (mountedLocal) {
        PlayerSkin* reloaded = PlayerSkin_Reload(skinName.c_str());
        if (gPlayState != nullptr) {
            for (Actor* it = gPlayState->actorCtx.actorLists[ACTORCAT_PLAYER].head; it != nullptr; it = it->next) {
                Player* p = (Player*)it;
                if (Player_GetSkin(p) == reloaded || strcmp(Player_GetSkin(p)->name, skinName.c_str()) == 0) {
                    Player_SetSkin(p, reloaded);
                    ReapplySkinSkeleton(p);
                }
            }
        }
    }

    if (stillMissing.empty() || !isConnected) {
        return;
    }

    for (const std::string& fileName : stillMissing) {
        if (m_requestedSkins.count(fileName)) {
            continue;
        }
        m_requestedSkins.insert(fileName);
        if (ZeldaOnlineRoomWindow::Instance != nullptr) {
            ZeldaOnlineRoomWindow::Instance->EmitEvent(ZO_EVT_SKIN_DOWNLOADING, skinName.c_str(), 0);
        }
        ByteStream pkt = newPacket(CLIENT_PACKET_SKIN_REQUEST);
        pkt << PackedUInt1((unsigned int)skinName.size()) << skinName;
        pkt << PackedUInt1((unsigned int)fileName.size()) << fileName;
        WritePacket(pkt);
    }
}

void ZeldaOnlineClient::RequestSkinZip(const std::string& resource) {
    const std::string fileName = resource + coop::kSkinZipSuffix;
    if (!isConnected || !ResourceDownloader::IsSafeFileName(fileName) || resource.rfind('_') == std::string::npos) {
        return;
    }
    m_requestedSkins.insert(fileName);
    m_incomingSkins.erase(fileName);
    ByteStream pkt = newPacket(CLIENT_PACKET_SKIN_REQUEST);
    pkt << PackedUInt1((unsigned int)resource.size()) << resource;
    pkt << PackedUInt1((unsigned int)fileName.size()) << fileName;
    WritePacket(pkt);
}

bool ZeldaOnlineClient::WritePacket(const ByteStream& data) {
    if (!isConnected) {
        return false;
    }
    if (data.Length() > MAX_FRAME_PAYLOAD) {
        SPDLOG_ERROR("[FramedNetwork] Packet payload too large: {} bytes", data.Length());
        return false;
    }

    outgoingBuffer.Reserve(FRAME_HEADER_SIZE + data.Length());
    outgoingBuffer << PackedUInt2(data.Length());
    outgoingBuffer.Write(data.Text(), data.Length());

    m_bytesSent += FRAME_HEADER_SIZE + data.Length();
    return true;
}

void ZeldaOnlineClient::SendSceneTrigger(const std::string& name, const ByteStream& payload) {

    auto sceneKey = MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));
    ByteStream packet = newPacket(CLIENT_PACKET_SCENE_TRIGGER);
    packet << PackedUInt4(sceneKey);
    packet << PackedUInt1(0);
    packet << PackedUInt1((unsigned int)(name.length())) << name << payload;
    WritePacket(packet);
}

void ZeldaOnlineClient::SendRoomTrigger(const std::string& name, const ByteStream& payload) {
    auto sceneKey = MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));
    ByteStream packet = newPacket(CLIENT_PACKET_SCENE_TRIGGER);
    packet << PackedUInt4(sceneKey);
    packet << PackedUInt1(1);
    packet << PackedUInt1((unsigned int)(name.length())) << name << payload;
    WritePacket(packet);
}

void ZeldaOnlineClient::SendHitTrigger(ActorID actorID, f32 posX, f32 posY, f32 posZ) {
    ByteStream payload;
    payload << PackedUInt2(actorID) << PackedInt2(int(posX)) << PackedInt2(int(posY)) << PackedInt2(int(posZ));
    SendSceneTrigger("hit", payload);
}

void ZeldaOnlineClient::ProcessOutgoingPackets() {
    if (outgoingBuffer.Length() == 0) {
        return;
    }
    ByteStream toSend = std::move(outgoingBuffer);
    outgoingBuffer.Clear();

    SendDataToRemote(toSend.Text(), (int)(toSend.Length()));
}



void ZeldaOnlineClient::OnIncomingData(const char* payload, int length) {
    recvBuffer.Write(payload, (unsigned int)(length));

    m_bytesReceived += static_cast<uint64_t>(length);

    ByteStream packet;
    while (NextPacket(packet)) {
        OnIncomingPacket(packet);
    }

    recvBuffer.Compact();
}

bool ZeldaOnlineClient::NextPacket(ByteStream& out) {
    if (recvBuffer.BytesLeft() < FRAME_HEADER_SIZE) {
        return false;
    }

    PackedUInt2 lenField;
    memcpy(&lenField, recvBuffer.Text() + recvBuffer.TellRead(), FRAME_HEADER_SIZE);
    unsigned int payloadLen = lenField.value();

    if (recvBuffer.BytesLeft() < FRAME_HEADER_SIZE + payloadLen) {
        return false;
    }

    recvBuffer.SeekRead(FRAME_HEADER_SIZE, ByteStream::ORIGIN_CUR);
    out = recvBuffer.Read(payloadLen);
    return true;
}



void ZeldaOnlineClient::SendPacket_PlayerUpdate() {
    if (!isConnected || gPlayState == NULL) {
        return;
    }

    if (gPlayState->actorCtx.actorLists[ACTORCAT_PLAYER].length > 0) {
        Player* player = GET_PLAYER(gPlayState);
        if (player == NULL) {
            return;
        }

        ByteStream frame;
        PlayerPuppetController::BuildLocalPlayerProperties(player, m_nickName, frame);

        unsigned int changedCount = 0;
        ByteStream delta =
            AbstractActorController::DiffProperties(m_lastPlayerProps, frame, m_sendFullPlayerProps, &changedCount);
        m_lastPlayerProps = frame;

        m_sendFullPlayerProps = false;

        if (delta.Length()) {
            WritePacket(newPacket(CLIENT_PACKET_UPDATE_PLAYER) << delta);
            ZNetworking::FlushSendBuffer();
        }
    }

    
}

void ZeldaOnlineClient::DrawOverlay(GraphicsContext* gfxCtx) {
    if (!isConnected)
        DrawScreenText(gfxCtx, "Disconnected", 5, 5, { 255, 64, 64, 255 }, 0.5f);
    else if (m_showConnectionStatusTimer > 0)
        DrawScreenText(gfxCtx, "Connected", 5, 5, { 0, 255, 0, 255 }, 0.5f);
    if (m_showConnectionStatusTimer > 0)
        --m_showConnectionStatusTimer;

    if (m_storyHold)
        DrawScreenText(gfxCtx, StoryHoldText().c_str(), 12, 170, { 255, 255, 255, 255 }, 0.45f);
}

void ZeldaOnlineClient::UpdateAppearance() {
    if (!isConnected || m_myNetworkID == 0) {
        return;
    }

    ByteStream blob;
    // 2 = unknown: title screen, file select, credits or no save loaded. The title demo runs adult Link,
    // so reporting LINK_IS_ADULT there would count as an adult vote in the party era (the server ignores >= 2).
    uint8_t age = 2;
    if (gPlayState != nullptr && gSaveContext.fileNum != 0xFF && gSaveContext.gameMode == GAMEMODE_NORMAL)
        age = LINK_IS_ADULT ? 0u : 1u;
    blob << PackedUInt1(age);
    blob << PackedUInt1((uint8_t)(m_skinRef.length())) << m_skinRef;
    blob << PackedUInt1((uint8_t)m_nickName.length()) << m_nickName;

    if (blob.compare(m_lastAppearanceBlob) == 0)
        return;

    m_lastAppearanceBlob = blob;

    WritePacket(newPacket(CLIENT_PACKET_UPDATE_APPEARANCE) << blob);
}

void ZeldaOnlineClient::TryTeleport() {
    ShowArrivalTitleCard();
    if (!sPendingTp.active) return;
    if (gSaveContext.fileNum == 0xFF || gSaveContext.gameMode != GAMEMODE_NORMAL || gSaveContext.health <= 0 ||
        Downed::IsDown()) {
        sPendingTp.active = false; // never move someone who is down, dead or out of the game
        return;
    }
    Player* player = gPlayState ? GET_PLAYER(gPlayState) : nullptr;
    // went somewhere else (door, warp song, time travel) while it waited: do not drag him back
    if ((sPendingTp.fromScene != -1 && gPlayState && gPlayState->sceneNum != sPendingTp.fromScene) ||
        gSaveContext.linkAge != sPendingTp.fromAge) {
        sPendingTp.active = false;
        if (ZeldaOnlineRoomWindow::Instance != nullptr)
            ZeldaOnlineRoomWindow::Instance->EmitEvent(ZO_EVT_INFO, "Teleporte cancelado: voce mudou de area", 0);
        return;
    }
    // receiving an item, talking or acting out a scene: a warp now would lose the item
    const bool acting =
        player && (player->csAction != 0 || (player->stateFlags1 & (PLAYER_STATE1_GETTING_ITEM |
                   PLAYER_STATE1_TALKING | PLAYER_STATE1_IN_CUTSCENE | PLAYER_STATE1_IN_ITEM_CS)));
    // paused, reading, watching or already changing place: try again next frame, give up after 10 s
    // (the fade in after a load is fine: "bring whoever joins to me" arrives then)
    if (player == nullptr || acting || gPlayState->pauseCtx.state != 0 ||
        gPlayState->msgCtx.msgMode != MSGMODE_NONE || gPlayState->csCtx.state != CS_STATE_IDLE ||
        gPlayState->transitionTrigger == TRANS_TRIGGER_START) {
        sPendingTp.freeFrames = 0;
        if (--sPendingTp.frames <= 0) {
            sPendingTp.active = false;
            if (ZeldaOnlineRoomWindow::Instance != nullptr)
                ZeldaOnlineRoomWindow::Instance->EmitEvent(ZO_EVT_INFO, "Teleporte cancelado: voce estava ocupado", 0);
        }
        return;
    }
    if (++sPendingTp.freeFrames < 10) return; // an NPC's offer starts a few frames after its text closes
    const PendingTeleport tp = sPendingTp;
    sPendingTp.active = false;

            if ((player->stateFlags1 & PLAYER_STATE1_ON_HORSE) && player->rideActor != NULL) {
                gSaveContext.horseData.scene = gPlayState->sceneNum;
                gSaveContext.horseData.pos.x = (int16_t)player->rideActor->world.pos.x;
                gSaveContext.horseData.pos.y = (int16_t)player->rideActor->world.pos.y;
                gSaveContext.horseData.pos.z = (int16_t)player->rideActor->world.pos.z;
                gSaveContext.horseData.angle = player->rideActor->world.rot.y;
            }

            // a race or a game played in a cutscene layer: the destination must not load in that layer
            if (gSaveContext.cutsceneIndex >= 0xFFF0) gSaveContext.nextCutsceneIndex = 0;
            gSaveContext.respawnFlag = 1;
            sArrivalCardScene = tp.scene != gPlayState->sceneNum ? tp.scene : -1;
            gSaveContext.respawn[RESPAWN_MODE_DOWN].entranceIndex = gPlayState->nextEntranceIndex = tp.entrance;
            gSaveContext.respawn[RESPAWN_MODE_DOWN].roomIndex = tp.room;
            gSaveContext.respawn[RESPAWN_MODE_DOWN].pos = tp.pos;
            gSaveContext.respawn[RESPAWN_MODE_DOWN].yaw = player->actor.shape.rot.y;
            gSaveContext.respawn[RESPAWN_MODE_DOWN].playerParams = 0x0DFF;
            /*
            if (gPlayState->roomCtx.curRoom.behaviorType2 < 4) {
                gSaveContext.respawn[RESPAWN_MODE_DOWN].playerParams = 0x0DFF;
            } else {
                Camera* camera = GET_ACTIVE_CAM(gPlayState);
                gSaveContext.respawn[RESPAWN_MODE_DOWN].playerParams = 0x0D00 | camera->camDataIdx;
            }*/
            gPlayState->transitionTrigger = TRANS_TRIGGER_START;
            gPlayState->transitionType = TRANS_TYPE_INSTANT;
            gSaveContext.nextTransitionType = TRANS_TYPE_FADE_BLACK_FAST;

            static int hookId = 0;
            hookId = REGISTER_VB_SHOULD(VB_INFLICT_VOID_DAMAGE, {
                *should = false;
                GameInteractor::Instance->UnregisterGameHookForID<GameInteractor::OnVanillaBehavior>(hookId);
            });
            m_blockSceneSetupActors = tp.scene;
}

void ZeldaOnlineClient::NetworkHook() 
{
    ZNetworking::Poll();
    Downed::NetTick(gPlayState);
    CoopCs::NetTick(gPlayState);
    TryTeleport();

    if (--m_keepAliveTimer <= 0) {
        m_keepAliveTimer = 3 * 20;
        WritePacket(newPacket(CLIENT_PACKET_KEEP_ALIVE));
    }
    //Handle downloads
    for (const DownloadResult& r : m_downloader.TakeCompleted()) {

        //Load the new archive files
        for (const DownloadedFile& file : r.files) {
            if (!file.success) {
                SPDLOG_WARN("download failed: {} ({})", file.fileName, file.error);
                continue;
            }

            auto archive =
                Ship::Context::GetRawInstance()->GetResourceManager()->GetArchiveManager()->AddArchive(file.filePath);
            if (archive == nullptr) {
                continue;
            }

            for (const auto& entry : *archive->ListFiles()) {
                const std::string& rPath = entry.second;

                std::vector<std::string> raw = StringHelper::Split(rPath, ".");
                std::string ext = raw[raw.size() - 1];
                std::string nPath = rPath.substr(0, rPath.size() - (ext.size() + 1));
                std::replace(nPath.begin(), nPath.end(), '\\', '/');

                ExtensionCache[nPath] = { rPath, ext };
            }
        }

        if (r.type != DOWNLOAD_RESOURCE_TYPE_PLAYER_SKIN) {
            continue;
        }

        //Reload the skin
        PlayerSkin* reloaded = PlayerSkin_Reload(r.resourceName.c_str());

        if (gPlayState == nullptr) {
            continue;
        }

        //Reapply the skeleton to those who are using this skin
        for (Actor* it = gPlayState->actorCtx.actorLists[ACTORCAT_PLAYER].head; it != nullptr; it = it->next) {
            Player* p = (Player*)it;
            if (Player_GetSkin(p) == reloaded) {
                ReapplySkinSkeleton(p);
            }
        }
    }
}

void ZeldaOnlineClient::RegisterNetworkingHook(bool enabled) {
    //ExecuteOnGameStateMainStart
    COND_HOOK(OnGameStateMainStart, enabled, [this] {
        this->NetworkHook();
        
    });

    COND_HOOK(OnPlayDrawEnd, enabled, [this]() { if (gPlayState != nullptr && gPlayState->state.gfxCtx != nullptr) DrawOverlay(gPlayState->state.gfxCtx); });
}

void ZeldaOnlineClient::RegisterHooks(bool enabled) {
    if (enabled == m_hooksEnabled)
        return;

    m_hooksEnabled = enabled;
    COND_HOOK(OnPlayDrawEnd, enabled, [&]() {
        SendPacket_PlayerUpdate();
        Downed::Draw(gPlayState);
    });

    if (!enabled) Downed::RestorePrompt(gPlayState);
    COND_HOOK(OnPlayDrawBegin, enabled, [&]() {
        Downed::ShowPrompt(gPlayState);
        PauseContext* pause = &gPlayState->pauseCtx;
        sLiveSlot = nullptr;
        if (sLivePause) { // the last draw skipped OnPlayDrawEnd
            if (pause->state != 0) R_PAUSE_MENU_MODE = 3;
            LiveRestoreOverlay();
            sLivePause = false;
        }
        const u16 state = pause->state; // not on the game over screens (8 to 0x11)
        if (!CVarGetInteger("gZeldaOnline.LivePause", 0) || state == 0 || (state >= 8 && state <= 0x11) ||
            pause->debugState != 0 || R_PAUSE_MENU_MODE != 3 || gTrnsnUnkState != 0)
            return;
        sLiveOvl = gKaleidoMgrCurOvl;
        if (sLiveOvl != nullptr) sLiveOvlCopy = *sLiveOvl;
        R_PAUSE_MENU_MODE = 0;
        sLivePause = true;
        sLiveSlot = gPlayState->state.gfxCtx->polyXlu.p++;
        gSPNoOp(sLiveSlot);
    });

    COND_HOOK(OnPlayDrawEnd, enabled, [&]() { // after the world draw, before the menu
        if (!sLivePause) return;
        sLivePause = false;
        R_PAUSE_MENU_MODE = 3;
        LiveRestoreOverlay();

        const u16 state = gPlayState->pauseCtx.state;
        if (!((state >= 4 && state <= 7) || (state >= 11 && state <= 18))) { // the menu is not drawn this frame
            LiveSpliceWorld(gPlayState->state.gfxCtx);
            return;
        }
        if (sKaleidoScopeDrawFunc != LiveKaleidoDraw) { // the game sets it again on every PlayState init
            sRealKaleidoDraw = sKaleidoScopeDrawFunc;
            sKaleidoScopeDrawFunc = LiveKaleidoDraw;
        }
    });

    COND_HOOK(OnTransitionEnd, enabled, [&](int16_t) {
        if (m_boundaryCueOnLoad != 0) {
            Sfx_PlaySfxCentered2(m_boundaryCueOnLoad == 1 ? NA_SE_EV_CHICKEN_CRY_M : NA_SE_EV_DOG_CRY_EVENING);
            m_boundaryCueOnLoad = 0;
        }
    });

    COND_HOOK(OnGameFrameUpdate, enabled, [&] { OnGameFrameUpdate(); });

    COND_HOOK(OnActorKill, enabled, [&](void* refActor) {
        Actor* actor = static_cast<Actor*>(refActor);

        OnActorKill(actor);
    });


    // ShouldActorDelayInit is invoked directly from z_actor.c via ZeldaOnline_ShouldActorDelayInit



    COND_ID_HOOK(ShouldActorInit, ACTOR_EN_HORSE, enabled, [&](void* actorRef, bool*) {
        Actor* actor = (Actor*)actorRef;
        if (!(actor->params & ZO_HORSE_PUPPET)) {
            return;
        }
        actor->params &= ~ZO_HORSE_PUPPET;
        actor->init = HorsePuppet_Init;
        actor->update = HorsePuppet_Update;
        actor->destroy = HorsePuppet_Destroy;
    });

    COND_HOOK(OnDungeonKeyUsed, enabled, [&](uint16_t mapIndex) {
        if (!m_partySettings.shareItemsAndChests)
            return;
        WritePacket(newPacket(CLIENT_PACKET_UPDATE_DUNGEON_KEYS)
                    << PackedUInt1(gSaveContext.mapIndex)
                    << PackedUInt1(gSaveContext.inventory.dungeonKeys[gSaveContext.mapIndex]));
    });

    COND_HOOK(OnItemReceive, isConnected, [&](GetItemEntry itemEntry) {
        if (m_skipItemGive || !m_partySettings.shareItemsAndChests)
            return;

        if (itemEntry.modIndex == MOD_NONE)
        {
            if (itemEntry.itemId == ITEM_KEY_SMALL) {
                WritePacket(newPacket(CLIENT_PACKET_UPDATE_DUNGEON_KEYS)
                            << PackedUInt1(gSaveContext.mapIndex)
                            << PackedUInt1(gSaveContext.inventory.dungeonKeys[gSaveContext.mapIndex]));
                return;
            }
        }

        else {
            RandomizerGet item = (RandomizerGet)itemEntry.getItemId;
 
            if ((item >= RG_FOREST_TEMPLE_SMALL_KEY) && (item <= RG_GANONS_CASTLE_SMALL_KEY)) {
                auto mapIndex = Rando::Logic::RandoGetToDungeonScene.at(item);
                if (mapIndex >= 0 && mapIndex < 19) {
                    WritePacket(newPacket(CLIENT_PACKET_UPDATE_DUNGEON_KEYS) << PackedUInt1(mapIndex) << PackedUInt1(gSaveContext.inventory.dungeonKeys[mapIndex]));
                }
            }
        }
    });

    // Story Co-op: these only mark the progress snapshot dirty, StoryUpdate does the work
    COND_HOOK(OnItemReceive, enabled, [&](GetItemEntry itemEntry) { StoryOnItemReceive(itemEntry); });
    COND_HOOK(OnLoadGame, enabled, [&](int32_t) {
        DarkLinkDuel::ResetWin();
        Downed::Reset();
        sPendingTp.active = false;
        CoopCs::Reset();
        StoryOnSaveChanged(true);
    });
    COND_HOOK(OnExitGame, enabled, [&](int32_t) {
        StoryOnSaveChanged(false);
        if (isConnected)
            WritePacket(newPacket(CLIENT_PACKET_LEFT_GAME));
    });
    COND_HOOK(OnFlagSet, enabled, [&](s16, s16) { StoryMarkDirty(); });
    COND_HOOK(OnSceneFlagSet, enabled, [&](s16 sceneNum, s16 flagType, s16 flag) {
        StoryOnDungeonFlag(sceneNum, flagType, flag, true);
        StoryMarkDirty();
    });
    COND_HOOK(OnSceneFlagUnset, enabled, [&](s16 sceneNum, s16 flagType, s16 flag) {
        StoryOnDungeonFlag(sceneNum, flagType, flag, false);
        StoryMarkDirty();
    });

    COND_HOOK(OnFlagSet, enabled, [&](s16 flagType, s16 flag) {
        if (gPlayState == NULL)
            return;

        if (flagType == FLAG_INF_TABLE || flagType == FLAG_EVENT_CHECK_INF) {
            auto sceneKey =
                MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));

            ByteStream packet = newPacket(CLIENT_PACKET_SCENE_FLAG);
            packet << PackedUInt4(sceneKey);
            packet << PackedInt1((gPlayState->roomCtx.curRoom.num));
            packet << PackedUInt1((u8)(flagType));
            packet << PackedUInt2(flag);
            packet << PackedUInt1(1u);
            WritePacket(packet);
        }
    });

    COND_HOOK(OnSceneFlagSet, enabled, [&](s16 sceneNum, s16 flagType, s16 flag) {
        if (gPlayState == NULL || sceneNum != gPlayState->sceneNum) {
            return;
        }
        if (flagType != FLAG_SCENE_SWITCH && flagType != FLAG_SCENE_CLEAR && flagType != FLAG_INF_TABLE &&
            flagType != FLAG_SCENE_TREASURE) {
            return;
        }

        auto sceneKey = MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));

        if (flagType == FLAG_SCENE_TREASURE) {
            if (!m_partySettings.shareItemsAndChests) {
                return;
            }
            for (Actor* actor = gPlayState->actorCtx.actorLists[ACTORCAT_CHEST].head; actor != NULL; actor = actor->next) {
                if (actor->id != ACTOR_EN_BOX || (actor->params & 0x1F) != flag) {
                    continue;
                }

                EnBox* chest = (EnBox*)actor;
                ByteStream packet = newPacket(CLIENT_PACKET_CHEST_OPENED);
                packet << PackedUInt4(gPlayState->sceneNum);
                packet << PackedInt1((gPlayState->roomCtx.curRoom.num));
                packet << PackedUInt2(gSaveContext.mapIndex);
                packet << PackedUInt1((u8)(flag));
                packet << PackedUInt2((u16)(chest->getItemEntry.modIndex));
                packet << PackedUInt2((u16)(chest->getItemEntry.getItemId));
                WritePacket(packet);
                break;
            }
            return;
        }

        u8 options = SCENE_FLAG_OPT_SET;
        if (flagType == FLAG_SCENE_SWITCH && flag < 32 && (m_sceneLockedDoorFlags & (1u << flag)) != 0) {
            options |= SCENE_FLAG_OPT_LOCKED_DOOR;
        }

        ByteStream packet = newPacket(CLIENT_PACKET_SCENE_FLAG);
        packet << PackedUInt4(sceneKey);
        packet << PackedInt1((gPlayState->roomCtx.curRoom.num));
        packet << PackedUInt1((u8)(flagType));
        packet << PackedUInt2(flag);
        packet << PackedUInt1(options);
        WritePacket(packet);
    });

    COND_HOOK(OnSceneFlagUnset, enabled, [&](s16 sceneNum, s16 flagType, s16 flag) {
        if (gPlayState == NULL || sceneNum != gPlayState->sceneNum)
            return;
        if (flagType != FLAG_SCENE_SWITCH && flagType != FLAG_SCENE_CLEAR)
            return;

        // same layout as the set packet, the server drops anything shorter as malformed
        auto sceneKey = MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));
        ByteStream packet = newPacket(CLIENT_PACKET_SCENE_FLAG);
        packet << PackedUInt4(sceneKey);
        packet << PackedInt1((gPlayState->roomCtx.curRoom.num));
        packet << PackedUInt1((u8)(flagType));
        packet << PackedUInt2(flag);
        packet << PackedUInt1(0u);
        WritePacket(packet);
    });

    COND_HOOK(OnSceneInit, enabled, [&](int16_t sceneNum) {
        m_reloadPending = false;
        if (!ShouldFreezeTime(sceneNum, GetSceneVariant(sceneNum))) {
            gSaveContext.skyboxTime = gSaveContext.dayTime = m_serverDayTime;
        }
        if (((void)0, gSaveContext.dayTime) > 0xC000 || ((void)0, gSaveContext.dayTime) < 0x4555) {
            ((void)0, gSaveContext.nightFlag = 1);
        } else {
            ((void)0, gSaveContext.nightFlag = 0);
        }
        OnSceneInited(sceneNum);
    });




    if (gPlayState != nullptr && gPlayState->roomCtx.prevRoom.num >= 0 && isConnected) {
        // Room transitions are signaled via ZeldaOnlineClient_OnRoomLoaded() from OTRfunc_800973FC
    }

    COND_ID_HOOK(ShouldActorInit, ACTOR_EN_DOOR, enabled, [&](void* refActor, bool*) {
        Actor* door = static_cast<Actor*>(refActor);
        s32 doorType = (door->params >> 7) & 7;
        if (doorType == DOOR_LOCKED) {
            m_sceneLockedDoorFlags |= 1U << (door->params & 0x3F);

        }
    });

    COND_ID_HOOK(ShouldActorInit, ACTOR_DOOR_SHUTTER, enabled, [&](void* refActor, bool*) {
        Actor* shutter = static_cast<Actor*>(refActor);
        s32 doorType = (shutter->params >> 6) & 0xF;
        if (doorType == SHUTTER_KEY_LOCKED || doorType == SHUTTER_BOSS) {
            m_sceneLockedDoorFlags |= 1U << (shutter->params & 0x3F);
        }
    });

    COND_HOOK(OnPlayerSfx, enabled, [&](u16 sfxId) {
        if (gPlayState == nullptr) {
            return;
        }
        TransmitActorSound(m_myNetworkID, sfxId);
    });

    COND_HOOK(OnOcarinaNote, enabled, [&](u8 note, f32 modulator, s8 bend) {
        ByteStream p = newPacket(CLIENT_PACKET_OCARINA_SFX);
        p << PackedUInt2(m_myNetworkID);
        p << PackedUInt1(note);
        p << PackedFloat4(modulator);
        p << PackedInt1(bend);
        WritePacket(p);
    });

    COND_HOOK(OnMinimapDrawCompassIcons, enabled, [&]() {
        struct CompassIcon {
            Vec3f pos;
            Vec3s rot;
            f32 scale;
            Color_RGB8 color;
        };
        std::vector<CompassIcon> compassIcons;

        bool isInDungeon = IsDungeonScene(gPlayState->sceneNum);

        s8 displayedRoomNum =
            gPlayState->roomCtx.prevRoom.num >= 0 ? gPlayState->roomCtx.prevRoom.num : gPlayState->roomCtx.curRoom.num;

        for (auto& [netId, controller] : m_networkedActors) {
            if (controller == nullptr || !controller->IsPlayer() || DarkLinkDuel::IsPeerHidden(netId))
                continue;

            PlayerPuppetController* playerController = static_cast<PlayerPuppetController*>(controller);
            if (isInDungeon && playerController->RealRoomIndex() != displayedRoomNum)
                continue;

            Actor* actor = playerController->GetActor();
            compassIcons.push_back(
                CompassIcon{ actor->world.pos, actor->shape.rot, 0.3f, playerController->GetTunicColour() });
        }

        Player* player = GET_PLAYER(gPlayState);
        compassIcons.push_back(CompassIcon{ player->actor.world.pos, player->actor.shape.rot, 0.4f,
                                            CVarGetColor24(CVAR_COSMETIC("HUD.Minimap.Color"), { 100, 255, 100 }) });

        s16 leftMinimapMargin = CVarGetInteger(CVAR_COSMETIC("HUD.Margin.L"), 0);
        s16 rightMinimapMargin = CVarGetInteger(CVAR_COSMETIC("HUD.Margin.R"), 0);
        s16 bottomMinimapMargin = CVarGetInteger(CVAR_COSMETIC("HUD.Margin.B"), 0);

        s16 xMarginsMinimap;
        s16 yMarginsMinimap;
        if (CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.UseMargins"), 0) != 0) {
            if (CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosType"), 0) == ORIGINAL_LOCATION) {
                xMarginsMinimap = rightMinimapMargin;
            }
            yMarginsMinimap = bottomMinimapMargin;
        } else {
            xMarginsMinimap = 0;
            yMarginsMinimap = 0;
        }

        s16 mapWidth = isInDungeon ? R_DGN_MINIMAP_X : R_OW_MINIMAP_X;
        s16 mapStartPosX = isInDungeon ? 96 : gMapData->owMinimapWidth[R_MAP_INDEX];

        {
            GraphicsContext* __gfxCtx = gPlayState->state.gfxCtx;
            Gfx* dispRefs[4];
            (void)__gfxCtx;
            Graph_OpenDisps(dispRefs, gPlayState->state.gfxCtx, __FILE__, __LINE__);
            Gfx_SetupDL_42Overlay(gPlayState->state.gfxCtx);

            for (auto& compassIcon : compassIcons) {
                gSPMatrix(OVERLAY_DISP++, &gMtxClear, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
                gDPSetCombineLERP(OVERLAY_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0,
                                  PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);
                gDPSetEnvColor(OVERLAY_DISP++, 0, 0, 0, 255);
                gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);

                s16 mirrorOffset =
                    ((mapWidth / 2) - ((R_COMPASS_OFFSET_X / 10) - (mapStartPosX - SCREEN_WIDTH / 2))) * 2 * 10;

                s16 tempX = (s16)compassIcon.pos.x;
                s16 tempZ = (s16)compassIcon.pos.z;
                tempX /= R_COMPASS_SCALE_X * (CVarGetInteger(CVAR_ENHANCEMENT("MirroredWorld"), 0) ? -1 : 1);
                tempZ /= R_COMPASS_SCALE_Y;

                s16 tempXOffset =
                    R_COMPASS_OFFSET_X + (CVarGetInteger(CVAR_ENHANCEMENT("MirroredWorld"), 0) ? mirrorOffset : 0);

                if (CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosType"), 0) != ORIGINAL_LOCATION) {
                    if (CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosType"), 0) == ANCHOR_LEFT) {
                        if (CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.UseMargins"), 0) != 0) {
                            xMarginsMinimap = leftMinimapMargin;
                        }
                        Matrix_Translate(
                            OTRGetDimensionFromLeftEdge((tempXOffset + (xMarginsMinimap * 10) + tempX +
                                                         (CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosX"), 0) * 10)) /
                                                        10.0f),
                            (R_COMPASS_OFFSET_Y + ((yMarginsMinimap * 10) * -1) - tempZ +
                             ((CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosY"), 0) * 10) * -1)) /
                                10.0f,
                            0.0f, MTXMODE_NEW);
                    } else if (CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosType"), 0) == ANCHOR_RIGHT) {
                        if (CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.UseMargins"), 0) != 0) {
                            xMarginsMinimap = rightMinimapMargin;
                        }
                        Matrix_Translate(
                            OTRGetDimensionFromRightEdge((tempXOffset + (xMarginsMinimap * 10) + tempX +
                                                          (CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosX"), 0) * 10)) /
                                                         10.0f),
                            (R_COMPASS_OFFSET_Y + ((yMarginsMinimap * 10) * -1) - tempZ +
                             ((CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosY"), 0) * 10) * -1)) /
                                10.0f,
                            0.0f, MTXMODE_NEW);
                    } else if (CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosType"), 0) == ANCHOR_NONE) {
                        Matrix_Translate(
                            (tempXOffset + tempX + (CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosX"), 0) * 10) / 10.0f),
                            (R_COMPASS_OFFSET_Y + ((yMarginsMinimap * 10) * -1) - tempZ +
                             ((CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosY"), 0) * 10) * -1)) /
                                10.0f,
                            0.0f, MTXMODE_NEW);
                    }
                } else {
                    Matrix_Translate(
                        OTRGetDimensionFromRightEdge((tempXOffset + (xMarginsMinimap * 10) + tempX) / 10.0f),
                        (R_COMPASS_OFFSET_Y + ((yMarginsMinimap * 10) * -1) - tempZ) / 10.0f, 0.0f, MTXMODE_NEW);
                }

                Matrix_Scale(compassIcon.scale, compassIcon.scale, compassIcon.scale, MTXMODE_APPLY);
                Matrix_RotateX(-1.6f, MTXMODE_APPLY);
                s16 rotation = ((0x7FFF - compassIcon.rot.y) / 0x400) *
                               (CVarGetInteger(CVAR_ENHANCEMENT("MirroredWorld"), 0) ? -1 : 1);
                Matrix_RotateY(rotation / 10.0f, MTXMODE_APPLY);
                gSPMatrix(OVERLAY_DISP++, MATRIX_NEWMTX(gPlayState->state.gfxCtx),
                          G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);

                gDPSetPrimColor(OVERLAY_DISP++, 0, 0xFF, compassIcon.color.r, compassIcon.color.g, compassIcon.color.b,
                                255);
                gSPDisplayList(OVERLAY_DISP++, (Gfx*)gCompassArrowDL);
            }

            Graph_CloseDisps(dispRefs, gPlayState->state.gfxCtx, __FILE__, __LINE__);
        }
    });
    RegisterActorHooks(enabled);
}

void ZeldaOnlineClient::OnActorKill(Actor* actor) {

    if (ZO_GetActorController(actor) == nullptr || gZeldaOnlineEngineCleanup) {
        return;
    }
    if (gPlayState != nullptr && actor->room >= 0 && actor->room != gPlayState->roomCtx.curRoom.num) {
        return;
    }
    auto* controller = static_cast<AbstractActorController*>(ZO_GetActorController((const Actor*)(actor)));
    if (!controller->IsLeader()) {
        return;
    }

    //Push our properties before the kill command
    controller->SendUpdate();
    SendActorDied(controller->NetworkID());
}

void ZeldaOnlineClient::ReportBandwidth() {
    time_t now = time(nullptr);
    if (now == m_lastReportTime)
        return;
    m_lastReportTime = now;

    uint64_t sent = m_bytesSent;
    uint64_t received = m_bytesReceived;
    m_bytesSent = 0;
    m_bytesReceived = 0;

    printf("[ZeldaOnline] bandwidth: up %.2f KB/s (%llu B)  down %.2f KB/s (%llu B)\n", sent / 1024.0,
           static_cast<unsigned long long>(sent), received / 1024.0, static_cast<unsigned long long>(received));
}

void ZeldaOnlineClient::OnGameFrameUpdate() {
    if (gPlayState == nullptr) { // reset to file select: what was loaded before means nothing now
        m_storyCsLastScene = -1;
        m_storyCsHasPending = false;
        return;
    }

    if (m_blockSceneSetupActors >= 0 && --m_blockSetupActorsFrames <= 0) {
        m_blockSceneSetupActors = -1;
    }

    auto localPlayer = GET_PLAYER(gPlayState);

    if (isConnected && localPlayer != nullptr && CVarGetInteger("gZeldaOnline.DebugFollowPlayer", 0) != 0 &&
        gPlayState->pauseCtx.state == 0 && gPlayState->msgCtx.msgMode == MSGMODE_NONE &&
        gPlayState->transitionTrigger == TRANS_TRIGGER_OFF) {
        if (m_autoFollowDoorPressCooldown > 0) {
            --m_autoFollowDoorPressCooldown;
        }

        auto tryPressDoorA = [&](Actor* doorActor) {
            if (doorActor == nullptr || m_autoFollowDoorPressCooldown > 0)
                return;
            const s16 doorYaw = Math_Atan2S(doorActor->world.pos.z - localPlayer->actor.world.pos.z,
                                            doorActor->world.pos.x - localPlayer->actor.world.pos.x);
            localPlayer->actor.world.rot.y = doorYaw;
            localPlayer->actor.shape.rot.y = doorYaw;
            localPlayer->yaw = doorYaw;
            gPlayState->state.input[0].press.button |= BTN_A;
            m_autoFollowDoorPressCooldown = 12;
        };

        if (localPlayer->interactRangeActor != nullptr &&
            localPlayer->interactRangeActor->category == ACTORCAT_DOOR) {
            tryPressDoorA(localPlayer->interactRangeActor);
        }

        Actor* followTarget = nullptr;
        f32 bestDistSq = 1e12f;
        for (const auto& kv : m_networkedActors) {
            AbstractActorController* ctl = kv.second;
            if (ctl == nullptr)
                continue;
            Actor* a = ctl->GetActor();
            if (a == nullptr || a == &localPlayer->actor || a->id != ACTOR_PLAYER || a->world.pos.y <= -9000.0f)
                continue;
            const f32 dx = a->world.pos.x - localPlayer->actor.world.pos.x;
            const f32 dz = a->world.pos.z - localPlayer->actor.world.pos.z;
            const f32 dSq = dx * dx + dz * dz;
            if (dSq < bestDistSq) {
                bestDistSq = dSq;
                followTarget = a;
            }
        }

        bool sameSceneDiffRoom = false;
        uint32_t crossScenePlayerId = 0;
        if (ZeldaOnlineRoomWindow::Instance != nullptr) {
            for (const auto& p : ZeldaOnlineRoomWindow::Instance->Players()) {
                if (p.networkID == m_myNetworkID)
                    continue;
                if (p.sceneNum == gPlayState->sceneNum && p.roomIndex != (uint8_t)gPlayState->roomCtx.curRoom.num) {
                    sameSceneDiffRoom = true;
                } else if (p.sceneNum != gPlayState->sceneNum && crossScenePlayerId == 0) {
                    crossScenePlayerId = p.networkID;
                }
            }
        }

        auto findNearestDoor = [&](const Vec3f& refPos) -> Actor* {
            Actor* bestDoor = nullptr;
            f32 bestDoorDistSq = 1e12f;
            for (Actor* d = gPlayState->actorCtx.actorLists[ACTORCAT_DOOR].head; d != nullptr; d = d->next) {
                if (d->update == nullptr)
                    continue;
                const f32 dx = d->world.pos.x - refPos.x;
                const f32 dz = d->world.pos.z - refPos.z;
                const f32 dSq = dx * dx + dz * dz;
                if (dSq < bestDoorDistSq) {
                    bestDoorDistSq = dSq;
                    bestDoor = d;
                }
            }
            return bestDoor;
        };

        auto runToward = [&](const Vec3f& targetPos, f32 stopDist) {
            const f32 dx = targetPos.x - localPlayer->actor.world.pos.x;
            const f32 dz = targetPos.z - localPlayer->actor.world.pos.z;
            const f32 distXZ = sqrtf(dx * dx + dz * dz);
            if (distXZ > stopDist) {
                const s16 targetYaw = Math_Atan2S(dz, dx);
                localPlayer->actor.world.rot.y = targetYaw;
                localPlayer->actor.shape.rot.y = targetYaw;
                localPlayer->yaw = targetYaw;
                localPlayer->linearVelocity = (distXZ > 110.0f) ? 7.5f : 5.0f;
            } else if (localPlayer->linearVelocity > 0.5f) {
                localPlayer->linearVelocity *= 0.5f;
            }
            return distXZ;
        };

        if (followTarget != nullptr) {
            m_autoFollowLastTargetPos = followTarget->world.pos;
            m_autoFollowCrossSceneTicks = 0;

            const f32 dx = followTarget->world.pos.x - localPlayer->actor.world.pos.x;
            const f32 dy = followTarget->world.pos.y - localPlayer->actor.world.pos.y;
            const f32 dz = followTarget->world.pos.z - localPlayer->actor.world.pos.z;
            const f32 distXZ = sqrtf(dx * dx + dz * dz);

            if (sameSceneDiffRoom) {
                Actor* door = findNearestDoor(followTarget->world.pos);
                if (door != nullptr) {
                    const f32 doorDist = runToward(door->world.pos, 25.0f);
                    if (doorDist < 75.0f) {
                        tryPressDoorA(door);
                    }
                } else {
                    runToward(followTarget->world.pos, 55.0f);
                }
            } else if (distXZ > 850.0f || fabsf(dy) > 350.0f) {
                const f32 backX = followTarget->world.pos.x - Math_SinS(followTarget->shape.rot.y) * 55.0f;
                const f32 backZ = followTarget->world.pos.z - Math_CosS(followTarget->shape.rot.y) * 55.0f;
                localPlayer->actor.world.pos.x = backX;
                localPlayer->actor.world.pos.y = followTarget->world.pos.y + 10.0f;
                localPlayer->actor.world.pos.z = backZ;
                localPlayer->actor.velocity.y = 0.0f;
            } else {
                runToward(followTarget->world.pos, 55.0f);
            }
        } else if (crossScenePlayerId != 0) {
            ++m_autoFollowCrossSceneTicks;
            if (m_autoFollowCrossSceneTicks > 0 && m_autoFollowCrossSceneTicks <= 30 &&
                m_autoFollowLastTargetPos.y > -9000.0f) {
                runToward(m_autoFollowLastTargetPos, 25.0f);
                Actor* door = findNearestDoor(localPlayer->actor.world.pos);
                if (door != nullptr) {
                    const f32 ddx = door->world.pos.x - localPlayer->actor.world.pos.x;
                    const f32 ddz = door->world.pos.z - localPlayer->actor.world.pos.z;
                    if (ddx * ddx + ddz * ddz < 75.0f * 75.0f) {
                        tryPressDoorA(door);
                    }
                }
            } else if (m_autoFollowCrossSceneTicks >= 45) {
                WritePacket(newPacket(CLIENT_PACKET_TELEPORT_TO_PARTY_MEMBER) << PackedUInt2(crossScenePlayerId));
                m_autoFollowCrossSceneTicks = -60;
            }
        }
    }

    StoryUpdate();

   // ReportBandwidth();
    if (m_hasWorldTime) {
        int sceneVariant = GetSceneVariant(gPlayState->sceneNum);

        if (!ShouldFreezeTime(gPlayState->sceneNum, sceneVariant)) {
            u16 rate = m_serverTimeRate / 20;
            u16 next = (u16)(gSaveContext.dayTime + rate);
            if (gSaveContext.dayTime > (u16)(0xFFFF - rate)) {
                gSaveContext.dayTime = 0xFFFF;
            } else if (IsNightTime(gSaveContext.dayTime) != IsNightTime(next)) {
            } else {
                gSaveContext.dayTime = next;
            }
            gSaveContext.skyboxTime = gSaveContext.dayTime;

            if (m_sceneLoadedAtNight != IsNightTime(m_serverDayTime) &&
                IsDayNightReloadScene(gPlayState->sceneNum, sceneVariant)) {
                m_reloadPending = true;
            }

            if (m_reloadPending && IsDayNightReloadScene(gPlayState->sceneNum, sceneVariant) &&
                CanReloadSceneNow(gPlayState)) {
                gSaveContext.skyboxTime = gSaveContext.dayTime = m_serverDayTime;
                m_boundaryCueOnLoad = IsNightTime(m_serverDayTime) ? 2 : 1;
                m_reloadPending = false;
                printf("RELOADING\n");
                ReloadSceneInPlace(gPlayState);
            }
        }
    }


    if (m_removeNametagTimer > 0)
    {
        if (--m_removeNametagTimer == 0)
        {
            NameTag_RemoveAllByActorTag(&GET_PLAYER(gPlayState)->actor, "name");
        }
    }

    if (m_chatVisibleTimer > 0) {
        if (--m_chatVisibleTimer == 0) {
            NameTag_RemoveAllByActorTag(&GET_PLAYER(gPlayState)->actor, "chat");
        }
    }

    if (m_clearPlayerListStatusTimer > 0)
    {
        if (--m_clearPlayerListStatusTimer == 0) {
            ZeldaOnlineRoomWindow::Instance->SetStatus("");
        }
    }

    u8 simulationPaused = ((gPlayState->pauseCtx.state != 0) || (localPlayer->stateFlags1 & (PLAYER_STATE1_TALKING | PLAYER_STATE1_DEAD | PLAYER_STATE1_IN_ITEM_CS))) ? 1 : 0;

    if (simulationPaused != m_wasSimulationPaused) {
        WritePacket(newPacket(CLIENT_PACKET_SET_PAUSE_STATE) << PackedUInt1(simulationPaused));
        m_wasSimulationPaused = simulationPaused;
    }

    if (simulationPaused) {
        ByteStream release;
        int count = 0;

        for (auto& entry : m_networkedActors) {
            AbstractActorController* c = entry.second;
            if (!c->IsPlayer() && c->IsLeader() && ((gPlayState->pauseCtx.state != 0) || c->CanRelinquishLeadership())) {
                release << PackedUInt2((unsigned int)(c->NetworkID()));
                count++;
                c->SetLeader(false);
            }
        }

        if (count > 0) {
            ByteStream p = newPacket(CLIENT_PACKET_RELINQUISH_ACTOR_LEADER);
            p << PackedUInt2((unsigned int)(count));
            p << release;
            WritePacket(p);
        }
    }

    UpdateAppearance();

    if (false) {
        if (ImGui::IsKeyDown(ImGuiKey_T)) {
            for (auto& entry : m_networkedActors) {
                AbstractActorController* c = entry.second;
                if (!c->IsPlayer())
                    continue;

                auto play = gPlayState;

                auto otherPlayerController = static_cast<PlayerPuppetController*>(c);

                Player* player = GET_PLAYER(play);
                if (player == NULL)
                    return;

                if ((player->stateFlags1 & PLAYER_STATE1_ON_HORSE) && player->rideActor != NULL) {
                    gSaveContext.horseData.scene = play->sceneNum;
                    gSaveContext.horseData.pos.x = (int16_t)player->rideActor->world.pos.x;
                    gSaveContext.horseData.pos.y = (int16_t)player->rideActor->world.pos.y;
                    gSaveContext.horseData.pos.z = (int16_t)player->rideActor->world.pos.z;
                    gSaveContext.horseData.angle = player->rideActor->world.rot.y;
                }

                gSaveContext.respawnFlag = 1;
                play->nextEntranceIndex = gSaveContext.entranceIndex;
                gSaveContext.respawn[RESPAWN_MODE_DOWN].entranceIndex = play->nextEntranceIndex;
                gSaveContext.respawn[RESPAWN_MODE_DOWN].roomIndex = otherPlayerController->RealRoomIndex();
                gSaveContext.respawn[RESPAWN_MODE_DOWN].pos = c->GetActor()->world.pos;
                gSaveContext.respawn[RESPAWN_MODE_DOWN].yaw = c->GetActor()->shape.rot.y;
                if (play->roomCtx.curRoom.behaviorType2 < 4) {
                    gSaveContext.respawn[RESPAWN_MODE_DOWN].playerParams = 0x0DFF;
                } else {
                    Camera* camera = GET_ACTIVE_CAM(play);
                    gSaveContext.respawn[RESPAWN_MODE_DOWN].playerParams = 0x0D00 | camera->camDataIdx;
                }
                play->transitionTrigger = TRANS_TRIGGER_START;
                play->transitionType = TRANS_TYPE_INSTANT;
                gSaveContext.nextTransitionType = TRANS_TYPE_FADE_BLACK_FAST;

                static int hookId = 0;
                hookId = REGISTER_VB_SHOULD(VB_INFLICT_VOID_DAMAGE, {
                    *should = false;
                    GameInteractor::Instance->UnregisterGameHookForID<GameInteractor::OnVanillaBehavior>(hookId);
                });

                break;
            }
        }

        // O -- save the current spot to zo_warp.txt
        if (ImGui::IsKeyDown(ImGuiKey_O)) {
            Player* player = gPlayState != nullptr ? GET_PLAYER(gPlayState) : nullptr;
            if (player != nullptr) {
                s16 playerParams;
                if (gPlayState->roomCtx.curRoom.behaviorType2 < 4) {
                    playerParams = 0x0DFF;
                } else {
                    playerParams = 0x0D00 | GET_ACTIVE_CAM(gPlayState)->camDataIdx;
                }

                FILE* f = fopen("zo_warp.txt", "w");
                if (f != nullptr) {
                    fprintf(f, "%d %d %d %.3f %.3f %.3f %d %d\n", gPlayState->sceneNum, gSaveContext.entranceIndex,
                            gPlayState->roomCtx.curRoom.num, player->actor.world.pos.x, player->actor.world.pos.y,
                            player->actor.world.pos.z, player->actor.shape.rot.y, playerParams);
                    fclose(f);
                    SPDLOG_INFO("[ZeldaOnline] warp point saved");
                }
            }
        }

        // L -- warp to whatever O last saved
        if (ImGui::IsKeyDown(ImGuiKey_L)) {
            FILE* f = fopen("zo_warp.txt", "r");
            if (f != nullptr) {
                int sceneNum, entranceIndex, roomIndex, yaw, playerParams;
                float x, y, z;

                if (fscanf(f, "%d %d %d %f %f %f %d %d", &sceneNum, &entranceIndex, &roomIndex, &x, &y, &z, &yaw,
                           &playerParams) == 8) {

                    gSaveContext.respawnFlag = 1;
                    gPlayState->nextEntranceIndex = entranceIndex;
                    gSaveContext.respawn[RESPAWN_MODE_DOWN].entranceIndex = entranceIndex;
                    gSaveContext.respawn[RESPAWN_MODE_DOWN].roomIndex = roomIndex;
                    gSaveContext.respawn[RESPAWN_MODE_DOWN].pos.x = x;
                    gSaveContext.respawn[RESPAWN_MODE_DOWN].pos.y = y;
                    gSaveContext.respawn[RESPAWN_MODE_DOWN].pos.z = z;
                    gSaveContext.respawn[RESPAWN_MODE_DOWN].yaw = (s16)yaw;
                    gSaveContext.respawn[RESPAWN_MODE_DOWN].playerParams = (s16)playerParams;

                    gPlayState->transitionTrigger = TRANS_TRIGGER_START;
                    gPlayState->transitionType = TRANS_TYPE_INSTANT;
                    gSaveContext.nextTransitionType = TRANS_TYPE_FADE_BLACK_FAST;

                    static int warpHookId = 0;
                    warpHookId = REGISTER_VB_SHOULD(VB_INFLICT_VOID_DAMAGE, {
                        *should = false;
                        GameInteractor::Instance->UnregisterGameHookForID<GameInteractor::OnVanillaBehavior>(
                            warpHookId);
                    });
                }
                fclose(f);
            }
        }
    }
}

void ZeldaOnlineClient::InitPuppetPlayer(Actor* actor) {
    RelinkPuppetBehindPlayer(actor);

    //actor->id = ACTOR_EN_OE2;
    actor->init = PlayerPuppetController::PuppetInit;
    actor->update = PlayerPuppetController::PuppetUpdate;
    actor->draw = PlayerPuppetController::PuppetDraw;
    actor->destroy = PlayerPuppetController::PuppetDestroy;
}

void ZeldaOnlineClient::OnSceneInited(int sceneNum) {
    StoryOnSceneInit();
    m_sceneLoadedAtNight = gSaveContext.nightFlag != 0;
    m_sceneLockedDoorFlags = 0U;
    m_savedSwch = 0U;
    m_blockSceneSetupActors = -1;


    UpdateAppearance();
    printf("ON TRANSITION SCENE: Current Room: %i\nLast Room: %i\nCurrent Scene: %i\nLast Scene: %i\n",
           gPlayState->roomCtx.curRoom.num, m_lastRoom, gPlayState->sceneNum, m_lastScene);
    RequestRoomSceneChange(false);



    if (!isConnected || !IsDungeonScene(sceneNum)) {
        return;
    }
    printf("BLOCKING SETUP ACTORS\n");
    m_blockSceneSetupActors = sceneNum;
    SavedSceneFlags* saved = &gSaveContext.sceneFlags[sceneNum];

    m_savedChests[sceneNum] |= saved->chest;
    m_savedSwch = saved->swch;

    StoryRememberDungeonFlags(sceneNum, saved->swch, saved->clear);
}


Actor* ZeldaOnlineClient::RequestSpawnActor(s16 actorId, f32 posX, f32 posY, f32 posZ, s16 rotX, s16 rotY, s16 rotZ,
                                            s16 params) {

    if (gPlayState == nullptr)
        return nullptr;

    if (!ActorControllerFactory::Instance().IsNetworked(actorId, params) || !isConnected ||
        gPlayState->roomCtx.curRoom.num < 0 || gSaveContext.gameMode == GAMEMODE_TITLE_SCREEN ||
        gSaveContext.gameMode == GAMEMODE_FILE_SELECT) {
        return Actor_SpawnDirect(&gPlayState->actorCtx, gPlayState, actorId, posX, posY, posZ, rotX, rotY, rotZ, posX,
                                 posY, posZ, rotX, rotY, rotZ, params, 0);
    }

    auto& dbEntry = ActorDB::Instance->RetrieveEntry(actorId).entry;

    if (dbEntry.valid) {
        if (dbEntry.category == ACTORCAT_ENEMY && Flags_GetClear(gPlayState, gPlayState->roomCtx.curRoom.num)) {
            return nullptr;
        }
    }

    SPDLOG_DEBUG("[ZeldaOnline] networked request spawn request: actor {:#06x}", actorId);

    auto sceneKey = MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));

    ByteStream packet = newPacket(CLIENT_PACKET_REQUEST_ACTOR_SPAWN);
    packet << PackedUInt4(sceneKey);
    packet << PackedInt1((gPlayState->roomCtx.curRoom.num));
    packet << PackedUInt2((u16)(actorId));
    packet << PackedInt2(params);
    packet << PackedFloat4(posX) << PackedFloat4(posY) << PackedFloat4(posZ);
    packet << PackedInt2(rotX) << PackedInt2(rotY) << PackedInt2(rotZ);

    auto* ctx = AbstractActorController::CurrentLeaderContext();
    packet << PackedUInt2(ctx != nullptr ? (unsigned int)(ctx->NetworkID()) : 0u);
    WritePacket(packet);
    return nullptr;
}

Actor* ZeldaOnlineClient::RequestSpawnActorAsChild(AbstractActorController* parent, s16 actorId, f32 posX, f32 posY,
                                                   f32 posZ, s16 rotX, s16 rotY, s16 rotZ, s16 params) {

    auto& dbEntry = ActorDB::Instance->RetrieveEntry(actorId).entry;

    if (dbEntry.valid) {
        if (dbEntry.category == ACTORCAT_ENEMY && Flags_GetClear(gPlayState, gPlayState->roomCtx.curRoom.num)) {
            return nullptr;
        }
    }

    SPDLOG_DEBUG("[ZeldaOnline] networked request spawn as child request: actor {:#06x}", actorId);

    auto sceneKey = MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));

    ByteStream packet = newPacket(CLIENT_PACKET_REQUEST_ACTOR_SPAWN_AS_CHILD);
    packet << PackedUInt4(sceneKey);
    packet << PackedInt1(gPlayState->roomCtx.curRoom.num);
    packet << PackedUInt2((u16)(parent->NetworkID()));
    packet << PackedUInt2((u16)(actorId));
    packet << PackedInt2(params);
    packet << PackedFloat4(posX) << PackedFloat4(posY) << PackedFloat4(posZ);
    packet << PackedInt2(rotX) << PackedInt2(rotY) << PackedInt2(rotZ);

    auto* ctx = AbstractActorController::CurrentLeaderContext();
    packet << PackedUInt2(ctx != nullptr ? (unsigned int)(ctx->NetworkID()) : 0u);
    WritePacket(packet);
    return nullptr;
}

static bool IsClusterDedupActor(s16 actorId) {
    return actorId == ACTOR_EN_ISHI || actorId == ACTOR_EN_KUSA;
}


Actor* ZeldaOnlineClient::SpawnActor(s16 actorId, f32 posX, f32 posY, f32 posZ, s16 rotX, s16 rotY, s16 rotZ,
                                     s16 params, bool neighbourSpawn) {
    if (gPlayState == nullptr)
        return nullptr;


    if (!isConnected || !ActorControllerFactory::Instance().IsNetworked(actorId, params))
    {
        // Gear eaten by a Like Like belongs to its victim: never suppressed nor mirrored.
        const s16 dropType = params & 0xFF;
        const bool ownGear = actorId == ACTOR_EN_ITEM00 &&
                             (dropType == ITEM00_SHIELD_DEKU || dropType == ITEM00_SHIELD_HYLIAN ||
                              dropType == ITEM00_TUNIC_GORON || dropType == ITEM00_TUNIC_ZORA);

        // A drop made while replaying remote state: the authoritative client's mirrored drop is ours.
        if (isConnected && actorId == ACTOR_EN_ITEM00 && !m_applyingRemoteSpawn && !ownGear &&
            AbstractActorController::IsReplayingRemoteState()) {
            return nullptr;
        }

        bool sentDropTrigger = false;
        if (isConnected && actorId == ACTOR_EN_ITEM00 && !m_applyingRemoteSpawn && !ownGear) {
            SendRoomTrigger("spawn", ByteStream()
                                         << PackedUInt2(actorId) << PackedFloat4(posX) << PackedFloat4(posY)
                                         << PackedFloat4(posZ) << PackedInt2(rotX) << PackedInt2(rotY)
                                         << PackedInt2(rotZ) << PackedInt2(params));
            sentDropTrigger = true;
        }

        auto currentExecutingController = AbstractActorController::CurrentLeaderContext();
        if (currentExecutingController != nullptr) {
            if (!sentDropTrigger && currentExecutingController->CanSpawnActorOverNetwork(actorId, params)) {
                SendRoomTrigger("spawn", ByteStream()
                                                << PackedUInt2(actorId) << PackedFloat4(posX) << PackedFloat4(posY)
                                                << PackedFloat4(posZ) << PackedInt2(rotX) << PackedInt2(rotY)
                                                << PackedInt2(rotZ) << PackedInt2(params));
            }

            if (actorId == ACTOR_DOOR_WARP1 || actorId == ACTOR_ITEM_B_HEART ||
                currentExecutingController->CanAddStaticActorOverNetwork(actorId, params)) {
                WritePacket(newPacket(CLIENT_PACKET_ADD_STATIC_ACTOR)
                            << PackedUInt4(MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0,
                                                        GetSceneVariant(gPlayState->sceneNum)))
                            << PackedInt1(gPlayState->roomCtx.curRoom.num) << PackedUInt2(currentExecutingController->NetworkID())<< PackedUInt2((u16)(actorId))
                            << PackedFloat4(posX) << PackedFloat4(posY) << PackedFloat4(posZ) << PackedInt2(rotX)
                            << PackedInt2(rotY) << PackedInt2(rotZ) << PackedInt2(params));
            }
        }

        return Actor_SpawnDirect(&gPlayState->actorCtx, gPlayState, actorId, posX, posY, posZ, rotX, rotY, rotZ, posX,
                                 posY, posZ, rotX, rotY, rotZ, params, 0);
    }


    if (IsClusterDedupActor(actorId)) {
        if (Actor* existing = FindExistingActor(actorId, params, ACTORCAT_PROP, posX, posZ)) {
            DbgPrintf("FOUND EXISTING ACTOR: %i\n", actorId);
            return nullptr;
        }
    }

    auto currentExecutingController = AbstractActorController::CurrentLeaderContext();

    if (currentExecutingController != nullptr && currentExecutingController->GetActor()->init != nullptr &&
        !currentExecutingController->IsCreator()) {
        //Init calls are called by both leaders and puppets
        //If we are inside "init", only the actors "creator" is allowed to spawn
        return nullptr;
    }

    bool instantSpawn = actorId == ACTOR_EN_BOM || actorId == ACTOR_EN_BOMBF || actorId == ACTOR_EN_BOM_CHU;


    Actor* actor = Actor_SpawnDirect(&gPlayState->actorCtx, gPlayState, actorId, posX, posY, posZ, rotX, rotY, rotZ,
                                     posX, posY, posZ, rotX, rotY, rotZ, params, !instantSpawn);

    if (actor == nullptr)
        return nullptr;

    auto sceneKey = MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));
    ZO_SetActorLocalId(actor, m_nextLocalID++);

    AbstractActorController* controller = !instantSpawn ? ActorControllerFactory::Instance().Create(actorId, actor, 0, (int)(sceneKey), gPlayState->roomCtx.curRoom.num, true)
                      : nullptr;

    //No controller means the actor runs straight through its normal init process ASAP. A controller will mean it waits until network ID arrives
    if (controller) {
        controller->SetCreator(true);

        //This actor is spawned as part of a neighbour spawn
        //Do not allow this actor to also spawn neighbours
        if (neighbourSpawn)
            controller->DisableNeighbourSpawn();
    }
    DbgPrintf("[ZeldaOnline] networked spawn: actor {:#06x}", actorId);

    ByteStream packet = newPacket(CLIENT_PACKET_ACTOR_SPAWN);
    packet << PackedUInt4(sceneKey);
    packet << PackedInt1(gPlayState->roomCtx.curRoom.num);
    packet << PackedUInt2((u16)(actorId));
    packet << PackedUInt4((u32)(ZO_GetActorLocalId(actor)));
    packet << PackedInt2(params);
    packet << PackedFloat4(posX) << PackedFloat4(posY) << PackedFloat4(posZ);
    packet << PackedInt2(rotX) << PackedInt2(rotY) << PackedInt2(rotZ);
    auto* ctx = AbstractActorController::CurrentLeaderContext();
    packet << PackedUInt2(ctx != nullptr ? (unsigned int)(ctx->NetworkID()) : 0u);

    WritePacket(packet);

    return actor;
}

Actor* ZeldaOnlineClient::SpawnActorAsChild(Actor* parent, s16 actorId, f32 posX, f32 posY, f32 posZ, s16 rotX,
                                            s16 rotY, s16 rotZ, s16 params) {
    if (gPlayState == nullptr)
        return nullptr;

    if (actorId == ACTOR_DOOR_WARP1 || actorId == ACTOR_ITEM_B_HEART) {
        auto currentExecutingController = AbstractActorController::CurrentLeaderContext();
        if (currentExecutingController != nullptr)
        {
            WritePacket(newPacket(CLIENT_PACKET_ADD_STATIC_ACTOR)
                        << PackedUInt4(MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0,
                                                    GetSceneVariant(gPlayState->sceneNum)))
                        << PackedInt1(gPlayState->roomCtx.curRoom.num) << PackedUInt2(currentExecutingController->NetworkID())
                        << PackedUInt2((u16)(actorId))
                        << PackedFloat4(posX) << PackedFloat4(posY) << PackedFloat4(posZ) << PackedInt2(rotX)
                        << PackedInt2(rotY) << PackedInt2(rotZ) << PackedInt2(params));

            return Actor_SpawnAsChildDirect(&gPlayState->actorCtx, parent, gPlayState, actorId, posX, posY, posZ, rotX,
                                            rotY, rotZ, posX, posY, posZ, rotX, rotY, rotZ, params, 0);
        }
    }

    bool shouldNotNetworkSpawn = !ActorControllerFactory::Instance().IsNetworked(actorId, params) || !isConnected ||
                                 gPlayState->roomCtx.curRoom.num < 0;

    if (!shouldNotNetworkSpawn) {
        auto currentExecutingController = AbstractActorController::CurrentLeaderContext();

        const bool insideParentInit = parent->init != nullptr;

        bool maySpawnDirectly = false;

        if (insideParentInit) {
            maySpawnDirectly = currentExecutingController != nullptr && currentExecutingController->IsCreator();
        } else if (currentExecutingController != nullptr &&
                   currentExecutingController->CanSpawnActorOverNetwork(actorId, params)) {
            maySpawnDirectly = true;
        }

        if (!maySpawnDirectly && (insideParentInit || m_blockedParentSpawners.contains(parent->id))) {
            if (ZO_GetActorController(parent) != nullptr) {
                return RequestSpawnActorAsChild(static_cast<AbstractActorController*>(ZO_GetActorController((const Actor*)(parent))), actorId,
                                                posX, posY, posZ, rotX, rotY, rotZ, params);
            }
            return RequestSpawnActor(actorId, posX, posY, posZ, rotX, rotY, rotZ, params);
        }
    }
    bool instantSpawn = actorId == ACTOR_EN_BOM || actorId == ACTOR_EN_BOMBF || actorId == ACTOR_EN_BOM_CHU;
    Actor* actor =
        Actor_SpawnAsChildDirect(&gPlayState->actorCtx, parent, gPlayState, actorId, posX, posY, posZ, rotX, rotY, rotZ,
                                 posX, posY, posZ, rotX, rotY, rotZ, params, shouldNotNetworkSpawn ? 0 : 1);
    if (actor == nullptr)
        return nullptr;
    if (shouldNotNetworkSpawn) {
        auto currentExecutingController = AbstractActorController::CurrentLeaderContext();
        if (currentExecutingController != nullptr &&
            currentExecutingController->CanSpawnActorOverNetwork(actorId, params)) {
            SendRoomTrigger("spawnC", ByteStream() << PackedUInt2(actorId) << PackedFloat4(posX) << PackedFloat4(posY)
                                                   << PackedFloat4(posZ) << PackedInt2(rotX) << PackedInt2(rotY)
                                                   << PackedInt2(rotZ) << PackedInt2(params)
                                                   << PackedUInt2(currentExecutingController->NetworkID()));
        }

        return actor;
    }

    //for bombchu, params = 1 means its OUR bombchu. So after we create it on our end, the others will receive params 0. This
    //Is required to stop remotebombchu from attaching to other players bombchu
    if (actorId == ACTOR_EN_BOM_CHU)
        params = 0;

    auto sceneKey = MakeSceneKey(gPlayState->sceneNum, LINK_IS_ADULT ? 1 : 0, GetSceneVariant(gPlayState->sceneNum));


    AbstractActorController* controller = !instantSpawn ? ActorControllerFactory::Instance().Create(actorId, actor, 0, (int)(sceneKey), gPlayState->roomCtx.curRoom.num, true) : nullptr;

    if (controller) {
        controller->SetCreator(true);
    }

    int packetType = CLIENT_PACKET_ACTOR_SPAWN_AS_CHILD;
    ZO_SetActorLocalId(actor, m_nextLocalID++);

    int parentID = 0;

    if (parent->id == ACTOR_PLAYER && ZO_GetActorController(parent) == nullptr) {
        parentID = m_myNetworkID;
    } else {

        auto parentController = static_cast<AbstractActorController*>(ZO_GetActorController((const Actor*)(parent)));
        if (parentController == nullptr) {
            packetType = CLIENT_PACKET_ACTOR_SPAWN;
        } else
            parentID = parentController->NetworkID();
    }

    SPDLOG_DEBUG("[ZeldaOnline] networked spawn as child request: actor {:#06x}", actorId);

    ByteStream packet = newPacket(packetType);
    packet << PackedUInt4(sceneKey);
    packet << PackedInt1(gPlayState->roomCtx.curRoom.num);

    if (packetType == CLIENT_PACKET_ACTOR_SPAWN_AS_CHILD) {
        packet << PackedUInt2((u16)(parentID));
        packet << PackedUInt4(ZO_GetActorLocalId(parent));
    }

    packet << PackedUInt2((u16)(actorId));
    packet << PackedUInt4((u32)(ZO_GetActorLocalId(actor)));
    packet << PackedInt2(params);
    packet << PackedFloat4(posX) << PackedFloat4(posY) << PackedFloat4(posZ);
    packet << PackedInt2(rotX) << PackedInt2(rotY) << PackedInt2(rotZ);
    auto* ctx = AbstractActorController::CurrentLeaderContext();
    packet << PackedUInt2(ctx != nullptr ? (unsigned int)(ctx->NetworkID()) : 0u);

    WritePacket(packet);

    return actor;
}

static bool IsOnTitleOrFileSelect() {
    return gSaveContext.gameMode == GAMEMODE_TITLE_SCREEN || gSaveContext.gameMode == GAMEMODE_FILE_SELECT;
}

bool ZeldaOnlineClient::RequestRoomSceneChange(bool roomTransition) {
    if (IsOnTitleOrFileSelect())
        return false;

    int roomIndex = gPlayState->roomCtx.curRoom.num;

    if (!roomTransition) {
        UpdateAppearance();


    }

    m_lastRoom = gPlayState->roomCtx.curRoom.num;
    m_lastScene = gPlayState->sceneNum;

    if (isConnected && gPlayState != nullptr) {
        m_blockSceneSetupActors = gPlayState->sceneNum;
        m_blockSetupActorsFrames = 25;
    }

    ByteStream packet = newPacket(CLIENT_PACKET_SET_ROOM_SCENE);
    packet << PackedUInt2((u16)(gPlayState->sceneNum));
    packet << PackedUInt1(LINK_IS_ADULT ? 1u : 0u);
    packet << PackedUInt2((u16)(GetSceneVariant(gPlayState->sceneNum)));
    packet << PackedInt1((s8)(roomIndex));
    packet << PackedInt4(gSaveContext.entranceIndex);
    packet << PackedUInt2(gSaveContext.mapIndex);
    packet << PackedUInt1(roomTransition ? 1u : 0u);

    if (!roomTransition)
    {
        packet << PackedUInt4(gSaveContext.sceneFlags[gPlayState->sceneNum].swch);
        packet << PackedUInt4(gSaveContext.sceneFlags[gPlayState->sceneNum].clear);
        if (gPlayState->actorCtx.actorLists[ACTORCAT_PLAYER].length > 0)
        {
            Player* player = GET_PLAYER(gPlayState);
            ByteStream frame;
            PlayerPuppetController::BuildLocalPlayerProperties(player, m_nickName, frame);

            unsigned int changedCount = 0;
            ByteStream delta =
                AbstractActorController::DiffProperties(m_lastPlayerProps, frame, m_sendFullPlayerProps, &changedCount);
            m_lastPlayerProps = frame;
            m_sendFullPlayerProps = false;
            packet << delta;
        }
    }
    WritePacket(packet);
    return true;
}

Actor* ZeldaOnlineClient::FindExistingActor(s16 actorId, s16 params, int category, f32 homeX, f32 homeZ) {
    ActorListEntry* list = &gPlayState->actorCtx.actorLists[category];
    Actor* actor = list->head;
    while (actor != nullptr) {
        if (actor->update && actor->id == actorId && actor->params == params &&
            fabsf(actor->home.pos.x - homeX) < 1.0f && fabsf(actor->home.pos.z - homeZ) < 1.0f) {
            return actor;
        }
        actor = actor->next;
    }
    return nullptr;
}


void ZeldaOnlineClient::SendActorDied(int networkID) {
    ByteStream packet = newPacket(CLIENT_PACKET_ACTOR_DIED);
    packet << PackedUInt2((u16)(networkID));
    WritePacket(packet);
}

void ZeldaOnlineClient::TransmitActorSound(int networkID, u16 sfxId) {
    if (!isConnected || gPlayState == nullptr) {
        return;
    }

    ByteStream packet = newPacket(CLIENT_PACKET_ACTOR_SOUND);
    packet << PackedUInt2((u16)(networkID));
    packet << PackedUInt2((u16)(sfxId));
    WritePacket(packet);
}

void ZeldaOnlineClient::SendDeclineActorLeader(int networkID, bool voluntary) {
    ByteStream p = newPacket(CLIENT_PACKET_DECLINE_ACTOR_LEADER);
    p << PackedUInt2((unsigned int)(networkID));
    p << PackedUInt1(voluntary ? 1 : 0);
    WritePacket(p);
}

void ZeldaOnlineClient::OnActorDeleted(Actor* actor) {
    if (actor == nullptr) {
        return;
    }
    auto* controller = static_cast<AbstractActorController*>(ZO_GetActorController(actor));
    if (controller == nullptr) {
        return;
    }
    controller->Detach();
    RemoveNetworkedActor(controller->NetworkID(), controller);
    delete controller;
}

void ZeldaOnlineClient::DetachAndKill(AbstractActorController* controller) {
    if (controller == nullptr) {
        return;
    }

    bool isRunningLocally = controller->IsRunningLocally();
    Actor* actor = controller->Detach();
    RemoveNetworkedActor(controller->NetworkID(), controller);
    delete controller;

    if (actor == nullptr) {
        return;
    }


    if (!isRunningLocally && actor->update != nullptr) {
        gZeldaOnlineEngineCleanup = true;
        Actor_Kill(actor);
        gZeldaOnlineEngineCleanup = false;
    }
}

int ZeldaOnlineClient::RollNeighbourCount(f32 weight) const {
    if (m_partyID == 0 || !m_partySettings.privateDungeons || !m_partySettings.extraEnemies)
        return 0;

    if (!IsPartyScene(gPlayState->sceneNum))
        return 0;

    if (weight <= 0.0f || m_partySettings.extraEnemyWeight <= 0.0f)
        return 0;

    f32 chance = m_partySize * m_neighbourChancePerPlayer * weight * m_partySettings.extraEnemyWeight;

    if (chance <= 0.0f)
        return 0;

    if (chance >= 1.0f)
        return m_maxNeighbours;

    f32 roll = Rand_ZeroOne();

    if (roll <= 0.0f)
        return m_maxNeighbours;

    int count = (int)(std::log(roll) / std::log(chance));

    return count > m_maxNeighbours ? m_maxNeighbours : count;
}

float ZeldaOnlineClient::RollHealthMultiplier(f32 weight, f32 settingWeight) const {
    if (m_partyID == 0 || !m_partySettings.privateDungeons || !m_partySettings.healthMultiplier)
        return 1.0f;

    if (!IsPartyScene(gPlayState->sceneNum))
        return 1.0f;

    if (weight <= 0.0f || settingWeight <= 0.0f)
        return 1.0f;

    if (m_partySize < 1)
        return 1.0f;

    f32 multiplier = 1.0f + (m_partySize * m_healthWeightPerPlayer * weight * settingWeight);

    if (multiplier < 1.0f)
        multiplier = 1.0f;

    if (multiplier > 3.0f)
        multiplier = 3.0f;

    return multiplier;
}

float ZeldaOnlineClient::RollEnemyHealthMultiplier(f32 weight) const {
    return RollHealthMultiplier(weight, m_partySettings.enemyHealthWeight);
}

float ZeldaOnlineClient::RollBossHealthMultiplier(f32 weight) const {
    return RollHealthMultiplier(weight, m_partySettings.bossHealthWeight);
}

std::vector<std::string> MissingArchives(const std::vector<std::string>& archiveNames) {
    std::unordered_set<std::string> loaded;

    auto archives = Ship::Context::GetRawInstance()->GetResourceManager()->GetArchiveManager()->GetArchives();
    if (archives != nullptr) {
        for (const auto& archive : *archives) {
            if (archive == nullptr) {
                continue;
            }

            const std::string& path = archive->GetPath();
            size_t slash = path.find_last_of("/\\");
            std::string base = (slash == std::string::npos) ? path : path.substr(slash + 1);

            std::transform(base.begin(), base.end(), base.begin(), ::tolower);
            loaded.insert(base);
        }
    }

    std::vector<std::string> missing;
    for (const std::string& name : archiveNames) {
        std::string key = name;
        std::transform(key.begin(), key.end(), key.begin(), ::tolower);

        if (loaded.count(key) == 0) {
            missing.push_back(name);
        }
    }

    return missing;
}

} // namespace ZeldaOnline

extern "C" Actor* ZeldaOnlineClient_SpawnActor(s16 actorId, f32 posX, f32 posY, f32 posZ, s16 rotX, s16 rotY, s16 rotZ,
                                               s16 params) {
    auto instance = ZeldaOnline::ZeldaOnlineClient::Instance;

    if (gMapLoading)
        return instance->RequestSpawnActor(actorId, posX, posY, posZ, rotX, rotY, rotZ, params);

    return instance->SpawnActor(actorId, posX, posY, posZ, rotX, rotY, rotZ, params);
}

extern "C" Actor* ZeldaOnlineClient_SpawnActorAsChild(Actor* parent, s16 actorId, f32 posX, f32 posY, f32 posZ,
                                                      s16 rotX, s16 rotY, s16 rotZ, s16 params) {

    auto instance = ZeldaOnline::ZeldaOnlineClient::Instance;
    return instance->SpawnActorAsChild(parent, actorId, posX, posY, posZ, rotX, rotY, rotZ, params);
}

extern "C" int ZeldaOnlineClient_RequestRoomSceneChange(int freshLoad) {
    (void)freshLoad;
    return 0;
}

extern "C" void ZeldaOnlineClient_OnRoomLoaded(void) {
    auto instance = ZeldaOnline::ZeldaOnlineClient::Instance;
    if (instance != nullptr && instance->isConnected) {
        instance->RequestRoomSceneChange(true);
    }
}

extern "C" int ZeldaOnline_ShouldBlockSetupActors(void) {
    auto instance = ZeldaOnline::ZeldaOnlineClient::Instance;
    return (instance != nullptr && instance->IsBlockingSceneSetupActors()) ? 1 : 0;
}

extern "C" int ZeldaOnline_ShouldActorDelayInit(void* refActor) {
    Actor* actor = static_cast<Actor*>(refActor);
    if (actor != nullptr && ZO_GetActorController(actor) != nullptr) {
        auto* controller = static_cast<ZeldaOnline::AbstractActorController*>(ZO_GetActorController(actor));
        return controller->ShouldDelayInit() ? 1 : 0;
    }
    return 0;
}

extern "C" void ZeldaOnlineClient_OnActorDeleted(void* refActor) {
    auto* instance = ZeldaOnline::ZeldaOnlineClient::Instance;
    if (instance != nullptr && refActor != nullptr) {
        instance->OnActorDeleted(static_cast<Actor*>(refActor));
    }
}

extern "C" const char* ZeldaOnline_LocalSkinName() {
    auto* client = ZeldaOnline::ZeldaOnlineClient::Instance;
    if (client == nullptr || !client->isConnected) {
        return "";
    }
    return client->LocalSkinName().c_str();
}
