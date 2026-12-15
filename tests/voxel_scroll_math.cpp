#include "PrehistoricEngine/src/engine/prehistoric/common/rendering/VoxelScroll.h"
#include "PrehistoricEngine/src/engine/prehistoric/common/rendering/VoxelCascades.h"
#include <cassert>
#include <iostream>

int main() {
    using namespace Prehistoric;
    const std::array<float, 4> start{0, 0, 0, 32};
    auto positive = PlanVoxelScroll(start, {0.5f, 0, 0, 32}, 64);
    assert(positive.incremental && positive.delta[0] == 1 && positive.dirtyCells == 4096);
    auto diagonal = PlanVoxelScroll(start, {-1, 0.5f, -1.5f, 32}, 64);
    assert(diagonal.incremental && diagonal.delta == (std::array < int, 3 >
    {
        -2, 1, -3
    }
    )
    )
    ;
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
