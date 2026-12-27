#pragma once

#include "practice/PracticeSession.h"
#include "prehistoric/application/Application.h"
#include "prehistoric/common/framework/Input.h"
#include "prehistoric/core/engines/RenderingEngine.h"
#include "prehistoric/core/node/movement/FirstPersonControl.h"
#include <GLFW/glfw3.h>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

// Run at the end of the smoke so the application need not regain foreground focus.
inline void LosePracticeFocus(Prehistoric::RenderingEngine &rendering) {
    auto *window = static_cast<GLFWwindow *>(rendering.getWindow()->getWindowHandle());
    glfwHideWindow(window);
    glfwPollEvents();
    if (Prehistoric::FirstPersonControl::Focused(rendering)) throw std::runtime_error("Window retained focus");
}

// Drive both real layers with the same input sequence, without sleeping between updates.
template<typename Update>
void CheckPracticeTiming(Prehistoric::FirstPersonControl &player, FPS::PracticeSession &practice,
                         float tick, Update update) {
    using namespace Prehistoric;
    const unsigned rate = __FrameworkConfig.windowMaxFPS;
    if (tick != 1.f / rate) throw std::runtime_error("Unexpected application tick");
    for (unsigned i = 0; i < rate; ++i) {
        update(tick);
    }

    auto &gun = practice.shooting;
    InputInstance.setPushedButtons({int(PR_MOUSE_LEFT_BUTTON)});
    update(tick);
    InputInstance.setPushedButtons({});
    if (gun.ammo != 11 || gun.hits != 1) throw std::runtime_error("Expected one centre target hit");

    InputInstance.setPushedKeys({int(PR_KEY_R)});
    update(tick);
    InputInstance.setPushedKeys({});

    // A fifth of a second spans whole ticks at 30, 60 and 120 Hz.
    const auto start = player.World().Feet();
    const unsigned samples = rate / 5;
    InputInstance.setKeysHolding({int(PR_KEY_W)});
    for (unsigned i = 0; i < samples; ++i) {
        update(tick);
    }
    InputInstance.setKeysHolding({});
    const auto distance = (player.World().Feet() - start).length();
    std::cout << "Practice at " << rate << " Hz moved " << distance << " m with "
            << gun.reload << " s left to reload" << std::endl;
    if (std::abs(gun.reload - (FPS::ShootingController::duration - samples * tick)) > .00001f) {
        throw std::runtime_error("Reload lost simulation time");
    }
    if (distance < .5f) throw std::runtime_error("Movement lost simulation time");
    if (gun.ammo != 11 || gun.hits != 1) throw std::runtime_error("Repeated a single press");
}