#include "Includes.hpp"
#include "VKRenderer.h"
#include "VKShadowPass.h"
#include "VKVoxelView.h"
#include "VKWaterSimulation.h"
#include "prehistoric/core/modules/water/Water.h"
#include "prehistoric/core/modules/water/WaterCapture.h"
#include "platform/vulkan/rendering/pipeline/VKGraphicsPipeline.h"
#include "VKEnvironmentBackground.h"
#include "VKAtmosphereParameters.h"
#include "VKEnvironmentLighting.h"
#include "platform/vulkan/texture/VKTexture.h"
#include "prehistoric/application/Application.h"
#include "prehistoric/core/resources/loaders/TextureLoader.h"

#include "prehistoric/core/node/component/renderer/RenderableComponent.h"

#include "platform/vulkan/framework/context/VKContext.h"
#include "platform/vulkan/framework/swapchain/VKSwapchain.h"
#include "platform/vulkan/rendering/shaders/VkShader.h"
#include "platform/vulkan/rendering/shaders/pbr/VKPBRShader.h"

#include "prehistoric/core/resources/AssetManager.h"

namespace Prehistoric {
    VKRenderer::VKRenderer(Window *window, Camera *camera, AssembledAssetManager *manager)
        : Renderer(window, camera, manager), commandPool(nullptr), renderpass(nullptr) {
        voxelSettings.halfResolution = voxelSettings.directionalMips = true;
        voxelSettings.traceDepth = 4;
        voxelMilliseconds.fill(-1);
        VKContext *context = (VKContext *) window->getContext();
        VKSwapchain *swapchain = (VKSwapchain *) window->getSwapchain();

        VKDevice *device = (VKDevice *) context->getDevices();

        shadows = std::make_unique<VKShadowPass>(device);
        renderpass = std::make_unique<VKRenderpass>(device, swapchain,
                                                    static_cast<VKTexture *>(getFlareAtlas())->getImage()->
                                                    getImageView());

        size_t NumImages = swapchain->getSwapchainImages().size();

        //Create command pool
        commandPool = std::make_unique<VKCommandPool>(device);

        for (size_t i = 0; i < NumImages; i++) {
            commandPool->AddCommandBuffer();
        }

        swapchain->setRenderpass(renderpass.get());
        //A nastly little cheat to avoid modifying everything in the Pipeline system because the Vulkan Graphics Pipelines require the renderpass
        background = std::make_unique<VKEnvironmentBackground>(window);
    }

    void VKRenderer::RequestEnvironmentBake() {
        bakeRequested = true;
    }

    Texture *VKRenderer::getOutputTexture() const {
        return renderpass->getEditorOutput();
    }

    void VKRenderer::UpdateEnvironmentLighting() {
        auto capture = EnvironmentCaptureSource::FromScene(
            atmosphere, 0, environmentObject);
        capture.includeSunDisk = !capture.scattering || ShadowCascades::FindSun(*this) != atmosphere->getSun();
        if (!bakeRequested && !environmentCapture.NeedsBake(capture, __EnvironmentMapConfig.atmosphereRefreshSeconds))
            return;
        ResetTemporalHistory();
        bool captureSky = capture.scattering;
        auto *device = static_cast<VKDevice *>(window->getContext()->getDevices());
        VkDescriptorImageInfo source{};
        std::unique_ptr<VKTexture> fallback;
        if (!captureSky) {
            source = background->LoadSource(window, capture.panorama);
            if (!source.imageView) {
                fallback.reset(static_cast<VKTexture *>(TextureLoader::LoadTexture(window,
                    "engine://textures/default.png", Bilinear, ClampToEdge)));
                source = {
                    fallback->getSampler(), fallback->getImage()->getImageView(),
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                };
            }
        }

        VkPhysicalDeviceProperties properties;
        vkGetPhysicalDeviceProperties(device->getPhysicalDevice(), &properties);
        const auto limit = properties.limits.maxImageDimensionCube;
        const bool editor = Application::Get().isEditor();
        // The sample caps startup bake cost. The editor exposes these sizes to the user.
        uint32_t irradianceSize = std::clamp(__EnvironmentMapConfig.irradianceMapResolution, 1u, editor ? limit : 64u);
        uint32_t prefilterSize = std::clamp(__EnvironmentMapConfig.prefilterMapResolution, editor ? 1u : 2u,
                                            editor ? limit : 256u);
        uint32_t levels = editor
                              ? std::max(1u, __EnvironmentMapConfig.prefilterLevels)
                              : std::clamp(__EnvironmentMapConfig.prefilterLevels, 2u, 9u);
        const char *captureShader = captureSky ? "vulkan/atmosphere/capture_CS.spv" : "vulkan/ibl/convert_CS.spv";
        environmentLighting = std::make_unique<VKEnvironmentLighting>(
            device->getPhysicalDevice(), device->getDevice(), device->getGraphicsQueue().getQueue(),
            device->getQueueFamilyIndices().graphicsFamily, source, irradianceSize, prefilterSize, levels,
            std::clamp(__EnvironmentMapConfig.environmentMapResolution, 1u, limit),
            ResourceLoader::LoadShaderVK(captureShader),
            ResourceLoader::LoadShaderVK("vulkan/ibl/ibl_CS.spv"), VKEnvironmentLighting::DefaultLutSize,
            VKEnvironmentLighting::DefaultSamples, captureSky ? &capture.sky : nullptr, environmentLighting.get(),
            capture.includeSunDisk, capture.worldToEnvironment.m);
        environmentCapture.Complete(capture);
        bakeRequested = false;
        if (!captureSky && !fallback) background->SetPrefilter(environmentLighting->getPrefilter());
    }

    VKRenderer::~VKRenderer() {
        vkDeviceWaitIdle(((VKDevice *) window->getContext()->getDevices())->getDevice());
    }

    RenderExtent VKRenderer::GetRenderExtent() const {
        const auto extent = static_cast<VKSwapchain *>(window->getSwapchain())->getSwapchainExtent();
        return {extent.width, extent.height};
    }

    std::vector<unsigned> VKRenderer::GetSupportedSampleCounts() const {
        return static_cast<VKSwapchain *>(window->getSwapchain())->GetSupportedSampleCounts();
    }

    unsigned VKRenderer::GetSampleCount() const {
        return unsigned(static_cast<VKSwapchain *>(window->getSwapchain())->getSceneSamples());
    }

    void VKRenderer::PrepareRendering() {
        VKSwapchain *swapchain = (VKSwapchain *) window->getSwapchain();
        frameReady = false;
        int framebufferWidth, framebufferHeight;
        glfwGetFramebufferSize((GLFWwindow *) window->getWindowHandle(), &framebufferWidth, &framebufferHeight);
        if (framebufferWidth == 0 || framebufferHeight == 0)
            return;

        if (ApplyPendingSampleCount()) window->setResized(true);

        if (window->isResized()) {
            PR_PROFILE("Resizing window");

            VKContext *context = (VKContext *) window->getContext();
            VKDevice *device = (VKDevice *) context->getDevices();
            vkDeviceWaitIdle(device->getDevice());

            ResetTemporalHistory();

            renderpass.reset();

            swapchain->SetWindowSize((uint32_t) framebufferWidth, (uint32_t) framebufferHeight);
            VkExtent2D extent = swapchain->getSwapchainExtent();
            uint32_t width = extent.width;
            uint32_t height = extent.height;
            camera->SetProjection(camera->getFov(), (float) width, (float) height);

            renderpass = std::make_unique<VKRenderpass>(device, swapchain,
                                                        static_cast<VKTexture *>(getFlareAtlas())->getImage()->
                                                        getImageView());
            swapchain->setRenderpass(renderpass.get());

            size_t NumImages = swapchain->getSwapchainImages().size();

            //Create command pool
            commandPool->DeleteCommandBuffers();
            for (size_t i = 0; i < NumImages; i++) {
                commandPool->AddCommandBuffer();
            }

            ResizePipelines(width, height);

            background->RecreatePipeline();

            window->setResized(false);
        }

        if (!swapchain->GetNextImageIndex())
            return;
        frameReady = true;
    }

    void VKRenderer::EndRendering() {
        if (frameReady) {
            PR_PROFILE("Submitting");
            window->Render(getDrawCommandBuffer());
            auto* gpu = static_cast<VKDevice*>(window->getContext()->getDevices());
            if (gpu->CountsVoxelVisibility() && !voxelSettings.debugView) {
                vkQueueWaitIdle(gpu->getGraphicsQueue().getQueue());
                for (const auto& entry : frameDescriptors)
                    if (auto* pbr = dynamic_cast<VKPBRShader*>(entry.first)) pbr->ReportVisibilityCounts();
            }
            CommitTemporalFrame();
        }

        waters.clear();
        ClearFrameSubmissions();
    }

    bool VKRenderer::SupportsVoxelGrid(const VoxelSettings &settings) const {
        const int size = settings.resolution;
        const auto snapshot = VoxelSnapshotBytes(size, voxelCascadeCount);
        if (!VoxelOffsetsFit(snapshot)) return false;
        auto *gpu = static_cast<VKDevice *>(window->getContext()->getDevices());
        VkPhysicalDeviceProperties properties;
        vkGetPhysicalDeviceProperties(gpu->getPhysicalDevice(), &properties);
        VkPhysicalDeviceMemoryProperties memory;
        vkGetPhysicalDeviceMemoryProperties(gpu->getPhysicalDevice(), &memory);
        VkDeviceSize heap = 0;
        for (unsigned i = 0; i < memory.memoryHeapCount; ++i) {
            if (memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) {
                heap = std::max(heap, memory.memoryHeaps[i].size);
            }
        }
        const VoxelLimits limits{properties.limits.maxStorageBufferRange, std::min<uint64_t>(heap / 4, 768ull << 20)};
        const auto grid = VKVoxelView::GridBytes(size, true);
        const auto far = VoxelCascadeCount(voxelCascadeCount) - 1;
        auto working = grid + far * VKVoxelView::GridBytes(64, true);
        if (size <= 128) working += VoxelFilterBytes(size) + far * VoxelFilterBytes(64);
        return grid <= limits.storageRange && limits.Fits(snapshot, working);
    }

    Renderer::VoxelTimings VKRenderer::GetVoxelTimings() const {
        return {
            {
                {"Geometry bake", voxelMilliseconds[VKVoxelView::Geometry]},
                {"Occlusion and injection", voxelMilliseconds[VKVoxelView::Injection]},
                {"Bounce propagation", voxelMilliseconds[VKVoxelView::Bounces]},
                {"Final radiance mips", voxelMilliseconds[VKVoxelView::Mips]},
                {"Cone tracing", voxelMilliseconds[VKVoxelView::Trace]},
                {"Main shading and GI composite", voxelMilliseconds[VKVoxelView::Shading]},
                {"Receiver shading", voxelMilliseconds[VKVoxelView::Receivers]},
                {"Cascade texture upload", voxelMilliseconds[VKVoxelView::FilterUpload]},
                {"Cascade update (includes bounces)", voxelMilliseconds[VKVoxelView::CascadeUpdate]}
            }
        };
    }

    VkDescriptorImageInfo VKRenderer::GetVoxelScreenInput(int index) const {
        const bool receivers = index < 2 && (ambientOcclusion.active() || screenSpaceReflections);
        const bool available = index >= 3 ? screenSpaceReflections : voxelSettings.globalIllumination || receivers;
        return available
                   ? renderpass->VoxelScreenInput(index, voxelSettings.halfResolution)
                   : environmentLighting->getBRDF();
    }

    VkBuffer VKRenderer::GetVoxelGeometryBuffer(unsigned cascade) const {
        if (cascade >= MaxVoxelCascades || !SupportsVoxelGrid(voxelSettings)) return VK_NULL_HANDLE;
        if (cascade == 0) return renderpass->Voxels(voxelSettings.resolution, true).Buffer();
        return cascade < voxelCascadeCount ? renderpass->FarVoxelBuffer(cascade) : VK_NULL_HANDLE;
    }

    VkBuffer VKRenderer::GetVoxelBuffer() const {
        return voxelSettings.globalIllumination || voxelSettings.voxelSunShadows
                   ? renderpass->CascadeBuffer()
                   : VK_NULL_HANDLE;
    }

    void VKRenderer::RenderScene() {
        if (voxelSettings.debugView) {
            getDrawCommandBuffer()->BindBuffer();
            return;
        }
        const bool gi = voxelSettings.globalIllumination;
        const bool cascades = gi || voxelSettings.voxelSunShadows;
        if (cascades) renderpass->EnsureVoxelCascades(*this);
        renderpass->RetainWaterTargets(waters);
        for (auto *water: waters) {
            renderpass->GetWaterTargets(water);
            water->captureDepthScale = MakeWaterCapture(camera->getViewMatrix(),
                                                        UseTemporalEffects()
                                                            ? temporalHistory.projection
                                                            : camera->getProjectionMatrix(),
                                                        camera->getPosition(), water->height(), false, true).depthScale;
        }
        const auto extent = static_cast<VKSwapchain *>(window->getSwapchain())->getSwapchainExtent();
        shadows->Prepare(*this, float(extent.width) / extent.height);
        const bool needReceivers = gi || ambientOcclusion.active() || screenSpaceReflections;
        if (needReceivers) renderpass->PrepareVoxelScreen(gi, screenSpaceReflections);
        PrepareDescriptors();
        ProcessDraws(nullptr);

        auto *swapchain = static_cast<VKSwapchain *>(window->getSwapchain());
        uint32_t index = swapchain->getAquiredImageIndex();
        VKCommandBuffer *buffer = commandPool->getCommandBuffer(index);
        buffer->BindBuffer();
        if (cascades) renderpass->PrepareVoxelCascades(buffer->getCommandBuffer(), *this);
        shadows->Record(*this, buffer);
        auto *timers = gi ? &renderpass->Voxels(voxelSettings.resolution, true) : nullptr;
        if (needReceivers) {
            if (timers) timers->Mark(buffer->getCommandBuffer(), VKVoxelView::Receivers, false);
            renderpass->BeginVoxelReceivers(buffer, screenSpaceReflections);
            ProcessDraws(buffer, nullptr, screenSpaceReflections ? VKMeshPass::LitReceiver : VKMeshPass::Receiver);
            vkCmdEndRenderPass(buffer->getCommandBuffer());
            if (timers) timers->Mark(buffer->getCommandBuffer(), VKVoxelView::Receivers, true);
            if (screenSpaceReflections) renderpass->BoundReflectionDepth(buffer, *this);
            if (gi) renderpass->TraceVoxelScreen(buffer, *this);
        }
        for (auto *water: waters) {
            ProceduralConfigScope scope(water);
            water->simulation().Record(buffer->getCommandBuffer(), water->GetSimulationTime());
            auto &targets = renderpass->GetWaterTargets(water);
            for (bool reflected: {true, false}) {
                const Matrix4f view = camera->getViewMatrix();
                const Matrix4f projection = camera->getProjectionMatrix();
                const auto pass = MakeWaterCapture(view, UseTemporalEffects() ? temporalHistory.projection : projection,
                                                   camera->getPosition(), water->height(), reflected,
                                                   true);
                const auto target = reflected ? targets.reflectionFrame.get() : targets.refractionFrame.get();
                renderpass->BeginRenderpass(buffer, Vector4f(0, 0, 0, 1), target);
                if (pass.sky) {
                    camera->setViewMatrix(pass.view);
                    camera->setProjectionMatrix(pass.projection);
                    background->Draw(buffer->getCommandBuffer(), camera,
                                     atmosphere,
                                     environmentPreviewLod);
                    camera->setViewMatrix(view);
                    camera->setProjectionMatrix(projection);
                }
                if (pass.visible) {
                    const Matrix4f worldToClip = pass.clippedProjection * pass.view;
                    CaptureConstants constants{{}, {pass.eye.x, pass.eye.y, pass.eye.z, 1.0f}};
                    std::copy_n(worldToClip.m, 16, constants.worldToClip);
                    ProcessDraws(buffer, &constants);
                }
                vkCmdEndRenderPass(buffer->getCommandBuffer());
            }
        }
        if (timers) timers->Mark(buffer->getCommandBuffer(), VKVoxelView::Shading, false);
        // The entire opaque list must have taken part in the lit receiver pass, in the same order.
        const bool replay = gi && screenSpaceReflections && !isWireframeMode() &&
                            renderpass->CanLoadReceiverDepth() && !models_3d.empty() &&
            std::all_of(models_3d.begin(), models_3d.end(), [](const auto& batch)
            {
                return static_cast<VKGraphicsPipeline*>(batch.first)->HasVoxelReceiver();
            });
        const bool sampleDepth = UseTemporalEffects() || depthOfField.active() || !getVolumetricSpheres().empty();
        using Depth = VKRenderpass::Depth;
        renderpass->BeginRenderpass(buffer, swapchain->getClearColour(), nullptr,
                                    replay ? Depth::LoadReceiver : (sampleDepth ? Depth::Sample : Depth::Discard));
        background->Draw(buffer->getCommandBuffer(), camera,
                         atmosphere, environmentPreviewLod);
        ProcessDraws(buffer, nullptr, replay ? VKMeshPass::Visible : VKMeshPass::Scene);
        renderpass->DrawPresentation(buffer->getCommandBuffer(), *this, false);
        if (timers) timers->Mark(buffer->getCommandBuffer(), VKVoxelView::Shading, true);
    }

    void VKRenderer::RenderHDR() {
        const bool underwater = std::any_of(waters.begin(), waters.end(),
                                            [](const Water *water) {
                                                return water->GetSettings().underwaterPostProcessing && water->
                                                       isCameraUnderwater();
                                            });
        renderpass->RenderHDR(getDrawCommandBuffer(), *this, bloomEnabled && bloomIntensity > 0.0f, underwater);
    }

    void VKRenderer::FinishFrame() {
        VKCommandBuffer *buffer = getDrawCommandBuffer();
        if (auto *ui = Application::Get().getImGuiLayer()) ui->Draw();
        vkCmdEndRenderPass(buffer->getCommandBuffer());
        if (static_cast<VKDevice*>(window->getContext()->getDevices())->CountsVoxelVisibility())
        {
            VkMemoryBarrier readback{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            readback.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            readback.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(buffer->getCommandBuffer(), VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                 VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &readback, 0, nullptr, 0, nullptr);
        }
        buffer->UnbindBuffer();
    }

    void VKRenderer::PrepareDescriptors() {
        frameDescriptors.clear();
        for (const auto *batches: {&models_3d, &models_transparency}) {
            for (const auto &[pipeline, groups]: *batches) {
                auto &frame = frameDescriptors[static_cast<VKShader *>(pipeline->getShader())];
                auto *vertices = static_cast<VKGraphicsPipeline *>(pipeline)->getVertexBuffer();
                if (vertices->getType() == VertexBufferType::MESH) {
                    for (auto *material: static_cast<MeshVertexBuffer *>(vertices)->getModel().getMaterials())
                        if (material) frame.materials.try_emplace(material, frame.materials.size());
                }
                for (const auto &[material, objects]: groups) {
                    frame.materials.try_emplace(material, frame.materials.size());
                    for (auto *object: objects) {
                        auto *component = dynamic_cast<RendererComponent *>(object);
                        if (!component) continue;
                        for (const auto &[index, overrideMaterial]: component->getSubmeshOverrides())
                            frame.materials.try_emplace(overrideMaterial.get(), frame.materials.size());
                    }
                    frame.objects += static_cast<uint32_t>(objects.size());
                }
            }
        }
        for (const auto &[pipeline, objects]: models_2d)
            frameDescriptors[static_cast<VKShader *>(pipeline->getShader())].objects += static_cast<uint32_t>(objects.
                size());
        for (const auto &[shader, frame]: frameDescriptors) {
            shader->EnsureDescriptorCapacity(std::max(frame.objects, static_cast<uint32_t>(frame.materials.size())));
            for (const auto &[material, slot]: frame.materials)
                shader->UpdateMaterialUniforms(material, slot);
        }
    }

    void VKRenderer::ProcessDraws(VKCommandBuffer* buffer, const CaptureConstants* capture, VKMeshPass pass) {
        const bool receivers = pass == VKMeshPass::Receiver || pass == VKMeshPass::LitReceiver;
        // Each shader owns its descriptor pool. Both traversals assign the same slots.
        std::unordered_map<VKShader *, uint32_t> objectSlots;
        Material *fallback = nullptr;
        MeshVertexBuffer *mesh = nullptr;
        VKShader *shader = nullptr;
        auto begin = [&](Pipeline *pipeline, bool wireframe) {
            shader = static_cast<VKShader *>(pipeline->getShader());
            mesh = nullptr;
            auto *graphics = static_cast<VKGraphicsPipeline *>(pipeline);
            if (receivers && !graphics->HasVoxelReceiver()) {
                shader = nullptr;
                return;
            }
            if (buffer) graphics->BindPipeline(buffer, wireframe, pass);
        };
        uint32_t lastSelected = 0;
        auto beginScene = [&](Pipeline *pipeline) {
            begin(pipeline, isWireframeMode());
            if (!shader) return;
            if (buffer) {
                auto *vertices = static_cast<VKGraphicsPipeline *>(pipeline)->getVertexBuffer();
                if (vertices->getType() == VertexBufferType::MESH)
                    mesh = static_cast<MeshVertexBuffer *>(vertices);
                lastSelected = 0;
                constexpr CaptureConstants mainView{};
                vkCmdPushConstants(buffer->getCommandBuffer(), shader->GetPipelineLayout(),
                                   VK_SHADER_STAGE_ALL_GRAPHICS,
                                   0, sizeof(mainView), capture ? capture : &mainView);
                shader->BindGlobalSets();
            } else shader->UpdateGlobalUniforms(this);
        };
        auto material = [&](Pipeline *, Material *material) {
            if (!shader) return;
            fallback = material;
            if (buffer && !mesh) shader->BindTextureSets(frameDescriptors.at(shader).materials.at(material));
        };
        auto object = [&](Pipeline *pipeline, RenderableComponent *renderable) {
            ProceduralConfigScope scope(renderable->getParent());
            if (!shader) return;
            if (buffer) {
                auto slot = objectSlots[shader]++;
                if (capture && !renderable->hasReflection()) return;
                shader->BindObjectSets(slot);
                if (!mesh) {
                    pipeline->RenderPipeline();
                    return;
                }
                const auto &materials = frameDescriptors.at(shader).materials;
                Material *bound = nullptr;
                for (uint32_t i = 0; i < mesh->getSubmeshCount(); ++i) {
                    const uint32_t selectedPart = !capture && !receivers && isSelected(renderable->getParent(), i);
                    if (selectedPart != lastSelected) {
                        vkCmdPushConstants(buffer->getCommandBuffer(), shader->GetPipelineLayout(),
                                           VK_SHADER_STAGE_ALL_GRAPHICS, offsetof(CaptureConstants, selected),
                                           sizeof(selectedPart), &selectedPart);
                        lastSelected = selectedPart;
                    }
                    auto *selected = renderable->ResolveSubmeshMaterial(mesh->getModel(), i, fallback);
                    if (selected != bound) {
                        shader->BindTextureSets(materials.at(selected));
                        bound = selected;
                    }
                    mesh->Draw(buffer, i);
                }
            } else {
                shader->UpdateObjectUniforms(renderable->getParent(), objectSlots[shader]++);
            }
        };
        auto end = [&](Pipeline *pipeline) {
            if (buffer && shader) pipeline->UnbindPipeline();
        };
        VisitBatches(models_3d, beginScene, material, object, end);
        if (capture || receivers) return;
        pass = VKMeshPass::Scene;
        VisitBatches(models_transparency, beginScene, material, object, end);
        for (const auto &[pipeline, objects]: models_2d) {
            begin(pipeline, false);
            for (RenderableComponent *renderable: objects) {
                object(pipeline, renderable);
            }
            end(pipeline);
        }
    }
}
