#pragma once

#include <memory>
#include "prehistoric/core/util/math/Math.h"

namespace Prehistoric
{
    class GameObject;

    // The scene owns the objects. Destroy the simulation before replacing its scene.
    class CharacterWorld
    {
    public:
        explicit CharacterWorld(GameObject& root);
        ~CharacterWorld();

        void Step(float seconds, const Vector3f& desiredVelocity, bool jump, bool crouch);
        Vector3f Eye() const;
        float SpawnYaw() const;

    private:
        struct Simulation;
        std::unique_ptr<Simulation> simulation;
    };
}
