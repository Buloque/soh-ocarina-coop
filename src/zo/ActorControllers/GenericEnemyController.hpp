#ifndef GENERICENEMYCONTROLLERH
#define GENERICENEMYCONTROLLERH

#include "../AbstractActorController.hpp"

namespace ZeldaOnline {

// Fallback Hyper-Sync controller for any ACTORCAT_ENEMY or ACTORCAT_BOSS actor
// that does not have a specialized controller in ActorControllerFactory.
class GenericEnemyController : public AbstractActorController {
  public:
    using AbstractActorController::AbstractActorController;

    void BuildCustomProperties(ByteStream& out) override {
        if (m_actor != nullptr) {
            PackProperty(PROP_WORLD_ROT,
                         ByteStream() << PackedInt2(m_actor->world.rot.x) << PackedInt2(m_actor->world.rot.y)
                                      << PackedInt2(m_actor->world.rot.z),
                         out);
            PackProperty(PROP_FLAGS, PackedUInt4(m_actor->flags), out);
        }
    }

    bool ApplyCustomProperty(unsigned int propertyID, ByteStream& packet, unsigned int propLen) override {
        (void)propLen;
        if (propertyID == PROP_WORLD_ROT && m_actor != nullptr) {
            m_actor->world.rot.x = static_cast<s16>(packet.Read<PackedInt2>().value());
            m_actor->world.rot.y = static_cast<s16>(packet.Read<PackedInt2>().value());
            m_actor->world.rot.z = static_cast<s16>(packet.Read<PackedInt2>().value());
            return true;
        }
        if (propertyID == PROP_FLAGS && m_actor != nullptr) {
            m_actor->flags = packet.Read<PackedUInt4>().value();
            return true;
        }
        return false;
    }
};

} // namespace ZeldaOnline

#endif
