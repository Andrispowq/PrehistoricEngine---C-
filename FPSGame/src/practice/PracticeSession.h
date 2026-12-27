#pragma once

#include "prehistoric/core/engines/OneShotPool.h"
#include "prehistoric/core/engines/CharacterWorld.h"
#include "prehistoric/core/node/component/ImpactSurface.h"
#include "prehistoric/core/node/component/physics/WorldComponents.h"
#include "prehistoric/common/rendering/PresentationFrame.h"
#include <random>

namespace Prehistoric { class Scene; struct RaycastHit; class RenderingEngine; }

namespace FPS
{
    struct ShootingController
    {
        enum class Event { None, Fire, Empty, Recharge, Charge, Ready };
        static constexpr int capacity = 12;
        static constexpr float duration = 1.1f;
        int ammo = capacity, hits = 0;
        // Avoid losing a tick to rounding when the reload ends on a step boundary.
        double reload = 0;
        float flash = 0, empty = 0, confirm = 0;

        Event Advance(float dt, bool fire, bool refill);
    };

    struct ViewModel
    {
        float age = 0, stride = 0, speed = 0, crouch = 0, lift = 0, landing = 0;
        float swayX = 0, swayY = 0;
        Prehistoric::Vector3f lastLook;
        void Draw(Prehistoric::PresentationFrame& frame, const Prehistoric::PlayerSpawn& spawn,
                  const ShootingController& state, const Prehistoric::Camera& camera,
                  const Prehistoric::CharacterWorld& world, float dt, float intensity);
    };

    class PracticeSession
    {
    public:
        static void CheckResources();

        explicit PracticeSession(Prehistoric::PlayerSpawn& spawn, bool editor = false);
        void Update(Prehistoric::Scene& scene, Prehistoric::RenderingEngine& rendering,
                    Prehistoric::CharacterWorld& world, float dt);
        void DrawHUD(float x, float y, bool debug) const;
        ShootingController shooting;
        Prehistoric::OneShotPool sounds;
        float master = .8f, motion = 1;
        std::array<float, 3> mix{.85f, .65f, .7f};

    private:
        using Vec = Prehistoric::Vector3f;
        struct Particle
        {
            Vec position, velocity, colour;
            float time = 0, life = 0, size = 0;
            bool glow = false;
        };
        struct Mark
        {
            Prehistoric::GameObject* owner = nullptr;
            Prehistoric::Matrix4f local;
            float time = 0, fade = 0, pulse = 0, pattern = 0, seed = 0;
        };
        enum Cue { Pulse, Empty, Lift, Charge, Lock, Confirm, Land, Step, Surface };
        std::array<ALuint, Surface + std::size(Prehistoric::surfaceNames)> cues{};
        Prehistoric::PlayerSpawn& profile;
        ViewModel model;
        std::mt19937 random{303};
        float Noise();
        std::array<Particle, 256> particles{};
        std::array<Mark, 64> marks{};
        size_t nextParticle = 0, nextMark = 0, active = 0, draws = 0;
        bool started = false, grounded = false;
        float distance = 0, fall = 0;
        std::string lastSurface = "-";

        void Impact(const Prehistoric::RaycastHit& hit);
        void Effects(Prehistoric::PresentationFrame& frame, const Prehistoric::Camera& camera, float dt);
    };
}
