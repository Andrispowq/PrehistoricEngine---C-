#ifndef VK_BUFFER_H
#define VK_BUFFER_H

#include "platform/vulkan/util/VKDeviceHandle.h"

#include "platform/vulkan/framework/device/VKDevice.h"
#include "platform/vulkan/framework/swapchain/VkSwapChain.h"

namespace Prehistoric
{
	/*
		Abstracts away a VkBuffer object and it's memory, with keeping track of the size
	*/
	class VKBuffer
	{
	public:
		VKBuffer(VKDevice* device, size_t size, VkBufferUsageFlags buFlags, VkMemoryPropertyFlags mpFlags);

        virtual ~VKBuffer() = default;

        void MapMemory(size_t offset = 0, size_t size = -1);
		void UnmapMemory();

		void Store(void* data);
		void Copy(VKBuffer* src);

        const VkBuffer &getBuffer() const {
            return buffer.Get();
        }

        const VkDeviceMemory &getMemory() const {
            return memory.Get();
        }

        inline size_t getSize() const { return size; }
		inline void setSize(size_t size) { this->size = size; }

		//We allow for copying and moving in this case because it is meant to be used in a platform-dependant way
		VKBuffer(const VKBuffer& other);
		VKBuffer(VKBuffer&& other) noexcept;
		VKBuffer& operator=(VKBuffer other);
	private:
		VKDevice* device;

        VKMemoryHandle memory;
        VKDeviceHandle<VkBuffer, vkDestroyBuffer> buffer;
        size_t size;

        void *mapped = nullptr;
        size_t mapped_size = 0;

        VkBufferUsageFlags buFlags;
		VkMemoryPropertyFlags mpFlags;
	};
};

#endif