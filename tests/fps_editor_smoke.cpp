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
        if (!block) throw std::runtime_error("Missing test block");
        if (frames == 3 && !entered)
        {
            entered = true;
            camera = rendering->getCamera();
            before = block->getWorldTransform().getPosition();
            BeginPreview();
            if (!preview || rendering->getCamera() == camera) throw std::runtime_error("Preview failed to start");
            for (int i = 0; i < 120; ++i) preview->World().Step(1.0f / 120, {}, false, false);
            if (block->getWorldTransform().getPosition() == before) throw std::runtime_error("Block did not move");
        }
        if (frames >= 8 && preview)
        {
            EndPreview();
            if (rendering->getCamera() != camera || block->getWorldTransform().getPosition() != before)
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
    Vector3f before;
    bool entered = false;
    int frames = 0;
};

class PreviewApp final : public Application
{
public:
    PreviewApp() : Application(true)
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
