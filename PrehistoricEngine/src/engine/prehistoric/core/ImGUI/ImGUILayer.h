#ifndef IMGUI_LAYER_H
#define IMGUI_LAYER_H

#include "prehistoric/core/layers/Layer.h"

namespace Prehistoric {
    class Texture;
    class Renderer;
    class Scene;
    class VKImGui;

    class ImGuiLayer : public Layer {
    public:
        ImGuiLayer();

        ~ImGuiLayer();

        virtual void OnAttach() override;

        virtual void OnDetach() override;

        void Begin();

        void End();

        void Draw();

        static void DrawVoxelFollow(Renderer &renderer, Scene *scene);

        static void DrawVoxelVolume(Renderer &renderer, const char *centerLabel, const char *widthLabel);

        static void DrawVoxelPreset(Renderer &renderer);

        static void DrawVoxelCascades(Renderer &renderer);

        void DrawImage(Texture *texture, float width, float height);

        void RenderPlatformWindows();

        void SetDarkThemeColors();

    private:
        void DrawRenderingControls(Renderer &renderer, Scene *scene);

        bool showRenderingControls = false;
        std::unique_ptr<VKImGui> vulkan;
    };
};

#endif