#include "Includes.hpp"
#include "FirstPersonControl.h"
#include "prehistoric/core/engines/RenderingEngine.h"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>

namespace Prehistoric
{
    namespace
    {
        constexpr float step = 1.0f / 120;

        GLFWwindow* Handle(RenderingEngine& rendering)
        {
            return static_cast<GLFWwindow*>(rendering.getWindow()->getWindowHandle());
        }
    }

    FirstPersonControl::FirstPersonControl(GameObject& root) : physics(root), yaw(physics.SpawnYaw()) {}

    void FirstPersonControl::Capture(RenderingEngine& rendering, bool enabled)
    {
        glfwSetInputMode(Handle(rendering), GLFW_CURSOR, enabled ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    }

    bool FirstPersonControl::Focused(RenderingEngine& rendering)
    {
        return glfwGetWindowAttrib(Handle(rendering), GLFW_FOCUSED) != 0;
    }

    void FirstPersonControl::Update(RenderingEngine& rendering, float elapsed, float sensitivity)
    {
        double x, y;
        glfwGetCursorPos(Handle(rendering), &x, &y);
        if (!skipMouse)
        {
            yaw += static_cast<float>(x - cursorX) * sensitivity;
            pitch = std::clamp(pitch + static_cast<float>(y - cursorY) * sensitivity, -1.54f, 1.54f);
        }
        skipMouse = false;
        cursorX = x;
        cursorY = y;

        const Vector3f back(std::sin(yaw), 0, std::cos(yaw));
        const Vector3f right(-std::cos(yaw), 0, std::sin(yaw));
        const Vector3f direction = back * std::cos(pitch) + Vector3f(0, std::sin(pitch), 0);
        const bool crouch = InputInstance.IsKeyHeld(PR_KEY_LEFT_CONTROL);
        const float speed = crouch ? 1.8f : InputInstance.IsKeyHeld(PR_KEY_LEFT_SHIFT) ? 2.6f : 5.5f;
        auto move = back * float(InputInstance.IsKeyHeld(PR_KEY_S) - InputInstance.IsKeyHeld(PR_KEY_W))
                  + right * float(InputInstance.IsKeyHeld(PR_KEY_D) - InputInstance.IsKeyHeld(PR_KEY_A));
        if (move.length() > 0) move = move.normalise() * speed;
        jump |= InputInstance.IsKeyPushed(PR_KEY_SPACE);
        remainder += elapsed;
        while (remainder >= step)
        {
            physics.Step(step, move, jump, crouch);
            jump = false;
            remainder -= step;
        }

        auto* camera = rendering.getCamera();
        camera->setPosition(physics.Eye());
        camera->setForward(direction);
        camera->setUp(right.cross(direction));
    }
}
