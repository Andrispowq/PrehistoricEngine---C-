#pragma once

#include "prehistoric/core/node/component/Component.h"

namespace Prehistoric
{
    class BoxCollider final : public Component
    {
    public:
        static constexpr const char* Name = "BoxCollider";
        static ComponentType getStaticComponentType() { return ComponentType::BoxCollider; }
        BoxCollider() { type = getStaticComponentType(); }
        std::unique_ptr<Component> Clone() const override { return std::make_unique<BoxCollider>(*this); }

        // Half extents in local space, matching the engine cube.
        Vector3f halfExtent{1, 1, 1};
        bool dynamic = false;
    };

    class PlayerSpawn final : public Component
    {
    public:
        static constexpr const char* Name = "PlayerSpawn";
        static ComponentType getStaticComponentType() { return ComponentType::PlayerSpawn; }
        PlayerSpawn() { type = getStaticComponentType(); }
        std::unique_ptr<Component> Clone() const override { return std::make_unique<PlayerSpawn>(*this); }
    };
}
