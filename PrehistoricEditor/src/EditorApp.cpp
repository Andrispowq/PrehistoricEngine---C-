#include "EditorApp.h"

#include "prehistoric/application/Application.h"

EditorApp::EditorApp() : Application(true, true) {
    using namespace Prehistoric;

    auto *rendering = engineLayer->getRenderingEngine();
    auto scene = std::make_unique<Scene>("res/world/sponza_midnight_gi.json", rendering->getWindow(),
                                         rendering->getCamera(), engineLayer->getAssetManager());
    engineLayer->SetScene(scene.get());

    auto *renderer = rendering->getRenderer();
    renderer->SetVoxelPreset(2);
    renderer->SetVoxelGI(true);
    editor = new EditorLayer(std::move(scene));
    PushLayer(editor);
}

EditorApp::~EditorApp() {
    layerStack.PopLayer(editor);
    delete editor;
}