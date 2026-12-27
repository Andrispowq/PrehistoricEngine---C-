#include "Includes.hpp"
#include "Application.h"

#include <thread>

namespace Prehistoric {
    Application *Application::instance = nullptr;

    Application::Application(bool editor, bool firstPerson) : editorMode(editor), firstPersonMode(firstPerson) {
        if (instance)
            PR_LOG_RUNTIME_ERROR("The application already exists!\n");

        instance = this;

        engineLayer = new CoreEngine();
        engineLayer->LoadEngines();
        engineLayer->getRenderingEngine()->getWindow()->setEventCallback(
            std::bind(&Application::OnEvent, this, std::placeholders::_1));

        //Input initialisation
        InputInstance.Init(engineLayer->getRenderingEngine()->getWindow());

        PushLayer(engineLayer);

        {
            imGUILayer = new ImGuiLayer();
            PushOverlay(imGUILayer);
            imGUILayer->SetDarkThemeColors();
        }
    }

    Application::~Application() {
        if (imGUILayer) {
            //Making sure that the ImGUI layer is deleted before the core engine, therefore deleting the GLFWwindow which is needed by ImGUI
            layerStack.PopOverlay(imGUILayer);
            delete imGUILayer;
        }
    }

    void Application::Run() {
        using namespace std::chrono_literals;
        using Timer = std::chrono::steady_clock;
        if (running) return;

        auto *mainWindow = engineLayer->getRenderingEngine()->getWindow();
        UpdateClock updates(__FrameworkConfig.windowMaxFPS, Timer::now());
        const float step = updates.StepSeconds();
        frameStats = {};
        running = true;
        while (running) {
            if (mainWindow->ShouldClose()) {
                Stop();
                break;
            }
            if (InputInstance.IsPause()) {
                // Iconified windows still need events, but no simulation debt on restore.
                InputInstance.Update();
                mainWindow->Input();
                std::this_thread::sleep_for(1ms);
                updates.Reset(Timer::now());
                frameStats = {};
                continue;
            }

            const unsigned ticks = updates.Poll(Timer::now());
            for (unsigned tick = 0; tick < ticks && running && !InputInstance.IsPause(); ++tick) {
                for (auto it = layerStack.rbegin(); it != layerStack.rend(); ++it) {
                    (*it)->Update(step);
                }
                if (mainWindow->ShouldClose()) Stop();
            }
            if (!running || InputInstance.IsPause()) continue;

            // Editor panels can have focus in another platform window.
            const bool hidden = !editorMode && InputInstance.IsPauseRendering();
            if (hidden) frameStats = {};
            if (!ticks || hidden) {
                std::this_thread::sleep_for(1ms);
                continue;
            }

            engineLayer->BeginRendering();
            auto *renderer = engineLayer->getRenderingEngine()->getRenderer();
            const bool frameReady = renderer->CanRenderFrame();
            const bool drawUI = imGUILayer && frameReady;
            auto buildUI = [&]() {
                imGUILayer->Begin();
                for (auto it = layerStack.rbegin(); it != layerStack.rend(); ++it) {
                    (*it)->ImGUIRender();
                }
                imGUILayer->End();
            };
            // Apply editor scene mutations before recording commands that reference scene assets.
            if (drawUI && __FrameworkConfig.api == Vulkan) buildUI();

            for (auto it = layerStack.rbegin(); it != layerStack.rend(); ++it) {
                (*it)->Render();
            }
            if (drawUI && __FrameworkConfig.api == OpenGL) {
                buildUI();
                imGUILayer->Draw();
            }
            engineLayer->EndRendering();
            if (drawUI) imGUILayer->RenderPlatformWindows();

            if (frameReady && frameStats.Record(Timer::now())) {
                PR_LOG(CYAN, "FPS: %i\n", frameStats.fps);
                PR_LOG(CYAN, "Delta time: %f ms\n", frameStats.milliseconds);
            }
        }
    }

    void Application::Stop() {
        if (!running)
            return;

        running = false;
    }

    void Application::OnEvent(Event &e) {
        for (auto it = layerStack.rbegin(); it != layerStack.rend(); ++it) {
            if (e.handled)
                break;

            (*it)->OnEvent(e);
        }
    }

    void Application::PushLayer(Layer *layer) {
        layerStack.PushLayer(layer);
        layer->OnAttach();
    }

    void Application::PushOverlay(Layer *layer) {
        layerStack.PushOverlay(layer);
        layer->OnAttach();
    }
};
