#pragma once
#include "VoxelScroll.h"
#include <array>
#include <cstddef>

namespace Prehistoric {
    inline constexpr unsigned MaxVoxelCascades = 6;
    // GPU snapshot, mirrored by shared/voxel/cascades.glsl.
    struct VoxelCascadeSnapshot {
        std::array<uint32_t, 4> meta{};
        std::array<std::array<float, 4>, MaxVoxelCascades> bounds{};
        std::array<std::array<uint32_t, 4>, MaxVoxelCascades> grids{};
    };
    static_assert(sizeof(VoxelCascadeSnapshot) == 208);

    // Keep the published bounds of deferred grids. Moving just their metadata
    // would shift the old radiance through the world before the next refresh.
    struct VoxelSchedule {
        VoxelCascadeSnapshot published{};
        unsigned cursor = 0, selected = 0, pending = 0;
        uint64_t generation = 0;
        int depth = -1;
        bool warm = false, reset = true;

        void Begin(VoxelCascadeSnapshot& next, bool incremental, uint64_t scene, int passes) {
            next.meta[2] = incremental ? 1u : 0u;
            const auto count = next.meta[0];
            const unsigned all = (1u << count) - 1;
            const bool compatible = generation == scene && depth == passes && published.meta == next.meta &&
                   published.grids[0] == next.grids[0] && published.bounds[0][3] == next.bounds[0][3];
            reset = !compatible;
            warm = incremental && compatible;
            for (int axis = 0; axis < 3; ++axis)
                if (std::abs(next.bounds[0][axis] - published.bounds[0][axis]) >= next.bounds[0][3] * .5f)
                    warm = false;
            depth = passes;
            generation = scene;
            selected = all;
            if (warm && count > 1) {
                selected = 1u | (2u << (cursor++ % (count - 1)));
                for (unsigned i = 1; i < count; ++i)
                    if (!Active(i)) next.bounds[i] = published.bounds[i];
            }
            if (!warm) pending = 0;
            published = next;
        }
        bool Active(unsigned i) const { return (selected & (1u << i)) != 0; }

        unsigned Work(unsigned changed) {
            const unsigned all = (1u << published.meta[0]) - 1;
            if (!warm) return changed ? all : 0;
            // Each modified level can illuminate its neighbours. Give every
            // level a chance to pick up that change, even after motion stops.
            if (depth <= 1) return changed;
            if (changed) {
                pending = all;
                return changed;
            }
            // Settle deferred neighbours first, then refresh near lighting once.
            const auto work = pending & ~1u ? pending & selected & ~1u : pending;
            pending &= ~work;
            return work;
        }
    };

    inline uint32_t VoxelPyramid(unsigned n) { return (8u * n * n * n - 1u) / 7u; }

    inline size_t VoxelFilterBytes(unsigned resolution) {
        return 8ull * (VoxelPyramid(resolution) + 6 * VoxelPyramid(resolution / 2));
    }

    inline size_t MakeVoxelCascades(VoxelCascadeSnapshot &snapshot, unsigned nearResolution,
                                    unsigned count, const std::array<float, 3> &center,
                                    float width, bool directional) {
        snapshot = {};
        snapshot.meta = {std::clamp(count, 1u, MaxVoxelCascades), unsigned(directional), 0, 0};
        uint32_t words = sizeof(snapshot) / 4;
        for (unsigned i = 0; i < snapshot.meta[0]; ++i) {
            const unsigned n = i ? 64 : nearResolution;
            const float extent = width * float(1u << i);
            const float cell = extent / n;
            snapshot.bounds[i] = {
                SnapVoxelCenter(center[0], cell) - extent / 2,
                SnapVoxelCenter(center[1], cell) - extent / 2,
                SnapVoxelCenter(center[2], cell) - extent / 2, extent
            };
            const auto pyramid = VoxelPyramid(n);
            snapshot.grids[i] = {n, words, words + pyramid, words + 3 * pyramid};
            words += 3 * pyramid + 12 * (pyramid - n * n * n);
        }
        return size_t(words) * 4;
    }
}
