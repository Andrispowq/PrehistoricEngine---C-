#pragma once

#include "prehistoric/core/layers/Layer.h"
#include "prehistoric/core/scene/Scene.h"
#include "prehistoric/core/node/movement/FirstPersonControl.h"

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
        Prehistoric::GameObject* target = nullptr;
        Prehistoric::Vector3f originalScale;
        double previous = 0;
        float sensitivity = 0.002f, fov = 80;
        static constexpr int capacity = 12;
        bool loadingDrawn = false;
        bool showPhysics = false;
        int ammo = capacity, hits = 0;
        float reload = 0, flash = 0;
    };
}
