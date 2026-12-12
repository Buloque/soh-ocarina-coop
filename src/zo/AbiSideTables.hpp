#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct Actor;

void* ZO_GetActorController(const struct Actor* actor);
void ZO_SetActorController(struct Actor* actor, void* controller);
void ZO_ClearActorController(const struct Actor* actor);
void ZO_ClearAllActorControllers(void);

uint32_t ZO_GetActorLocalId(const struct Actor* actor);
void ZO_SetActorLocalId(struct Actor* actor, uint32_t localId);

#ifdef __cplusplus
}
#endif
