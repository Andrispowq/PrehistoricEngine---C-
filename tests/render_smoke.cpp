#include "tests/render_controls_driver.h"
#include "tests/temporal_benchmark_driver.h"
#include "tests/terrain_voxel_driver.h"
#include "tests/voxel_scroll_driver.h"
#include "tests/voxel_visual_driver.h"
#include "tests/world_scene_driver.h"

#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {
    std::unique_ptr<Prehistoric::Layer> MakeDriver(std::string_view mode, Prehistoric::Scene *scene) {
        if (mode == "temporal") return std::make_unique<TemporalRenderDriver>(scene);
        if (mode == "benchmark") return std::make_unique<TemporalBenchmarkDriver>(scene);
        if (mode == "world-suite") return std::make_unique<WorldSceneDriver>(scene);
        if (mode == "render-controls") return std::make_unique<RenderControlsDriver>(scene);
        if (mode == "terrain-voxels") return std::make_unique<TerrainVoxelDriver>(scene);
        if (mode == "voxel-scroll") return std::make_unique<VoxelScrollDriver>(scene);
        if (mode == "voxel-visual") return std::make_unique<VoxelVisualDriver>(scene);
        throw std::invalid_argument("Unknown render test mode");
    }
}

int main(int argc, char **argv) {
    if (argc != 2) {
        std::fprintf(stderr, "Run this target through tests/temporal_render_smoke.py\n");
        return 2;
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    try {
        std::unique_ptr<Prehistoric::Application> app(Prehistoric::CreateApplication());
        auto *scene = app->getEngineLayer()->getScene();
        if (!scene) throw std::runtime_error("Application started without a scene");
        auto driver = MakeDriver(argv[1], scene);
        app->PushOverlay(driver.release());
        app->Run();
    } catch (const std::exception &error) {
        std::fprintf(stderr, "Render test failed: %s\n", error.what());
        return 1;
    }
    return 0;
}