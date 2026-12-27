#pragma once

#include "VoxelCascades.h"

namespace Prehistoric {
    // Session controls only. Terrain contribution and reception belong to the scene.
    struct VoxelSettings {
        static constexpr int MaxTraceDepth = 5;

        bool globalIllumination = false;
        bool debugView = false;
        bool voxelSunShadows = false;
        bool halfResolution = false;
        bool directionalMips = false;
        int resolution = 128;
        int traceDepth = 1;
        float giStrength = 1.0f;

        bool Active() const {
            return globalIllumination || debugView || voxelSunShadows;
        }

        bool operator==(const VoxelSettings &other) const {
            return globalIllumination == other.globalIllumination && debugView == other.debugView &&
                   voxelSunShadows == other.voxelSunShadows && halfResolution == other.halfResolution &&
                   directionalMips == other.directionalMips && resolution == other.resolution &&
                   traceDepth == other.traceDepth && giStrength == other.giStrength;
        }

        template<typename Supports>
        int NextResolution(Supports supports) const {
            auto candidate = *this;
            const auto first = std::begin(VoxelResolutions);
            const auto next = std::upper_bound(first, std::end(VoxelResolutions), resolution) - first;
            for (size_t step = 0; step < std::size(VoxelResolutions); ++step) {
                candidate.resolution = VoxelResolutions[(next + step) % std::size(VoxelResolutions)];
                if (supports(candidate)) return candidate.resolution;
            }
            return resolution;
        }

        template<typename Supports>
        bool FitResolution(Supports supports) {
            const int index = SelectVoxelResolutionIndex(resolution, [&](int size) {
                auto candidate = *this;
                candidate.resolution = size;
                return supports(candidate);
            });
            if (index < 0) return false;
            resolution = VoxelResolutions[index];
            return true;
        }

        template<typename Supports>
        bool Apply(VoxelSettings next, Supports supports) {
            next.traceDepth = std::clamp(next.traceDepth, 1, MaxTraceDepth);
            if (*this == next) return false;
            // An explicit choice must fit exactly. Costlier modes can fall back to a smaller grid.
            if (next.resolution != resolution) {
                if (!std::binary_search(std::begin(VoxelResolutions), std::end(VoxelResolutions), next.resolution) ||
                    !supports(next)) {
                    return false;
                }
            } else if (next.Active() && !next.FitResolution(supports)) {
                return false;
            }
            *this = next;
            return true;
        }
    };
}