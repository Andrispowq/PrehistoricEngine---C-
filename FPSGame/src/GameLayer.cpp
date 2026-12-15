#include "GameLayer.h"
#include "prehistoric/core/ImGUI/PhysicsOverlay.h"
#include "platform/opengl/rendering/GLRenderer.h"
#include "platform/vulkan/rendering/VKRenderer.h"
#include "prehistoric/application/Application.h"
#include "prehistoric/core/node/movement/ScriptableCamera.h"

#include <chrono>
#include <imgui.h>
#include <algorithm>
#include <cmath>

namespace FPS
{
    using namespace Prehistoric;

    namespace
    {
        RenderingEngine& Rendering() { return *Application::Get().getEngineLayer()->getRenderingEngine(); }
        double TimeSeconds()
        {
            return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }
    }

    GameLayer::GameLayer() : Layer("FPS Game")
    {
        Rendering().SetDefaultShortcuts(false);
        Rendering().ChangeCamera(std::make_unique<ScriptableCamera>(Vector3f(), fov));
        ImGui::GetIO().IniFilename = nullptr;
        Load("res/world/Foundry.json");
        Rendering().getRenderer()->SetVoxelPreset(1);
    }

    void GameLayer::Load(const std::string& path)
    {
        auto* engine = Application::Get().getEngineLayer();
        auto next = std::make_unique<Scene>(path, Rendering().getWindow(), Rendering().getCamera(),
                                            engine->getAssetManager());
        auto simulation = std::make_unique<FirstPersonControl>(*next->getSceneRoot());
        auto session = std::make_unique<PracticeSession>(simulation->World().Spawn());
        if (practice)
        {
            session->master = practice->master;
            session->mix = practice->mix;
            session->motion = practice->motion;
        }
        practice = std::move(session);
        Rendering().getRenderer()->presentation.Clear();
        engine->SetScene(next.get());
        player = std::move(simulation);
        scene = std::move(next);
        error.clear();
    }

    void GameLayer::Switch(Screen next)
    {
        if (next == Screen::Settings) settingsParent = screen;
        if ((screen == Screen::Playing) != (next == Screen::Playing))
        {
            FirstPersonControl::Capture(Rendering(), next == Screen::Playing);
            player->ResetMouse();
            previous = TimeSeconds();
        }
        if (next == Screen::Paused) practice->sounds.Pause();
        if (next == Screen::Main || next == Screen::Maps)
        {
            practice->sounds.Stop();
            Rendering().getRenderer()->presentation.Clear();
        }
        loadingDrawn = false;
        screen = next;
    }

    void GameLayer::Update(float)
    {
        if (screen == Screen::Loading && !loadingDrawn) return;
        if (screen == Screen::Loading)
        {
            try
            {
                PracticeSession::CheckResources(dynamic_cast<VKRenderer*>(Rendering().getRenderer()) != nullptr);
                Load(pending);
                Switch(Screen::Playing);
            }
            catch (const std::exception& exception)
            {
                error = exception.what();
                Switch(Screen::Maps);
            }
            return;
        }
        if (InputInstance.IsKeyPushed(PR_KEY_ESCAPE))
        {
            if (screen == Screen::Playing) Switch(Screen::Paused);
            else if (screen == Screen::Paused) Switch(Screen::Playing);
            else if (screen == Screen::Settings) Switch(settingsParent);
            else Switch(Screen::Main);
        }
        if (screen != Screen::Playing) return;
        if (!FirstPersonControl::Focused(Rendering()))
        {
            Switch(Screen::Paused);
            return;
        }
        if (InputInstance.IsKeyPushed(PR_KEY_F3)) showPhysics = !showPhysics;
        const double now = TimeSeconds();
        Play(static_cast<float>(std::clamp(now - previous, 0.0, 0.1)));
        previous = now;
    }

    void GameLayer::Play(float elapsed)
    {
        player->Update(Rendering(), elapsed, sensitivity);
        practice->Update(*scene, Rendering(), player->World(), elapsed);
    }

    void GameLayer::DrawHUD()
    {
        auto* viewport = ImGui::GetMainViewport();
        if (showPhysics)
            DrawPhysicsOverlay(*scene->getSceneRoot(), *Rendering().getCamera(), viewport->Pos, viewport->Size,
                               &player->World());
        auto* draw = ImGui::GetForegroundDrawList();
        const auto center = viewport->GetCenter();
        practice->DrawHUD(center.x, center.y, diagnostics);
        const auto& state = practice->shooting;
        const int ammo = state.ammo, hits = state.hits, capacity = state.capacity;
        const float reload = state.reload;
        const ImVec2 origin(viewport->Pos.x + 24, viewport->Pos.y + viewport->Size.y - 64);
        draw->AddRectFilled(origin, {origin.x + 350, origin.y + 42}, IM_COL32(9,19,25,215), 4);
        const auto status = scene->getName() + "     HITS  " + std::to_string(hits) + "     " +
            (reload > 0 ? "RELOADING" : ammo ? std::to_string(ammo) + " / " + std::to_string(capacity) : "[R]  RELOAD");
        for (int i = 0; i < capacity; ++i)
            draw->AddRectFilled({origin.x+i*29,origin.y+40},{origin.x+i*29+26,origin.y+44},
                                i < ammo ? IM_COL32(72,225,199,255) : IM_COL32(68,74,79,255));
        draw->AddText({origin.x + 14, origin.y + 12}, IM_COL32_WHITE, status.c_str());
    }

    bool* GameLayer::VoxelGISetting()
    {
        // The renderer owns this setting across scene loads and the G shortcut.
        auto* renderer = Rendering().getRenderer();
        if (auto* vk = dynamic_cast<VKRenderer*>(renderer))
            return vk->voxelGI || vk->SupportsVoxelResolution(64) ? &vk->voxelGI : nullptr;
        if (auto* gl = dynamic_cast<GLRenderer*>(renderer))
        {
            auto* pass = gl->getVoxelPass();
            if (pass && pass->IsSupported()) return &pass->GetSettings().globalIllumination;
        }
        return nullptr;
    }

    void GameLayer::ImGUIRender()
    {
        if (screen == Screen::Playing)
        {
            DrawHUD();
            return;
        }
        auto* view = ImGui::GetMainViewport();
        const float width = std::min(view->Size.x, 410.0f);
        ImGui::SetNextWindowPos(view->Pos);
        ImGui::SetNextWindowSize({width, view->Size.y});
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.035f, 0.065f, 0.09f, 0.96f));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.11f, 0.18f, 0.22f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.13f, 0.43f, 0.43f, 1));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {32, 30});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {10, screen == Screen::Settings ? 7.f : 12.f});
        ImGui::Begin("FPS Game", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking);
        if (screen != Screen::Settings) ImGui::Dummy({0, view->Size.y * 0.09f});
        ImGui::TextColored({0.36f, 0.9f, 0.75f, 1}, "PREHISTORIC ENGINE    /    0.3");
        ImGui::SetWindowFontScale(2.1f);
        ImGui::TextUnformatted(screen == Screen::Maps ? "Select map" : screen == Screen::Paused ? "Paused" :
                               screen == Screen::Settings ? "Settings" : "FPS Game");
        ImGui::SetWindowFontScale(1);
        ImGui::Dummy({0, 16});
        auto button = [](const char* text) { return ImGui::Button(text, {-1, 46}); };
        if (screen == Screen::Main)
        {
            if (button("Play")) Switch(Screen::Maps);
            if (button("Settings")) Switch(Screen::Settings);
            if (button("Quit")) Application::Get().Stop();
        }
        else if (screen == Screen::Settings)
        {
            ImGui::PushItemWidth(200);
            ImGui::SliderFloat("Sensitivity", &sensitivity, 0.0005f, 0.006f, "%.4f");
            if (ImGui::SliderFloat("FOV", &fov, 55, 100, "%.0f"))
                Rendering().getCamera()->SetProjection(fov, view->Size.x, view->Size.y);
            if (auto* enabled = VoxelGISetting())
            {
                if (ImGui::Checkbox("Enable VXGI", enabled))
                    Rendering().getRenderer()->ResetTemporalHistory();
            }
            else ImGui::TextDisabled("VXGI unavailable on this device");
            auto* renderer = Rendering().getRenderer();
            int preset = renderer->voxelPreset;
            if (ImGui::Combo("GI preset", &preset, Renderer::voxelPresets, 4))
                renderer->SetVoxelPreset(preset);
            ImGui::Checkbox("Physics overlay (F3)", &showPhysics);
            ImGui::Checkbox("Impact diagnostics", &diagnostics);
            ImGui::SliderFloat("Motion", &practice->motion, 0, 1);
            ImGui::SliderFloat("Master", &practice->master, 0, 1);
            ImGui::SliderFloat("Effects", &practice->mix[0], 0, 1);
            ImGui::SliderFloat("Steps", &practice->mix[1], 0, 1);
            ImGui::SliderFloat("Confirmation", &practice->mix[2], 0, 1);
            ImGui::PopItemWidth();
            if (button("Back")) Switch(settingsParent);
        }
        else if (screen == Screen::Maps)
        {
            for (const char* map : {"Foundry", "Courtyard", "Relay"})
            {
                if (button(map))
                {
                    pending = std::string("res/world/") + map + ".json";
                    Switch(Screen::Loading);
                }
            }
            if (button("Back")) Switch(Screen::Main);
            if (!error.empty()) ImGui::TextWrapped("%s", error.c_str());
        }
        else if (screen == Screen::Paused)
        {
            if (button("Resume")) Switch(Screen::Playing);
            if (button("Settings")) Switch(Screen::Settings);
            if (button("Main menu")) Switch(Screen::Main);
        }
        else
        {
            ImGui::TextUnformatted("Loading...");
            loadingDrawn = true;
        }
        ImGui::Spacing();
        ImGui::TextDisabled("WASD  Move     Space  Jump");
        ImGui::TextDisabled("Shift  Walk    Ctrl   Crouch");
        ImGui::TextDisabled("LMB   Fire     R      Reload");
        ImGui::TextDisabled("Esc   Pause");
        ImGui::End();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(3);
    }
}
