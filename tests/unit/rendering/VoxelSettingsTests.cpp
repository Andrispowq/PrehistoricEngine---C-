#include <catch2/catch_test_macros.hpp>
#include "prehistoric/common/rendering/VoxelSettings.h"

using namespace Prehistoric;

TEST_CASE (
"Voxel edits validate the proposed lighting mode before committing"
,
"[voxel]"
)
{
    VoxelSettings current;
    auto edit = current;
    edit.globalIllumination = true;
    const auto unavailable = [](const VoxelSettings& grid) { return !grid.globalIllumination; };
    CHECK_FALSE(current.Apply(edit, unavailable));
    CHECK_FALSE(current.globalIllumination);
    CHECK(current.resolution == 128);

    const auto limited = [](const VoxelSettings& grid)
    {
        return grid.resolution <= (grid.globalIllumination && grid.directionalMips ? 64 : 128);
    };
    REQUIRE(current.Apply(edit, limited));
    CHECK(current.resolution == 128);
    edit.directionalMips = true;
    REQUIRE(current.Apply(edit, limited));
    CHECK(current.globalIllumination);
    CHECK(current.directionalMips);
    CHECK(current.resolution == 64);

    // Explicit grid selections cannot silently pick a different entry.
    edit.giStrength = 2.0f;
    CHECK_FALSE(current.Apply(edit, limited));
    CHECK(current.resolution == 64);
    CHECK(current.giStrength == 1.0f);
    edit = current;
    edit.globalIllumination = false;
    REQUIRE(current.Apply(edit, [](const VoxelSettings&) { return false; }));
    CHECK_FALSE(current.globalIllumination);
}

TEST_CASE (
"Voxel controls ignore no-ops, clamp trace depth and cycle supported grids only"
,
"[voxel]"
)
{
    VoxelSettings current;
    const auto available = [](const VoxelSettings& grid) { return grid.resolution != 128; };
    current.resolution = 64;
    CHECK_FALSE(current.Apply(current, available));
    CHECK(current.NextResolution(available) == 256);
    CHECK(current.NextResolution([](const VoxelSettings& grid) { return grid.resolution == 64; }) == 64);
    CHECK(current.NextResolution([](const VoxelSettings&) { return false; }) == 64);
    current.resolution = 1024;
    CHECK(current.NextResolution(available) == 64);
    auto edit = current;
    edit.resolution = 96;
    CHECK_FALSE(current.Apply(edit, available));
    CHECK(current.resolution == 1024);
    edit = current;
    edit.traceDepth = 0;
    CHECK_FALSE(current.Apply(edit, available));
    edit.traceDepth = 12;
    CHECK(current.Apply(edit, available));
    CHECK(current.traceDepth == 5);
    CHECK_FALSE(current.Apply(edit, available));
}

TEST_CASE (
"Voxel display and lighting controls report exactly one change per edit"
,
"[voxel]"
)
{
    VoxelSettings current;
    const auto available = [](const VoxelSettings&) { return true; };
    for (auto field : {&VoxelSettings::globalIllumination, &VoxelSettings::debugView,
                       &VoxelSettings::voxelSunShadows, &VoxelSettings::halfResolution,
                       &VoxelSettings::directionalMips})
    {
        auto edit = current;
        edit.*field = true;
        REQUIRE(current.Apply(edit, available));
        CHECK(current.*field);
        CHECK_FALSE(current.Apply(edit, available));
    }
    auto edit = current;
    edit.resolution = 256;
    CHECK(current.Apply(edit, available));
    CHECK(current.resolution == 256);
    edit.giStrength = 2.5f;
    CHECK(current.Apply(edit, available));
    CHECK(current.giStrength == 2.5f);
    CHECK_FALSE(current.Apply(edit, available));
}