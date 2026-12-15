#pragma once

#include "platform/vulkan/util/VKUtil.h"
#include "prehistoric/common/rendering/VoxelCascades.h"

namespace Prehistoric {
    // Near-grid cache only. Far grids and propagation read the packed snapshot.
    class VKVoxelTextures {
        struct Chain {
            VkImage image{};
            VkImageView view{};
            VkDeviceMemory memory{};
            uint32_t levels = 0;
        };
        std::array<Chain, 7> chains{};
        VkSampler sampler{};
        VkDevice device{};
        bool ready = false;
        static constexpr auto format = VK_FORMAT_R16G16B16A16_SFLOAT;

        void Create(VKDevice& gpu, Chain& chain, uint32_t size) {
            for (auto n = size; n; n >>= 1) ++chain.levels;
            VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            image.imageType = VK_IMAGE_TYPE_3D;
            image.format = format;
            image.extent = {size, size, size};
            image.mipLevels = chain.levels;
            image.arrayLayers = 1;
            image.samples = VK_SAMPLE_COUNT_1_BIT;
            image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
            if (vkCreateImage(device, &image, nullptr, &chain.image) != VK_SUCCESS)
                throw std::runtime_error("VXGI texture creation failed");
            VkMemoryRequirements requirements{};
            vkGetImageMemoryRequirements(device, chain.image, &requirements);
            VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            allocation.allocationSize = requirements.size;
            allocation.memoryTypeIndex = VKUtil::FindMemoryType(gpu.getPhysicalDevice(), requirements.memoryTypeBits,
                                                                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            if (vkAllocateMemory(device, &allocation, nullptr, &chain.memory) != VK_SUCCESS ||
                vkBindImageMemory(device, chain.image, chain.memory, 0) != VK_SUCCESS)
                throw std::runtime_error("VXGI texture allocation failed");
            VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            view.image = chain.image;
            view.viewType = VK_IMAGE_VIEW_TYPE_3D;
            view.format = format;
            view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, chain.levels, 0, 1};
            if (vkCreateImageView(device, &view, nullptr, &chain.view) != VK_SUCCESS)
                throw std::runtime_error("VXGI texture view failed");
        }

    public:
        VKVoxelTextures() = default;
        VKVoxelTextures(const VKVoxelTextures&) = delete;
        ~VKVoxelTextures() {
            if (!device) return;
            for (const auto& chain : chains) {
                vkDestroyImageView(device, chain.view, nullptr);
                vkDestroyImage(device, chain.image, nullptr);
                vkFreeMemory(device, chain.memory, nullptr);
            }
            vkDestroySampler(device, sampler, nullptr);
        }

        bool Init(VKDevice& gpu, uint32_t size) {
            device = gpu.getDevice();
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(gpu.getPhysicalDevice(), format, &properties);
            const auto required = VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
            if ((properties.optimalTilingFeatures & required) != required) return false;
            VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            info.minFilter = info.magFilter = VK_FILTER_LINEAR;
            info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            info.maxLod = 16;
            info.addressModeU = info.addressModeV = info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            if (vkCreateSampler(device, &info, nullptr, &sampler) != VK_SUCCESS) return false;
            for (unsigned i = 0; i < chains.size(); ++i) Create(gpu, chains[i], i ? size / 2 : size);
            return true;
        }

        void Bind(VkDescriptorSet set) const {
            std::array<VkDescriptorImageInfo, 7> inputs{};
            for (unsigned i = 0; i < chains.size(); ++i)
                inputs[i] = {sampler, chains[i].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet = set;
            write.dstBinding = 2;
            write.descriptorCount = uint32_t(inputs.size());
            write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            write.pImageInfo = inputs.data();
            vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
        }

        void Upload(VkCommandBuffer cmd, VkBuffer source, uint32_t n) {
            std::array<VkImageMemoryBarrier, 7> barriers{};
            for (unsigned i = 0; i < chains.size(); ++i) {
                auto& b = barriers[i];
                b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                b.image = chains[i].image;
                b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, chains[i].levels, 0, 1};
                b.oldLayout = ready ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
                b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                b.srcAccessMask = ready ? VK_ACCESS_SHADER_READ_BIT : 0;
                b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            }
            VkMemoryBarrier sourceReady{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            sourceReady.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            sourceReady.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                                 1, &sourceReady, 0, nullptr, uint32_t(barriers.size()), barriers.data());
            VkDeviceSize offset = ((VoxelPyramid(n) + 2 * n*n*n + 1) & ~1u) * 4ull;
            for (unsigned i = 0; i < chains.size(); ++i) {
                std::array<VkBufferImageCopy, 16> copies{};
                auto width = i ? n / 2 : n;
                for (unsigned level = 0; level < chains[i].levels; ++level, width >>= 1) {
                    copies[level].bufferOffset = offset;
                    copies[level].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
                    copies[level].imageExtent = {width, width, width};
                    offset += 8ull * width * width * width;
                }
                vkCmdCopyBufferToImage(cmd, source, chains[i].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                       chains[i].levels, copies.data());
                auto& b = barriers[i];
                b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            }
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
                                 0, nullptr, 0, nullptr, uint32_t(barriers.size()), barriers.data());
            ready = true;
        }
    };
}
