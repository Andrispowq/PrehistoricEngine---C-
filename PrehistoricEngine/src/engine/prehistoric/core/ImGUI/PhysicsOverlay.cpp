#include "Includes.hpp"
#include "PhysicsOverlay.h"
#include "prehistoric/application/Application.h"
#include "prehistoric/core/engines/CharacterWorld.h"
#include "prehistoric/core/node/component/physics/WorldComponents.h"

namespace Prehistoric
{
    void DrawPhysicsOverlay(GameObject& root, const Camera& camera, ImVec2 origin, ImVec2 size,
                            const CharacterWorld* player)
    {
        auto* draw = player ? ImGui::GetForegroundDrawList(ImGui::GetMainViewport()) : ImGui::GetWindowDrawList();
        draw->PushClipRect(origin, {origin.x + size.x, origin.y + size.y}, true);
        const auto& view = camera.getViewProjectionMatrix();
        const float flip = __FrameworkConfig.api == Vulkan ? 1.0f : -1.0f;
        const auto screen = [&](const Vector4f& point)
        {
            return ImVec2(origin.x + (1 + point.x / point.w) * size.x * 0.5f,
                          origin.y + (1 + flip * point.y / point.w) * size.y * 0.5f);
        };
        auto line = [&](Vector3f from, Vector3f to, ImU32 colour)
        {
            auto a = view * Vector4f(from, 1);
            auto b = view * Vector4f(to, 1);
            if (a.w > b.w) std::swap(a, b);
            const float nearPlane = __EngineConfig.rendererNearPlane;
            if (b.w <= nearPlane) return;
            if (a.w < nearPlane) a = a + (b - a) * ((nearPlane - a.w) / (b.w - a.w));
            draw->AddLine(screen(a), screen(b), colour, 1.5f);
        };
        constexpr auto capsule = IM_COL32(97, 255, 132, 255);
        auto ring = [&](Vector3f center, Vector3f u, Vector3f v, ImU32 colour, bool half = false)
        {
            auto last = center + u;
            for (int i = 1; i <= (half ? 16 : 32); ++i)
            {
                const float angle = float(PI) * i / 16;
                auto next = center + u * std::cos(angle) + v * std::sin(angle);
                line(last, next, colour);
                last = next;
            }
        };
        for (auto* object : root.getAllChildren())
        {
            Node* node = object;
            while (node && node->isEnabled()) node = node->getParent();
            if (node) continue;
            const auto& transform = object->getWorldTransform();
            const auto p = transform.getPosition();
            if (object->HasComponent<PlayerSpawn>())
            {
                const float r = CharacterWorld::Radius;
                const auto bottom = p + Vector3f(0, r, 0);
                const auto top = p + Vector3f(0, CharacterWorld::Height - r, 0);
                for (auto axis : {Vector3f(r, 0, 0), Vector3f(0, 0, r)})
                {
                    ring(bottom, axis, {0, -r, 0}, capsule, true);
                    ring(top, axis, {0, r, 0}, capsule, true);
                    line(bottom + axis, top + axis, capsule);
                    line(bottom - axis, top - axis, capsule);
                }
            }
            const auto* body = object->GetComponent<BodyCollider>();
            if (!body) continue;
            const auto colour = body->dynamic ? IM_COL32(255, 187, 56, 240) : IM_COL32(70, 207, 255, 160);
            if (body->sphere)
            {
                const float radius = body->WorldRadius(transform.getScaling());
                Vector3f x(radius, 0, 0), y(0, radius, 0), z(0, 0, radius);
                ring(p, x, y, colour);
                ring(p, x, z, colour);
                ring(p, y, z, colour);
                continue;
            }
            Vector3f corners[8];
            for (int i = 0; i < 8; ++i)
            {
                const Vector3f sign(i & 1 ? 1 : -1, i & 2 ? 1 : -1, i & 4 ? 1 : -1);
                corners[i] = (transform.getTransformationMatrix() * Vector4f(body->halfExtent * sign, 1)).xyz();
                for (int bit : {1, 2, 4})
                    if (i & bit) line(corners[i], corners[i ^ bit], colour);
            }
        }
        if (player)
        {
            const auto p = player->Feet();
            const auto v = player->Velocity();
            char info[192];
            std::snprintf(info, sizeof(info), "%s   %s\nFeet    %6.2f %6.2f %6.2f m\nSpeed   %6.2f %6.2f %6.2f m/s",
                          player->Grounded() ? "Grounded" : "Air / steep", player->Crouched() ? "Crouched" : "Standing",
                          p.x, p.y, p.z, v.x, v.y, v.z);
            const float x = origin.x + 20, y = origin.y + 54;
            draw->AddRectFilled({x, y}, {x + 395, y + 100}, IM_COL32(8, 15, 21, 230), 5);
            draw->AddText({x + 56, y + 14}, IM_COL32_WHITE, info);
            // Side view at 44 pixels per metre. The first-person camera is inside the capsule.
            const float h = (player->Crouched() ? CharacterWorld::LowHeight : CharacterWorld::Height) * 44;
            const float r = CharacterWorld::Radius * 44;
            draw->AddRect({x + 26 - r, y + 90 - h}, {x + 26 + r, y + 90}, capsule, r, 0, 2);
            draw->AddCircleFilled({x + 26, y + 90 - (player->Eye().y - p.y) * 44}, 3, IM_COL32_WHITE);
        }
        draw->PopClipRect();
    }
}
