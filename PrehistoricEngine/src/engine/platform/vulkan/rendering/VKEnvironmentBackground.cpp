#include "Includes.hpp"
#include "VKEnvironmentBackground.h"
#include "VKAtmosphereParameters.h"
#include "prehistoric/core/modules/atmosphere/Atmosphere.h"
#include "platform/vulkan/framework/context/VKContext.h"
#include "platform/vulkan/framework/swapchain/VkSwapChain.h"
#include "platform/vulkan/rendering/renderpass/VKRenderpass.h"
#include "platform/vulkan/texture/VKTexture.h"
#include "prehistoric/application/Application.h"
#include "prehistoric/core/resources/loaders/TextureLoader.h"
#include "prehistoric/common/rendering/shaders/Shader.h"

namespace Prehistoric {
    namespace {
        constexpr VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

        struct BackgroundConstants {
            float rayX[4];
            float rayY[4];
            float rayCenter[4];
            AtmosphereParameters sky;
        };

        static_assert(offsetof(BackgroundConstants, sky) == AtmospherePushOffset);
        static_assert(sizeof(BackgroundConstants) == 120);

    }

    VKEnvironmentBackground::VKEnvironmentBackground(Window *window)
        : device((VKDevice *) window->getContext()->getDevices()),
          swapchain((VKSwapchain *) window->getSwapchain()) {
        VkDescriptorSetLayoutBinding binding{};
        binding.binding = 0;
        binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        binding.descriptorCount = 1;
        binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

        VkDescriptorSetLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        layoutInfo.bindingCount = 1;
        layoutInfo.pBindings = &binding;
        descriptorLayout.Create(device->getDevice(), vkCreateDescriptorSetLayout, layoutInfo);

        VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = 1;
        poolInfo.poolSizeCount = 1;
        poolInfo.pPoolSizes = &poolSize;
        descriptorPool.Create(device->getDevice(), vkCreateDescriptorPool, poolInfo);

        VkDescriptorSetAllocateInfo allocation{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocation.descriptorPool = descriptorPool;
        allocation.descriptorSetCount = 1;
        allocation.pSetLayouts = &descriptorLayout.Get();
        CheckVulkan(vkAllocateDescriptorSets(device->getDevice(), &allocation, &descriptorSet),
                    "vkAllocateDescriptorSets");

        VkPushConstantRange constants{stages, 0, sizeof(BackgroundConstants)};
        VkPipelineLayoutCreateInfo pipelineLayoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pipelineLayoutInfo.setLayoutCount = 1;
        pipelineLayoutInfo.pSetLayouts = &descriptorLayout.Get();
        pipelineLayoutInfo.pushConstantRangeCount = 1;
        pipelineLayoutInfo.pPushConstantRanges = &constants;
        pipelineLayout.Create(device->getDevice(), vkCreatePipelineLayout, pipelineLayoutInfo);

        RecreatePipeline();
    }

    void VKEnvironmentBackground::SetPrefilter(const VkDescriptorImageInfo &imageInfo) {
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = descriptorSet;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &imageInfo;

        vkUpdateDescriptorSets(device->getDevice(), 1, &write, 0, nullptr);
    }

    VkDescriptorImageInfo VKEnvironmentBackground::LoadSource(Window *window, const std::string& location) {
        if (location != sourceLocation) {
            texture.reset();
            sampler.Reset();
            sourceLocation = location;
        }
        if (!texture && !location.empty()) {
            auto source = std::unique_ptr<VKTexture>(
                static_cast<VKTexture *>(TextureLoader::LoadTexture(window, location, Bilinear, ClampToEdge)));

            VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(device->getPhysicalDevice(), source->getImage()->getImageFormat(),
                                                &properties);
            samplerInfo.magFilter = samplerInfo.minFilter =
                                    properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT
                                        ? VK_FILTER_LINEAR
                                        : VK_FILTER_NEAREST;
            samplerInfo.mipmapMode = samplerInfo.minFilter == VK_FILTER_LINEAR
                                         ? VK_SAMPLER_MIPMAP_MODE_LINEAR
                                         : VK_SAMPLER_MIPMAP_MODE_NEAREST;
            samplerInfo.maxLod = float(source->getImage()->getMipLevels() - 1);
            samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
            samplerInfo.addressModeV = samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            sampler.Create(device->getDevice(), vkCreateSampler, samplerInfo);
            texture = std::move(source);
        }
        return
        {
            sampler, texture ? texture->getImage()->getImageView() : VK_NULL_HANDLE,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
        };
    }

    VKEnvironmentBackground::~VKEnvironmentBackground() = default;

    void VKEnvironmentBackground::RecreatePipeline() {
        auto *pass = swapchain->getRenderpass();
        const char *vertex = "vulkan/background/background_VS.spv";
        auto atmosphere = pass->CreateFullscreenPipeline(vertex, "vulkan/atmosphere/scattering_FS.spv", pipelineLayout);
        auto background = pass->CreateFullscreenPipeline(vertex, "vulkan/background/background_FS.spv", pipelineLayout);
        atmospherePipeline = std::move(atmosphere);
        pipeline = std::move(background);
    }

    void VKEnvironmentBackground::Draw(VkCommandBuffer commandBuffer, const Camera *camera,
                                       const Atmosphere *atmosphere, float lod) const {
        VkPipeline selected = atmosphere ? atmospherePipeline : pipeline;
        if (!atmosphere && !texture) return;
        // Remove translation from the actual view matrix, retaining camera rotation.
        Matrix4f view = camera->getViewMatrix();
        view.m[12] = view.m[13] = view.m[14] = 0.0f;
        Matrix4f inverse = (camera->getProjectionMatrix() * view).Invert();
        BackgroundConstants constants{};
        constants.rayX[3] = lod;

        for (int axis = 0; axis < 3; ++axis) {
            constants.rayX[axis] = inverse.m[axis];
            constants.rayY[axis] = inverse.m[4 + axis];
            constants.rayCenter[axis] = inverse.m[8 + axis] + inverse.m[12 + axis];
        }
        if (atmosphere) {
            constants.sky = GetAtmosphereParameters(*atmosphere);
        }
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, selected);

        if (!atmosphere) {
            vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1,
                                    &descriptorSet, 0,
                                    nullptr);
        }
        vkCmdPushConstants(commandBuffer, pipelineLayout, stages, 0, sizeof(constants), &constants);
        vkCmdDraw(commandBuffer, 3, 1, 0, 0);
    }
}