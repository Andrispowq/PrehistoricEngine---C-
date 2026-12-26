#include "Includes.hpp"
#include "VKBuffer.h"

namespace Prehistoric
{
	VKBuffer::VKBuffer(VKDevice* device, size_t size, VkBufferUsageFlags buFlags, VkMemoryPropertyFlags mpFlags)
		: device(device), size(size), buFlags(buFlags), mpFlags(mpFlags)
	{
		VkBufferCreateInfo bufferInfo = {};
		bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		bufferInfo.size = size;
		bufferInfo.usage = buFlags;
		bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        buffer.Create(device->getDevice(), vkCreateBuffer, bufferInfo);

        VkMemoryRequirements memRequirements;
		vkGetBufferMemoryRequirements(device->getDevice(), buffer, &memRequirements);

		VkMemoryAllocateInfo allocInfo = {};
		allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		allocInfo.allocationSize = memRequirements.size;
		allocInfo.memoryTypeIndex = VKUtil::FindMemoryType(device->getPhysicalDevice(), memRequirements.memoryTypeBits, mpFlags);

        memory.Create(device->getDevice(), vkAllocateMemory, allocInfo);
        CheckVulkan(vkBindBufferMemory(device->getDevice(), buffer, memory, 0), "vkBindBufferMemory");
    }

	void VKBuffer::MapMemory(size_t offset, size_t size)
	{
		vkMapMemory(device->getDevice(), memory, offset, (size == -1) ? this->size : size, 0, &mapped);
		mapped_size = size;
	}

	void VKBuffer::UnmapMemory()
	{
		mapped_size = -1;
		vkUnmapMemory(device->getDevice(), memory);
	}

	void VKBuffer::Store(void* data)
	{
		memcpy(mapped, data, mapped_size == -1 ? size : mapped_size);
	}

	void VKBuffer::Copy(VKBuffer* src)
	{
		VKUtil::CopyBuffer(device, src->buffer, buffer, size);
	}

    // As before, copying creates matching storage. Copy() transfers its contents.
    VKBuffer::VKBuffer(const VKBuffer& other)
        : VKBuffer(other.device, other.size, other.buFlags, other.mpFlags) {
    }

    VKBuffer::VKBuffer(VKBuffer &&other) noexcept = default;

    VKBuffer& VKBuffer::operator=(VKBuffer other)
	{
        std::swap(device, other.device);
        std::swap(buffer, other.buffer);
        std::swap(memory, other.memory);
        std::swap(size, other.size);
        std::swap(mapped, other.mapped);
        std::swap(mapped_size, other.mapped_size);
        std::swap(buFlags, other.buFlags);
        std::swap(mpFlags, other.mpFlags);
        return *this;
	}
}
