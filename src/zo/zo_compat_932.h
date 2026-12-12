#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#ifndef MAIN_CAM
#define MAIN_CAM 0
#endif

#ifndef DOOR_KILLER_DOOR
#define DOOR_KILLER_DOOR 0
#endif

#ifndef func_8002F974
#define func_8002F974 Actor_PlaySfx_Flagged
#endif

#ifndef func_8002F948
#define func_8002F948 Actor_PlaySfx_Flagged2
#endif

#ifndef func_8002F71C
#define func_8002F71C Actor_SetPlayerKnockbackSmallNoDamage
#endif

#ifndef func_8002F7A0
#define func_8002F7A0 Actor_SetPlayerKnockbackLargeNoDamage
#endif

#ifndef func_8002F6D4
#define func_8002F6D4 Actor_SetPlayerKnockbackLarge
#endif

#ifndef func_8002F994
#define func_8002F994 Actor_PlaySfx_FlaggedTimer
#endif

#ifndef func_80038290
#define func_80038290 Actor_TrackPlayer
#endif

#ifndef func_800AA000
#define func_800AA000 Rumble_Request
#endif

#ifndef sceneSetupIndex
#define sceneSetupIndex sceneLayer
#endif

#ifndef Camera_ChangeSetting
#define Camera_ChangeSetting Camera_RequestSetting
#endif

#ifndef NameTag_RemoveAllByActorTag
#define NameTag_RemoveAllByActorTag(actor, tag) NameTag_RemoveAllForActor(actor)
#endif

#ifdef __cplusplus
}
#endif
