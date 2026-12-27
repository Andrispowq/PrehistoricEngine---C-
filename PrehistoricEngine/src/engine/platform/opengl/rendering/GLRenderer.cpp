#include "Includes.hpp"
#include "GLRenderer.h"
#include "GLPresentation.h"
#include "GLTemporalPass.h"
#include "prehistoric/core/modules/water/Water.h"

#include "prehistoric/core/node/component/renderer/RenderableComponent.h"
#include "prehistoric/core/modules/gui/GUIElement.h"
#include "prehistoric/core/util/ModelFabricator.h"

#include "platform/opengl/rendering/pipeline/GLComputePipeline.h"

#include "prehistoric/core/modules/environmentMapRenderer/EnvironmentMapRenderer.h"
#include "prehistoric/core/resources/AssetManager.h"

#include "platform/opengl/rendering/shaders/forwardPlus/GLDepthPassShader.h"
#include "platform/opengl/rendering/shaders/forwardPlus/GLLightCullingPassShader.h"
#include "platform/opengl/rendering/shaders/postProcessing/GLHDRShader.h"
#include "platform/opengl/rendering/shaders/gui/GLGUIShader.h"

namespace Prehistoric {
    RenderExtent GLRenderer::GetRenderExtent() const {
        const auto image = mainPass->getColourImage();
        return {image->getWidth(), image->getHeight()};
    }

    unsigned GLRenderer::GetSampleCount() const {
        return std::max(1u, __FrameworkConfig.windowNumSamples);
    }

    std::vector<unsigned> GLRenderer::GetSupportedSampleCounts() const {
        auto counts = [](GLenum target, GLenum format) {
            GLint count = 0;
            glGetInternalformativ(target, format, GL_NUM_SAMPLE_COUNTS, 1, &count);
            std::vector<GLint> values(std::max(0, count));
            if (count) glGetInternalformativ(target, format, GL_SAMPLES, count, values.data());
            unsigned mask = 0;
            for (GLint value: values) {
                if (value > 0 && (value & (value - 1)) == 0) mask |= unsigned(value);
            }
            return mask;
        };
        const unsigned supported = counts(GL_RENDERBUFFER, GL_RGBA16F) & counts(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24) &
                                   counts(GL_RENDERBUFFER, GL_DEPTH_COMPONENT32F) &
                                   (counts(GL_TEXTURE_2D_MULTISAMPLE, GL_RGBA32F) | counts(
                                        GL_TEXTURE_2D_MULTISAMPLE, GL_RGBA16F));
        std::vector<unsigned> result{1};
        for (unsigned count = 2; count <= 64; count <<= 1) {
            if (supported & count) result.push_back(count);
        }
        return result;
    }

    GLRenderer::GLRenderer(Window *window, Camera *camera, AssembledAssetManager *manager)
        : Renderer(window, camera, manager), atmospherePass(*manager) {
        const unsigned requested = __FrameworkConfig.windowNumSamples;
        __FrameworkConfig.windowNumSamples = 1;
        for (unsigned count: GetSupportedSampleCounts()) {
            if (count <= requested) __FrameworkConfig.windowNumSamples = count;
        }
        depthPass = std::make_unique<GLDepthPass>(this);
        shadowDepthPass = std::make_unique<GLShadowDepthPass>(this);
        lightCullingPass = std::make_unique<GLLightCullingPass>(this);
        mainPass = std::make_unique<GLMainPass>(this);
        bloomPass = std::make_unique<GLBloomPass>(this);
        volumetricPostProcessingPass = std::make_unique<GLVolumetricPostProcessingPass>(this);
        hdrPass = std::make_unique<GLHDRPass>(this);

        voxelPass = std::make_unique<GLVoxelRendererPass>(this);

        rtxPass = std::make_unique<GLRayTracingPass>(this);

        environmentLighting = std::make_unique<EnvironmentMapRenderer>(window, manager, atmospherePass);

        AssetManager *man = manager->getAssetManager();

        renderShader = man->loadShader(ShaderName::Gui).value();

        quad = man->storeVertexBuffer(ModelFabricator::CreateQuad(window));
        quad->setFrontFace(FrontFace::DOUBLE_SIDED);

        renderPipeline = manager->storePipeline(new GLGraphicsPipeline(window, man, renderShader, quad));

        manager->addReference<Pipeline>(renderPipeline.handle);
    }

    GLRenderer::~GLRenderer() {
        manager->removeReference<Pipeline>(renderPipeline.handle);
    }

    void GLRenderer::PrepareRendering() {
        if (ApplyPendingSampleCount()) window->setResized(true);
        if (window->isResized()) {
            PR_PROFILE("Window resize pass");
            ResetTemporalHistory();
            temporalPass.reset();
            uint32_t width = window->getWidth();
            uint32_t height = window->getHeight();

            depthPass->OnResized();
            lightCullingPass->OnResized();
            mainPass->OnResized();
            bloomPass->OnResized();
            volumetricPostProcessingPass->OnResized();
            hdrPass->OnResized();

            rtxPass->OnResized();

            window->getSwapchain()->SetWindowSize(width, height);

            ResizePipelines(width, height);

            window->setResized(false);
        }
    }

    void GLRenderer::EndRendering() {
        window->Render(nullptr);
        CommitTemporalFrame();

        ClearFrameSubmissions();
        waters.clear();
    }

    void GLRenderer::DrawModelBatches(const ModelBatches &batches) {
        VisitBatches(batches, [this](Pipeline *pipeline) {
                         pipeline->BindPipeline(nullptr);
                         pipeline->getShader()->UpdateGlobalUniforms(this);
                         lightCullingPass->getLightBuffer()->BindBase(nullptr, 0);
                         lightCullingPass->getVisibleLightIndicesBuffer()->BindBase(nullptr, 1);
                     }, [](Pipeline *pipeline, Material *material) {
                         pipeline->getShader()->UpdateMaterialUniforms(material, 0);
                     }, [](Pipeline *, RenderableComponent *object) {
                         object->BatchRender();
                     }, [this](Pipeline *pipeline) {
                         lightCullingPass->getVisibleLightIndicesBuffer()->UnbindBase(1);
                         lightCullingPass->getLightBuffer()->UnbindBase(0);
                         pipeline->UnbindPipeline();
                     });
    }

    void GLRenderer::RequestEnvironmentBake() {
        environmentLighting->RequestBake();
        ResetTemporalHistory();
    }

    void GLRenderer::DrawBackground(Camera *camera) {
        if (atmosphere) atmospherePass.DrawScene(*atmosphere, *camera);
        else if (environmentLighting->enabled) environmentLighting->RenderCube(camera, environmentPreviewLod);
    }

    void GLRenderer::UpdateEnvironmentLighting() {
        // The directional light already supplies direct sun with scene shadows.
        const auto *sun = ShadowCascades::FindSun(*this);
        if (environmentLighting->UpdateEnvironment(atmosphere, !atmosphere || sun != atmosphere->getSun(),
                                                   environmentObject))
            ResetTemporalHistory();
    }

    bool GLRenderer::SupportsVoxelGrid(const VoxelSettings &settings) const {
        return voxelPass && voxelPass->SupportsVoxelGrid(settings);
    }

    Renderer::VoxelTimings GLRenderer::GetVoxelTimings() const {
        using Stage = GLVoxelRendererPass::GpuStage;
        return {
            {
                {"Occluder bake", voxelPass->GetGpuMilliseconds(Stage::Occluders)},
                {"Radiance injection", voxelPass->GetGpuMilliseconds(Stage::Injection)},
                {"Bounce propagation", voxelPass->GetGpuMilliseconds(Stage::Propagation)},
                {"Final radiance mips", voxelPass->GetGpuMilliseconds(Stage::RadianceMips)},
                {"Cone tracing", voxelPass->GetGpuMilliseconds(Stage::Trace)},
                {"Filter and composite", voxelPass->GetGpuMilliseconds(Stage::Composite)},
                {"Screen reflections", voxelPass->GetGpuMilliseconds(Stage::ScreenReflections)},
                {"Cascade texture upload", voxelPass->GetGpuMilliseconds(Stage::FilterUpload)},
                {"Cascade update (includes bounces)", voxelPass->GetGpuMilliseconds(Stage::CascadeUpdate)}
            }
        };
    }

    void GLRenderer::PrepareVoxelGrid() {
        if (!voxelSettings.Active()) return;
        Renderer::PrepareVoxelGrid();
        if (!voxelSettings.Active()) voxelSettings.resolution = VoxelResolutions[0];
    }

    void GLRenderer::RenderScene() {
        voxelPass->Render();
        if (voxelSettings.debugView && voxelPass->IsReady()) return;

        depthPass->Render();

        //shadow pass
        if (!voxelPass->UsesVoxelSunShadows()) {
            renderingShadow = true;
            shadowDepthPass->Render();
            renderingShadow = false;
        }

        lightCullingPass->Render();
        for (Water *water: waters) {
            water->RenderCaptures(this);
        }

        mainPass->Render();
    }

    bool GLRenderer::isUnderwater() const {
        for (const Water *water: waters) {
            if (water->GetSettings().underwaterPostProcessing && water->isCameraUnderwater()) return true;
        }
        return false;
    }

    void GLRenderer::DrawEffects()
    {
        if (presentation.effects.empty()) return;
        if (!presentationPass) presentationPass = std::make_unique<GLPresentation>();
        presentationPass->Draw(presentation.effects, camera->getViewProjectionMatrix());
    }

    void GLRenderer::RenderHDR() {
        using Lighting = GLVoxelRendererPass::CompositeLighting;
        if (voxelPass->IsReady() && voxelSettings.debugView) {
            voxelPass->Composite(getOutputTexture());
            return;
        }

        auto *colour = mainPass->getColourImage().pointer;
        const bool diffuseGI = voxelPass->IsReady() && voxelSettings.globalIllumination;
        if (screenSpaceReflections) {
            // Snapshot the diffusely lit scene before writing any screen-space reflections.
            if (diffuseGI) voxelPass->Composite(colour, Lighting::DiffuseOnly);
            voxelPass->RenderScreenReflections(colour);
            if (diffuseGI) voxelPass->Composite(colour, Lighting::SpecularOnly);
        } else if (diffuseGI) {
            voxelPass->Composite(colour);
        }
        if (UseTemporalEffects()) {
            if (!temporalPass) temporalPass = std::make_unique<GLTemporalPass>();
            temporalPass->Render(*this, mainPass->getColourImage().pointer);
        } else {
            temporalPass.reset();
            temporalBytes = 0;
        }
        if (bloomEnabled &&bloomIntensity


        
        >
        0.0f
        )
        {
            bloomPass->Render();
        }

        if (!getVolumetricSpheres().empty()) {
            volumetricPostProcessingPass->Render();
        }
        hdrPass->Render();
        if (!presentation.foreground.empty())
        {
            if (!presentationPass) presentationPass = std::make_unique<GLPresentation>();
            auto* image = static_cast<GLTexture*>(hdrPass->getOutputImage().pointer);
            auto projection = Matrix4f::PerspectiveProjection(presentation.fov,
                float(image->getWidth()) / image->getHeight(), 0.015f, 5.0f);
            presentationPass->Draw(presentation.foreground, projection, image->getTextureID(),
                                   image->getWidth(), image->getHeight());
        }
    }

    void GLRenderer::FinishFrame() {
        {
            Texture *result = hdrPass->getOutputImage().pointer;

            PR_PROFILE("Render to screen");
            renderPipeline->BindPipeline(nullptr);
            static_cast<GLGUIShader *>(renderPipeline->getShader())->UpdateCustomUniforms(result, -1);
            renderPipeline->RenderPipeline();
            renderPipeline->UnbindPipeline();
        }

        //TODO: disable alpha blending and depth testing
        {
            PR_PROFILE("GUI pass");
            for (const auto &pipeline: models_2d) {
                Pipeline *pl = pipeline.first;

                pl->BindPipeline(nullptr);

                for (auto renderer: pipeline.second) {
                    renderer->BatchRender();
                }

                pl->UnbindPipeline();
            }
        }
    }
};