#pragma once

#include <vulkan/vulkan.h>
#include <stdexcept>
#include <string>
#include <utility>

namespace Prehistoric {
    inline void CheckVulkan(VkResult result, const char *operation) {
        if (result != VK_SUCCESS) {
            throw std::runtime_error(std::string(operation) + " failed (VkResult " + std::to_string(result) + ")");
        }
    }

    // Only for objects destroyed with a device and the default allocator.
    // The device and synchronization remain the responsibility of the calling pass.
    template<typename Handle, auto Destroy>
    class VKDeviceHandle {
    public:
        VKDeviceHandle() = default;

        VKDeviceHandle(VkDevice device, Handle handle) noexcept : device(device), handle(handle) {
        }

        VKDeviceHandle(const VKDeviceHandle &) = delete;

        VKDeviceHandle &operator=(const VKDeviceHandle &) = delete;

        VKDeviceHandle(VKDeviceHandle &&other) noexcept
            : device(other.device), handle(std::exchange(other.handle, VK_NULL_HANDLE)) {
        }

        VKDeviceHandle &operator=(VKDeviceHandle &&other) noexcept {
            if (this != &other) {
                Reset();
                device = other.device;
                handle = std::exchange(other.handle, VK_NULL_HANDLE);
            }
            return *this;
        }

        ~VKDeviceHandle() {
            Reset();
        }

        void Reset() noexcept {
            if (handle) Destroy(device, handle, nullptr);
            handle = VK_NULL_HANDLE;
        }

        template<typename Function, typename Info>
        void Create(VkDevice parent, Function create, const Info &info) {
            // Vulkan may leave an undefined output on failure. Only adopt successful results.
            Handle next{};
            const VkResult result = create(parent, &info, nullptr, &next);
            if (result != VK_SUCCESS) {
                throw std::runtime_error("Vulkan creation failed (sType " + std::to_string(info.sType) +
                                         ", VkResult " + std::to_string(result) + ")");
            }
            *this = VKDeviceHandle(parent, next);
        }

        const Handle &Get() const noexcept {
            return handle;
        }

        operator Handle() const noexcept {
            return handle;
        }

    private:
        VkDevice device{};
        Handle handle{};
    };

    using VKPipelineHandle = VKDeviceHandle<VkPipeline, vkDestroyPipeline>;
    using VKPipelineLayoutHandle = VKDeviceHandle<VkPipelineLayout, vkDestroyPipelineLayout>;
    using VKRenderPassHandle = VKDeviceHandle<VkRenderPass, vkDestroyRenderPass>;
    using VKSetLayoutHandle = VKDeviceHandle<VkDescriptorSetLayout, vkDestroyDescriptorSetLayout>;
    using VKDescriptorPoolHandle = VKDeviceHandle<VkDescriptorPool, vkDestroyDescriptorPool>;
    using VKSamplerHandle = VKDeviceHandle<VkSampler, vkDestroySampler>;
    using VKMemoryHandle = VKDeviceHandle<VkDeviceMemory, vkFreeMemory>;
}