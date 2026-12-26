#pragma once

#include "platform/vulkan/util/VKDeviceHandle.h"

namespace Prehistoric {
    // One vertex/fragment pair can build several pipeline variants during pass creation.
    class VKPassShaders {
    public:
        VKPassShaders(VkDevice device, const char *vertexPath, const char *fragmentPath);

        struct Output {
            VkRenderPass pass;
            VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
            unsigned colourCount = 1;
            bool testDepth = false;
            bool writeDepth = false;
            bool blend = false;
            VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};

            static Output Scene(VkRenderPass pass, VkSampleCountFlagBits samples) {
                return {pass, samples, 2, true};
            }
        };

        VKPipelineHandle CreateOutputPipeline(VkPipelineLayout layout, const Output &output) const;

        VKPipelineHandle CreatePipeline(VkGraphicsPipelineCreateInfo info) const;

    private:
        VkDevice device;
        VKDeviceHandle<VkShaderModule, vkDestroyShaderModule> modules[2];
    };
}