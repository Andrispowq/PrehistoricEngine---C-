#include "Prehistoric.h"
#include "platform/opengl/rendering/GLRenderer.h"
#include "platform/opengl/texture/GLTexture.h"
#include "platform/vulkan/rendering/VKRenderer.h"
#include "prehistoric/core/node/movement/ScriptableCamera.h"

#include <chrono>
#include <fstream>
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
                if (std::getenv("VOXEL_COUNTS"))
                {
                    glCreateBuffers(1, &sampleCounter);
                    glNamedBufferData(sampleCounter, sizeof(counts), counts.data(), GL_STREAM_READ);
                    gl->SetSampleCounter(sampleCounter);
                }
            }
            if (const char* preset = std::getenv("VOXEL_PRESET")) renderer->SetVoxelPreset(std::atoi(preset));
            if (std::getenv("VOXEL_BUFFER")) renderer->voxelHardwareFilter = false;
            if (const char* frames = std::getenv("VOXEL_FRAMES")) frameCount = std::max(40, std::atoi(frames));
        }
        else
        {
            std::cout << "VXFRAME " << frame << " " << std::chrono::duration<double, std::milli>(now-last).count();
            using Stage = GLVoxelRendererPass::GpuStage;
            static_assert(int(Stage::Count) == VKVoxelView::TimingCount);
            for (int stage = 0; stage < VKVoxelView::TimingCount; ++stage)
            {
                if (stage == VKVoxelView::Receivers)
                    std::cout << " " << renderer->voxelPublishedBytes << " " << renderer->voxelFilterActive;
                std::cout << " " << (vk ? vk->voxelMilliseconds[stage] :
                    gl->GetGpuMilliseconds(static_cast<Stage>(stage)));
            }
            std::cout << " " << renderer->voxelCascadeBytes << std::endl;
            if (sampleCounter)
            {
                glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
                glGetNamedBufferSubData(sampleCounter, 0, sizeof(counts), counts.data());
                std::cout << "VXSAMPLES " << frame << " " << counts[0] << " " << counts[1] << " " << counts[2] << std::endl;
                counts.fill(0);
                glNamedBufferSubData(sampleCounter, 0, sizeof(counts), counts.data());
            }
            if (gl && (frame == 13 || frame == 36))
            {
                if (const char* path = std::getenv("VOXEL_CAPTURE_DIR"))
                    Capture(path, *static_cast<GLTexture*>(renderer->getOutputTexture()));
            }
        }
        last = now;
        if (frame >= 16)
        {
            const int step = 24 - std::abs((frame - 15) % 48 - 24);
            camera->setPosition(start + Vector3f(step * .35f, 0, 0));
        }
        if (++frame == frameCount)
        {
            if (sampleCounter)
            {
                gl->SetSampleCounter(0);
                glDeleteBuffers(1, &sampleCounter);
            }
            Application::Get().Stop();
        }
    }

private:
    void Capture(const std::string& path, GLTexture& image) const
    {
        const auto width = image.getWidth(), height = image.getHeight();
        std::vector<unsigned char> pixels(width * height * 3);
        GLint alignment = 0;
        glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);
        glGetTextureImage(image.getTextureID(), 0, GL_RGB, GL_UNSIGNED_BYTE, GLsizei(pixels.size()), pixels.data());
        glPixelStorei(GL_PACK_ALIGNMENT, alignment);
        std::ofstream output(path + "/" + std::to_string(frame) + ".ppm", std::ios::binary);
        output << "P6\n" << width << "\n" << height << "\n255\n";
        const auto stride = width * 3;
        for (auto row = height; row > 0; --row)
            output.write(reinterpret_cast<const char*>(pixels.data() + (row - 1) * stride), stride);
    }

    GLuint sampleCounter = 0;
    std::array<GLuint, 3> counts{};
    int frame = 0;
    int frameCount = 40;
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
