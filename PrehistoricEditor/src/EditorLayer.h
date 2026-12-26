#ifndef EDITOR_LAYER_H
#define EDITOR_LAYER_H

#include "prehistoric/core/layers/Layer.h"
#include "prehistoric/core/events/Event.h"
#include "prehistoric/core/scene/Scene.h"

#include "panels/SceneHierarchyPanel.h"
#include "prehistoric/core/node/movement/FirstPersonControl.h"
#include "practice/PracticeSession.h"
#include <chrono>
#include <cstdint>

namespace Prehistoric {
    class Renderer;
}

class EditorLayer : public Prehistoric::Layer {
public:
    EditorLayer(std::unique_ptr<Prehistoric::Scene> scene);

    virtual ~EditorLayer() = default;

    virtual void OnAttach() override;

    virtual void OnDetach() override;

    virtual void Update(float delta) override;

    virtual void ImGUIRender() override;

    virtual void OnEvent(Prehistoric::Event &e) override;

protected:
    void NewButton();

    void OpenButton();

    void SaveButton();

    void QuitButton();

private:
    friend class PreviewSmoke;
    void DrawRenderSettings(Prehistoric::Renderer &renderer);

    void DrawAntialiasingSettings(Prehistoric::Renderer &renderer);

    void DrawCameraSettings(Prehistoric::Renderer &renderer);

    void DrawLightingSettings(Prehistoric::Renderer &renderer);

    void DrawVoxelSettings(Prehistoric::Renderer &renderer);

    void DrawEnvironmentSettings(Prehistoric::Renderer &renderer);

    void DrawDiagnostics(Prehistoric::Renderer &renderer);

    void DrawEditorInteraction();

    void BeginPreview();
    void EndPreview();
    void DrawPreview();

    std::unique_ptr<Prehistoric::FirstPersonControl> preview;
    std::unique_ptr<Prehistoric::Camera> authorCamera;
    std::vector<std::pair<Prehistoric::GameObject*, Prehistoric::Transform>> savedTransforms;
    std::chrono::steady_clock::time_point lastUpdate;
    std::unique_ptr<FPS::PracticeSession> practice;
    std::string previewError;
    std::string worldError;
    bool startPreview = false;
    bool showPhysics = false;

    std::uint32_t statsDockId = 0;
    std::unique_ptr<SceneHierarchyPanel> scenePanel;
    std::unique_ptr<Prehistoric::Scene> scene;

    float pickDistance = 1000.0f;
    Prehistoric::Vector2f viewportStart;
    Prehistoric::Vector2f viewportSize;

    Prehistoric::GameObject *root;
};

#endif