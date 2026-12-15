#pragma once

#include "prehistoric/core/node/component/Component.h"

namespace Prehistoric
{
    class BodyCollider final : public Component
    {
    public:
        static constexpr const char* Name = "BodyCollider";
        static constexpr const char* Box = "BoxCollider";
        static constexpr const char* Sphere = "SphereCollider";
        static ComponentType getStaticComponentType() { return ComponentType::BodyCollider; }
        BodyCollider() { type = getStaticComponentType(); }
        std::unique_ptr<Component> Clone() const override { return std::make_unique<BodyCollider>(*this); }

        // Half extents in local space, matching the engine cube.
        Vector3f halfExtent{1, 1, 1};
        bool sphere = false;
        bool dynamic = false;
        float radius = 1.0f;
        float mass = 10.0f;
        float friction = 0.4f;
        float restitution = 0.0f;

        float WorldRadius(const Vector3f& scale) const
        {
            return radius * std::max({std::abs(scale.x), std::abs(scale.y), std::abs(scale.z)});
        }
    };

    struct MovementSettings
    {
        float run = 5.5f, walk = 2.6f, crouch = 1.8f;
        float acceleration = 36, braking = 45, friction = 8, airControl = 6;
        float jump = 4.8f, stepHeight = 0.28f, slope = 45, smoothing = 18;

        struct Field
        {
            const char* key;
            const char* label;
            float MovementSettings::*value;
            float minimum, maximum;
        };
    };

    inline constexpr MovementSettings::Field movementFields[] = {
        {"run_speed", "Run (m/s)", &MovementSettings::run, 0.1f, 20},
        {"walk_speed", "Walk (m/s)", &MovementSettings::walk, 0.1f, 20},
        {"crouch_speed", "Crouch (m/s)", &MovementSettings::crouch, 0.1f, 20},
        {"acceleration", "Acceleration", &MovementSettings::acceleration, 1, 150},
        {"braking", "Braking", &MovementSettings::braking, 1, 150},
        {"friction", "Ground friction", &MovementSettings::friction, 0, 40},
        {"air_control", "Air control", &MovementSettings::airControl, 0, 50},
        {"jump_speed", "Jump speed (m/s)", &MovementSettings::jump, 0, 12},
        {"step_height", "Step height (m)", &MovementSettings::stepHeight, 0.01f, 0.6f},
        {"slope_angle", "Max slope (deg)", &MovementSettings::slope, 1, 80},
        {"smoothing", "Eye smoothing rate", &MovementSettings::smoothing, 4, 80}
    };

    class PlayerSpawn final : public Component
    {
    public:
        static constexpr const char* Name = "PlayerSpawn";
        static ComponentType getStaticComponentType() { return ComponentType::PlayerSpawn; }
        MovementSettings movement;
        bool firstPerson = false;
        Vector3f modelOffset{0.18f, -0.16f, -0.46f};
        float modelFov = 58;
        float motion = 1;
        PlayerSpawn() { type = getStaticComponentType(); }
        std::unique_ptr<Component> Clone() const override { return std::make_unique<PlayerSpawn>(*this); }
    };
}
