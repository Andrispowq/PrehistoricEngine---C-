#pragma once

#include <memory>
#include "prehistoric/core/util/math/Math.h"

namespace Prehistoric
{
    class GameObject;
    struct MovementSettings;
    class PlayerSpawn;

    // The scene owns the objects. Destroy the simulation before replacing its scene.
    class CharacterWorld
    {
    public:
        explicit CharacterWorld(GameObject& root);
        ~CharacterWorld();

        void Step(float seconds, const Vector3f& desiredVelocity, bool jump, bool crouch);
        Vector3f Eye() const;
        Vector3f Feet() const;
        Vector3f Velocity() const;
        bool Grounded() const;
        bool Crouched() const;
        PlayerSpawn& Spawn() const;
        const MovementSettings& Tuning() const;
        static constexpr float Radius = 0.32f, Height = 1.8f, LowHeight = 1.15f;
        float SpawnYaw() const;

    private:
        struct Simulation;
        std::unique_ptr<Simulation> simulation;
    };
}
