#include "AbiSideTables.hpp"
#include <unordered_map>

namespace {
std::unordered_map<const Actor*, void*>& ControllerMap() {
    static std::unordered_map<const Actor*, void*> sMap;
    return sMap;
}
std::unordered_map<const Actor*, uint32_t>& LocalIdMap() {
    static std::unordered_map<const Actor*, uint32_t> sIds;
    return sIds;
}
} // namespace

extern "C" void* ZO_GetActorController(const Actor* actor) {
    if (actor == nullptr) {
        return nullptr;
    }
    auto& m = ControllerMap();
    if (m.empty()) {
        return nullptr;
    }
    auto it = m.find(actor);
    return it != m.end() ? it->second : nullptr;
}

extern "C" void ZO_SetActorController(Actor* actor, void* controller) {
    if (actor == nullptr) {
        return;
    }
    if (controller == nullptr) {
        ControllerMap().erase(actor);
    } else {
        ControllerMap()[actor] = controller;
    }
}

extern "C" void ZO_ClearActorController(const Actor* actor) {
    if (actor == nullptr) {
        return;
    }
    ControllerMap().erase(actor);
    LocalIdMap().erase(actor);
}

extern "C" void ZO_ClearAllActorControllers(void) {
    ControllerMap().clear();
    LocalIdMap().clear();
}

extern "C" uint32_t ZO_GetActorLocalId(const Actor* actor) {
    if (actor == nullptr) {
        return 0;
    }
    auto& m = LocalIdMap();
    if (m.empty()) {
        return 0;
    }
    auto it = m.find(actor);
    return it != m.end() ? it->second : 0;
}

extern "C" void ZO_SetActorLocalId(Actor* actor, uint32_t localId) {
    if (actor == nullptr) {
        return;
    }
    if (localId == 0) {
        LocalIdMap().erase(actor);
    } else {
        LocalIdMap()[actor] = localId;
    }
}
