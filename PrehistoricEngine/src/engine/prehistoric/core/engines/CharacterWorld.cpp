#include "Includes.hpp"
#include "CharacterWorld.h"
#include "prehistoric/core/node/GameObject.h"
#include "prehistoric/core/node/component/physics/WorldComponents.h"

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceTable.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterTable.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>

namespace Prehistoric
{
    namespace
    {
        struct JoltRuntime
        {
            JoltRuntime()
            {
                JPH::RegisterDefaultAllocator();
                JPH::Factory::sInstance = new JPH::Factory();
                JPH::RegisterTypes();
            }

            ~JoltRuntime()
            {
                JPH::UnregisterTypes();
                delete JPH::Factory::sInstance;
                JPH::Factory::sInstance = nullptr;
            }
        };

        constexpr JPH::ObjectLayer fixedLayer = 0, movingLayer = 1;
        JPH::Vec3 ToJolt(const Vector3f& v) { return {v.x, v.y, v.z}; }
        Vector3f FromJolt(JPH::Vec3 v) { return {v.GetX(), v.GetY(), v.GetZ()}; }

        // Jolt Euler angles compose Z Y X. Match Matrix4f::Rotation in both engine math paths.
        JPH::Quat BodyRotation(const Vector3f& degrees)
        {
            const auto v = ToJolt(degrees) * JPH::DegreesToRadians(1.0f);
#if defined(PR_FAST_MATH)
            // X Y Z is the inverse of Z Y X with negated angles.
            return JPH::Quat::sEulerAngles(-v).Conjugated();
#else
            // Swap X and Y in both spaces for the scalar Y X Z convention.
            const auto q = JPH::Quat::sEulerAngles({v.GetY(), v.GetX(), v.GetZ()});
            return {q.GetY(), q.GetX(), q.GetZ(), q.GetW()};
#endif
        }

        Vector3f SceneRotation(JPH::Quat q)
        {
#if defined(PR_FAST_MATH)
            const auto v = -q.Conjugated().GetEulerAngles();
#else
            const auto yxz = JPH::Quat(q.GetY(), q.GetX(), q.GetZ(), q.GetW()).GetEulerAngles();
            const auto v = JPH::Vec3(yxz.GetY(), yxz.GetX(), yxz.GetZ());
#endif
            return FromJolt(v) * JPH::RadiansToDegrees(1.0f);
        }

        JPH::RefConst<JPH::Shape> Capsule(float height)
        {
            constexpr float radius = 0.32f;
            return new JPH::RotatedTranslatedShape(JPH::Vec3(0, height / 2, 0), JPH::Quat::sIdentity(),
                                                    new JPH::CapsuleShape(height / 2 - radius, radius));
        }
    }

    struct CharacterWorld::Simulation
    {
        JPH::TempAllocatorImpl memory{8 * 1024 * 1024};
        JPH::JobSystemSingleThreaded jobs{JPH::cMaxPhysicsJobs};
        JPH::BroadPhaseLayerInterfaceTable layers{2, 2};
        JPH::ObjectLayerPairFilterTable pairs{2};
        std::unique_ptr<JPH::ObjectVsBroadPhaseLayerFilterTable> broadFilter;
        JPH::PhysicsSystem system;
        JPH::RefConst<JPH::Shape> standing = Capsule(1.8f), low = Capsule(1.15f);
        JPH::Ref<JPH::CharacterVirtual> character;
        std::vector<std::pair<JPH::BodyID, GameObject*>> moving;
        float yaw = 0;
        float eye = 1.65f;
        bool crouched = false;

        explicit Simulation(GameObject& root)
        {
            layers.MapObjectToBroadPhaseLayer(fixedLayer, JPH::BroadPhaseLayer(0));
            layers.MapObjectToBroadPhaseLayer(movingLayer, JPH::BroadPhaseLayer(1));
            pairs.EnableCollision(fixedLayer, movingLayer);
            pairs.EnableCollision(movingLayer, movingLayer);
            broadFilter = std::make_unique<JPH::ObjectVsBroadPhaseLayerFilterTable>(layers, 2, pairs, 2);
            system.Init(4096, 0, 8192, 4096, layers, *broadFilter, pairs);
            GameObject* spawn = nullptr;
            for (auto* object : root.getAllChildren())
            {
                auto* node = static_cast<Node*>(object);
                while (node && node->isEnabled()) node = node->getParent();
                if (node) continue;
                if (object->HasComponent<PlayerSpawn>())
                {
                    if (spawn) throw std::runtime_error("Multiple player spawns");
                    spawn = object;
                }
                if (auto* box = object->GetComponent<BoxCollider>()) AddBox(*object, *box);
            }
            if (!spawn) throw std::runtime_error("Missing player spawn");
            system.OptimizeBroadPhase();
            const auto& transform = spawn->getWorldTransform();
            yaw = JPH::DegreesToRadians(transform.getRotation().y);
            JPH::CharacterVirtualSettings settings;
            settings.mShape = standing;
            settings.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -0.32f);
            settings.mMaxSlopeAngle = JPH::DegreesToRadians(45.0f);
            character = new JPH::CharacterVirtual(&settings, ToJolt(transform.getPosition()),
                                                   JPH::Quat::sIdentity(), &system);
        }

        void AddBox(GameObject& object, const BoxCollider& box)
        {
            const auto& transform = object.getWorldTransform();
            auto size = ToJolt(transform.getScaling()).Abs() * ToJolt(box.halfExtent);
            if (!(size.ReduceMin() >= 0.001f) || !std::isfinite(size.ReduceMax()))
                throw std::runtime_error("Invalid collider size on " + object.getName());
            JPH::BodyCreationSettings body(new JPH::BoxShape(size, 0), ToJolt(transform.getPosition()),
                BodyRotation(transform.getRotation()), box.dynamic ? JPH::EMotionType::Dynamic : JPH::EMotionType::Static,
                box.dynamic ? movingLayer : fixedLayer);
            auto id = system.GetBodyInterface().CreateAndAddBody(body,
                box.dynamic ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
            if (id.IsInvalid()) throw std::runtime_error("Physics body capacity exceeded");
            if (box.dynamic) moving.emplace_back(id, &object);
        }
    };

    CharacterWorld::CharacterWorld(GameObject& root)
    {
        static JoltRuntime runtime;
        simulation = std::make_unique<Simulation>(root);
    }

    CharacterWorld::~CharacterWorld() = default;

    Vector3f CharacterWorld::Eye() const
    {
        return FromJolt(simulation->character->GetPosition()) + Vector3f(0, simulation->eye, 0);
    }

    float CharacterWorld::SpawnYaw() const { return simulation->yaw; }

    void CharacterWorld::Step(float seconds, const Vector3f& desiredVelocity, bool jump, bool crouch)
    {
        auto& world = *simulation;
        auto& player = *world.character;
        auto broad = world.system.GetDefaultBroadPhaseLayerFilter(movingLayer);
        auto objects = world.system.GetDefaultLayerFilter(movingLayer);
        if (world.crouched != crouch &&
            player.SetShape(crouch ? world.low : world.standing, 0.02f, broad, objects, {}, {}, world.memory))
            world.crouched = crouch;
        world.eye += ((world.crouched ? 1.0f : 1.65f) - world.eye) * std::min(1.0f, seconds * 18);
        const auto gravity = world.system.GetGravity();
        const auto velocity = player.GetLinearVelocity();
        const bool grounded = player.GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
        auto horizontal = velocity;
        horizontal.SetY(0);
        auto change = ToJolt(desiredVelocity) - horizontal;
        horizontal += change.NormalizedOr(JPH::Vec3::sZero()) * std::min(change.Length(), seconds * (grounded ? 36.0f : 6.0f));
        float vertical = grounded ? (jump ? 4.8f : 0.0f) : velocity.GetY();
        player.SetLinearVelocity(horizontal + JPH::Vec3(0, vertical, 0) + gravity * seconds);
        player.ExtendedUpdate(seconds, gravity, {}, broad, objects, {}, {}, world.memory);
        if (world.system.Update(seconds, 1, &world.memory, &world.jobs) != JPH::EPhysicsUpdateError::None)
            throw std::runtime_error("Physics simulation exceeded contact capacity");
        for (auto& [id, object] : world.moving)
        {
            auto& bodies = world.system.GetBodyInterface();
            object->SetPosition(FromJolt(bodies.GetPosition(id)));
            object->SetRotation(SceneRotation(bodies.GetRotation(id)));
        }
    }
}
