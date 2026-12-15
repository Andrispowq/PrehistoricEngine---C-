#pragma once

#include "prehistoric/core/node/component/physics/WorldComponents.h"
#include "prehistoric/core/node/movement/FirstPersonControl.h"

#include <cmath>
#include <iostream>

namespace FPS
{
    // Use the real level colliders, but isolate moving bodies from the rendered scene.
    inline void CheckFoundry(Prehistoric::GameObject& scene)
    {
        using namespace Prehistoric;
        GameObject root;
        for (auto* object : scene.getAllChildren())
        {
            auto* collider = object->GetComponent<BodyCollider>();
            if (!collider) continue;
            auto* copy = new GameObject();
            copy->getWorldTransform() = object->getWorldTransform();
            copy->AddComponent(BodyCollider::Name, collider->Clone().release());
            root.AddChild(object->getName(), copy);
        }
        auto* spawn = new GameObject();
        auto* entry = static_cast<GameObject*>(scene.getChild("Entry"));
        spawn->AddComponent(PlayerSpawn::Name, entry->GetComponent<PlayerSpawn>()->Clone().release());
        root.AddChild("Spawn", spawn);

        bool passed = true;
        auto check = [&](bool ok, const char* name, Vector3f p)
        {
            if (ok) return;
            passed = false;
            std::cerr << name << " failed at " << p.x << ", " << p.y << ", " << p.z << std::endl;
        };
        auto* ball = static_cast<GameObject*>(root.getChild("Ball 2"));
        auto* material = ball ? ball->GetComponent<BodyCollider>() : nullptr;
        check(material && material->sphere && material->dynamic && material->mass == 3 &&
              material->restitution == 0.8f && material->friction == 0.4f, "sphere properties", {});
        Vector3f reference;
        for (int fps : {30, 60, 120})
        {
            const float dt = 1.0f / fps;
            const Vector3f forward(0, 0, -1), right(1, 0, 0);
            std::unique_ptr<FirstPersonControl> controller;
            auto start = [&](float x, float z)
            {
                spawn->SetPosition({x, 0.04f, z});
                controller = std::make_unique<FirstPersonControl>(root);
                for (int i = 0; i < fps / 2; ++i) controller->Advance(dt, {}, false, false, false);
            };
            auto move = [&](Vector3f dir, int frames, bool crouch = false, bool jump = false, bool walk = false)
            {
                for (int i = 0; i < frames; ++i)
                    controller->Advance(dt, dir, walk, crouch, jump && i == 0);
                return controller->World().Feet();
            };
            start(-12, 0);
            float maxRise = 0;
            Vector3f p;
            for (int i = 0; i < 12 * fps / 5; ++i)
            {
                const float y = controller->World().Eye().y;
                p = move(forward, 1);
                maxRise = std::max(maxRise, controller->World().Eye().y - y);
            }
            check(maxRise < 0.2f, "smoothed stair camera", p);
            check(p.y > 2.95f && p.z < -8.5f, "stairs", p);
            p = move(right, 4 * fps);
            check(p.x > 8 && p.y > 2.95f, "catwalk", p);
            if (fps == 30) reference = p;
            else check((p - reference).length() < 0.01f, "frame-rate independence", p);
            spawn->SetPosition({-12, 3.04f, -10});
            controller = std::make_unique<FirstPersonControl>(root);
            p = move({0, 0, 1}, 2 * fps);
            check(std::abs(p.y) < 0.04f && p.z > -1, "stair descent", p);
            start(12, 5);
            p = move(forward, 3 * fps);
            check(p.y > 2.95f && p.z < -8, "access ramp", p);
            start(30, 7);
            p = move(forward, 2 * fps);
            check(p.y > 2.95f && p.z < 0, "walkable incline", p);
            start(-30, 7);
            p = move(forward, 2 * fps);
            check(p.y < 0.4f && p.z > 5.5f, "steep ramp", p);
            spawn->SetPosition({-30, 2.3f, 5});
            controller = std::make_unique<FirstPersonControl>(root);
            p = move({}, fps);
            check(p.z > 6 && p.y < 0.4f, "steep slide", p);
            start(-20, 25);
            p = move(forward, 4 * fps / 3);
            check(p.y > 1.2f && p.z < 21, "variable steps", p);
            start(10, 22);
            p = move(forward, fps);
            check(p.z > 21, "standing duct clearance", p);
            move(forward, fps, true);
            p = move(forward, fps);
            check(controller->World().Crouched() && p.z > 17 && p.z < 19 && controller->World().Eye().y < 1.35f,
                  "blocked uncrouch and speed", p);
            p = move(forward, 2 * fps);
            check(!controller->World().Crouched() && p.z < 15, "stand after duct", p);
            start(20, 26);
            p = move(forward, 2 * fps);
            check(p.z > 18 && p.z < 18.5f, "narrow lane", p);
            p = move(right, 2 * fps);
            check(p.x > 23 && p.x < 24.5f, "thin partition", p);
            start(-12, 29.5f);
            move(forward, fps / 5);
            p = move(forward, fps / 2, false, true);
            check(p.y > 0.95f && p.z < 26.5f, "jump over platform lip", p);
            p = move({}, fps / 2);
            check(controller->World().Grounded() && std::abs(p.y - 0.75f) < 0.05f, "platform landing", p);
            start(0, 29);
            const auto takeoff = move(forward, fps / 5);
            p = move({}, fps / 2, false, true);
            check(p.y > 1 && std::abs(takeoff.z - p.z - 2.75f) < 0.02f, "airborne momentum", p);
            start(0, 29);
            p = move(forward, fps, false, false, true);
            check(p.z > 26.3f && p.z < 26.7f, "walk speed", p);
            p = move({}, fps / 2);
            check(controller->World().Velocity().z == 0, "braking", p);
            std::cout << "Foundry traversal at " << fps << " FPS" << std::endl;
        }
        if (!passed) throw std::runtime_error("Foundry traversal failed");
    }
}
