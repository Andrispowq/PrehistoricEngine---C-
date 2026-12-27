#include "Prehistoric.h"
#include "EditorLayer.h"
#include "fps_timing.h"
#include <imgui_internal.h>

#include <iostream>

using namespace Prehistoric;

class PreviewSmoke final : public EditorLayer
{
public:
    using EditorLayer::EditorLayer;

    void ImGUIRender() override {
        EditorLayer::ImGUIRender();
        if (frames < 9 || frames > 11) return;
        auto &renderer = *Application::Get().getEngineLayer()->getRenderingEngine()->getRenderer();
        if (!renderer.SupportsVoxelGI()) return;
        const auto &settings = renderer.GetVoxelSettings();
        const bool before = settings.globalIllumination;
        const bool terrain = scene->voxeliseTerrain;
        const bool receives = scene->terrainReceivesGI;
        ImGui::SetNextWindowSize({440, 500});
        ImGui::Begin("Voxel settings test", nullptr, ImGuiWindowFlags_NoSavedSettings);
        if (frames == 9) {
            ImGui::ActivateItem(ImGui::GetID("Voxel GI (G)"));
        }
        // Check directly around the widget, before frame submission can reset history.
        renderer.temporalHistory.frame = 17;
        DrawVoxelSettings(renderer);
        ImGui::End();
        const bool edited = frames == 10;
        if (settings.globalIllumination != (edited ? !before : before)) {
            throw std::runtime_error("Editor GI checkbox did not toggle once");
        }
        if (renderer.temporalHistory.frame != (edited ? 0 : 17)) {
            throw std::runtime_error(edited ? "Editor GI edit retained stale history" : "Idle editor reset history");
        }
        if (scene->voxeliseTerrain != terrain || scene->terrainReceivesGI != receives) {
            throw std::runtime_error("Session GI edit changed the scene");
        }
        if (frames == 11) {
            auto unsupported = settings;
            unsupported.resolution = 1024;
            if (renderer.SetVoxelSettings(unsupported) || settings.resolution == 1024 || renderer.temporalHistory.frame
                != 17) {
                throw std::runtime_error("Rejected grid changed the renderer or temporal history");
            }
            std::cout << "Editor GI toggle, idle and rejected grid passed" << std::endl;
        }
    }

    void Update(float delta) override
    {
        if (delta != 1.f / __FrameworkConfig.windowMaxFPS) {
            throw std::runtime_error("Layer received a polling interval of " + std::to_string(delta) + " seconds");
        }
        const auto limit = std::ceil(__FrameworkConfig.windowMaxFPS * .1);
        if (++ticks > limit) throw std::runtime_error("Catch-up exceeded the permitted tick count");
        auto* engine = Application::Get().getEngineLayer();
        auto* rendering = engine->getRenderingEngine();
        auto* block = engine->getSceneRoot()->getChild("West loose block");
        auto* ball = engine->getSceneRoot()->getChild("Ball 2");
        if (!block || !ball) throw std::runtime_error("Missing physics props");
        if (frames == 3 && !entered)
        {
            entered = true;
            camera = rendering->getCamera();
            before = block->getWorldTransform().getPosition();
            ballBefore = ball->getWorldTransform().getPosition();
            startPreview = true;
            EditorLayer::Update(delta);
            if (!preview || rendering->getCamera() == camera) throw std::runtime_error("Preview failed to start");
            if (!practice) throw std::runtime_error("Missing practice session");
            CheckPracticeTiming(*preview, *practice, delta, [&](float seconds) {
                EditorLayer::Update(seconds);
                if (!preview) throw std::runtime_error("Preview lost focus during timing test");
            });
            if (block->getWorldTransform().getPosition() == before || ball->getWorldTransform().getPosition() == ballBefore) {
                throw std::runtime_error("Dynamic props did not move");
            }
            InputInstance.setPushedKeys({int(PR_KEY_F3)});
        }
        if (preview && frames < 8)
        {
            EditorLayer::Update(delta);
            if (!showPhysics) throw std::runtime_error("Physics overlay did not toggle exactly once");
            if (!practice || practice->shooting.hits != 1 || rendering->getRenderer()->presentation.foreground.empty()
                ||
                rendering->getRenderer()->presentation.effects.empty()) {
                throw std::runtime_error("Practice feedback missing");
            }
        }
        if (frames >= 8 && preview)
        {
            InputInstance.setPushedKeys({int(PR_KEY_ESCAPE)});
            EditorLayer::Update(delta);
            InputInstance.setPushedKeys({});
            if (preview || practice || !rendering->getRenderer()->presentation.foreground.empty() ||
                !rendering->getRenderer()->presentation.effects.empty()) {
                throw std::runtime_error("Practice feedback leaked");
            }
            if (rendering->getCamera() != camera || block->getWorldTransform().getPosition() != before ||
                ball->getWorldTransform().getPosition() != ballBefore) {
                throw std::runtime_error("Preview failed to restore scene");
            }
        }
        if (frames >= 12)
        {
            BeginPreview();
            if (!preview) throw std::runtime_error("Failed to restart preview");
            LosePracticeFocus(*rendering);
            EditorLayer::Update(delta);
            if (preview || rendering->getCamera() != camera) throw std::runtime_error("Focus loss kept preview active");
            std::cout << "Editor movement preview passed" << std::endl;
            Application::Get().Stop();
        }
    }

    void Render() override {
        ticks = 0;
        ++frames;
    }

private:
    Camera* camera = nullptr;
    Vector3f before, ballBefore;
    bool entered = false;
    int frames = 0, ticks = 0;
};

class PreviewApp final : public Application
{
public:
    PreviewApp() : Application(true, true)
    {
        auto* rendering = engineLayer->getRenderingEngine();
        auto scene = std::make_unique<Scene>("res/world/Foundry.json", rendering->getWindow(),
                                             rendering->getCamera(), engineLayer->getAssetManager());
        engineLayer->SetScene(scene.get());
        editor = new PreviewSmoke(std::move(scene));
        PushLayer(editor);
    }

    ~PreviewApp() override
    {
        layerStack.PopLayer(editor);
        delete editor;
    }

private:
    PreviewSmoke* editor;
};

Prehistoric::Application* Prehistoric::CreateApplication() { return new PreviewApp(); }
