#include "Includes.hpp"
#include "VKFramebuffer.h"
#include "platform/vulkan/util/VKDeviceHandle.h"

namespace Prehistoric {
    VKFramebuffer::VKFramebuffer(VkDevice device, VkRenderPass renderpass, uint32_t width, uint32_t height,
                                 size_t imageViewCount, VkImageView imageViews[])
        : device(device), extent{width, height} {
        VkFramebufferCreateInfo framebufferInfo = {};
        framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebufferInfo.renderPass = renderpass;
        framebufferInfo.attachmentCount = (uint32_t) imageViewCount;
        framebufferInfo.pAttachments = imageViews;
        framebufferInfo.width = width;
        framebufferInfo.height = height;
        framebufferInfo.layers = 1;

        CheckVulkan(vkCreateFramebuffer(device, &framebufferInfo, nullptr, &framebuffer), "vkCreateFramebuffer");
    }

    VKFramebuffer::~VKFramebuffer() {
        vkDestroyFramebuffer(device, framebuffer, nullptr);
    }
};