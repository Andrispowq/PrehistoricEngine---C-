#include "Includes.hpp"
#include "VKPresentation.h"
#include "VKPassShaders.h"
#include "VKRenderpass.h"
#include "platform/vulkan/rendering/VKRenderer.h"

namespace Prehistoric {
    VKPresentation::VKPresentation(VKDevice *device, VKSwapchain *swapchain)
        : device(device), swapchain(swapchain), streams(2 * swapchain->getSwapchainImages().size()) {
        VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT, 0, 64};
        VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        info.pushConstantRangeCount = 1;
        info.pPushConstantRanges = &range;
        layout.Create(device->getDevice(), vkCreatePipelineLayout, info);
    }

    VKPresentation::~VKPresentation() = default;

    void VKPresentation::Draw(VkCommandBuffer command, VKRenderpass &owner, VKRenderer &renderer, bool foreground) {
        auto &frame = renderer.presentation;
        auto &instances = foreground ? frame.foreground : frame.effects;
        auto &pipeline = foreground ? model : world;
        if (!pipeline) {
            const char *fragment = foreground
                                       ? "vulkan/presentation/model.frag.spv"
                                       : "vulkan/presentation/effect.frag.spv";
            VKPassShaders shaders(device->getDevice(), "vulkan/presentation/instance.vert.spv", fragment);
            auto output = foreground
                              ? VKPassShaders::Output{owner.OutputPass()}
                              : VKPassShaders::Output::Scene(owner.getRenderPass(), swapchain->getSceneSamples());
            output.testDepth = true;
            output.writeDepth = foreground;
            output.blend = !foreground;
            VkVertexInputBindingDescription binding{0, sizeof(PresentationInstance), VK_VERTEX_INPUT_RATE_INSTANCE};
            VkVertexInputAttributeDescription attributes[6]{};
            for (unsigned i = 0; i < std::size(attributes); ++i) {
                attributes[i] = {i, 0, VK_FORMAT_R32G32B32A32_SFLOAT, i * 16};
            }
            output.vertex.vertexBindingDescriptionCount = 1;
            output.vertex.pVertexBindingDescriptions = &binding;
            output.vertex.vertexAttributeDescriptionCount = std::size(attributes);
            output.vertex.pVertexAttributeDescriptions = attributes;
            pipeline = shaders.CreateOutputPipeline(layout, output);
        }

        // Separate uploads for each acquired image and each pass. Never overwrite an in-flight batch.
        auto &stream = streams[2 * swapchain->getAquiredImageIndex() + unsigned(foreground)];
        const size_t bytes = instances.size() * sizeof(PresentationInstance);
        if (!stream || stream->getSize() < bytes) {
            stream = std::make_unique<VKBuffer>(device, std::max<size_t>(bytes, 65536),
                                                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        }
        stream->MapMemory(0, bytes);
        stream->Store(instances.data());
        stream->UnmapMemory();
        const auto extent = swapchain->getSwapchainExtent();
        VkRect2D rect{{0, 0}, extent};
        VkViewport viewport{0, 0, float(extent.width), float(extent.height), 0, 1};
        auto projection = renderer.getCamera()->getViewProjectionMatrix();
        if (foreground) {
            VkClearAttachment clear{};
            clear.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
            clear.clearValue.depthStencil.depth = 1;
            VkClearRect full{rect, 0, 1};
            vkCmdClearAttachments(command, 1, &clear, 1, &full);
            projection = Matrix4f::PerspectiveProjection(frame.fov, viewport.width / viewport.height, 0.015f, 5.0f);
            projection.m[5] *= -1;
        }
        VkDeviceSize offset = 0;
        vkCmdSetViewport(command, 0, 1, &viewport);
        vkCmdSetScissor(command, 0, 1, &rect);
        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindVertexBuffers(command, 0, 1, &stream->getBuffer(), &offset);
        vkCmdPushConstants(command, layout, VK_SHADER_STAGE_VERTEX_BIT, 0, 64, projection.m);
        vkCmdDraw(command, foreground ? 324 : 6, uint32_t(instances.size()), 0, 0);
    }
}