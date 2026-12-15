#pragma once

#include "prehistoric/core/layers/Layer.h"
#include "prehistoric/core/scene/Scene.h"
#include "prehistoric/core/node/movement/FirstPersonControl.h"
#include "practice/PracticeSession.h"

namespace FPS
{
    class GameLayer final : public Prehistoric::Layer
    {
    public:
        GameLayer();
        void Update(float delta) override;
        void ImGUIRender() override;

    private:
        friend class PrototypeSmoke;
        enum class Screen { Main, Maps, Loading, Playing, Paused, Settings };
        void Load(const std::string& path);
        void Switch(Screen next);
        void Play(float elapsed);
        void DrawHUD();
        static bool* VoxelGISetting();

        Screen screen = Screen::Main, settingsParent = Screen::Main;
        std::string pending, error;
        std::unique_ptr<Prehistoric::Scene> scene;
        std::unique_ptr<Prehistoric::FirstPersonControl> player;
        std::unique_ptr<PracticeSession> practice;
        double previous = 0;
        float sensitivity = 0.002f, fov = 80;
        bool loadingDrawn = false;
        bool showPhysics = false;
        bool diagnostics = false;
    };
}
