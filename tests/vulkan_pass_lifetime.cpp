// Only this executable intercepts device calls. Forward to the real Vulkan dispatch
// table so validation, allocation, and all engine cleanup code run normally.
#include "Includes.hpp"
#include "prehistoric/application/Application.h"
#include "platform/vulkan/rendering/VKRenderer.h"
#include "platform/vulkan/rendering/VKTemporalPass.h"
#include "platform/vulkan/rendering/VKEnvironmentBackground.h"
#include <cstdlib>
#include <iostream>
#include <initializer_list>
#include <map>
#include <set>
#include <string_view>

namespace {
    using Name = std::string_view;

    struct Trial;
    thread_local Trial *trial = nullptr;

    struct Trial {
        Trial(Name name, unsigned index) : operation(name), failAt(index) {
            trial = this;
        }

        ~Trial() {
            trial = nullptr;
        }

        Name operation;
        unsigned failAt = 0;
        std::map<Name, unsigned> calls;
        std::set<std::pair<Name, uintptr_t> > live;
        bool injected = false;
        bool mismatch = false;

        bool Fail(Name name) {
            const unsigned index = ++calls[name];
            if (name != operation || index != failAt) return false;
            injected = true;
            return true;
        }
    };

    thread_local VkDevice drawDevice{};
    thread_local std::string draws;
    thread_local const Prehistoric::VKRenderer *observedRenderer = nullptr;
    thread_local Prehistoric::Vector4f expectedVolume;
    thread_local unsigned dispatches = 0, changedVolumes = 0;

    class SingleFrame final : public Prehistoric::Layer {
    public:
        void Update(float) override {
            Prehistoric::Input::getInstance().setPauseRendering(false);
        }

        void Render() override {
            Prehistoric::Application::Get().Stop();
        }
    };

    void CheckFrame(Prehistoric::Application &app, Prehistoric::VKRenderer &renderer) {
        using namespace Prehistoric;
        auto *core = app.getEngineLayer();
        const char *world = std::getenv("PREHISTORIC_WORLD");
        if (!world) throw std::runtime_error("Run through temporal_render_smoke.py --vulkan-lifetime");
        Scene scene(world, renderer.getWindow(), renderer.getCamera(), core->getAssetManager());
        core->SetScene(&scene);
        // Distinct instance counts distinguish the two draws from other fullscreen work.
        const PresentationInstance instance(Matrix4f::Identity(), Vector4f(1.f), Vector4f(0.f));
        renderer.presentation.effects.assign(2, instance);
        renderer.presentation.foreground.assign(3, instance);
        renderer.voxelIncremental = renderer.voxelHardwareFilter = false;
        renderer.voxelCascadeCount = 2;
        auto settings = renderer.GetVoxelSettings();
        settings.globalIllumination = settings.directionalMips = true;
        settings.resolution = 64;
        settings.traceDepth = 2;
        renderer.SetVoxelSettings(settings);
        renderer.voxelFollowCamera = false;
        renderer.SetVoxelVolume({1.25f, 2.5f, -3.25f}, 32);
        expectedVolume = renderer.GetVoxelVolume();
        draws.clear();
        app.PushOverlay(new SingleFrame());
        dispatches = changedVolumes = 0;
        observedRenderer = &renderer;
        app.Run();
        observedRenderer = nullptr;
        if (!dispatches || changedVolumes) {
            throw std::runtime_error("Renderer volume changed during " + std::to_string(changedVolumes) +
                                     " of " + std::to_string(dispatches) + " compute dispatches");
        }

        // A cold bake publishes geometry once and both rounds of lighting.
        const auto bytes = 2 * (4 * VoxelPyramid(64) + 2 * VoxelFilterBytes(64));
        if (renderer.voxelPublishedBytes != bytes || renderer.voxelScheduled != 3 || draws != "world model ") {
            throw std::runtime_error("Unexpected frame, published " + std::to_string(renderer.voxelPublishedBytes) +
                                     " bytes, draws " + draws);
        }
        std::cout << "LIFETIME frame verified two cascades, world effects and foreground model, "
                << dispatches << " dispatches with unchanged volume" << std::endl;
    }

    template<typename Handle>
    void Track(Name name, Handle value) {
        if (trial && value && !trial->live.emplace(name, uintptr_t(value)).second) trial->mismatch = true;
    }

    template<typename Handle>
    void Drop(Name name, Handle value) {
        if (trial && value && !trial->live.erase({name, uintptr_t(value)})) trial->mismatch = true;
    }

    template<typename Construct>
    void Exercise(Name pass, std::initializer_list<Name> required, Construct construct) {
        auto run = [&](Name operation, unsigned occurrence) {
            Trial current{operation, occurrence};
            bool threw = false;
            try {
                construct();
            } catch (const std::runtime_error &) {
                threw = true;
            }
            if (threw != bool(occurrence) || current.injected != threw || current.mismatch || !current.live.empty()) {
                std::cerr << "LIFETIME failed " << pass << " at " << operation << " #" << occurrence
                        << ", injected " << current.injected << ", threw " << threw
                        << ", unmatched destruction " << current.mismatch << ", live handles";
                for (const auto &entry: current.live) {
                    std::cerr << ' ' << entry.first;
                }
                std::cerr << std::endl;
                throw std::runtime_error("Unbalanced Vulkan constructor");
            }
            return current.calls;
        };

        const auto calls = run({}, 0);
        for (auto name: required) {
            if (!calls.count(name)) throw std::runtime_error("Missing Vulkan call " + std::string(name));
        }
        unsigned failures = 0;
        for (const auto &[name, count]: calls) {
            for (unsigned index = 1; index <= count; ++index) {
                run(name, index);
                ++failures;
            }
        }
        run({}, 0);
        std::cout << "LIFETIME " << pass << " recovered from " << failures << " injected failures" << std::endl;
    }
}

#define FORWARD(function) reinterpret_cast<PFN_##function>(vkGetDeviceProcAddr(device, #function))

#define TRACK_RESOURCE(Type, Create, Info, Destroy)                                                      \
    VKAPI_ATTR VkResult VKAPI_CALL Create(VkDevice device, const Info* info,                              \
                                          const VkAllocationCallbacks* allocator, Vk##Type* output)        \
    {                                                                                                    \
        if (trial && trial->Fail(#Type)) return VK_ERROR_OUT_OF_DEVICE_MEMORY;                            \
        const auto result = FORWARD(Create)(device, info, allocator, output);                             \
        if (result == VK_SUCCESS) Track(#Type, *output);                                                  \
        return result;                                                                                   \
    }                                                                                                    \
    VKAPI_ATTR void VKAPI_CALL Destroy(VkDevice device, Vk##Type value, const VkAllocationCallbacks* allocator) \
    {                                                                                                    \
        Drop(#Type, value);                                                                              \
        FORWARD(Destroy)(device, value, allocator);                                                      \
    }

#define TRACK_OBJECT(Type) TRACK_RESOURCE(Type, vkCreate##Type, Vk##Type##CreateInfo, vkDestroy##Type)

TRACK_OBJECT(ShaderModule)
TRACK_OBJECT(PipelineLayout)
TRACK_OBJECT(DescriptorSetLayout)
TRACK_OBJECT(DescriptorPool)
TRACK_OBJECT(QueryPool)
TRACK_OBJECT(RenderPass)
TRACK_OBJECT(Sampler)
TRACK_OBJECT(Framebuffer)
TRACK_OBJECT(Image)
TRACK_OBJECT(ImageView)
TRACK_OBJECT(Buffer)
TRACK_RESOURCE(DeviceMemory, vkAllocateMemory, VkMemoryAllocateInfo, vkFreeMemory)

VKAPI_ATTR VkResult VKAPI_CALL vkBindImageMemory(VkDevice device, VkImage image, VkDeviceMemory memory,
                                                 VkDeviceSize offset) {
    if (trial && trial->Fail("BindImage")) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    return FORWARD(vkBindImageMemory)(device, image, memory, offset);
}

VKAPI_ATTR VkResult VKAPI_CALL vkBindBufferMemory(VkDevice device, VkBuffer buffer, VkDeviceMemory memory,
                                                  VkDeviceSize offset) {
    if (trial && trial->Fail("BindBuffer")) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    return FORWARD(vkBindBufferMemory)(device, buffer, memory, offset);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateGraphicsPipelines(VkDevice device, VkPipelineCache cache, uint32_t count,
                                                         const VkGraphicsPipelineCreateInfo *info,
                                                         const VkAllocationCallbacks *allocator, VkPipeline *output) {
    drawDevice = device;
    if (trial && trial->Fail("Pipeline")) {
        std::fill_n(output, count, VK_NULL_HANDLE);
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    }
    const auto result = FORWARD(vkCreateGraphicsPipelines)(device, cache, count, info, allocator, output);
    for (uint32_t i = 0; i < count; ++i) {
        Track("Pipeline", output[i]);
    }
    return result;
}

VKAPI_ATTR void VKAPI_CALL vkCmdDispatch(VkCommandBuffer command, uint32_t x, uint32_t y, uint32_t z) {
    const auto device = drawDevice;
    if (observedRenderer) {
        ++dispatches;
        if (!(observedRenderer->GetVoxelVolume() == expectedVolume)) ++changedVolumes;
    }
    FORWARD(vkCmdDispatch)(command, x, y, z);
}

VKAPI_ATTR void VKAPI_CALL vkCmdDraw(VkCommandBuffer command, uint32_t vertices, uint32_t instances,
                                     uint32_t firstVertex, uint32_t firstInstance) {
    const auto device = drawDevice;
    if (vertices == 6 && instances == 2) draws += "world ";
    if (vertices == 324 && instances == 3) draws += "model ";
    FORWARD(vkCmdDraw)(command, vertices, instances, firstVertex, firstInstance);
}

VKAPI_ATTR void VKAPI_CALL
vkDestroyPipeline(VkDevice device, VkPipeline value, const VkAllocationCallbacks *allocator) {
    Drop("Pipeline", value);
    FORWARD(vkDestroyPipeline)(device, value, allocator);
}

VKAPI_ATTR VkResult VKAPI_CALL vkAllocateDescriptorSets(VkDevice device, const VkDescriptorSetAllocateInfo *info,
                                                        VkDescriptorSet *output) {
    // Descriptor sets are implicitly released with the tracked pool.
    if (trial && trial->Fail("DescriptorSets")) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    return FORWARD(vkAllocateDescriptorSets)(device, info, output);
}

int main() {
    using namespace Prehistoric;
    try {
        Application app(false, true);
        auto *renderer = app.getEngineLayer()->getRenderingEngine()->getRenderer();
        auto *window = renderer->getWindow();
        auto *chain = dynamic_cast<VKSwapchain *>(window->getSwapchain());
        if (!chain) throw std::runtime_error("Vulkan required");
        auto *device = static_cast<VKDevice *>(window->getContext()->getDevices());
        auto atlas = static_cast<VKTexture *>(renderer->getFlareAtlas())->getImage()->getImageView();
        const std::initializer_list<Name> pipelineCalls{"ShaderModule", "Pipeline", "PipelineLayout", "DescriptorSets"};
        Exercise("temporal", pipelineCalls, [&] {
            VKTemporalPass pass(*chain->getRenderpass());
        });
        Exercise("fullscreen", pipelineCalls, [&] {
            VKRenderpass pass(device, chain, atlas);
        });
        Exercise("background", pipelineCalls, [&] {
            VKEnvironmentBackground pass(window);
            pass.RecreatePipeline();
        });
        Exercise("buffer", {"Buffer", "DeviceMemory", "BindBuffer"}, [&] {
            VKBuffer source(device, 256, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            VKBuffer copy(source);
            copy = source;
            if (copy.getBuffer() == source.getBuffer()) throw std::runtime_error("Shared buffer ownership");
            const auto buffer = copy.getBuffer();
            source = std::move(copy);
            if (source.getBuffer() != buffer || copy.getBuffer()) throw std::runtime_error("Invalid buffer move");
        });
        Exercise("borrowed image", {"ImageView"}, [&] {
            const auto image = chain->getSwapchainImages().front()->getImage();
            VKImage borrowed(device, image, 1, chain->getSwapchainImageFormat(), VK_IMAGE_ASPECT_COLOR_BIT);
        });
        CheckFrame(app, static_cast<VKRenderer &>(*renderer));
    } catch (const std::exception &error) {
        std::cerr << "LIFETIME error " << error.what() << std::endl;
        return 1;
    }
    std::cout << "LIFETIME PASS" << std::endl;
}
