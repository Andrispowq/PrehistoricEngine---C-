#include "Prehistoric.h"
#include "EditorLayer.h"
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
        auto* engine = Application::Get().getEngineLayer();
        auto* rendering = engine->getRenderingEngine();
        auto* block = engine->getSceneRoot()->getChild("West loose block");
        auto* ball = engine->getSceneRoot()->getChild("Ball 2");
        if (!block || !ball) throw std::runtime_error("Missing physics props");
        if (frames == 3 && !entered)
        {
            entered = true;
            showPhysics = true;
            camera = rendering->getCamera();
            before = block->getWorldTransform().getPosition();
            ballBefore = ball->getWorldTransform().getPosition();
            BeginPreview();
            if (!preview || rendering->getCamera() == camera) throw std::runtime_error("Preview failed to start");
            for (int i = 0; i < 120; ++i) preview->World().Step(1.0f / 120, {}, false, false);
            if (block->getWorldTransform().getPosition() == before || ball->getWorldTransform().getPosition() == ballBefore)
                throw std::runtime_error("Dynamic props did not move");
        }
        if (preview && frames < 8)
        {
            if (!practice) throw std::runtime_error("Missing practice session");
            InputInstance.setPushedButtons(frames == 3 ? std::vector<int>{int(PR_MOUSE_LEFT_BUTTON)} : std::vector<int>{});
            preview->ResetMouse();
            preview->Update(*rendering, .1f, .002f);
            practice->Update(*scene, *rendering, preview->World(), .1f);
            if (practice->shooting.hits != 1 || rendering->getRenderer()->presentation.foreground.empty() ||
                rendering->getRenderer()->presentation.effects.empty())
                throw std::runtime_error("Practice feedback missing");
        }
        if (frames >= 8 && preview)
        {
            EndPreview();
            if (practice || !rendering->getRenderer()->presentation.foreground.empty() ||
                !rendering->getRenderer()->presentation.effects.empty())
                throw std::runtime_error("Practice feedback leaked");
            if (rendering->getCamera() != camera || block->getWorldTransform().getPosition() != before ||
                ball->getWorldTransform().getPosition() != ballBefore)
                throw std::runtime_error("Preview failed to restore scene");
        }
        if (frames >= 12)
        {
            std::cout << "Editor movement preview passed" << std::endl;
            Application::Get().Stop();
        }
    }

    void Render() override { ++frames; }

private:
    Camera* camera = nullptr;
    Vector3f before, ballBefore;
    bool entered = false;
    int frames = 0;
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
