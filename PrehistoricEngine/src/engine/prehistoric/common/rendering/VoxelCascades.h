#pragma once
#include "VoxelScroll.h"
#include <array>
#include <cstddef>
#include <iterator>

namespace Prehistoric {
    inline constexpr unsigned MaxVoxelCascades = 6;
    using VoxelBounds = std::array<float, 4>; // Minimum corner and width in world units.

    // GPU snapshot, mirrored by shared/voxel/cascades.glsl.
    struct VoxelCascadeSnapshot {
        std::array<uint32_t, 4> meta{};
        std::array<VoxelBounds, MaxVoxelCascades> bounds{};
        std::array<std::array<uint32_t, 4>, MaxVoxelCascades> grids{};
    };
    static_assert(sizeof(VoxelCascadeSnapshot) == 208);

    struct VoxelPublication {
        unsigned geometry;
        unsigned lighting;
        bool intermediate = false; // Publish the bounce source instead of the accumulated result.
    };

    // Keep the published bounds of deferred grids. Moving just their metadata
    // would shift the old radiance through the world before the next refresh.
    struct VoxelSchedule {
        VoxelCascadeSnapshot published{};
        unsigned cursor = 0, selected = 0, pending = 0;
        uint64_t generation = 0;
        int depth = -1;
        bool warm = false, reset = true;

        void Begin(VoxelCascadeSnapshot &next, bool incremental, uint64_t scene, int passes) {
            next.meta[2] = incremental ? 1u : 0u;
            const auto count = next.meta[0];
            const bool compatible = generation == scene && depth == passes && published.meta == next.meta &&
                                    published.grids[0] == next.grids[0] && published.bounds[0][3] == next.bounds[0][3];
            reset = !compatible;
            warm = incremental && compatible;
            for (int axis = 0; axis < 3; ++axis) {
                if (std::abs(next.bounds[0][axis] - published.bounds[0][axis]) >= next.bounds[0][3] * .5f) {
                    warm = false;
                }
            }
            depth = passes;
            generation = scene;
            selected = (1u << count) - 1;
            if (warm && count > 1) {
                selected = 1u | (2u << (cursor++ % (count - 1)));
                for (unsigned i = 1; i < count; ++i) {
                    if (!Active(i)) next.bounds[i] = published.bounds[i];
                }
            }
            if (!warm) pending = 0;
            published = next;
        }

        bool Active(unsigned i) const {
            return (selected & (1u << i)) != 0;
        }

        unsigned Work(unsigned changed) {
            const unsigned all = (1u << published.meta[0]) - 1;
            if (!warm) return changed ? all : 0;
            // Each modified level can illuminate its neighbours, even after motion stops.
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

        // All levels in a round read the same snapshot. Backends own GPU commands,
        // synchronization and the timer enclosing propagation and its copies.
        template<typename Prepare, typename Inject, typename Bounce, typename Publish, typename Measure>
        unsigned Execute(Prepare prepare, Inject inject, Bounce bounce, Publish publish, Measure measure) {
            const auto &bounds = published.bounds;
            const auto count = published.meta[0];
            unsigned changed = reset ? selected : 0;
            for (unsigned i = 0; i < count; ++i) {
                if (Active(i) && prepare(i, bounds[i])) changed |= 1u << i;
            }

            const unsigned work = Work(changed);
            if (!work) return 0;
            if (!warm) publish(VoxelPublication{changed, 0});
            if (!depth) return work;
            for (unsigned i = 0; i < count; ++i) {
                if (work & (1u << i)) inject(i, bounds[i]);
            }

            // Warm propagation must finish reading last frame's bounds and light
            // before publishing any part of the new snapshot.
            const bool feedback = warm && depth > 1;
            if (!feedback) publish(VoxelPublication{warm ? changed : 0, work});
            measure([&] {
                const int rounds = feedback ? 2 : depth;
                for (int round = 1; round < rounds; ++round) {
                    const bool last = round + 1 == rounds;
                    for (unsigned i = 0; i < count; ++i) {
                        if (work & (1u << i)) bounce(i, round, last);
                    }
                    publish(VoxelPublication{feedback ? changed : 0, work, !last});
                }
            });
            return work;
        }
    };

    inline constexpr int VoxelResolutions[] = {64, 128, 256, 512, 1024};
    inline constexpr unsigned MaxVoxelEdge = VoxelResolutions[std::size(VoxelResolutions) - 1];

    inline constexpr unsigned VoxelCascadeCount(unsigned requested) {
        return std::clamp(requested, 1u, MaxVoxelCascades);
    }

    // Bound the edge before cubing it. All chains and six cascades then fit in 64 bits.
    inline constexpr uint64_t VoxelCells(unsigned edge) {
        if (!edge || edge > MaxVoxelEdge || (edge & (edge - 1))) return 0;
        return uint64_t(edge) * edge * edge;
    }

    inline constexpr uint64_t VoxelPyramid(unsigned edge) {
        const auto cells = VoxelCells(edge);
        return cells ? (8 * cells - 1) / 7 : 0;
    }

    inline constexpr uint64_t VoxelFilterBytes(unsigned edge) {
        const auto pyramid = VoxelPyramid(edge);
        return pyramid ? 8 * (pyramid + 6 * VoxelPyramid(edge / 2)) : 0;
    }

    inline constexpr uint64_t VoxelCascadeWords(unsigned edge) {
        return VoxelPyramid(edge) + VoxelFilterBytes(edge) / sizeof(uint32_t);
    }

    inline constexpr uint64_t VoxelSnapshotBytes(unsigned edge, unsigned count) {
        if (edge < 64 || !VoxelPyramid(edge)) return 0;
        const auto far = VoxelCascadeCount(count) - 1;
        return sizeof(VoxelCascadeSnapshot) + sizeof(uint32_t) * (
                   VoxelCascadeWords(edge) + far * VoxelCascadeWords(64));
    }

    inline constexpr bool VoxelOffsetsFit(uint64_t bytes) {
        return bytes && bytes <= uint64_t(UINT32_MAX) * sizeof(uint32_t) && bytes <= SIZE_MAX;
    }

    struct VoxelLimits {
        uint64_t storageRange;
        uint64_t budget;
        uint64_t transferLimit = UINT64_MAX;

        bool Fits(uint64_t snapshot, uint64_t working, uint64_t transfer = 0) const {
            return VoxelOffsetsFit(snapshot) && snapshot <= storageRange && transfer <= transferLimit &&
                   snapshot <= budget && working <= budget - snapshot;
        }
    };

    template<typename Supports>
    int SelectVoxelResolutionIndex(int requested, Supports supports) {
        for (int i = int(std::size(VoxelResolutions)) - 1; i >= 0; --i) {
            const int edge = VoxelResolutions[i];
            if (edge <= requested && supports(edge)) return i;
        }
        return -1;
    }

    inline size_t MakeVoxelCascades(VoxelCascadeSnapshot &snapshot, unsigned nearResolution,
                                    unsigned count, const std::array<float, 3> &center,
                                    float width, bool directional) {
        snapshot = {};
        const auto bytes = VoxelSnapshotBytes(nearResolution, count);
        // Reject the complete layout before publishing even the first shader offset.
        if (!VoxelOffsetsFit(bytes)) return 0;
        snapshot.meta = {VoxelCascadeCount(count), unsigned(directional), 0, 0};
        uint64_t words = sizeof(snapshot) / sizeof(uint32_t);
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
            snapshot.grids[i] = {n, uint32_t(words), uint32_t(words + pyramid), uint32_t(words + 3 * pyramid)};
            words += VoxelCascadeWords(n);
        }
        return size_t(bytes);
    }
}
