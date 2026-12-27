#include "Prehistoric.h"
#include "GameLayer.h"
#include <GLFW/glfw3.h>
#include "fps_foundry.h"
#include "fps_timing.h"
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
            using Event = ShootingController::Event;
            for (float hz : {30.f, 60.f, 120.f})
            {
                ShootingController controller;
                for (int i = 0; i < controller.capacity; ++i)
                {
                    Check(controller.Advance(.16f, true, false) == Event::Fire, "fire event");
                    Check(controller.Advance(.01f, true, false) == Event::None, "cooldown");
                }
                Check(controller.Advance(.16f, true, false) == Event::Empty, "empty");
                Check(controller.Advance(.01f, true, true) == Event::Recharge, "reload priority");
                int charges = 0, ready = 0;
                const int reloadTicks = int(std::lround(hz * ShootingController::duration));
                for (int i = 0; i < int(hz*1.2f); ++i)
                {
                    auto event = controller.Advance(1/hz, false, false);
                    charges += event == Event::Charge;
                    ready += event == Event::Ready;
                    Check((event == Event::Ready) == (i + 1 == reloadTicks), "reload deadline");
                }
                Check(charges == 1 && ready == 1 && controller.ammo == controller.capacity, "reload markers");
            }
        }

        void ImGUIRender() override
        {
            if (map < 3)
            {
                using Screen = GameLayer::Screen;
                auto* menu = ImGui::FindWindowByName("FPS Game");
                if (!menu || frames < 2) return;
                if (game.screen == Screen::Main) ImGui::ActivateItem(menu->GetID("Play"));
                if (game.screen == Screen::Maps) ImGui::ActivateItem(menu->GetID(maps[map]));
                return;
            }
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
            const auto *renderer = Application::Get().getEngineLayer()->getRenderingEngine()->getRenderer();
            if (!renderer->SupportsVoxelGI()) return;
            Check(renderer->GetVoxelSettings().globalIllumination == (index == 4), "VXGI before toggle");
            auto* menu = ImGui::FindWindowByName("FPS Game");
            Check(menu != nullptr, "settings window");
            ImGui::ActivateItem(menu->GetID("Enable VXGI"));
        }

        void Update(float delta) override {
            // A background smoke window can lose focus while waiting for the next rendered frame.
            if (InputInstance.IsPauseRendering())
            {
                std::cout << "Continuing background smoke rendering" << std::endl;
                InputInstance.setPauseRendering(false);
            }
            if (map < 3)
            {
                using Screen = GameLayer::Screen;
                Check(game.error.empty(), game.error.c_str());
                Check(frames < 90, "menu loading timeout");
                if (game.screen != Screen::Playing && game.screen != Screen::Paused) return;
                Check(game.scene->getName() == maps[map], "selected map");
                // Background runs can auto-pause before the first simulation tick.
                if (game.screen == Screen::Paused || !entered) game.Play(.016f);
                if (!entered) { entered = true; frames = 0; }
                if (frames < 4) return;
                std::cout << "Played via menu: " << maps[map] << std::endl;
                game.Switch(Screen::Main);
                if (++map == 3)
                {
                    game.Load("res/world/Foundry.json");
                    game.Switch(Screen::Playing);
                    CheckPracticeTiming(*game.player, *game.practice, delta, [&](float seconds) {
                        game.Update(seconds);
                        Check(game.screen == Screen::Playing, "game lost focus during timing test");
                    });
                    InputInstance.setPushedKeys({int(PR_KEY_ESCAPE)});
                    game.Update(delta);
                    InputInstance.setPushedKeys({});
                    const auto remaining = game.practice->shooting.reload;
                    game.Update(1.f);
                    Check(game.screen == Screen::Paused && game.practice->shooting.reload == remaining,
                          "reload advanced while paused");
                    game.Load("res/world/Foundry.json");
                    game.Switch(Screen::Settings);
                }
                frames = 0;
                entered = false;
                return;
            }
            if (frames < 4) return;
            frames = 0;
            if (index >= 5)
            {
                Check(game.screen == (index == 5 ? GameLayer::Screen::Settings : GameLayer::Screen::Paused),
                      "pause settings navigation");
                auto* window = Application::Get().getEngineLayer()->getRenderingEngine()->getWindow();
                Check(window->getWidth() == 1024 && window->getHeight() == 640, "resize");
                if (++index == 7)
                {
                    game.Switch(GameLayer::Screen::Playing);
                    auto &gun = game.practice->shooting;
                    gun.reload = .75f;
                    LosePracticeFocus(*Application::Get().getEngineLayer()->getRenderingEngine());
                    game.Update(delta);
                    Check(game.screen == GameLayer::Screen::Paused && gun.reload == .75f, "focus loss did not pause");
                    std::cout << "FPS smoke passed" << std::endl;
                    Application::Get().Stop();
                }
                return;
            }
            const auto *renderer = Application::Get().getEngineLayer()->getRenderingEngine()->getRenderer();
            if (renderer->SupportsVoxelGI()) {
                const bool enabled = renderer->GetVoxelSettings().globalIllumination;
                Check(enabled == (index != 4), "VXGI toggle and map persistence");
                std::cout << "VXGI " << (enabled ? "on" : "off") << std::endl;
            }
            else std::cout << "VXGI unavailable" << std::endl;
            if (index == 3)
            {
                Check(game.player->World().Tuning().smoothing == 21, "serialized movement tuning");
                CheckFoundry(*game.scene->getSceneRoot());
                const auto& spawn = game.player->World().Spawn();
                Check(spawn.firstPerson && spawn.modelFov == 63 && spawn.motion == .75f, "serialized model");
                for (int i = 0; i < 5; ++i)
                {
                    auto hit = game.scene->Raycast({float((i-2)*3),1,-23}, {0,0,-1}, 4);
                    Check(hit && hit->material && hit->normal.z > .99f, "panel normal and material");
                    auto* surface = hit->object->GetComponent<ImpactSurface>();
                    Check(surface && int(surface->settings.kind) == i, "serialized impact surface");
                }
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
            Check(game.practice->shooting.ammo == 11 && game.practice->shooting.hits == 1, "center target");
            auto* rendering = Application::Get().getEngineLayer()->getRenderingEngine();
            const auto& frame = rendering->getRenderer()->presentation;
            Check(frame.foreground.size() >= 40 && frame.effects.size() == 12, "model and target feedback");
            Check(frame.fov == (index == 3 ? 63 : 58), "independent projection");
            if (index == 4)
            {
                auto* camera = rendering->getCamera();
                const auto position = camera->getPosition();
                auto* prop = static_cast<GameObject*>(block);
                const auto initial = prop->getWorldTransform().getPosition();
                camera->setPosition(initial + Vector3f(0,0,2));
                InputInstance.setPushedButtons({int(PR_MOUSE_LEFT_BUTTON)});
                game.practice->Update(*game.scene, *rendering, simulation, .2f);
                Check(game.practice->shooting.hits == 1, "unscored prop");
                InputInstance.setPushedButtons({});
                prop->SetPosition(initial + Vector3f(1,0,0));
                game.practice->Update(*game.scene, *rendering, simulation, .2f);
                Check(frame.effects.size() >= 2 && std::abs(frame.effects[1].transform[12] - initial.x - 1) < .01f,
                      "attached mark");
                prop->SetPosition(initial);
                camera->setPosition({0,500,0});
                InputInstance.setPushedButtons({int(PR_MOUSE_LEFT_BUTTON)});
                game.practice->Update(*game.scene, *rendering, simulation, .2f);
                Check(game.practice->shooting.ammo == 9 && game.practice->shooting.hits == 1, "miss");
                camera->setPosition(position);
                Check(alGetError() == AL_NO_ERROR && AudioEngine::getIndexOf("res/sounds/pulse.wav") != size_t(-1),
                      "OpenAL cues");
                for (int i = 0; i < 90; ++i)
                {
                    game.practice->shooting.ammo = 12;
                    game.practice->shooting.flash = 0;
                    game.practice->Update(*game.scene, *rendering, simulation, .001f);
                    Check(frame.effects.size() <= 384, "bounded effects");
                }
                InputInstance.setPushedButtons({});
                Check(frame.effects.size() >= 320, "particle and mark saturation");
                game.practice->Update(*game.scene, *rendering, simulation, 9);
                game.practice->Update(*game.scene, *rendering, simulation, .01f);
                Check(frame.effects.empty(), "expired effects");
                InputInstance.setPushedButtons({int(PR_MOUSE_LEFT_BUTTON)});
                game.practice->Update(*game.scene, *rendering, simulation, .01f);
                InputInstance.setPushedButtons({});
            }
            if (index == 0)
            {
                using Screen = GameLayer::Screen;
                auto* scene = game.scene.get();
                const auto before = simulation.Feet();
                auto* camera = Application::Get().getEngineLayer()->getRenderingEngine()->getCamera();
                const auto direction = camera->getForward();
                const auto flash = game.practice->shooting.flash;
                const auto beforeCount = frame.effects.size();
                game.Switch(Screen::Paused);
                game.Switch(Screen::Settings);
                game.Update(1);
                InputInstance.setPushedKeys({static_cast<int>(PR_KEY_ESCAPE)});
                game.Update(dt);
                InputInstance.setPushedKeys({});
                Check(game.screen == Screen::Paused && before == simulation.Feet() && game.scene.get() == scene &&
                      game.practice->shooting.ammo == 11 && game.practice->shooting.hits == 1 && game.practice->shooting.flash == flash &&
                      frame.effects.size() == beforeCount &&
                      camera->getForward() == direction, "paused settings");
                game.Switch(Screen::Main);
                game.Switch(Screen::Settings);
            }
            game.Play(0.15f);
            InputInstance.setPushedKeys({static_cast<int>(PR_KEY_R)});
            game.Play(dt);
            InputInstance.setPushedKeys({});
            for (int i = 0; i < 12; ++i) game.Play(0.1f);
            Check(game.practice->shooting.ammo == 12, "reload");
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
                entry->GetComponent<PlayerSpawn>()->modelFov = 63;
                entry->GetComponent<PlayerSpawn>()->motion = .75f;
                writer.SerialiseWorldJSON(saved, game.scene.get());
            }
            if (index == 4)
            {
                std::filesystem::remove(saved);
                glfwSetWindowSize(static_cast<GLFWwindow*>(rendering->getWindow()->getWindowHandle()), 1024, 640);
                game.Switch(GameLayer::Screen::Paused);
                ++index;
                return;
            }
            const std::string paths[] = {"res/world/Courtyard.json", "res/world/Relay.json", saved, "res/world/Foundry.json"};
            game.Load(paths[index++]);
            Check(frame.effects.empty() && frame.foreground.empty(), "reset presentation on load");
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
        const char* maps[3] = {"Foundry", "Courtyard", "Relay"};
        bool entered = false;
        int map = 0, frames = 0, index = 0;
        const std::string saved = (std::filesystem::temp_directory_path() /
            ("fps-roundtrip-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".json")).string();
    };

    class SmokeApp final : public Application
    {
    public:
        SmokeApp() : Application(false, true)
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
