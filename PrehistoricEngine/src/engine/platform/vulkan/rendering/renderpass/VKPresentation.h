#pragma once

#include "platform/vulkan/util/VKDeviceHandle.h"
#include <memory>
#include <vector>

namespace Prehistoric {
    class VKBuffer;
    class VKDevice;
    class VKRenderer;
    class VKRenderpass;
    class VKSwapchain;

    class VKPresentation {
    public:
        VKPresentation(VKDevice *device, VKSwapchain *swapchain);

        ~VKPresentation();

        void Draw(VkCommandBuffer command, VKRenderpass &owner, VKRenderer &renderer, bool foreground);

    private:
        VKDevice *device;
        VKSwapchain *swapchain;
        VKPipelineLayoutHandle layout;
        VKPipelineHandle world, model;
        std::vector<std::unique_ptr<VKBuffer> > streams;
    };
}