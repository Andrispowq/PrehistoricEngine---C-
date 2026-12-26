#pragma once

#include "platform/vulkan/util/VKUtil.h"
#include "prehistoric/common/rendering/VoxelCascades.h"

namespace Prehistoric {
    inline uint64_t VoxelRadianceOffset(unsigned edge) {
        // Align the radiance chain following occupancy, surface and emission to two words.
        return ((VoxelPyramid(edge) + 2 * VoxelCells(edge) + 1) & ~1ull) * sizeof(uint32_t);
    }

    class VKVoxelTextures {
        struct Chain {
            VkImage image{};
            VkImageView view{};
            VkDeviceMemory memory{};
            uint32_t levels = 0;
        };
        static constexpr unsigned nearChains = 7, chainCount = nearChains + 2;
        std::array<Chain, chainCount> chains{};
        unsigned cascades = 0;
        VkSampler sampler{};
        VkDevice device{};
        bool ready = false;
        static constexpr auto format = VK_FORMAT_R16G16B16A16_SFLOAT;

        void Create(VKDevice& gpu, Chain& chain, uint32_t size, uint32_t layers = 1)
        {
            for (auto n = size; n; n >>= 1) ++chain.levels;
            VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            image.imageType = VK_IMAGE_TYPE_3D;
            image.format = format;
            image.extent = {size, size, size * layers};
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

        unsigned CascadeCount() const { return cascades; }

        bool Init(VKDevice& gpu, uint32_t size, unsigned count)
        {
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
            cascades = count;
            for (unsigned i = 0; i < nearChains; ++i) Create(gpu, chains[i], i ? size / 2 : size);
            if (count > 1)
            {
                Create(gpu, chains[nearChains], 64, count - 1);
                Create(gpu, chains[nearChains + 1], 32, 6 * (count - 1));
            }
            return true;
        }

        void Bind(VkDescriptorSet set) const {
            std::array<VkDescriptorImageInfo, chainCount> inputs{};
            for (unsigned index = 0; index < chains.size(); ++index)
            {
                auto view = chains[index].view ? chains[index].view : chains[0].view;
                inputs[index] = {sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            }
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet = set;
            write.dstBinding = 2;
            write.descriptorCount = uint32_t(inputs.size());
            write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            write.pImageInfo = inputs.data();
            vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
        }

        void Upload(VkCommandBuffer cmd, const std::array<VkBuffer, MaxVoxelCascades>& sources,
                    unsigned resolution, unsigned work)
        {
            std::array<VkImageMemoryBarrier, chainCount> barriers{};
            unsigned barrierCount = 0;
            for (unsigned index = 0; index < chains.size(); ++index)
            {
                const bool dirty = index < nearChains ? (work & 1u) != 0 : (work >> 1) != 0;
                if (!dirty) continue;
                auto& barrier = barriers[barrierCount++];
                barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                barrier.image = chains[index].image;
                barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, chains[index].levels, 0, 1};
                barrier.oldLayout = ready ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
                barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                barrier.srcAccessMask = ready ? VK_ACCESS_SHADER_READ_BIT : 0;
                barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            }
            VkMemoryBarrier sourceReady{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            sourceReady.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            sourceReady.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                                 1, &sourceReady, 0, nullptr, barrierCount, barriers.data());
            for (unsigned cascade = 0; cascade < cascades; ++cascade)
            {
                if (!(work & (1u << cascade))) continue;
                const unsigned size = cascade ? 64 : resolution;
                VkDeviceSize offset = VoxelRadianceOffset(size);
                for (unsigned index = 0; index < (cascade ? 2u : nearChains); ++index)
                {
                    const auto& chain = chains[cascade ? nearChains + index : index];
                    constexpr unsigned directionalFaces = 6, farDirectionalLevels = 6;
                    const unsigned faces = cascade && index ? directionalFaces : 1;
                    std::array<VkBufferImageCopy, directionalFaces * farDirectionalLevels> copies{};
                    unsigned regions = 0;
                    for (unsigned face = 0; face < faces; ++face)
                    {
                        const unsigned layer = cascade ? (cascade - 1) * faces + face : 0;
                        unsigned width = index ? size / 2 : size;
                        for (unsigned level = 0; level < chain.levels; ++level, width >>= 1)
                        {
                            auto& copy = copies[regions++];
                            copy.bufferOffset = offset;
                            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
                            copy.imageOffset.z = int32_t(layer * width);
                            copy.imageExtent = {width, width, width};
                            offset += 8ull * width * width * width;
                        }
                    }
                    vkCmdCopyBufferToImage(cmd, sources[cascade], chain.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                           regions, copies.data());
                }
            }
            for (unsigned index = 0; index < barrierCount; ++index)
            {
                auto& barrier = barriers[index];
                barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            }
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
                                 0, nullptr, 0, nullptr, barrierCount, barriers.data());
            ready = true;
        }
    };
}
