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
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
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
            constexpr float radius = CharacterWorld::Radius;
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
        JPH::RefConst<JPH::Shape> standing = Capsule(Height), low = Capsule(LowHeight);
        JPH::Ref<JPH::CharacterVirtual> character;
        std::vector<std::pair<JPH::BodyID, GameObject*>> moving;
        float yaw = 0;
        MovementSettings tuning;
        PlayerSpawn* profile = nullptr;
        JPH::CharacterVirtual::ExtendedUpdateSettings traversal;
        float eye = Height - 0.15f;
        float stepOffset = 0;
        Vector3f measuredVelocity{};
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
                if (auto* body = object->GetComponent<BodyCollider>()) AddBody(*object, *body);
            }
            if (!spawn) throw std::runtime_error("Missing player spawn");
            system.OptimizeBroadPhase();
            const auto& transform = spawn->getWorldTransform();
            yaw = JPH::DegreesToRadians(transform.getRotation().y);
            profile = spawn->GetComponent<PlayerSpawn>();
            tuning = profile->movement;
            traversal.mWalkStairsStepUp = JPH::Vec3(0, tuning.stepHeight, 0);
            traversal.mStickToFloorStepDown = JPH::Vec3(0, -tuning.stepHeight, 0);
            JPH::CharacterVirtualSettings settings;
            settings.mShape = standing;
            settings.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -Radius);
            settings.mMaxSlopeAngle = JPH::DegreesToRadians(tuning.slope);
            character = new JPH::CharacterVirtual(&settings, ToJolt(transform.getPosition()),
                                                   JPH::Quat::sIdentity(), &system);
        }

        void AddBody(GameObject& object, const BodyCollider& collider)
        {
            const auto& transform = object.getWorldTransform();
            const auto scale = transform.getScaling();
            const auto size = ToJolt(scale).Abs() * ToJolt(collider.halfExtent);
            const float radius = collider.WorldRadius(scale);
            const float smallest = collider.sphere ? radius : size.ReduceMin();
            const float largest = collider.sphere ? radius : size.ReduceMax();
            if (!(smallest >= 0.001f && largest <= 10000 && collider.mass >= 0.01f && collider.mass <= 10000 &&
                  collider.friction >= 0 && collider.friction <= 2 && collider.restitution >= 0 && collider.restitution <= 1))
                throw std::runtime_error("Invalid collider dimensions or material on " + object.getName());

            JPH::RefConst<JPH::Shape> shape;
            if (collider.sphere) shape = new JPH::SphereShape(radius);
            else shape = new JPH::BoxShape(size, 0);
            JPH::BodyCreationSettings body(shape, ToJolt(transform.getPosition()), BodyRotation(transform.getRotation()),
                collider.dynamic ? JPH::EMotionType::Dynamic : JPH::EMotionType::Static,
                collider.dynamic ? movingLayer : fixedLayer);
            body.mFriction = collider.friction;
            body.mRestitution = collider.restitution;
            if (collider.dynamic)
            {
                body.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
                body.mMassPropertiesOverride.mMass = collider.mass;
            }
            auto id = system.GetBodyInterface().CreateAndAddBody(body,
                collider.dynamic ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
            if (id.IsInvalid()) throw std::runtime_error("Physics body capacity exceeded");
            if (collider.dynamic) moving.emplace_back(id, &object);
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
        return Feet() + Vector3f(0, simulation->eye + simulation->stepOffset, 0);
    }

    Vector3f CharacterWorld::Feet() const { return FromJolt(simulation->character->GetPosition()); }
    Vector3f CharacterWorld::Velocity() const { return simulation->measuredVelocity; }
    bool CharacterWorld::Grounded() const
    {
        return simulation->character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
    }
    bool CharacterWorld::Crouched() const { return simulation->crouched; }
    PlayerSpawn& CharacterWorld::Spawn() const { return *simulation->profile; }
    const MovementSettings& CharacterWorld::Tuning() const { return simulation->tuning; }

    float CharacterWorld::SpawnYaw() const { return simulation->yaw; }

    void CharacterWorld::Step(float seconds, const Vector3f& desiredVelocity, bool jump, bool crouch)
    {
        if (!(seconds > 0)) return;
        auto& world = *simulation;
        auto& player = *world.character;
        auto broad = world.system.GetDefaultBroadPhaseLayerFilter(movingLayer);
        auto objects = world.system.GetDefaultLayerFilter(movingLayer);
        if (world.crouched != crouch &&
            player.SetShape(crouch ? world.low : world.standing, 0.02f, broad, objects, {}, {}, world.memory))
            world.crouched = crouch;
        const auto& settings = world.tuning;
        const float decay = std::exp(-seconds * settings.smoothing);
        const float targetEye = (world.crouched ? LowHeight : Height) - 0.15f;
        world.eye = targetEye + (world.eye - targetEye) * decay;
        const auto gravity = world.system.GetGravity();
        const auto velocity = player.GetLinearVelocity();
        const bool grounded = Grounded();
        auto horizontal = velocity;
        horizontal.SetY(0);
        auto desired = ToJolt(desiredVelocity);
        // A low ceiling can keep the capsule crouched after the key is released.
        if (world.crouched && desired.LengthSq() > settings.crouch * settings.crouch)
            desired = desired.Normalized() * settings.crouch;
        // Ground drag applies while coasting. Airborne input steers without braking on release.
        const bool onFloor = grounded && !jump;
        if (onFloor && desired.IsNearZero())
            horizontal *= std::max(0.0f, 1.0f - seconds * settings.friction);
        if (onFloor || !desired.IsNearZero())
        {
            const auto change = desired - horizontal;
            const float groundRate = horizontal.Dot(change) < 0 ? settings.braking : settings.acceleration;
            const float rate = onFloor ? groundRate : settings.airControl;
            horizontal += change.NormalizedOr(JPH::Vec3::sZero()) * std::min(change.Length(), seconds * rate);
        }

        const auto before = player.GetPosition();
        if (world.crouched && grounded && horizontal.LengthSq() > settings.crouch * settings.crouch)
            horizontal = horizontal.Normalized() * settings.crouch;
        const float vertical = grounded ? (jump ? settings.jump : 0.0f) : velocity.GetY();
        player.SetLinearVelocity(horizontal + JPH::Vec3(0, vertical, 0) + gravity * seconds);
        player.ExtendedUpdate(seconds, gravity, world.traversal, broad, objects, {}, {}, world.memory);

        world.measuredVelocity = FromJolt((player.GetPosition() - before) / seconds);
        // Absorb step changes at the eye only. Keep the physical feet on the floor.
        if (grounded && Grounded() && !jump)
            world.stepOffset += before.GetY() - player.GetPosition().GetY();
        world.stepOffset = std::clamp(world.stepOffset * decay, -settings.stepHeight, settings.stepHeight);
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
