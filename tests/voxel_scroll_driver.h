#pragma once
#include "tests/voxel_readback.h"
#include "tests/voxel_cascade_traversal.h"

class VoxelScrollDriver : public Prehistoric::Layer {
public:
    explicit VoxelScrollDriver(Prehistoric::Scene *scene) : scene(scene) {
    }

    void Render() override { ++frames; }

    void Update(float) override {
        using namespace Prehistoric;
        Input::getInstance().setPauseRendering(false);
        if (frame == frames) return;
        frame = frames;
        auto *core = Application::Get().getEngineLayer();
        auto *renderer = core->getRenderingEngine()->getRenderer();
        auto *camera = renderer->getCamera();
        using Mode = Renderer::VoxelUpdate;
        auto expect = [&](Mode::Mode mode) {
            if (renderer->voxelUpdate.mode != mode)
                throw std::runtime_error("Unexpected voxel update mode at frame " + std::to_string(frame));
        };
        auto setWidth = [&](float width) {
            const auto volume = renderer->GetVoxelVolume();
            renderer->SetVoxelVolume({volume.x, volume.y, volume.z}, width);
        };
        auto compare = [&]() {
            auto fresh = ReadVoxelCascades(*renderer);
            if (fresh != scrolled) {
                if (fresh.size() != scrolled.size()) throw std::runtime_error("Scroll changed grid layout");
                constexpr size_t cells = 64 * 64 * 64;
                size_t geometry = 0, light = 0;
                for (size_t i = 0; i < fresh.size(); ++i) {
                    if (fresh[i] == scrolled[i]) continue;
                    const auto word = i % (5 * cells);
                    if (!geometry && !light) {
                        const auto level = i / (5 * cells);
                        const auto shift = PlanVoxelScroll(previous.bounds[level], current.bounds[level], 64);
                        const auto cell = word < 3 * cells ? word % cells : (word - 3 * cells) / 2;
                        const int xyz[] = {int(cell % 64), int(cell / 64 % 64), int(cell / 4096)};
                        bool retained = true;
                        for (int axis = 0; axis < 3; ++axis) {
                            const int old = xyz[axis] + shift.delta[axis];
                            retained &= old >= 0 && old < 64;
                        }
                        const char *fields[] = {"occupancy", "surface", "emission", "radiance", "radiance"};
                        std::fprintf(stderr, "First mismatch at frame %u, cascade %zu, %s (%d,%d,%d), %s, "
                                     "scrolled %08x, rebuilt %08x\n", frame, level, fields[word / cells],
                                     xyz[0], xyz[1], xyz[2], retained ? "retained" : "exposed", scrolled[i], fresh[i]);
                    }
                    if (word < 3 * cells) ++geometry;
                    else ++light;
                }
                throw std::runtime_error(
                    "Scroll/full mismatch: geometry=" + std::to_string(geometry) + " light=" + std::to_string(light));
            }
        };
        auto scrollTo = [&](const Vector3f &next) {
            const auto eye = camera->getPosition();
            MakeVoxelCascades(previous, 64, 4, {eye.x, eye.y, eye.z}, 32, true);
            MakeVoxelCascades(current, 64, 4, {next.x, next.y, next.z}, 32, true);
            camera->setPosition(next);
        };
        if (frame == 1) {
            renderer->voxelIncremental = false;
            renderer->voxelHardwareFilter = false;
            renderer->voxelCascadeCount = 4;
            renderer->voxelFollowCamera = true;
            renderer->voxeliseTerrain = false;
            renderer->terrainReceivesGI = false;
            renderer->temporal = {};
            renderer->screenSpaceReflections = false;
            renderer->ambientOcclusion.enabled = false;
            renderer->SetVoxelVolume({0, 0, 0}, 32);
            camera->setPosition({0, 0, 0});
            auto settings = renderer->GetVoxelSettings();
            settings.globalIllumination = true;
            settings.voxelSunShadows = false;
            settings.debugView = false;
            settings.resolution = 64;
            settings.traceDepth = 3;
            settings.directionalMips = true;
            renderer->SetVoxelSettings(settings);
            auto *manager = core->getAssetManager();
            auto *assets = manager->getAssetManager();
            auto mesh = assets->loadVertexBuffer(std::nullopt, "engine://models/cube.obj").value();
            auto shader = assets->loadShader(ShaderName::PBR).value();
            auto pipeline = manager->createPipeline(PipelineTypeHashFlags::Graphics, shader, mesh);
            auto material = manager->storeMaterial(new Material(assets));
            material->addVector3f(COLOUR, {0.7f, 0.2f, 0.1f});
            material->addVector4f(MROT, {0, 0.6f, 1, 0});
            material->addFloat(EMISSION, 3);
            const Vector3f positions[] = {
                {0, 0, -4}, {16.5f, 0, 0}, {-16.5f, 0, 0},
                {0, 16.5f, 0}, {0, -16.5f, 0}, {0, 0, 16.5f}, {0, 0, -16.5f},
                {24, 0, -4}, {48, 0, -4}, {96, 0, -4}
            };
            for (unsigned i = 0; i < std::size(positions); ++i) {
                auto *object = new GameObject();
                object->SetPosition(positions[i]);
                object->SetScale(i >= 7 ? Vector3f(8) : Vector3f(1.3f, 1.7f, 1.1f));
                object->AddComponent(RENDERER_COMPONENT,
                                     new RendererComponent(renderer->getWindow(), manager, pipeline, material));
                scene->AddGameObject("scroll cube " + std::to_string(i), object);
                if (i == 0) moving = object;
            }
        }
        if (frame == 3) {
            ValidateCascadeTraversal(*renderer);
            auto initial = ReadVoxelCascades(*renderer);
            if (std::count_if(initial.begin(), initial.begin() + 64 * 64 * 64, [](auto v) { return v != 0; }) < 50)
                throw std::runtime_error("Scroll fixture has insufficient occupied cells");
            for (unsigned c = 1; c < 4; ++c) {
                const auto begin = initial.begin() + c * 5 * 64 * 64 * 64;
                if (std::none_of(begin, begin + 64 * 64 * 64, [](auto v) { return v != 0; }))
                    throw std::runtime_error("Distant cascade has no geometry");
            }
            camera->setPosition({0.1f, 0, 0});
        }
        if (frame == 4) {
            expect(Mode::Reused);
            camera->setForward({1, 0, 0});
        }
        if (frame == 5) {
            expect(Mode::Reused);
            scrollTo({0.5f, 0, 0});
        }
        if (frame == 6) {
            expect(Mode::Scrolled);
            if (renderer->voxelCascadeUpdates[2].mode != Mode::Reused ||
                renderer->voxelCascadeUpdates[3].mode != Mode::Reused)
                throw std::runtime_error("Coarse grids did not retain their independent snapped centres");
            if (renderer->voxelUpdate.dirtyCells != 4096)
                throw std::runtime_error(
                    "Single-cell scroll dirtied retained cells");
            scrolled = ReadVoxelCascades(*renderer);
            renderer->voxelFollowCamera = false;
            setWidth(33);
        }
        if (frame == 7) {
            expect(Mode::Rebuilt);
            setWidth(32);
        }
        if (frame == 8) {
            expect(Mode::Rebuilt);
            compare();
            renderer->voxelFollowCamera = true;
            scrollTo({-0.5f, 0.5f, -1});
        }
        if (frame == 9) {
            expect(Mode::Scrolled);
            scrolled = ReadVoxelCascades(*renderer);
            renderer->voxelFollowCamera = false;
            setWidth(33);
        }
        if (frame == 10) {
            expect(Mode::Rebuilt);
            setWidth(32);
        }
        if (frame == 11) {
            expect(Mode::Rebuilt);
            compare();
            renderer->voxelFollowCamera = true;
            camera->setPosition({100, 0, 0});
        }
        if (frame == 12) {
            expect(Mode::Rebuilt);
            camera->setPosition({0, 0, 0});
        }
        if (frame == 13) {
            expect(Mode::Rebuilt);
            moving->Move({3, 0, 0});
        }
        if (frame == 14) {
            expect(Mode::Rebuilt);
            scene->RemoveGameObject(moving);
        }
        if (frame == 15) expect(Mode::Rebuilt);
        if (frame == 16) {
            expect(Mode::Reused);
            renderer->voxelCascadeCount = 1;
        }
        if (frame == 17) {
            if (ReadVoxelCascades(*renderer).size() != 5 * 64 * 64 * 64)
                throw std::runtime_error("Single cascade reconfiguration failed");
            renderer->voxelCascadeCount = 4;
        }
        if (frame == 19) {
            if (ReadVoxelCascades(*renderer).size() != 20 * 64 * 64 * 64)
                throw std::runtime_error("Four cascade reconfiguration failed");
            renderer->voxelDebugCascade = 3;
            renderer->voxelCascadeColours = true;
        }
        if (frame == 20) renderer->voxelDebugCascade = 0;
        if (frame == 19 || frame == 21) {
            auto settings = renderer->GetVoxelSettings();
            settings.debugView = frame == 19;
            renderer->SetVoxelSettings(settings);
        }
        if (frame == 23) {
            renderer->voxelIncremental = true;
            ++renderer->voxelGeneration;
        }
        if (frame == 24) {
            if (renderer->voxelScheduled != 15 || !renderer->voxelPublishedBytes) {
                throw std::runtime_error("Incremental mode missed a cold cascade");
            }
            camera->setPosition({0.5f, 0, 0});
        }
        if (frame >= 25 && frame <= 30) {
            const unsigned selection[] = {3, 5, 9, 3, 5, 9};
            const auto light = VoxelFilterBytes(64);
            const uint64_t bytes[] = {2 * (4 * VoxelPyramid(64) + light), light, light, light, light, 0};
            if (renderer->voxelScheduled != selection[frame - 25] || renderer->voxelPublishedBytes != bytes[
                    frame - 25]) {
                throw std::runtime_error("Unexpected incremental publication at frame " + std::to_string(frame) +
                                         ", scheduled " + std::to_string(renderer->voxelScheduled) +
                                         ", bytes " + std::to_string(renderer->voxelPublishedBytes));
            }
        }
        if (frame == 30) {
            scrolled = ReadVoxelCascades(*renderer);
            renderer->voxelHardwareFilter = true;
        }
        if (frame == 31) {
            if (renderer->voxelPublishedBytes || ReadVoxelCascades(*renderer) != scrolled) {
                throw std::runtime_error("Changing only the filter changed the settled snapshot");
            }
            std::fprintf(stderr, "VOXEL filter: %s\n", renderer->voxelFilterActive ? "texture" : "buffer fallback");
            renderer->SetVoxelGI(false);
        }
        if (frame == 32) {
            if (renderer->voxelScheduled || renderer->voxelPublishedBytes || renderer->voxelFilterActive) {
                throw std::runtime_error("Disabled GI reported stale cascade work or filtering");
            }
            renderer->voxelHardwareFilter = false;
            renderer->SetVoxelGI(true);
        }
        if (frame == 33) {
            if (renderer->voxelFilterActive || !renderer->voxelScheduled || renderer->voxelPublishedBytes ||
                ReadVoxelCascades(*renderer) != scrolled) {
                throw std::runtime_error("GI did not resume with the settled cascades");
            }
            std::fprintf(
                stderr,
                "VOXEL SCROLL PASS: subcell/rotation reuse, four cascades axis/diagonal scroll equals full geometry "
                "and radiance, resize/teleport/mutation fallback, staggered updates, filtering and GI toggles\n");
            Application::Get().Stop();
        }
    }

private:
    Prehistoric::Scene *scene;
    Prehistoric::GameObject *moving = nullptr;
    unsigned frame = 0, frames = 0;
    Prehistoric::VoxelCascadeSnapshot previous{}, current{};
    std::vector<uint32_t> scrolled;
};
