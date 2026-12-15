#include "Prehistoric.h"
#include "GameLayer.h"
#include "fps_foundry.h"
#include "prehistoric/core/scene/world/WorldSerialiser.h"
#include <imgui_internal.h>

#include <chrono>
#include <filesystem>
#include <iostream>

namespace FPS
{
    using namespace Prehistoric;

    class PrototypeSmoke final : public Layer
    {
    public:
        explicit PrototypeSmoke(GameLayer& game) : game(game)
        {
            game.Switch(GameLayer::Screen::Settings);
        }

        void ImGUIRender() override
        {
            if (index == 0 && frames == 1)
            {
                game.showPhysics = true;
                game.DrawHUD();
                game.showPhysics = false;
            }
            if (index >= 5 && frames == 2)
            {
                auto* menu = ImGui::FindWindowByName("FPS Game");
                Check(menu != nullptr, "pause window");
                ImGui::ActivateItem(menu->GetID(index == 5 ? "Settings" : "Back"));
                return;
            }
            if (frames != 2 || (index != 0 && index != 4)) return;
            auto* enabled = game.VoxelGISetting();
            if (!enabled) return;
            Check(*enabled == (index == 4), "VXGI before toggle");
            auto* menu = ImGui::FindWindowByName("FPS Game");
            Check(menu != nullptr, "settings window");
            ImGui::ActivateItem(menu->GetID("Enable VXGI"));
        }

        void Update(float) override
        {
            if (frames < 4) return;
            frames = 0;
            if (index >= 5)
            {
                Check(game.screen == (index == 5 ? GameLayer::Screen::Settings : GameLayer::Screen::Paused),
                      "pause settings navigation");
                if (++index == 7)
                {
                    std::cout << "FPS smoke passed" << std::endl;
                    Application::Get().Stop();
                }
                return;
            }
            if (auto* enabled = game.VoxelGISetting())
            {
                Check(*enabled == (index != 4), "VXGI toggle and map persistence");
                std::cout << "VXGI " << (*enabled ? "on" : "off") << std::endl;
            }
            else std::cout << "VXGI unavailable" << std::endl;
            if (index == 3)
            {
                Check(game.player->World().Tuning().smoothing == 21, "serialized movement tuning");
                CheckFoundry(*game.scene->getSceneRoot());
            }
            auto& simulation = game.player->World();
            constexpr float dt = 1.0f / 120;
            for (int i = 0; i < 120; ++i) simulation.Step(dt, {}, false, false);
            if (index == 0)
            {
                auto* root = game.scene->getSceneRoot();
                auto* low = root->getChild("Ball 1");
                auto* high = root->getChild("Ball 2");
                Check(low && high && high->getWorldTransform().getPosition().y >
                      low->getWorldTransform().getPosition().y + 0.5f, "sphere restitution");
            }
            auto eye = simulation.Eye();
            Check(std::abs(eye.y - 1.65f) < 0.06f, "standing height");
            auto* block = game.scene->getSceneRoot()->getChild("West loose block");
            Check(block && std::abs(block->getWorldTransform().getPosition().y - 2.5f) < 0.1f, "dynamic box");
            game.player->ResetMouse();
            InputInstance.setPushedButtons({static_cast<int>(PR_MOUSE_LEFT_BUTTON)});
            game.Play(dt);
            InputInstance.setPushedButtons({});
            Check(game.ammo == 11 && game.hits == 1, "center target");
            if (index == 0)
            {
                using Screen = GameLayer::Screen;
                auto* scene = game.scene.get();
                const auto before = simulation.Feet();
                auto* camera = Application::Get().getEngineLayer()->getRenderingEngine()->getCamera();
                const auto direction = camera->getForward();
                const auto flash = game.flash;
                game.Switch(Screen::Paused);
                game.Switch(Screen::Settings);
                game.Update(1);
                InputInstance.setPushedKeys({static_cast<int>(PR_KEY_ESCAPE)});
                game.Update(dt);
                InputInstance.setPushedKeys({});
                Check(game.screen == Screen::Paused && before == simulation.Feet() && game.scene.get() == scene &&
                      game.ammo == 11 && game.hits == 1 && game.flash == flash &&
                      camera->getForward() == direction, "paused settings");
                game.Switch(Screen::Main);
                game.Switch(Screen::Settings);
            }
            game.Play(0.15f);
            InputInstance.setPushedKeys({static_cast<int>(PR_KEY_R)});
            game.Play(dt);
            InputInstance.setPushedKeys({});
            for (int i = 0; i < 12; ++i) game.Play(0.1f);
            Check(game.ammo == 12, "reload");
            for (int i = 0; i < 35; ++i) simulation.Step(dt, {}, i == 0, false);
            Check(simulation.Eye().y > eye.y + 0.5f, "jump");
            for (int i = 0; i < 150; ++i) simulation.Step(dt, {}, false, true);
            Check(std::abs(simulation.Eye().y - 1.0f) < 0.06f, "crouch");
            for (int i = 0; i < 240; ++i) simulation.Step(dt, {0, 0, 5}, false, false);
            Check(simulation.Eye().z > eye.z + 4 && simulation.Eye().z < eye.z + 6, "boundary collision");
            std::cout << "Checked " << game.scene->getName() << std::endl;

            if (index == 0)
            {
                auto* engine = Application::Get().getEngineLayer();
                WorldSerialiser writer(engine->getRenderingEngine()->getWindow(), engine->getAssetManager());
                auto* entry = static_cast<GameObject*>(game.scene->getSceneRoot()->getChild("Entry"));
                entry->GetComponent<PlayerSpawn>()->movement.smoothing = 21;
                writer.SerialiseWorldJSON(saved, game.scene.get());
            }
            if (index == 4)
            {
                std::filesystem::remove(saved);
                game.Switch(GameLayer::Screen::Paused);
                ++index;
                return;
            }
            const std::string paths[] = {"res/world/Courtyard.json", "res/world/Relay.json", saved, "res/world/Foundry.json"};
            game.Load(paths[index++]);
        }

        void Render() override { ++frames; }

    private:
        static void Check(bool success, const char* message)
        {
            if (!success)
            {
                std::cerr << "FPS smoke failed: " << message << std::endl;
                throw std::runtime_error(message);
            }
        }

        GameLayer& game;
        int frames = 0, index = 0;
        const std::string saved = (std::filesystem::temp_directory_path() /
            ("fps-roundtrip-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".json")).string();
    };

    class SmokeApp final : public Application
    {
    public:
        SmokeApp()
        {
            PushLayer(game);
            PushLayer(new PrototypeSmoke(*game));
        }

        ~SmokeApp() override
        {
            layerStack.PopLayer(game);
            delete game;
        }

    private:
        GameLayer* game = new GameLayer();
    };
}

Prehistoric::Application* Prehistoric::CreateApplication() { return new FPS::SmokeApp(); }
