#pragma once

#include <vulkan/vulkan.h>
#include "prehistoric/common/rendering/VoxelCascades.h"
#include <memory>

namespace Prehistoric {
    class VKBuffer;
    class VKDevice;
    class VKRenderer;
    class VKRenderpass;
    class VKVoxelView;

    class VKVoxelCascades {
    public:
        VKVoxelCascades(VKDevice *device, VKRenderpass &owner);

        ~VKVoxelCascades();

        void Ensure(VKRenderer &renderer);

        bool Record(VkCommandBuffer cmd, VKRenderer &renderer, VKVoxelView &nearGrid);

        VkBuffer Buffer() const;

        VkBuffer FarBuffer(unsigned cascade) const;

    private:
        VKVoxelView &Grid(VKVoxelView &nearGrid, unsigned index);

        void Publish(VkCommandBuffer cmd, VKRenderer &renderer, VKVoxelView &nearGrid,
                     unsigned work, unsigned geometry, bool light);

        unsigned Update(VkCommandBuffer cmd, VKRenderer &renderer, VKVoxelView &nearGrid);

        VKDevice *device;
        VKRenderpass &owner;
        VoxelSchedule schedule;
        VoxelCascadeSnapshot snapshot{};
        std::unique_ptr<VKBuffer> buffer;
        std::array<std::unique_ptr<VKVoxelView>, MaxVoxelCascades - 1> farGrids;
    };
}