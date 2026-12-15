#pragma once

#include "prehistoric/core/engines/CharacterWorld.h"

namespace Prehistoric
{
    class RenderingEngine;

    class FirstPersonControl
    {
    public:
        explicit FirstPersonControl(GameObject& root);
        void Update(RenderingEngine& rendering, float elapsed, float sensitivity);
        void Advance(float elapsed, Vector3f direction, bool walk, bool crouch, bool pressedJump);
        static void Capture(RenderingEngine& rendering, bool enabled);
        static bool Focused(RenderingEngine& rendering);
        void ResetMouse() { skipMouse = true; }

        CharacterWorld& World() { return physics; }

    private:
        CharacterWorld physics;
        double cursorX = 0, cursorY = 0;
        double remainder = 0;
        float yaw = 0, pitch = 0;
        bool jump = false, skipMouse = true;
    };
}
