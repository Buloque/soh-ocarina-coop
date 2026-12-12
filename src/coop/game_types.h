#pragma once

#include <cstddef>
#include <cstdint>

namespace coop::game {

struct Vec3f {
    float x, y, z;
};

struct Vec3s {
    std::int16_t x, y, z;
};

struct PosRot {
    Vec3f pos;
    Vec3s rot;
};

struct CollisionCheckInfo {
    void* damageTable;
    Vec3f displacement;
    std::int16_t cylRadius;
    std::int16_t cylHeight;
    std::int16_t cylYShift;
    std::uint8_t mass;
    std::uint8_t health;
    std::uint8_t damage;
    std::uint8_t damageEffect;
    std::uint8_t atHitEffect;
    std::uint8_t acHitEffect;
};

struct ActorShape {
    Vec3s rot;
    std::int16_t face;
    float yOffset;
    void* shadowDraw;
    float shadowScale;
    std::uint8_t shadowAlpha;
    std::uint8_t feetFloorFlags;
    Vec3f feetPos[2];
};

struct CoopActor {
    std::int16_t id;
    std::uint8_t category;
    std::int8_t room;
    std::uint32_t flags;
    PosRot home;
    std::int16_t params;
    std::int8_t objBankIndex;
    std::int8_t targetMode;
    std::uint16_t sfx;
    PosRot world;
    PosRot focus;
    float targetArrowOffset;
    Vec3f scale;
    Vec3f velocity;
    float speedXZ;
    float gravity;
    float minVelocityY;
    void* wallPoly;
    void* floorPoly;
    std::uint8_t wallBgId;
    std::uint8_t floorBgId;
    std::int16_t wallYaw;
    float floorHeight;
    float yDistToWater;
    std::uint16_t bgCheckFlags;
    std::int16_t yawTowardsPlayer;
    float xyzDistToPlayerSq;
    float xzDistToPlayer;
    float yDistToPlayer;
    CollisionCheckInfo colChkInfo;
    ActorShape shape;
    Vec3f projectedPos;
    float projectedW;
    float uncullZoneForward;
    float uncullZoneScale;
    float uncullZoneDownward;
    Vec3f prevPos;
    std::uint8_t isTargeted;
    std::uint8_t targetPriority;
    std::uint16_t textId;
    std::uint16_t freezeTimer;
    std::uint16_t colorFilterParams;
    std::uint8_t colorFilterTimer;
    std::uint8_t isDrawn;
    std::uint8_t dropFlag;
    std::uint8_t naviEnemyId;
    CoopActor* parent;
    CoopActor* child;
    CoopActor* prev;
    CoopActor* next;
    void* init;
    void* destroy;
    void (*update)(CoopActor*, void* play);
    void* draw;
    void* reset;
};

static_assert(offsetof(CoopActor, world) == 0x24, "CoopActor::world offset mismatch");
static_assert(offsetof(CoopActor, yawTowardsPlayer) == 0x96, "CoopActor::yawTowardsPlayer offset mismatch");
static_assert(offsetof(CoopActor, xzDistToPlayer) == 0x9C, "CoopActor::xzDistToPlayer offset mismatch");

constexpr std::uint8_t kActorCatPlayer = 2;
constexpr std::uint8_t kActorCatEnemy = 5;
constexpr std::uint8_t kActorCatBoss = 9;
constexpr std::int16_t kActorIdEnZf = 0x0090;
constexpr std::int16_t kActorIdBossGoma = 0x0028;
constexpr std::int16_t kActorIdBossDodongo = 0x0027;
constexpr std::int16_t kActorIdBossVa = 0x00BA;
constexpr std::int16_t kActorIdBossGanondorf = 0x0052;
constexpr std::int16_t kActorIdBossFd = 0x0096;
constexpr std::int16_t kActorIdBossFd2 = 0x00A2;
constexpr std::int16_t kActorIdBossMo = 0x00C4;
constexpr std::int16_t kActorIdBossSst = 0x00E9;
constexpr std::int16_t kActorIdBossTw = 0x00DC;
constexpr std::int16_t kActorIdBossGanon = 0x00E8;
constexpr std::int16_t kActorIdBossGanon2 = 0x017A;

struct ActorListEntry {
    std::int32_t length;
    CoopActor* head;
};

struct CoopActorContext {
    std::uint8_t freezeFlashTimer;
    std::uint8_t unk_01;
    std::uint8_t unk_02;
    std::uint8_t lensActive;
    std::uint8_t unk_04[4];
    std::uint8_t total;
    ActorListEntry actorLists[12];
};

static_assert(sizeof(ActorListEntry) == 16, "ActorListEntry size mismatch");
static_assert(offsetof(CoopActorContext, actorLists) == 0x10, "CoopActorContext::actorLists offset mismatch");

} // namespace coop::game
