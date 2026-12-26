#ifndef VK_RENDERPASS_H
#define VK_RENDERPASS_H

#include <vulkan/vulkan.h>
#include "platform/vulkan/util/VKDeviceHandle.h"
#include "VKVoxelCascades.h"
#include "platform/vulkan/texture/VKTexture.h"

#include "platform/vulkan/framework/device/VKDevice.h"
#include "platform/vulkan/rendering/framebuffer/VKFramebuffer.h"
#include "platform/vulkan/rendering/command/VKCommandBuffer.h"

namespace Prehistoric {
    class Water;
    class VKTemporalPass;
    class VKPresentation;
    class VKBuffer;
    class VKRenderer;
    class VKVoxelView;
    class VKSwapchain;
    class VKImage;

    enum class VKMeshPass { Scene, Receiver, LitReceiver, Visible };

    class VKRenderpass {
    public:
        VKRenderpass(VKDevice *device, VKSwapchain *swapchain, VkImageView flareAtlas);

        virtual ~VKRenderpass();
        void DrawPresentation(VkCommandBuffer command, VKRenderer& renderer, bool foreground);

        enum class Depth { Discard, Sample, LoadReceiver };
        void BeginRenderpass(VKCommandBuffer* commandBuffer, Vector4f clearColour,
                             const VKFramebuffer* target = nullptr, Depth depth = Depth::Discard);
        bool CanLoadReceiverDepth() const { return sceneWithReceiverDepth != VK_NULL_HANDLE; }

        struct WaterTargets {
            std::unique_ptr<VKTexture> reflection, refraction;
            std::unique_ptr<VKFramebuffer> reflectionFrame, refractionFrame;
        };

        WaterTargets &GetWaterTargets(const Water *water);

        void RetainWaterTargets(const std::vector<Water *> &active);

        Texture *getEditorOutput() const { return editorOutput.get(); }

        void PrepareVoxelScreen(bool traceIndirect, bool withRadiance);

        void BeginVoxelReceivers(VKCommandBuffer *buffer, bool withRadiance);

        void BoundReflectionDepth(VKCommandBuffer *buffer, VKRenderer &renderer);

        void TraceVoxelScreen(VKCommandBuffer *buffer, VKRenderer &renderer);

        VkDescriptorImageInfo VoxelScreenInput(int index, bool half) const;

        VKVoxelView &Voxels(uint32_t resolution, bool lighting);

        void EnsureVoxelCascades(VKRenderer &renderer) {
            cascades.Ensure(renderer);
        }

        void PrepareVoxelCascades(VkCommandBuffer cmd, VKRenderer &renderer);

        VkBuffer CascadeBuffer() const {
            return cascades.Buffer();
        }

        VkBuffer FarVoxelBuffer(unsigned cascade) const {
            return cascades.FarBuffer(cascade);
        }

        VkRenderPass OutputPass() const {
            return editorOutput ? editorPass : presentPass;
        }

        VkRenderPass getPresentPass() const { return presentPass; }

        void RenderHDR(VKCommandBuffer *commandBuffer, VKRenderer &renderer, bool bloomEnabled, bool underwater);

        VKPipelineHandle CreateFullscreenPipeline(const char *vertexPath, const char *fragmentPath,
                                                  VkPipelineLayout layout, VkRenderPass postPass = VK_NULL_HANDLE);

        VkRenderPass getReceiverPass() const { return receiverPass; }

        VkRenderPass getRenderPass() const { return renderpass; }

    private:
        friend class VKTemporalPass;
        // Declare pass dependencies before their users. Destruction runs in reverse,
        // including when scene or post-processing creation throws.
        VKRenderPassHandle renderpass, sceneWithReadableDepth, sceneWithReceiverDepth, receiverPass;
        VKRenderPassHandle bloomPass, presentPass, editorPass, reflectionDepthPass;
        VKSamplerHandle sampler, depthSampler;
        VKSetLayoutHandle hdrSetLayout, volumeSetLayout;
        VKDescriptorPoolHandle hdrPool, volumePool;
        VKPipelineLayoutHandle hdrLayout, volumeLayout, reflectionDepthLayout, traceLayout;
        VKPipelineHandle hdrPipeline, dofPipeline, bloomPipeline, volumePipeline, reflectionDepthPipeline;
        VKPipelineHandle tracePipeline, filteredTracePipeline;
        std::vector<VkDescriptorSet> temporalInputs;
        VkImageView bloomResult{};

        struct BloomDraw {
            VkFramebuffer framebuffer;
            VkExtent2D extent;
            VkDescriptorSet inputs;
            float settings[15];
        };

        std::unique_ptr<VKVoxelView> voxelPass;

        void RenderLitHDR(VKCommandBuffer *commandBuffer, VKRenderer &renderer, bool bloomEnabled, bool underwater);

        void CreateScenePass();

        void CreateVolumePass();

        void UpdateVolumeInputs(VKRenderer &renderer);

        VkFramebuffer volumeFramebuffer{};
        VkDescriptorSet volumeOutput{};
        std::vector<VkDescriptorSet> volumeSets;

        struct VolumeFrame {
            std::unique_ptr<VKBuffer> media;
            std::unique_ptr<VKBuffer> shadows;
        };

        std::vector<VolumeFrame> volumeBuffers;

        void CreatePostProcessing();

        VKRenderPassHandle CreateOutputPass(VkFormat format, VkImageLayout finalLayout, bool foreground = false);

        VkDescriptorSet CreateInputs(VkImageView source, VkImageView second);

        VKImage *CreateImage(VkExtent2D extent, VkSampleCountFlagBits samples);

        VKFramebuffer *CreateFramebuffer(VkRenderPass pass, VkExtent2D extent, uint32_t count, VkImageView *views);

        std::unique_ptr<VKTexture> editorOutput;
        VkFramebuffer editorFramebuffer{};
        VkImageView receiverRadiance{}, reflectionDepth{};
        VkFramebuffer reflectionDepthFrame{};
        VkImageView flareAtlas;
        VkDescriptorSet hdrInputs[2]{};
        VKFramebuffer *litReceiverFramebuffer{};
        VKFramebuffer *receiverFramebuffer{};
        VkImageView receiverImages[2]{}, indirectImages[2]{};
        VkFramebuffer indirectFrames[2]{};
        VkDescriptorSet receiverInputs{};
        bool filteredTrace = false;
        // Sequential water captures share attachments whose contents are discarded.
        std::unique_ptr<VKImage> captureDepth;
        std::unique_ptr<VKImage> foregroundDepth;
        VKVoxelCascades cascades;
        std::unique_ptr<VKPresentation> presentation;
        VKImage *captureEmission{};
        VKImage *captureMsaaColour{};
        VKImage *captureMsaaEmission{};
        VKImage *emissionTarget{};
        VKImage *emission{};
        VKFramebuffer *sceneFramebuffer{};
        std::vector<std::unique_ptr<VKImage> > images;
        std::vector<std::unique_ptr<VKFramebuffer> > framebuffers;
        std::unordered_map<const Water *, WaterTargets> waterTargets;
        std::unique_ptr<VKTemporalPass> temporalPass;
        std::vector<VkFramebuffer> presentFramebuffers;
        std::vector<BloomDraw> bloomDraws;

        VKDevice *device;
        VKSwapchain *swapchain;
    };
};

#endif
