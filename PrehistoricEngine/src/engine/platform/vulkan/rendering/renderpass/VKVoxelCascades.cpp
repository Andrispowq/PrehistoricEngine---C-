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
        const auto &options = renderer.GetVoxelSettings();
        const auto center = renderer.voxelFollowCamera ? renderer.getCamera()->getPosition() : renderer.voxelCenter;
        const auto bytes = MakeVoxelCascades(snapshot, options.resolution, renderer.voxelCascadeCount,
                                             {center.x, center.y, center.z}, renderer.voxelExtent,
                                             options.directionalMips);
        // Near bounds retain manual positioning and the existing scroll cache contract.
        auto minimum = renderer.voxelCenter - Vector3f(renderer.voxelExtent / 2);
        snapshot.bounds[0] = {minimum.x, minimum.y, minimum.z, renderer.voxelExtent};
        if (!buffer || buffer->getSize() != bytes) {
            CheckVulkan(vkDeviceWaitIdle(device->getDevice()), "vkDeviceWaitIdle");
            buffer = std::make_unique<VKBuffer>(device, bytes,
                                                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                                VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                                VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        }
        schedule.Begin(snapshot, renderer.voxelIncremental && options.globalIllumination && !options.voxelSunShadows,
                       renderer.voxelGeneration, options.globalIllumination ? options.traceDepth : 0);
        renderer.voxelScheduled = schedule.selected;
        renderer.voxelPublishedBytes = 0;
        renderer.voxelCascadeBytes = bytes;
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
                                  unsigned work, unsigned geometry, bool light) {
        const auto &options = renderer.GetVoxelSettings();
        // Previous-frame feedback must read the old world bounds until every dispatch has finished.
        Barrier(cmd, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
        vkCmdUpdateBuffer(cmd, buffer->getBuffer(), 0, sizeof(snapshot), &snapshot);
        for (unsigned i = 0; i < snapshot.meta[0]; ++i) {
            if (!(work & (1u << i))) continue;
            auto &pass = Grid(nearGrid, i);
            const auto &grid = snapshot.grids[i];
            const auto pyramid = VoxelPyramid(grid[0]);
            const auto lightBytes = options.directionalMips ? VoxelFilterBytes(grid[0]) : 8 * pyramid;
            Barrier(cmd, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT);
            VkBufferCopy regions[] = {
                {0, VkDeviceSize(grid[1]) * 4, pyramid * 4},
                {VoxelRadianceOffset(grid[0]), VkDeviceSize(grid[2]) * 4, lightBytes}
            };
            const bool occupancy = (geometry & (1u << i)) != 0;
            renderer.voxelPublishedBytes += (occupancy ? regions[0].size : 0) + (light ? regions[1].size : 0);
            if (occupancy || light) {
                vkCmdCopyBuffer(cmd, pass.Buffer(), buffer->getBuffer(), unsigned(occupancy) + unsigned(light),
                                regions + (occupancy ? 0 : 1));
            }
        }
        Barrier(cmd, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
    }

    unsigned VKVoxelCascades::Update(VkCommandBuffer cmd, VKRenderer &renderer, VKVoxelView &nearGrid) {
        const auto &options = renderer.GetVoxelSettings();
        // VKVoxelView reads the active bounds from the renderer. Restore them even if a bake fails.
        struct SavedBounds {
            VKRenderer &renderer;
            Vector3f center;
            float width;

            ~SavedBounds() {
                renderer.voxelCenter = center;
                renderer.voxelExtent = width;
            }
        } saved{renderer, renderer.voxelCenter, renderer.voxelExtent};

        auto selectBounds = [&](unsigned index) {
            const auto &bounds = snapshot.bounds[index];
            renderer.voxelCenter = Vector3f(bounds[0], bounds[1], bounds[2]) + Vector3f(bounds[3] / 2);
            renderer.voxelExtent = bounds[3];
        };
        unsigned changed = 0;
        renderer.voxelCascadeUpdates = {};
        for (unsigned i = 0; i < snapshot.meta[0]; ++i) {
            if (!schedule.Active(i)) continue;
            selectBounds(i);
            renderer.voxelUpdate = {};
            auto &pass = Grid(nearGrid, i);
            if (schedule.reset || pass.cascadeSource != buffer->getBuffer()) pass.InvalidateLighting();
            pass.cascadeSource = buffer->getBuffer();
            pass.cascadeSourceBytes = buffer->getSize();
            pass.Prepare(cmd, renderer, true);
            if (pass.lightingChanged) changed |= 1u << i;
            renderer.voxelCascadeUpdates[i] = renderer.voxelUpdate;
        }
        const unsigned work = schedule.Work(changed);
        if (work) {
            const bool feedback = schedule.warm && options.traceDepth > 1;
            if (!schedule.warm) Publish(cmd, renderer, nearGrid, work, changed, false);
            for (unsigned i = 0; options.globalIllumination && i < snapshot.meta[0]; ++i) {
                if (!(work & (1u << i))) continue;
                auto &pass = Grid(nearGrid, i);
                selectBounds(i);
                pass.InvalidateLighting();
                pass.Prepare(cmd, renderer, true, true);
            }
            if (!feedback && options.globalIllumination) {
                Publish(cmd, renderer, nearGrid, work, schedule.warm ? changed : 0, true);
            }
            nearGrid.Mark(cmd, VKVoxelView::Bounces, false);
            const int rounds = feedback ? 2 : options.traceDepth;
            for (int bounce = 1; options.globalIllumination && bounce < rounds; ++bounce) {
                for (unsigned i = 0; i < snapshot.meta[0]; ++i) {
                    if (!(work & (1u << i))) continue;
                    auto &pass = Grid(nearGrid, i);
                    pass.CascadeBounce(cmd, bounce, bounce + 1 == rounds);
                }
                Publish(cmd, renderer, nearGrid, work, feedback ? changed : 0, true);
            }
            nearGrid.Mark(cmd, VKVoxelView::Bounces, true);
        }
        return work;
    }

    bool VKVoxelCascades::Record(VkCommandBuffer cmd, VKRenderer &renderer, VKVoxelView &nearGrid) {
        const auto &options = renderer.GetVoxelSettings();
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