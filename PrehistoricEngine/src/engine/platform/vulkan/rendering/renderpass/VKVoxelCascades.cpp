#include "Includes.hpp"
#include "VKVoxelCascades.h"
#include "VKRenderpass.h"
#include "platform/vulkan/rendering/VKRenderer.h"
#include "platform/vulkan/rendering/VKVoxelTextures.h"
#include "platform/vulkan/rendering/VKVoxelView.h"

namespace Prehistoric {
    VKVoxelCascades::VKVoxelCascades(VKDevice *device, VKRenderpass &owner)
        : device(device), owner(owner) {
    }

    VKVoxelCascades::~VKVoxelCascades() = default;

    VkBuffer VKVoxelCascades::Buffer() const {
        return buffer ? buffer->getBuffer() : VK_NULL_HANDLE;
    }

    VkBuffer VKVoxelCascades::FarBuffer(unsigned cascade) const {
        if (!cascade || cascade >= MaxVoxelCascades || !farGrids[cascade - 1]) return VK_NULL_HANDLE;
        return farGrids[cascade - 1]->Buffer();
    }

    void VKVoxelCascades::Ensure(VKRenderer &renderer) {
        const auto bytes = renderer.BeginVoxelCascades(schedule);
        const auto &snapshot = schedule.published;
        const auto &options = renderer.GetVoxelSettings();
        if (!buffer || buffer->getSize() != bytes) {
            CheckVulkan(vkDeviceWaitIdle(device->getDevice()), "vkDeviceWaitIdle");
            buffer = std::make_unique<VKBuffer>(device, bytes,
                                                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                                VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                                VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        }
        owner.Voxels(options.resolution, true);
        for (unsigned i = 1; i < MaxVoxelCascades; ++i) {
            if (i < snapshot.meta[0] && !farGrids[i - 1]) {
                farGrids[i - 1] = std::make_unique<VKVoxelView>(device, owner, owner.OutputPass(), 64, true);
            }
            if (i >= snapshot.meta[0] && farGrids[i - 1]) {
                CheckVulkan(vkDeviceWaitIdle(device->getDevice()), "vkDeviceWaitIdle");
                farGrids[i - 1].reset();
            }
            if (farGrids[i - 1]) {
                farGrids[i - 1]->reportTimings = false;
                renderer.voxelCascadeBytes += VKVoxelView::GridBytes(64, true);
            }
        }
        renderer.voxelCascadeBytes += VKVoxelView::GridBytes(options.resolution, true);
    }

    VKVoxelView &VKVoxelCascades::Grid(VKVoxelView &nearGrid, unsigned index) {
        return index ? *farGrids[index - 1] : nearGrid;
    }

    static void Barrier(VkCommandBuffer cmd, VkAccessFlags source, VkAccessFlags destination) {
        VkMemoryBarrier memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, source, destination};
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                             0, 1, &memory, 0, nullptr, 0, nullptr);
    }

    void VKVoxelCascades::Publish(VkCommandBuffer cmd, VKRenderer &renderer, VKVoxelView &nearGrid,
                                  const VoxelPublication &copy) {
        const auto &snapshot = schedule.published;
        const auto &options = renderer.GetVoxelSettings();
        // Previous-frame feedback must read the old world bounds until every dispatch has finished.
        Barrier(cmd, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
        vkCmdUpdateBuffer(cmd, buffer->getBuffer(), 0, sizeof(snapshot), &snapshot);
        for (unsigned i = 0; i < snapshot.meta[0]; ++i) {
            const bool occupancy = (copy.geometry & (1u << i)) != 0;
            const bool light = (copy.lighting & (1u << i)) != 0;
            if (!occupancy && !light) continue;
            auto &pass = Grid(nearGrid, i);
            const auto &grid = snapshot.grids[i];
            const auto pyramid = VoxelPyramid(grid[0]);
            const auto lightBytes = options.directionalMips ? VoxelFilterBytes(grid[0]) : 8 * pyramid;
            Barrier(cmd, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT);
            VkBufferCopy regions[] = {
                {0, VkDeviceSize(grid[1]) * 4, pyramid * 4},
                {VoxelRadianceOffset(grid[0]), VkDeviceSize(grid[2]) * 4, lightBytes}
            };
            renderer.voxelPublishedBytes += (occupancy ? regions[0].size : 0) + (light ? regions[1].size : 0);
            vkCmdCopyBuffer(cmd, pass.Buffer(), buffer->getBuffer(), unsigned(occupancy) + unsigned(light),
                            regions + (occupancy ? 0 : 1));
        }
        Barrier(cmd, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
    }

    unsigned VKVoxelCascades::Update(VkCommandBuffer cmd, VKRenderer &renderer, VKVoxelView &nearGrid) {
        auto prepare = [&](unsigned i, const VoxelBounds &bounds) {
            auto &pass = Grid(nearGrid, i);
            if (schedule.reset || pass.cascadeSource != buffer->getBuffer()) pass.InvalidateLighting();
            pass.cascadeSource = buffer->getBuffer();
            pass.cascadeSourceBytes = buffer->getSize();
            return pass.Prepare(cmd, renderer, bounds, renderer.voxelCascadeUpdates[i]);
        };
        auto inject = [&](unsigned i, const VoxelBounds &bounds) {
            Grid(nearGrid, i).Inject(cmd, renderer, bounds);
        };
        auto bounce = [&](unsigned i, int round, bool last) {
            Grid(nearGrid, i).CascadeBounce(cmd, round, last);
        };
        auto publish = [&](const VoxelPublication &copy) {
            Publish(cmd, renderer, nearGrid, copy);
        };
        auto measure = [&](auto propagate) {
            nearGrid.Mark(cmd, VKVoxelView::Bounces, false);
            propagate();
            nearGrid.Mark(cmd, VKVoxelView::Bounces, true);
        };
        return schedule.Execute(prepare, inject, bounce, publish, measure);
    }

    bool VKVoxelCascades::Record(VkCommandBuffer cmd, VKRenderer &renderer, VKVoxelView &nearGrid) {
        const auto &options = renderer.GetVoxelSettings();
        const auto &snapshot = schedule.published;
        nearGrid.StartTimings(cmd, renderer);
        nearGrid.Mark(cmd, VKVoxelView::CascadeUpdate, false);
        const unsigned work = Update(cmd, renderer, nearGrid);
        renderer.voxelUpdate = renderer.voxelCascadeUpdates[0];
        nearGrid.Mark(cmd, VKVoxelView::CascadeUpdate, true);
        nearGrid.Mark(cmd, VKVoxelView::FilterUpload, false);
        std::array<VkBuffer, MaxVoxelCascades> sources{nearGrid.Buffer()};
        const unsigned count = snapshot.meta[0];
        for (unsigned index = 1; index < count; ++index) {
            sources[index] = Grid(nearGrid, index).Buffer();
        }
        const bool filter = options.globalIllumination && renderer.voxelHardwareFilter && options.resolution <= 128;
        const bool filteredTrace = nearGrid.FilterCascades(cmd, filter, work, count, sources);
        renderer.voxelFilterActive = filteredTrace;
        nearGrid.Mark(cmd, VKVoxelView::FilterUpload, true);
        if (nearGrid.textures) {
            renderer.voxelCascadeBytes += VoxelFilterBytes(options.resolution) + (count - 1) *
                    VoxelFilterBytes(64);
        }
        Barrier(cmd, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
        VkDescriptorBufferInfo grid{buffer->getBuffer(), 0, buffer->getSize()};
        VkWriteDescriptorSet write{
            VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, nearGrid.GridSet(),
            0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &grid
        };
        vkUpdateDescriptorSets(device->getDevice(), 1, &write, 0, nullptr);
        return filteredTrace;
    }
}