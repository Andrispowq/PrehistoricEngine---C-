#pragma once
#include "platform/vulkan/util/VKDeviceHandle.h"

#include "platform/vulkan/buffer/VKBuffer.h"
#include <array>
#include "prehistoric/common/rendering/VoxelCascades.h"
#include "prehistoric/common/rendering/TerrainVoxel.h"

namespace Prehistoric {
    class VKRenderer;
    class VKVoxelTextures;
    class VKRenderpass;

    class VKVoxelView {
    public:
        VKVoxelView(VKDevice *gpu, VKRenderpass &passes, VkRenderPass output, uint32_t resolution, bool lighting);

        ~VKVoxelView();

        void Render(VkCommandBuffer cmd, VKRenderer &renderer, VkRenderPass pass, VkFramebuffer frame,
                    VkExtent2D extent, const VoxelBounds &grid);

        bool Prepare(VkCommandBuffer cmd, VKRenderer &renderer, const VoxelBounds &grid, VoxelGeometryUpdate &update);

        void Inject(VkCommandBuffer cmd, VKRenderer &renderer, const VoxelBounds &grid);

        bool reportTimings = true;
        VkBuffer cascadeSource = VK_NULL_HANDLE, boundCascadeSource = VK_NULL_HANDLE;
        size_t cascadeSourceBytes = 0;
        void InvalidateLighting() { previousBounces = -1; }

        void CascadeBounce(VkCommandBuffer cmd, int bounce, bool last);

        bool FilterCascades(VkCommandBuffer cmd, bool enable, unsigned work, unsigned count,
                            const std::array<VkBuffer, MaxVoxelCascades>& sources);
        std::unique_ptr<VKVoxelTextures> textures;
        bool uploaded = false, unavailable = false;
        VkDescriptorSet GridSet() const { return viewInputs; }
        VkDescriptorSetLayout GridLayout() const { return viewSet; }

        enum Timing {
            Geometry,
            Injection,
            Bounces,
            Mips,
            Trace,
            Shading,
            Receivers,
            FilterUpload,
            CascadeUpdate,
            TimingCount
        };

        void Mark(VkCommandBuffer cmd, Timing stage, bool end);
        void StartTimings(VkCommandBuffer cmd, VKRenderer& renderer);

        static uint64_t GridBytes(unsigned resolution, bool lighting);

        VkBuffer Buffer() const { return cells->getBuffer(); }
        const uint32_t resolution;
        const bool lighting;

    private:
        using Vec4 = std::array<float, 4>;

        struct LightingDispatch;

        struct Surface {
            std::array<float, 16> model;
            Vec4 grid, colour, material;
            std::array<uint32_t, 4> range;
        };

        struct Draw {
            Surface surface;
            VkBuffer vertices, indices;
            VkImageView albedo;
            VkSampler sampler, metallicSampler;
            VkImageView metallic;
            bool culled = false; // Per-grid visibility is independent of geometry identity.

            bool operator==(const Draw &other) const;
        };

        std::vector<Draw> Collect(VKRenderer &renderer, const Vec4 &grid) const;

        void Bake(VkCommandBuffer cmd, const std::vector<Draw> &draws, const std::vector<TerrainVoxelInput> &terrains,
                  const VoxelScroll &scroll);

        void Release();

        VKDevice *gpu;
        VkDevice device;
        VkDescriptorSetLayout terrainSet{};
        VkPipelineLayout terrainLayout{};
        VkPipeline terrainPipeline{};
        std::vector<std::unique_ptr<VKBuffer> > terrainParameters;
        std::vector<TerrainVoxelInput> previousTerrains;
        VkQueryPool timers{};
        double timestampMs = 0;
        uint64_t timestampMask = 0;
        bool recorded[TimingCount]{};


        void ScrollGeometry(VkCommandBuffer cmd, const VoxelScroll &scroll);

        Vec4 previousGrid{};
        std::unique_ptr<VKBuffer> scrollScratch;
        VkDescriptorPool scrollPool{};
        VkDescriptorSetLayout scrollSet{};
        VkPipelineLayout scrollLayout{};
        VkPipeline scrollPipeline{};
        VkDescriptorSet scrollInputs{};
        std::unique_ptr<VKBuffer> cells;
        VkDescriptorPool pool{};
        VkDescriptorSetLayout bakeSet{}, viewSet{};
        VkPipelineLayout bakeLayout{}, viewLayout{};
        VkPipeline bakePipeline{}, lightPipeline{};
        VKPipelineHandle viewPipeline;
        VkPipelineLayout lightLayout{};
        VkDescriptorSetLayout lightSet{};
        VkDescriptorSet lightInputs{};
        VkImageView previousEnvironment{};
        Vec4 previousSun{}, previousDirection{};
        int previousBounces = -1;
        bool previousDirectional = false, previousVoxelShadows = false;
        std::vector<std::pair<VkBuffer, std::array<float, 16> > > previousCasters;
        VkDescriptorSet viewInputs{};
        std::vector<VkDescriptorSet> sets;
        std::vector<Draw> previous;
    };
}
