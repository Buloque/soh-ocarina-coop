#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ZOPlayerPod {
    uint32_t networkId;
    char name[64];
    int16_t sceneNum;
    uint8_t roomIndex;
    uint8_t age;
    uint8_t isInParty;
    uint32_t pendingInvitePartyId;
} ZOPlayerPod;

typedef struct ZORoomSnapshot {
    uint8_t connected;
    uint8_t connecting;
    uint8_t hasParty;
    uint8_t isPartyAdmin;
    uint32_t myNetworkId;
    uint32_t partyAdminId;
    uint8_t shareItemsAndChests;
    uint8_t shareAmmoRupeesHp;
    uint8_t privateDungeons;
    uint8_t extraEnemies;
    uint8_t healthMultiplier;
    uint8_t downedRevive; // effective, chosen by the party admin
    uint8_t coopCutscene;
    int32_t networkedActorCount;
    int32_t playerCount;
    ZOPlayerPod players[16];
    char statusText[128];
    char currentSkin[128];
} ZORoomSnapshot;

typedef void (*ZOEventCallback)(int kind, const char* arg1, uint32_t arg2);

void ZO_InitBridge(const char* gameDir, ZOEventCallback onEvent);
void ZO_Connect(const char* host, uint16_t port, const char* nickname);
void ZO_Disconnect(void);
int ZO_IsConnected(void);
uint32_t ZO_MyNetworkId(void);
void ZO_SetIdentity(const char* nickname, const char* skinRef, float voicePitch, int pitchEnabled);
void ZO_SetPartySettings(int shareItemsAndChests, int shareAmmoRupeesHp, int privateDungeons, int extraEnemies, int healthMultiplier);
void ZO_SetBehaviorOptions(int pvpEnabled, int hidePlayersInCutscenes, int notifyImportantItems, int ghostStyle,
                           int downedRevive, int coopCutscene,
                           int livePause,
                           int downedStyle);
void ZO_SetSharedSave(int enabled);
void ZO_SetDebugFollowPlayer(int enabled);
void ZO_TeleportToPlayer(uint32_t targetNetId);
void ZO_RequestSkinZip(const char* resource);
void ZO_UnstuckMe(void);
void ZO_GetSavePlayerName(char* outBuf, int bufSize);
void ZO_DebugWarp(int32_t entranceIndex, int32_t roomIndex, float x, float y, float z, int usePos);
void ZO_CreateParty(void);
void ZO_LeaveParty(void);
void ZO_InvitePlayer(uint32_t targetNetId);
void ZO_AcceptInvite(uint32_t fromNetId, uint32_t partyId);
void ZO_DeclineInvite(uint32_t fromNetId, uint32_t partyId);
void ZO_GetSnapshot(ZORoomSnapshot* outSnapshot);

#ifdef __cplusplus
}
#endif
