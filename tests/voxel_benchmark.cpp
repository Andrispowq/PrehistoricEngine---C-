#include "Prehistoric.h"
#include "platform/opengl/rendering/GLRenderer.h"
#include "platform/vulkan/rendering/VKRenderer.h"
#include "prehistoric/core/node/movement/ScriptableCamera.h"

#include <chrono>
#include <iostream>

using namespace Prehistoric;

class VoxelBenchmark final : public Layer
{
public:
    void Update(float) override { InputInstance.setPauseRendering(false); }

    void Render() override
    {
        auto* renderer = Application::Get().getEngineLayer()->getRenderingEngine()->getRenderer();
        auto* camera = renderer->getCamera();
        auto* vk = dynamic_cast<VKRenderer*>(renderer);
        auto* gl = vk ? nullptr : static_cast<GLRenderer*>(renderer)->getVoxelPass();
        auto now = std::chrono::steady_clock::now();
        if (frame == 0)
        {
            start = camera->getPosition();
            renderer->setBloomEnabled(false);
            if (vk) vk->voxelGI = true;
            else
            {
                auto& settings = gl->GetSettings();
                settings.globalIllumination = settings.directionalMips = settings.halfResolution = true;
                settings.traceDepth = 4;
            }
            if (const char* preset = std::getenv("VOXEL_PRESET")) renderer->SetVoxelPreset(std::atoi(preset));
            if (std::getenv("VOXEL_BUFFER")) renderer->voxelHardwareFilter = false;
        }
        else
        {
            std::cout << "VXFRAME " << frame << " " << std::chrono::duration<double, std::milli>(now-last).count();
            for (int i = 0; i < 6; ++i)
                std::cout << " " << (vk ? vk->voxelMilliseconds[i] :
                    gl->GetGpuMilliseconds(static_cast<GLVoxelRendererPass::GpuStage>(i)));
            std::cout << " " << renderer->voxelPublishedBytes << " " << renderer->voxelFilterActive << std::endl;
        }
        last = now;
        if (frame >= 16) camera->setPosition(start + Vector3f((frame-15)*.35f, 0, 0));
        if (++frame == 40) Application::Get().Stop();
    }

private:
    int frame = 0;
    Vector3f start;
    std::chrono::steady_clock::time_point last;
};

class BenchmarkApp final : public Application
{
public:
    BenchmarkApp() : Application(false)
    {
        auto* rendering = engineLayer->getRenderingEngine();
        rendering->ChangeCamera(std::make_unique<ScriptableCamera>(Vector3f(), 80.f));
        const auto* path = std::getenv("VOXEL_WORLD");
        scene = std::make_unique<Scene>(path ? path : "res/world/Foundry.json", rendering->getWindow(),
                                        rendering->getCamera(), engineLayer->getAssetManager());
        engineLayer->SetScene(scene.get());
        PushOverlay(new VoxelBenchmark());
    }
private:
    std::unique_ptr<Scene> scene;
};

Prehistoric::Application* Prehistoric::CreateApplication() { return new BenchmarkApp(); }
