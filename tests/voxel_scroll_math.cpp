// Keep this standalone contract active in Release configurations too.
#ifdef NDEBUG
#undef NDEBUG
#endif

#include "PrehistoricEngine/src/engine/prehistoric/common/rendering/VoxelCascades.h"
#include <cassert>
#include <iostream>

namespace {
    uint64_t CountCells(unsigned edge) {
        uint64_t cells = 0;
        for (uint64_t level = edge; level; level /= 2) {
            cells += level * level * level;
        }
        return cells;
    }

    void CheckLayouts() {
        using namespace Prehistoric;
        static_assert(sizeof(VoxelCascadeSnapshot) == 208);
        for (unsigned edge: {64u, 128u, 256u, 512u, 1024u}) {
            assert(VoxelPyramid(edge) == CountCells(edge));
            assert(VoxelFilterBytes(edge) == 8 * (CountCells(edge) + 6 * CountCells(edge / 2)));
            for (unsigned count = 1; count <= MaxVoxelCascades; ++count) {
                VoxelCascadeSnapshot snapshot;
                const auto bytes = MakeVoxelCascades(snapshot, edge, count, {}, 256, true);
                uint64_t words = sizeof(snapshot) / 4;
                for (unsigned i = 0; i < count; ++i) {
                    const unsigned size = i ? 64 : edge;
                    const auto occupancy = words;
                    const auto radiance = occupancy + CountCells(size);
                    const auto directional = radiance + 2 * CountCells(size);
                    words = directional + 12 * CountCells(size / 2);
                    if (words > UINT32_MAX) continue;
                    const auto &grid = snapshot.grids[i];
                    assert(grid[0] == size && grid[1] == occupancy);
                    assert(grid[2] == radiance && grid[3] == directional);
                }
                assert(VoxelSnapshotBytes(edge, count) == words * 4);
                if (words > UINT32_MAX) {
                    assert(bytes == 0 && snapshot.meta[0] == 0);
                } else {
                    assert(snapshot.meta[0] == count && bytes == words * 4);
                }
            }
        }
        for (unsigned edge: {0u, 63u, 65u, 2048u, UINT32_MAX}) {
            VoxelCascadeSnapshot snapshot;
            snapshot.meta[0] = 4;
            assert(MakeVoxelCascades(snapshot, edge, 1, {}, 32, false) == 0);
            assert(snapshot.meta[0] == 0);
        }
        assert(VoxelSnapshotBytes(64, 0) == VoxelSnapshotBytes(64, 1));
        assert(VoxelSnapshotBytes(64, UINT32_MAX) == VoxelSnapshotBytes(64, MaxVoxelCascades));
    }

    void CheckLimits() {
        using namespace Prehistoric;
        const uint64_t minimum = VoxelSnapshotBytes(64, 1);
        assert(minimum == 5392876 && VoxelSnapshotBytes(1024, 1) == 22088403436ull);
        constexpr uint64_t working = 1024;
        VoxelLimits limits{minimum, minimum + working, INT32_MAX};
        assert(limits.Fits(minimum, working, INT32_MAX));
        assert(!limits.Fits(minimum, working, uint64_t(INT32_MAX) + 1));
        assert(!limits.Fits(minimum, UINT64_MAX));
        assert(!limits.Fits(minimum + 4, 0));
        assert(!limits.Fits(0, working));
        auto choose = [&] {
            return SelectVoxelResolutionIndex(1024, [&](int size) {
                return limits.Fits(VoxelSnapshotBytes(size, 1), working);
            });
        };
        assert(choose() == 0);
        --limits.budget;
        assert(choose() == -1);
        limits = {UINT64_MAX, UINT64_MAX, UINT64_MAX};
        assert(choose() == 3);
        assert(SelectVoxelResolutionIndex(128, [](int) {
            return true;
        }) == 1);
        assert(limits.Fits(4ull * UINT32_MAX, 0));
        assert(!limits.Fits(4ull * (uint64_t(UINT32_MAX) + 1), 0));
        assert(!limits.Fits(VoxelSnapshotBytes(1024, 1), 0));
    }
}

int main() {
    CheckLayouts();
    CheckLimits();
    using namespace Prehistoric;
    const std::array<float, 4> start{0, 0, 0, 32};
    auto positive = PlanVoxelScroll(start, {0.5f, 0, 0, 32}, 64);
    assert(positive.incremental && positive.delta[0] == 1 && positive.dirtyCells == 4096);
    auto diagonal = PlanVoxelScroll(start, {-1, 0.5f, -1.5f, 32}, 64);
    const std::array<int, 3> expectedDelta{-2, 1, -3};
    assert(diagonal.incremental && diagonal.delta == expectedDelta);
    assert(diagonal.dirtyCells == 64 * 64 * 64 - 62 * 63 * 61);
    assert(!PlanVoxelScroll(start, {0.1f, 0, 0, 32}, 64).incremental);
    assert(!PlanVoxelScroll(start, {32, 0, 0, 32}, 64).incremental);
    assert(!PlanVoxelScroll(start, {0, 0, 0, 64}, 64).incremental);
    assert(!PlanVoxelScroll(start, start, 64).incremental);
    assert(SnapVoxelCenter(-0.26f, 0.5f) == -0.5f && SnapVoxelCenter(0.24f, 0.5f) == 0);
    VoxelCascadeSnapshot snapshot;
    const auto bytes = MakeVoxelCascades(snapshot, 128, 4, {0, 0, 0}, 256, true);
    assert(snapshot.meta[0] == 4 && snapshot.meta[1] == 1);
    assert(snapshot.grids[0][0] == 128 && snapshot.grids[3][0] == 64);
    assert(snapshot.bounds[0][3] == 256 && snapshot.bounds[3][3] == 2048);
    assert(snapshot.bounds[0][0] == -128 && snapshot.bounds[3][0] == -1024);
    assert(bytes > 0 && snapshot.grids[3][3] * 4 < bytes);
    for (unsigned index = 0; index < snapshot.meta[0]; ++index) {
        const auto& grid = snapshot.grids[index];
        const auto end = index + 1 == snapshot.meta[0] ? bytes : snapshot.grids[index + 1][1] * 4ull;
        assert(end - grid[2] * 4ull == VoxelFilterBytes(grid[0]));
    }
    auto previous = snapshot;
    MakeVoxelCascades(snapshot, 128, 4, {2, 0, 0}, 256, false);
    assert(snapshot.bounds[0][0] == previous.bounds[0][0] + 2);
    assert(snapshot.bounds[1] == previous.bounds[1]);
    assert(snapshot.bounds[3] == previous.bounds[3]);
    VoxelSchedule schedule;
    auto step = [&](float x, uint64_t scene = 1) {
        MakeVoxelCascades(snapshot, 64, 6, {x, 0, 0}, 32, true);
        schedule.Begin(snapshot, true, scene, 2);
    };
    step(0);
    assert(snapshot.meta[0] == 6 && schedule.selected == 63 && !schedule.warm);
    assert(schedule.Work(63) == 63);
    const auto oldBounds = snapshot.bounds[2];
    step(4);
    assert(schedule.selected == 3 && schedule.warm && snapshot.bounds[2] == oldBounds);
    assert(schedule.Work(1) == 1);
    step(4);
    assert(schedule.selected == 5 && snapshot.bounds[2] != oldBounds);
    assert(schedule.Work(0) == 4);
    for (int i = 0; i < 6; ++i) {
        step(4);
        schedule.Work(0);
    }
    assert(schedule.pending == 0);
    step(40);
    assert(!schedule.warm && schedule.selected == 63);
    step(40, 2);
    assert(schedule.reset && !schedule.warm);
    MakeVoxelCascades(snapshot, 64, 9, {0, 0, 0}, 32, true);
    assert(snapshot.meta[0] == MaxVoxelCascades);
    std::cout << "Voxel scroll planning passed\n";
}
