#pragma once

#include <imgui.h>

namespace Prehistoric
{
    class Camera;
    class GameObject;
    class CharacterWorld;

    void DrawPhysicsOverlay(GameObject& root, const Camera& camera, ImVec2 origin, ImVec2 size,
                            const CharacterWorld* player = nullptr);
}
