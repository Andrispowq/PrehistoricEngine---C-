#include "Includes.hpp"
#include "AssembledAssetManager.h"

#include "prehistoric/application/Application.h"

#include "platform/opengl/rendering/pipeline/GLGraphicsPipeline.h"
#include "platform/opengl/rendering/pipeline/GLComputePipeline.h"
#include "platform/opengl/rendering/pipeline/GLRayTracingPipeline.h"

#include "platform/vulkan/rendering/pipeline/VKGraphicsPipeline.h"
#include "platform/vulkan/rendering/pipeline/VKComputePipeline.h"

namespace Prehistoric {
    AssembledAssetManager::AssembledAssetManager(Window *window)
        : manager{nullptr} {
        this->window = window;

        manager = std::make_unique<AssetManager>(window);

        pipelines.reserve(PipelinesSize);
        materials.reserve(MaterialsSize);
    }

    PipelineHandle AssembledAssetManager::createPipeline(PipelineTypeHashFlags type, ShaderHandle shaderHandle,
                                                         VertexBufferHandle vboHandle, std::optional<FrontFace> face) {
        uint64_t hash;
        if (__FrameworkConfig.api == OpenGL) {
            hash = Pipeline::GetHash(APIHashFlags::GL, type, shaderHandle.handle,
                                     type == PipelineTypeHashFlags::Compute ? 0 : vboHandle.handle);
        } else if (__FrameworkConfig.api == Vulkan) {
            hash = Pipeline::GetHash(APIHashFlags::VK, type, shaderHandle.handle,
                                     type == PipelineTypeHashFlags::Compute ? 0 : vboHandle.handle);
        }

        const auto winding = type == PipelineTypeHashFlags::Graphics
                                 ? face.value_or(vboHandle->getFrontFace())
                                 : FrontFace::CLOCKWISE;
        const auto key = std::make_pair(hash, winding);
        auto idx = pipelineHashMap.find(key);
        if (idx != pipelineHashMap.end() && type != PipelineTypeHashFlags::Compute) {
            return {pipelines[idx->second].first.get(), idx->second};
        }

        Pipeline *pipe = nullptr;

        switch (type) {
            case Prehistoric::PipelineTypeHashFlags::Graphics:
                if (__FrameworkConfig.api == OpenGL) {
                    pipe = new GLGraphicsPipeline(window, manager.get(), shaderHandle, vboHandle, winding);
                } else if (__FrameworkConfig.api == Vulkan) {
                    pipe = new VKGraphicsPipeline(window, manager.get(), shaderHandle, vboHandle, winding);
                }
                break;
            case Prehistoric::PipelineTypeHashFlags::Compute:
                if (__FrameworkConfig.api == OpenGL) {
                    pipe = new GLComputePipeline(window, manager.get(), shaderHandle);
                } else if (__FrameworkConfig.api == Vulkan) {
                    pipe = new VKComputePipeline(window, manager.get(), shaderHandle);
                }
                break;
            case Prehistoric::PipelineTypeHashFlags::RayTracing:
                if (__FrameworkConfig.api == OpenGL) {
                    pipe = new GLRayTracingPipeline(window, manager.get(), shaderHandle);
                }
                break;
            default:
                break;
        }

        size_t han = pipeline_ID++;

        PipelineHandle handle;
        handle.pointer = pipe;
        handle.handle = han;

        pipelines.insert(std::make_pair(handle.handle, std::make_pair(pipe, 0)));
        // Compute wrappers contain mutable image bindings and dispatch sizes.
        if (type != PipelineTypeHashFlags::Compute) pipelineHashMap.insert(std::make_pair(key, handle.handle));

        return handle;
    }

    MaterialHandle AssembledAssetManager::getMaterial(size_t hash) {
        auto idx = materialHashMap.find(hash);
        if (idx != materialHashMap.end()) {
            return {materials[idx->second].first.get(), idx->second};
        }

        return {nullptr, (size_t) -1};
    }

    PipelineHandle AssembledAssetManager::getPipelineFromHandle(size_t handle) {
        auto idx = pipelines.find(handle);
        if (idx != pipelines.end()) {
            return {idx->second.first.get(), handle};
        }

        return {nullptr, (size_t) -1};
    }

    MaterialHandle AssembledAssetManager::getMaterialFromHandle(size_t handle) {
        auto idx = materials.find(handle);
        if (idx != materials.end()) {
            return {idx->second.first.get(), handle};
        }

        return {nullptr, (size_t) -1};
    }

    PipelineHandle AssembledAssetManager::storePipeline(Pipeline *pipeline) {
        auto *graphics = dynamic_cast<GraphicsPipeline *>(pipeline);
        const bool compute = dynamic_cast<GLComputePipeline *>(pipeline) || dynamic_cast<VKComputePipeline *>(pipeline);
        const auto key = std::make_pair(pipeline->GetHash(),
                                        graphics ? graphics->getFrontFace() : FrontFace::CLOCKWISE);
        auto idx = pipelineHashMap.find(key);
        if (idx != pipelineHashMap.end() && !compute) {
            if (pipeline != pipelines.at(idx->second).first.get()) delete pipeline;
            return {pipelines.at(idx->second).first.get(), idx->second};
        }

        size_t han = pipeline_ID++;

        PipelineHandle handle;
        handle.pointer = pipeline;
        handle.handle = han;

        pipelines.insert(std::make_pair(handle.handle, std::make_pair(pipeline, 0)));
        if (!compute) pipelineHashMap.insert(std::make_pair(key, handle.handle));

        return handle;
    }

    MaterialHandle AssembledAssetManager::storeMaterial(Material *material) {
        uint64_t hash;
        if (material == nullptr)
            hash = 0;
        else
            hash = material->GetHash();

        /*auto idx = materialHashMap.find(hash);
		if (idx != materialHashMap.end())
		{
			return { material, idx->second };
		}*/

        size_t han = material_ID++;

        MaterialHandle handle;
        handle.pointer = material;
        handle.handle = han;

        materials.insert(std::make_pair(handle.handle, std::make_pair(material, 0)));
        materialHashMap.insert(std::make_pair(hash, handle.handle));

        return handle;
    }

    AssetLoadScope::AssetLoadScope(AssembledAssetManager& manager)
        : manager(manager), firstPipeline(manager.pipeline_ID), firstMaterial(manager.material_ID),
          firstBuffer(manager.manager->vertexBuffer_ID), firstShader(manager.manager->shader_ID),
          firstTexture(manager.manager->texture_ID)
    {
        // A temporary cache hit must not evict an existing, currently unreferenced asset.
        // Entries stay valid across unordered_map rehashes while the extra reference is held.
        auto remember = [&](auto& entries)
        {
            for (auto& [id, entry] : entries)
            {
                if (entry.second == 0) pinned.push_back(&entry.second);
            }
        };
        remember(manager.pipelines);
        remember(manager.materials);
        remember(manager.manager->vertexBuffers);
        remember(manager.manager->shaders);
        remember(manager.manager->textures);
        for (auto* count : pinned)
        {
            ++*count;
        }
    }

    template<typename Asset, typename Manager, typename Entries>
    static void DiscardUnused(Manager& manager, Entries& entries, size_t first)
    {
        for (auto it = entries.begin(); it != entries.end();)
        {
            auto current = it++;
            if (current->first < first || current->second.second != 0) continue;
            // Use the ordinary final release to invalidate the corresponding lookup key too.
            manager.template addReference<Asset>(current->first);
            manager.template removeReference<Asset>(current->first);
        }
    }

    AssetLoadScope::~AssetLoadScope()
    {
        if (!committed)
        {
            auto& assets = *manager.manager;
            DiscardUnused<Pipeline>(manager, manager.pipelines, firstPipeline);
            DiscardUnused<Material>(manager, manager.materials, firstMaterial);
            DiscardUnused<VertexBuffer>(assets, assets.vertexBuffers, firstBuffer);
            DiscardUnused<Shader>(assets, assets.shaders, firstShader);
            DiscardUnused<Texture>(assets, assets.textures, firstTexture);
        }
        for (auto* count : pinned)
        {
            --*count;
        }
    }
};
