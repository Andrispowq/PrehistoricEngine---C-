#ifndef VK_IMAGE_H
#define VK_IMAGE_H

#include "platform/vulkan/util/VKDeviceHandle.h"

#include "platform/vulkan/framework/device/VKDevice.h"

#include "prehistoric/common/texture/Texture.h"
#include "prehistoric/core/resources/loaders/TextureLoader.h"

namespace Prehistoric {
    class VKImage {
    public:
        VKImage(VKDevice *device, uint32_t width, uint32_t height, uint32_t mipLevels, VkFormat format,
                VkImageTiling tiling,
                VkImageUsageFlags usage, VkSampleCountFlagBits samples, VkMemoryPropertyFlags memoryFlags,
                VkImageAspectFlagBits aspect, uint32_t layers = 1);

        VKImage(VKDevice *device, VkImage image, uint32_t mipLevels, VkFormat format, VkImageAspectFlagBits aspect);

        ~VKImage() = default;

        void UploadImageData(ImageData data);

        VkImageView getImageView() const { return imageView; }
        VkImage getImage() const { return image; }
        VkDeviceMemory getImageMemory() const { return imageMemory; }

        uint32_t getMipLevels() const { return mipLevels; }
        VkFormat getImageFormat() const { return format; }

        static VkFormat getFormat(ImageFormat format);

    private:
        VKDevice *device;

        uint32_t width, height, mipLevels;

        VkFormat format;
        VkImageLayout layout;

        void CreateView(VkImageAspectFlagBits aspect, uint32_t layers);

        // Swapchain images are borrowed. Both paths own the view.
        VkImage image{};
        VKMemoryHandle imageMemory;
        VKDeviceHandle<VkImage, vkDestroyImage> ownedImage;
        VKDeviceHandle<VkImageView, vkDestroyImageView> imageView;
    };
};

#endif