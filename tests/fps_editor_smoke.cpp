#include "Prehistoric.h"
#include "EditorLayer.h"

#include <iostream>

using namespace Prehistoric;

class PreviewSmoke final : public EditorLayer
{
public:
    using EditorLayer::EditorLayer;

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
