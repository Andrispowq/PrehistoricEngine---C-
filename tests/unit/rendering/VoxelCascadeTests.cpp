#include <catch2/catch_test_macros.hpp>
#include "prehistoric/common/rendering/VoxelCascades.h"

#include <string>

using namespace Prehistoric;

namespace {
    struct CascadeFixture {
        VoxelSchedule schedule;
        std::string events;

        unsigned Run(unsigned dirty, int depth = 3, float x = 0, float width = 32, bool incremental = true) {
            VoxelCascadeSnapshot next;
            MakeVoxelCascades(next, 64, 3, {x, 0, 0}, width, true);
            schedule.Begin(next, incremental && depth > 0, 1, depth);
            events.clear();
            auto prepare = [&](unsigned level, const auto &bounds) {
                CHECK(bounds == next.bounds[level]);
                events += "check" + std::to_string(level) + " ";
                return (dirty & (1u << level)) != 0;
            };
            auto inject = [&](unsigned level, const auto &bounds) {
                CHECK(bounds == next.bounds[level]);
                events += "inject" + std::to_string(level) + " ";
            };
            auto bounce = [&](unsigned level, int round, bool last) {
                events += "bounce" + std::to_string(round) + "." + std::to_string(level) + (last ? "* " : " ");
            };
            auto publish = [&](const VoxelPublication &copy) {
                events += "copy" + std::to_string(copy.geometry) + "/" + std::to_string(copy.lighting) +
                        (copy.intermediate ? "i " : " ");
            };
            return schedule.Execute(prepare, inject, bounce, publish, [](auto propagate) { propagate(); });
        }
    };
}

TEST_CASE (
"A cold cascade bake publishes geometry before light and each bounce before the next"
,
"[voxel]"
)
{
    CascadeFixture fixture;
    REQUIRE(fixture.Run(0) == 7);
    CHECK(fixture.events == "check0 check1 check2 copy7/0 inject0 inject1 inject2 copy0/7 "
                            "bounce1.0 bounce1.1 bounce1.2 copy0/7i bounce2.0* bounce2.1* bounce2.2* copy0/7 ");
    CHECK(fixture.Run(0) == 0);
    CHECK(fixture.events == "check0 check1 ");
}

TEST_CASE (
"Warm updates read the old snapshot, then settle distant grids before near lighting"
,
"[voxel]"
)
{
    CascadeFixture fixture;
    fixture.Run(7);
    const auto oldBounds = fixture.schedule.published.bounds[2];
    CHECK(fixture.Run(1, 3, 4) == 1);
    CHECK(fixture.schedule.published.bounds[2] == oldBounds);
    CHECK(fixture.events == "check0 check1 inject0 bounce1.0* copy1/1 ");
    CHECK(fixture.Run(0, 3, 4) == 4);
    CHECK(fixture.events == "check0 check2 inject2 bounce1.2* copy0/4 ");
    CHECK(fixture.Run(0, 3, 4) == 2);
    CHECK(fixture.Run(0, 3, 4) == 1);
    CHECK(fixture.Run(0, 3, 4) == 0);
}

TEST_CASE (
"Teleport, resize, shadows and GI changes preserve cascade publication order"
,
"[voxel]"
)
{
    CascadeFixture fixture;
    fixture.Run(7);
    CHECK(fixture.Run(3, 3, 40) == 7);
    CHECK(fixture.events.find("check0 check1 check2 copy3/0 inject0 ") == 0);
    CHECK(fixture.Run(0, 3, 40, 64) == 7);
    CHECK(fixture.events.find("check0 check1 check2 copy7/0 inject0 ") == 0);
    CHECK(fixture.Run(0, 0) == 7);
    CHECK(fixture.events == "check0 check1 check2 copy7/0 ");
    CHECK(fixture.Run(0, 1) == 7);
    CHECK(fixture.events == "check0 check1 check2 copy7/0 inject0 inject1 inject2 copy0/7 ");
    CHECK(fixture.Run(1, 1) == 1);
    CHECK(fixture.events == "check0 check1 inject0 copy1/1 ");
    CHECK(fixture.Run(0, 1, 0, 32, false) == 7);
    CHECK(fixture.Run(2, 1, 0, 32, false) == 7);
    CHECK(fixture.events == "check0 check1 check2 copy2/0 inject0 inject1 inject2 copy0/7 ");
}