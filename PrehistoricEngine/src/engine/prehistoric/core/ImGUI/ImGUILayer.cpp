#include "Includes.hpp"
#include "prehistoric/core/resources/EngineResources.h"
#include "ImGUILayer.h"
#include "prehistoric/core/scene/Scene.h"
#include "platform/vulkan/rendering/command/VKCommandBuffer.h"
#include "platform/vulkan/texture/VKTexture.h"

#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_glfw.h"

#include "prehistoric/application/Application.h"

#include "platform/vulkan/framework/context/VKContext.h"
#include "platform/vulkan/rendering/VKImGui.h"
#include "platform/opengl/texture/GLTexture.h"
#include "prehistoric/common/rendering/Renderer.h"

namespace Prehistoric {
    void ImGuiLayer::DrawVoxelFollow(Renderer &renderer, Scene *scene) {
        if (ImGui::Checkbox("Follow camera (snapped)", &renderer.voxelFollowCamera)) renderer.ResetTemporalHistory();
        if (ImGui::Checkbox("Terrain receives GI", &renderer.terrainReceivesGI)) {
            if (scene) scene->terrainReceivesGI = renderer.terrainReceivesGI;
            renderer.ResetTemporalHistory();
        }
    }

    void ImGuiLayer::DrawVoxelVolume(Renderer &renderer, const char *centerLabel, const char *widthLabel) {
        auto bounds = renderer.GetVoxelVolume();
        bool changed = ImGui::DragFloat3(centerLabel, &bounds.x, 1.0f);
        if (changed) renderer.voxelFollowCamera = false;
        changed |= ImGui::DragFloat(widthLabel, &bounds.w, 1.0f, 1.0f, 100000.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        if (changed) renderer.SetVoxelVolume({bounds.x, bounds.y, bounds.z}, bounds.w);
    }

    void ImGuiLayer::DrawVoxelPreset(Renderer &renderer) {
        int preset = renderer.voxelPreset;
        if (ImGui::Combo("GI preset", &preset, Renderer::voxelPresets, int(std::size(Renderer::voxelPresets)))) {
            renderer.SetVoxelPreset(preset);
        }
    }

    void ImGuiLayer::DrawVoxelCascades(Renderer &renderer) {
        DrawVoxelPreset(renderer);
        const unsigned nearResolution = unsigned(renderer.GetVoxelSettings().resolution);
        bool changed = ImGui::Checkbox("Stagger distant GI", &renderer.voxelIncremental);
        changed |= ImGui::Checkbox("Cascade texture filtering", &renderer.voxelHardwareFilter);
        if (changed) {
            ++renderer.voxelGeneration;
            renderer.ResetTemporalHistory();
        }
        ImGui::TextDisabled("Voxel sun shadows require synchronous updates.");
        ImGui::Text("Near cell %.3f | %s | copied %.2f MiB", renderer.GetVoxelVolume().w / nearResolution,
                    renderer.voxelFilterActive ? "Texture" : "Buffer",
                    double(renderer.voxelPublishedBytes) / (1024 * 1024));
        int count = int(renderer.voxelCascadeCount);
        if (ImGui::SliderInt("Voxel cascades", &count, 1, int(MaxVoxelCascades))) {
            renderer.voxelCascadeCount = unsigned(count);
            renderer.voxelDebugCascade = std::min(renderer.voxelDebugCascade, count - 1);
            renderer.ResetTemporalHistory();
        }
        ImGui::SliderInt("Debug cascade", &renderer.voxelDebugCascade, 0, count - 1);
        ImGui::Checkbox("Cascade colours in voxel view", &renderer.voxelCascadeColours);
        ImGui::Text("Voxel storage estimate: %.1f MiB", double(renderer.voxelCascadeBytes) / (1024 * 1024));
        const char *modes[] = {"reused", "scrolled", "rebuilt"};
        const float width = renderer.GetVoxelVolume().w;
        for (int i = 0; i < count; ++i) {
            const auto &update = renderer.voxelCascadeUpdates[i];
            ImGui::Text("%d: %u cubed | width %.0f | %s | %llu cells", i, i ? 64 : nearResolution,
                        width * float(1 << i), (renderer.voxelScheduled & (1u << i)) ? modes[update.mode] : "deferred",
                        static_cast<unsigned long long>(update.dirtyCells));
        }
    }

    ImGuiLayer::ImGuiLayer() {
    }

    ImGuiLayer::~ImGuiLayer() = default;

    void ImGuiLayer::OnAttach() {
        // Setup Dear ImGui context
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO &io = ImGui::GetIO();
        (void) io;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; // Enable Keyboard Controls
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad; // Enable Gamepad Controls
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable; // Enable Docking
        io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable; // Enable Multi-Viewport / Platform Windows
        //io.ConfigFlags |= ImGuiConfigFlags_ViewportsNoTaskBarIcons;
        //io.ConfigFlags |= ImGuiConfigFlags_ViewportsNoMerge;

        io.Fonts->AddFontFromFileTTF(EngineResourcePath("fonts/opensans/OpenSans-Bold.ttf").c_str(), 18.0f);
        io.FontDefault = io.Fonts->AddFontFromFileTTF(EngineResourcePath("fonts/opensans/OpenSans-Regular.ttf").c_str(),
                                                      18.0f);

        // Setup Dear ImGui style
        ImGui::StyleColorsDark();
        //ImGui::StyleColorsClassic();

        // When viewports are enabled we tweak WindowRounding/WindowBg so platform windows can look identical to regular ones.
        ImGuiStyle &style = ImGui::GetStyle();
        if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
            style.WindowRounding = 0.0f;
            style.Colors[ImGuiCol_WindowBg].w = 1.0f;
        }

        SetDarkThemeColors();

        Application &app = Application::Get();
        Window *window = app.getEngineLayer()->getRenderingEngine()->getWindow();
        GLFWwindow *glfw_window = static_cast<GLFWwindow *>(window->getWindowHandle());

        // Setup Platform/Renderer bindings
        if (__FrameworkConfig.api == OpenGL) {
            ImGui_ImplGlfw_InitForOpenGL(glfw_window, true);
            ImGui_ImplOpenGL3_Init("#version 410");
        } else {
            ImGui_ImplGlfw_InitForVulkan(glfw_window, true);
            vulkan = std::make_unique<VKImGui>(static_cast<VKContext *>(window->getContext()),
                                               static_cast<VKSwapchain *>(window->getSwapchain()));
        }
    }

    void ImGuiLayer::OnDetach() {
        if (vulkan) vulkan.reset();
        else ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
    }

    void ImGuiLayer::Begin() {
        if (vulkan) vulkan->Begin();
        else ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        auto *core = Application::Get().getEngineLayer();
        auto *renderer = core->getRenderingEngine()->getRenderer();
        const auto &io = ImGui::GetIO();
        const bool shortcuts = !io.WantTextInput && !io.KeyCtrl && !io.KeyAlt && !io.KeySuper;
        const auto pressed = [shortcuts](ImGuiKey key) { return shortcuts && ImGui::IsKeyPressed(key, false); };
        if (pressed(ImGuiKey_F8)) showRenderingControls = !showRenderingControls;
        const auto &settings = renderer->GetVoxelSettings();
        auto edit = settings;
        if (pressed(ImGuiKey_G)) edit.globalIllumination = !edit.globalIllumination;
        const bool toggleView = pressed(ImGuiKey_V);
        if (toggleView) edit.debugView = !edit.debugView;
        if (pressed(ImGuiKey_H)) edit.halfResolution = !edit.halfResolution;
        if (pressed(ImGuiKey_M)) edit.directionalMips = !edit.directionalMips;
        if (pressed(ImGuiKey_J)) edit.voxelSunShadows = !edit.voxelSunShadows;
        edit.traceDepth += int(pressed(ImGuiKey_RightBracket)) - int(pressed(ImGuiKey_LeftBracket));
        const bool cycle = pressed(ImGuiKey_B);
        const bool terrain = pressed(ImGuiKey_T);
        const bool place = pressed(ImGuiKey_C);
        if (!showRenderingControls && !terrain && !place && !cycle && edit == settings) return;
        if (!renderer->SupportsVoxelGI()) return;

        if (cycle) {
            edit.resolution = edit.NextResolution([&](const VoxelSettings &grid) {
                return renderer->SupportsVoxelGrid(grid);
            });
        }
        const bool changed = renderer->SetVoxelSettings(edit);
        if (changed && toggleView && settings.debugView) showRenderingControls = true;
        if (terrain) {
            renderer->voxeliseTerrain = !renderer->voxeliseTerrain;
            if (auto *scene = core->getScene()) scene->voxeliseTerrain = renderer->voxeliseTerrain;
            renderer->ResetTemporalHistory();
        }
        if (place) {
            renderer->voxelFollowCamera = false;
            renderer->FrameVoxelVolume();
        }
        if (changed || terrain || place) {
            PR_LOG_MESSAGE("Rendering: GI=%d terrain=%d view=%d grid=%d half=%d directional=%d shadows=%d depth=%d\n",
                           settings.globalIllumination, renderer->voxeliseTerrain, settings.debugView,
                           settings.resolution,
                           settings.halfResolution, settings.directionalMips, settings.voxelSunShadows,
                           settings.traceDepth);
        }
        if (showRenderingControls) DrawRenderingControls(*renderer, core->getScene());
    }

    void ImGuiLayer::DrawRenderingControls(Renderer &renderer, Scene *scene) {
        const auto &settings = renderer.GetVoxelSettings();
        ImGui::SetNextWindowBgAlpha(0.9f);
        ImGui::SetNextWindowSizeConstraints(ImVec2(350, 100),
                                            ImVec2(800, ImGui::GetMainViewport()->WorkSize.y - 40));
        if (ImGui::Begin("Rendering comparison (F8)", &showRenderingControls, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::Text("%d FPS | %.2f ms/frame", Application::Get().getLastFPS(),
                        Application::Get().getFrameTime());
            ImGui::Text("G GI: %s | T Terrain voxels: %s", settings.globalIllumination ? "on" : "off",
                        renderer.voxeliseTerrain ? "on" : "off");
            ImGui::Text("V Voxel view: %s | B Grid: %d cubed", settings.debugView ? "on" : "off", settings.resolution);
            ImGui::Text("H Half resolution: %s | M Directional mips: %s", settings.halfResolution ? "on" : "off",
                        settings.directionalMips ? "on" : "off");
            ImGui::Text("J Voxel shadows: %s | [ / ] Trace depth: %d",
                        settings.voxelSunShadows ? "on" : "off", settings.traceDepth);
            ImGui::TextUnformatted("E Wireframe | K Bloom");
            DrawVoxelFollow(renderer, scene);
            const char *modes[] = {"Reused", "Scrolled", "Full rebuild"};
            ImGui::Text("Geometry: %s | Revoxelised cells: %llu", modes[renderer.voxelUpdate.mode],
                        static_cast<unsigned long long>(renderer.voxelUpdate.dirtyCells));
            ImGui::TextUnformatted("Coverage changes refresh lighting across the volume.");
            DrawVoxelCascades(renderer);
            ImGui::TextUnformatted("C Place voxel volume around the current view");
            DrawVoxelVolume(renderer, "Volume centre", "Volume width");
            ImGui::Text("Voxel size: %.3f world units", renderer.GetVoxelVolume().w / settings.resolution);
            if (!renderer.IsCameraInsideVoxelVolume()) {
                ImGui::TextWrapped(
                    "Camera outside voxel volume: nearby surfaces may receive no GI. Press C to reposition it.");
            }
            if (!renderer.voxeliseTerrain) {
                ImGui::TextWrapped(
                    "Terrain is excluded from voxel coverage. Press T to include it. Water is always excluded.");
            }
            if (settings.debugView) {
                ImGui::TextWrapped(
                    "V shows occupied cells only. Empty space has a dark background; press V again for shaded GI comparisons.");
                ImGui::TextWrapped(
                    "Distant terrain can be outside the volume even when the camera is inside. Increase width or reposition the centre to cover it.");
            }
            ImGui::Separator();
            ImGui::TextUnformatted("Latest available GPU measurements (ms)");
            const auto timings = renderer.GetVoxelTimings();
            const char *labels[] = {
                "Near geometry / occluders", "Near injection", "All cascade bounces / copies", "Near initial mips",
                "Cone tracing", "Shading / composite"
            };
            static_assert(std::size(labels) == Renderer::VoxelLightingStages);
            for (size_t i = 0; i < timings.size(); ++i) {
                const char *label = i < std::size(labels) ? labels[i] : timings[i].label;
                if (timings[i].milliseconds >= 0) ImGui::Text("%s: %.3f", label, timings[i].milliseconds);
            }
        }
        ImGui::End();
    }

    void ImGuiLayer::End() {
        ImGui::Render();
    }

    void ImGuiLayer::DrawImage(Texture *texture, float width, float height) {
        if (!texture || texture->getType() != TEXTURE_2D || width <= 0 || height <= 0) return;
        ImTextureID id;
        if (vulkan) id = (ImTextureID) vulkan->BindTexture(static_cast<VKTexture *>(texture));
        else id = (ImTextureID)(uintptr_t)
        static_cast<GLTexture *>(texture)->getTextureID();
        const bool flip = !vulkan;
        ImGui::Image(id, ImVec2(width, height), ImVec2(0, flip ? 1 : 0), ImVec2(1, flip ? 0 : 1));
    }

    void ImGuiLayer::Draw() {
        if (vulkan) {
            auto *renderer = Application::Get().getEngineLayer()->getRenderingEngine()->getRenderer();
            auto *buffer = static_cast<VKCommandBuffer *>(renderer->getDrawCommandBuffer());
            vulkan->Draw(buffer->getCommandBuffer());
        } else ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }

    void ImGuiLayer::RenderPlatformWindows() {
        if (!(ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable)) return;
        GLFWwindow *previous = vulkan ? nullptr : glfwGetCurrentContext();
        ImGui::UpdatePlatformWindows();
        if (vulkan) vulkan->RenderPlatformWindows();
        else {
            ImGui::RenderPlatformWindowsDefault();
            glfwMakeContextCurrent(previous);
        }
    }

    void ImGuiLayer::SetDarkThemeColors() {
        auto &colors = ImGui::GetStyle().Colors;
        colors[ImGuiCol_WindowBg] = ImVec4{0.1f, 0.105f, 0.11f, 1.0f};

        // Headers
        colors[ImGuiCol_Header] = ImVec4{0.2f, 0.205f, 0.21f, 1.0f};
        colors[ImGuiCol_HeaderHovered] = ImVec4{0.3f, 0.305f, 0.31f, 1.0f};
        colors[ImGuiCol_HeaderActive] = ImVec4{0.15f, 0.1505f, 0.151f, 1.0f};

        // Buttons
        colors[ImGuiCol_Button] = ImVec4{0.2f, 0.205f, 0.21f, 1.0f};
        colors[ImGuiCol_ButtonHovered] = ImVec4{0.3f, 0.305f, 0.31f, 1.0f};
        colors[ImGuiCol_ButtonActive] = ImVec4{0.15f, 0.1505f, 0.151f, 1.0f};

        // Frame BG
        colors[ImGuiCol_FrameBg] = ImVec4{0.2f, 0.205f, 0.21f, 1.0f};
        colors[ImGuiCol_FrameBgHovered] = ImVec4{0.3f, 0.305f, 0.31f, 1.0f};
        colors[ImGuiCol_FrameBgActive] = ImVec4{0.15f, 0.1505f, 0.151f, 1.0f};

        // Tabs
        colors[ImGuiCol_Tab] = ImVec4{0.15f, 0.1505f, 0.151f, 1.0f};
        colors[ImGuiCol_TabHovered] = ImVec4{0.38f, 0.3805f, 0.381f, 1.0f};
        colors[ImGuiCol_TabActive] = ImVec4{0.28f, 0.2805f, 0.281f, 1.0f};
        colors[ImGuiCol_TabUnfocused] = ImVec4{0.15f, 0.1505f, 0.151f, 1.0f};
        colors[ImGuiCol_TabUnfocusedActive] = ImVec4{0.2f, 0.205f, 0.21f, 1.0f};

        // Title
        colors[ImGuiCol_TitleBg] = ImVec4{0.15f, 0.1505f, 0.151f, 1.0f};
        colors[ImGuiCol_TitleBgActive] = ImVec4{0.15f, 0.1505f, 0.151f, 1.0f};
        colors[ImGuiCol_TitleBgCollapsed] = ImVec4{0.15f, 0.1505f, 0.151f, 1.0f};
    }
};
