#include "Includes.hpp"
#include "VKRenderpass.h"
#include "../VKTemporalPass.h"
#include "../VKVoxelView.h"
#include "platform/vulkan/rendering/VKRenderer.h"
#include "platform/vulkan/rendering/VKShadowPass.h"
#include "platform/vulkan/rendering/VKEnvironmentLighting.h"
#include "platform/vulkan/buffer/VKBuffer.h"
#include "prehistoric/core/modules/water/Water.h"
#include "prehistoric/application/Application.h"
#include "prehistoric/common/rendering/shaders/Shader.h"
#include "platform/vulkan/rendering/shaders/VKColourSpace.h"

#include "platform/vulkan/framework/swapchain/VKSwapchain.h"

namespace Prehistoric {
    static void Check(VkResult result) {
        if (result != VK_SUCCESS) {
            PR_LOG_RUNTIME_ERROR("Vulkan fullscreen pass creation failed (%d)!\n", result);
        }
    }

    class VKPresentation
    {
    public:
        VkDevice device{};
        VkPipelineLayout layout{};
        VkPipeline world{}, model{};
        std::vector<std::unique_ptr<VKBuffer>> streams;

        ~VKPresentation()
        {
            vkDestroyPipeline(device, world, nullptr);
            vkDestroyPipeline(device, model, nullptr);
            vkDestroyPipelineLayout(device, layout, nullptr);
        }
    };

    VkPipeline VKRenderpass::CreateFullscreenPipeline(const char *vertexPath, const char *fragmentPath,
                                                      VkPipelineLayout layout, VkRenderPass postPass, bool instanced) {
        VkShaderModule modules[2]{};
        VkPipelineShaderStageCreateInfo shaderStages[2]{};
        const char *paths[] = {vertexPath, fragmentPath};

        for (size_t i = 0; i < 2; ++i) {
            auto code = ResourceLoader::LoadShaderVK(paths[i]);
            VkShaderModuleCreateInfo moduleInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            moduleInfo.codeSize = code.size();
            moduleInfo.pCode = reinterpret_cast<const uint32_t *>(code.data());
            Check(vkCreateShaderModule(device->getDevice(), &moduleInfo, nullptr, &modules[i]));

            shaderStages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            shaderStages[i].stage = i == 0 ? VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT;
            shaderStages[i].module = modules[i];
            shaderStages[i].pName = "main";
        }

        VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = viewport.scissorCount = 1;

        VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount = 2;
        dynamic.pDynamicStates = dynamicStates;

        VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.cullMode = VK_CULL_MODE_NONE;
        raster.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        multisample.rasterizationSamples = !postPass ? swapchain->getSceneSamples() : VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        depth.depthTestEnable = !postPass;
        depth.depthWriteEnable = VK_FALSE;
        depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

        VkPipelineColorBlendAttachmentState attachment{};
        attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                                    VK_COLOR_COMPONENT_A_BIT;

        VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        VkPipelineColorBlendAttachmentState attachments[] = {attachment, attachment};
        blend.attachmentCount = postPass ? 1 : 2;
        blend.pAttachments = attachments;

        VkVertexInputBindingDescription binding{0, sizeof(PresentationInstance), VK_VERTEX_INPUT_RATE_INSTANCE};
        VkVertexInputAttributeDescription attributes[6]{};
        if (instanced)
        {
            for (unsigned i = 0; i < 6; ++i) attributes[i] = {i, 0, VK_FORMAT_R32G32B32A32_SFLOAT, i * 16};
            vertex.vertexBindingDescriptionCount = 1;
            vertex.pVertexBindingDescriptions = &binding;
            vertex.vertexAttributeDescriptionCount = 6;
            vertex.pVertexAttributeDescriptions = attributes;
            depth.depthTestEnable = VK_TRUE;
            depth.depthWriteEnable = postPass != VK_NULL_HANDLE;
            if (!postPass)
            {
                for (auto& target : attachments)
                {
                    target.blendEnable = VK_TRUE;
                    target.srcColorBlendFactor = target.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                    target.dstColorBlendFactor = target.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                }
            }
        }
        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.stageCount = 2;
        info.pStages = shaderStages;
        info.pVertexInputState = &vertex;
        info.pInputAssemblyState = &assembly;
        info.pViewportState = &viewport;
        info.pDynamicState = &dynamic;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &multisample;
        info.pDepthStencilState = &depth;
        info.pColorBlendState = &blend;
        info.layout = layout;
        info.renderPass = postPass ? postPass : renderpass;
        VkPipeline pipeline{};
        const VkResult result = vkCreateGraphicsPipelines(device->getDevice(), VK_NULL_HANDLE, 1, &info, nullptr,
                                                          &pipeline);

        for (auto module: modules) {
            vkDestroyShaderModule(device->getDevice(), module, nullptr);
        }
        Check(result);
        return pipeline;
    }

    VKRenderpass::VKRenderpass(VKDevice *device, VKSwapchain *swapchain, VkImageView flareAtlas)
        : flareAtlas(flareAtlas), device(device), swapchain(swapchain) {
        CreateScenePass();
        CreatePostProcessing();
    }

    VKImage *VKRenderpass::CreateImage(VkExtent2D extent, VkSampleCountFlagBits samples) {
        VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        usage |= samples == VK_SAMPLE_COUNT_1_BIT
                     ? VK_IMAGE_USAGE_SAMPLED_BIT
                     : VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
        images.push_back(std::make_unique<VKImage>(device, extent.width, extent.height, 1,
                                                   swapchain->getHDRImage()->getImageFormat(), VK_IMAGE_TILING_OPTIMAL,
                                                   usage, samples,
                                                   VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, VK_IMAGE_ASPECT_COLOR_BIT));
        return images.back().get();
    }

    VKFramebuffer *VKRenderpass::CreateFramebuffer(VkRenderPass pass, VkExtent2D extent, uint32_t count,
                                                   VkImageView *views) {
        framebuffers.push_back(
            std::make_unique<VKFramebuffer>(device->getDevice(), pass, extent.width, extent.height, count, views));
        return framebuffers.back().get();
    }

    static VkAttachmentDescription Attachment(VkFormat format, VkSampleCountFlagBits samples,
                                              VkAttachmentLoadOp load, VkAttachmentStoreOp store,
                                              VkImageLayout finalLayout) {
        VkAttachmentDescription attachment{};
        attachment.format = format;
        attachment.samples = samples;
        attachment.loadOp = load;
        attachment.storeOp = store;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.finalLayout = finalLayout;
        return attachment;
    }

    static VkRenderPass CreatePass(VkDevice device, const VkSubpassDescription &subpass,
                                   uint32_t count, const VkAttachmentDescription *attachments) {
        // Targets are reused across frames. Order earlier sampling and attachment writes
        // before reuse, and make each colour result visible to subsequent fullscreen draws.
        const VkPipelineStageFlags writes = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        VkSubpassDependency dependencies[] =
        {
            {
                VK_SUBPASS_EXTERNAL, 0, writes | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, writes,
                VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                0
            },
            {
                0, VK_SUBPASS_EXTERNAL, writes,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                VK_ACCESS_SHADER_READ_BIT, 0
            }
        };
        VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        info.attachmentCount = count;
        info.pAttachments = attachments;
        info.subpassCount = 1;
        info.pSubpasses = &subpass;
        info.dependencyCount = 2;
        info.pDependencies = dependencies;
        VkRenderPass pass{};
        Check(vkCreateRenderPass(device, &info, nullptr, &pass));
        return pass;
    }

    void VKRenderpass::CreateScenePass() {
        VkExtent2D extent = swapchain->getSwapchainExtent();
        auto samples = swapchain->getSceneSamples();
        bool resolve = samples != VK_SAMPLE_COUNT_1_BIT;
        emission = CreateImage(extent, VK_SAMPLE_COUNT_1_BIT);
        emissionTarget = resolve ? CreateImage(extent, samples) : emission;
        auto colour = Attachment(emission->getImageFormat(), samples, VK_ATTACHMENT_LOAD_OP_CLEAR,
                                 resolve ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE,
                                 resolve
                                     ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                                     : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        auto depth = Attachment(swapchain->getDepthImage()->getImageFormat(), samples, VK_ATTACHMENT_LOAD_OP_CLEAR,
                                VK_ATTACHMENT_STORE_OP_STORE, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
        auto resolved = Attachment(colour.format, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                   VK_ATTACHMENT_STORE_OP_STORE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        VkAttachmentDescription attachments[] = {colour, colour, depth, resolved, resolved};
        VkImageView views[] = {
            swapchain->getColourImage()->getImageView(), emissionTarget->getImageView(),
            swapchain->getDepthImage()->getImageView(), swapchain->getHDRImage()->getImageView(),
            emission->getImageView()
        };
        VkAttachmentReference colours[] = {
            {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, {1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}
        };
        VkAttachmentReference resolves[] = {
            {3, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, {4, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}
        };
        VkAttachmentReference depthRef{2, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription scene{};
        scene.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        scene.colorAttachmentCount = 2;
        scene.pColorAttachments = colours;
        scene.pDepthStencilAttachment = &depthRef;
        if (resolve) scene.pResolveAttachments = resolves;
        uint32_t count = resolve ? 5 : 3;
        sceneWithReadableDepth = CreatePass(device->getDevice(), scene, count, attachments);
        if (!resolve && depth.format == VK_FORMAT_D32_SFLOAT_S8_UINT)
        {
            // The lit receiver publishes depth and a coverage bit. Load both after the screen traces.
            attachments[2].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            attachments[2].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            attachments[2].initialLayout = depth.finalLayout;
            sceneWithReceiverDepth = CreatePass(device->getDevice(), scene, count, attachments);
            attachments[2] = depth;
            depth.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            depth.stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
        }
        // Water captures and frames without media have no depth consumer.
        attachments[2].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[2].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        renderpass = CreatePass(device->getDevice(), scene, count, attachments);
        // Match the first three main attachments so the receiver pass can share transient storage.
        VkAttachmentDescription receiverAttachments[] = {colour, colour, depth, colour, resolved, resolved, resolved};
        VkAttachmentReference receiverColours[] = {
            colours[0], colours[1], {3, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}
        };
        VkAttachmentReference receiverResolves[] = {
            {4, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, {5, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
            {6, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}
        };
        scene.colorAttachmentCount = 3;
        scene.pColorAttachments = receiverColours;
        scene.pResolveAttachments = resolve ? receiverResolves : nullptr;
        receiverPass = CreatePass(device->getDevice(), scene, resolve ? 7 : 4, receiverAttachments);
        sceneFramebuffer = CreateFramebuffer(renderpass, extent, count, views);
    }

    VKRenderpass::WaterTargets &VKRenderpass::GetWaterTargets(const Water *water) {
        auto &targets = waterTargets[water];
        if (targets.reflectionFrame) return targets;
        constexpr VkExtent2D extent{Water::captureSize, Water::captureSize};
        const auto samples = swapchain->getSceneSamples();
        const bool resolve = samples != VK_SAMPLE_COUNT_1_BIT;
        if (!captureDepth) {
            captureDepth = std::make_unique<VKImage>(device, extent.width, extent.height, 1,
                                                     swapchain->getDepthImage()->getImageFormat(),
                                                     VK_IMAGE_TILING_OPTIMAL,
                                                     VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, samples,
                                                     VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                                     VK_IMAGE_ASPECT_DEPTH_BIT);
            captureEmission = CreateImage(extent, VK_SAMPLE_COUNT_1_BIT);
            if (resolve) {
                captureMsaaColour = CreateImage(extent, samples);
                captureMsaaEmission = CreateImage(extent, samples);
            }
        }
        auto make = [&](std::unique_ptr<VKTexture> &texture, std::unique_ptr<VKFramebuffer> &framebuffer) {
            texture = VKTexture::CreateColourTarget(device, extent, emission->getImageFormat());
            VkImageView colour = texture->getImage()->getImageView();
            VkImageView views[] = {
                resolve ? captureMsaaColour->getImageView() : colour,
                (resolve ? captureMsaaEmission : captureEmission)->getImageView(), captureDepth->getImageView(),
                colour, captureEmission->getImageView()
            };
            framebuffer = std::make_unique<VKFramebuffer>(device->getDevice(), renderpass, extent.width, extent.height,
                                                          resolve ? 5 : 3, views);
        };
        make(targets.reflection, targets.reflectionFrame);
        make(targets.refraction, targets.refractionFrame);
        return targets;
    }

    void VKRenderpass::RetainWaterTargets(const std::vector<Water *> &active) {
        for (auto it = waterTargets.begin(); it != waterTargets.end();) {
            if (std::find(active.begin(), active.end(), it->first) == active.end()) it = waterTargets.erase(it);
            else ++it;
        }
    }

    VkRenderPass VKRenderpass::CreateOutputPass(VkFormat format, VkImageLayout finalLayout, bool foreground) {
        auto output = Attachment(format, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                 VK_ATTACHMENT_STORE_OP_STORE, finalLayout);
        VkAttachmentReference colour{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &colour;
        if (!foreground) return CreatePass(device->getDevice(), subpass, 1, &output);
        const auto extent = swapchain->getSwapchainExtent();
        const auto depthFormat = swapchain->getDepthImage()->getImageFormat();
        foregroundDepth = std::make_unique<VKImage>(device, extent.width, extent.height, 1, depthFormat,
            VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_SAMPLE_COUNT_1_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
        VkAttachmentReference depth{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        subpass.pDepthStencilAttachment = &depth;
        VkAttachmentDescription targets[] = {output, Attachment(depthFormat, VK_SAMPLE_COUNT_1_BIT,
            VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, depth.layout)};
        return CreatePass(device->getDevice(), subpass, 2, targets);
    }

    VkDescriptorSet VKRenderpass::CreateInputs(VkImageView source, VkImageView second) {
        VkDevice handle = device->getDevice();
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool = hdrPool;
        alloc.descriptorSetCount = 1;
        alloc.pSetLayouts = &hdrSetLayout;
        VkDescriptorSet set{};
        Check(vkAllocateDescriptorSets(handle, &alloc, &set));
        VkDescriptorImageInfo inputs[] = {
            {sampler, source, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {sampler, second, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {sampler, flareAtlas, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {sampler, emission->getImageView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {depthSampler, swapchain->getDepthImage()->getImageView(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}
        };
        VkWriteDescriptorSet writes[std::size(inputs)]{};
        for (uint32_t i = 0; i < std::size(inputs); ++i) {
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = set;
            writes[i].dstBinding = i;
            writes[i].descriptorCount = 1;
            writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[i].pImageInfo = &inputs[i];
        }
        vkUpdateDescriptorSets(handle, std::size(writes), writes, 0, nullptr);
        return set;
    }

    void VKRenderpass::CreatePostProcessing() {
        constexpr uint32_t levels = 8;
        const uint32_t maxSets = levels * 2 + (levels - 1) + 4 + uint32_t(swapchain->getSwapchainImages().size());
        VkDevice handle = device->getDevice();
        VkExtent2D extent = swapchain->getSwapchainExtent();
        bloomPass = CreateOutputPass(emission->getImageFormat(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        const bool foreground = Application::Get().hasForeground();
        const bool onScreen = foreground && !Application::Get().isEditor();
        presentPass = CreateOutputPass(swapchain->getSwapchainImageFormat(), VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, onScreen);
        for (auto *image: swapchain->getSwapchainImages()) {
            VkImageView views[] = {image->getImageView(), onScreen ? foregroundDepth->getImageView() : VK_NULL_HANDLE};
            presentFramebuffers.push_back(CreateFramebuffer(presentPass, extent, onScreen ? 2 : 1, views)->getFramebuffer());
        }

        VkSamplerCreateInfo sampling{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sampling.magFilter = sampling.minFilter = VK_FILTER_LINEAR;
        sampling.addressModeU = sampling.addressModeV = sampling.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        Check(vkCreateSampler(handle, &sampling, nullptr, &sampler));
        VkSamplerCreateInfo nearest{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        nearest.addressModeU = nearest.addressModeV = nearest.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        Check(vkCreateSampler(handle, &nearest, nullptr, &depthSampler));
        VkDescriptorSetLayoutBinding bindings[] =
        {
            {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}
        };
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = std::size(bindings);
        setInfo.pBindings = bindings;
        Check(vkCreateDescriptorSetLayout(handle, &setInfo, nullptr, &hdrSetLayout));
        VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, maxSets * uint32_t(std::size(bindings))};
        VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pool.maxSets = maxSets;
        pool.poolSizeCount = 1;
        pool.pPoolSizes = &size;
        Check(vkCreateDescriptorPool(handle, &pool, nullptr, &hdrPool));
        VkPushConstantRange range{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(BloomDraw::settings)};
        VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layout.setLayoutCount = layout.pushConstantRangeCount = 1;
        layout.pSetLayouts = &hdrSetLayout;
        layout.pPushConstantRanges = &range;
        Check(vkCreatePipelineLayout(handle, &layout, nullptr, &hdrLayout));
        const char *vertex = "vulkan/postProcessing/hdr_VS.spv";
        bloomPipeline = CreateFullscreenPipeline(vertex, "vulkan/postProcessing/bloom_FS.spv", hdrLayout, bloomPass);
        if (Application::Get().isEditor()) {
            editorOutput = VKTexture::CreateColourTarget(device, extent);
            auto *image = editorOutput->getImage();
            editorPass = CreateOutputPass(image->getImageFormat(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, foreground);
            VkImageView views[] = {image->getImageView(), foreground ? foregroundDepth->getImageView() : VK_NULL_HANDLE};
            editorFramebuffer = CreateFramebuffer(editorPass, extent, foreground ? 2 : 1, views)->getFramebuffer();
        }
        hdrPipeline = CreateFullscreenPipeline(vertex, "vulkan/postProcessing/hdr_FS.spv", hdrLayout,
                                               editorOutput ? editorPass : presentPass);

        struct Level {
            VkExtent2D extent;
            VkImageView vertical;
            VkImageView blurred;
            VkFramebuffer verticalFramebuffer;
        };
        std::vector<Level> pyramid;
        VkImageView source = emission->getImageView();
        for (uint32_t i = 0; i < levels; ++i) {
            extent = {std::max(1u, extent.width / 2), std::max(1u, extent.height / 2)};
            auto vertical = CreateImage(extent, VK_SAMPLE_COUNT_1_BIT)->getImageView();
            auto blurred = CreateImage(extent, VK_SAMPLE_COUNT_1_BIT)->getImageView();
            auto first = CreateFramebuffer(bloomPass, extent, 1, &vertical)->getFramebuffer();
            auto second = CreateFramebuffer(bloomPass, extent, 1, &blurred)->getFramebuffer();
            bloomDraws.push_back({first, extent, CreateInputs(source, source), {0, 1.0f / extent.height, 0}});
            bloomDraws.push_back({second, extent, CreateInputs(vertical, vertical), {1.0f / extent.width, 0, 0}});
            pyramid.push_back({extent, vertical, blurred, first});
            source = blurred;
            if (extent.width == 1 && extent.height == 1) break;
        }
        for (size_t i = pyramid.size() - 1; i > 0; --i) {
            const auto &level = pyramid[i - 1];
            bloomDraws.push_back({
                level.verticalFramebuffer, level.extent, CreateInputs(level.blurred, source), {0, 0, 1}
            });
            source = level.vertical;
        }
        auto scene = swapchain->getHDRImage()->getImageView();
        hdrInputs[0] = CreateInputs(scene, scene);
        hdrInputs[1] = CreateInputs(scene, source);
        bloomResult = source;
        for (size_t i = 0; i < swapchain->getSwapchainImages().size(); ++i)
            temporalInputs.push_back(CreateInputs(scene, source));
    }

    namespace {
        constexpr size_t MaxVolumeSpheres = 8;

        struct VolumeUniforms {
            float inverseViewProjection[16];
            std::array<float, 4> cameraAndCount;
            std::array<float, 4> bounds[MaxVolumeSpheres];
            std::array<float, 4> media[MaxVolumeSpheres];
            float anisotropy[MaxVolumeSpheres];
            float voxelBounds[4];
            int voxelOptions[4];
        };

        static_assert(sizeof(VolumeUniforms) == 400);
    }

    void VKRenderpass::CreateVolumePass() {
        auto handle = device->getDevice();
        const auto extent = swapchain->getSwapchainExtent();
        auto view = CreateImage(extent, VK_SAMPLE_COUNT_1_BIT)->getImageView();
        volumeFramebuffer = CreateFramebuffer(bloomPass, extent, 1, &view)->getFramebuffer();
        volumeOutput = CreateInputs(view, view);


        const VkDescriptorSetLayoutBinding bindings[] = {
            {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {7, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {8, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {9, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}
        };
        VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        set.bindingCount = std::size(bindings);
        set.pBindings = bindings;
        Check(vkCreateDescriptorSetLayout(handle, &set, nullptr, &volumeSetLayout));
        const auto count = static_cast<uint32_t>(swapchain->getSwapchainImages().size());
        const VkDescriptorPoolSize sizes[] = {
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 3 * count},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2 * count},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, count}
        };
        VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pool.maxSets = count;
        pool.poolSizeCount = std::size(sizes);
        pool.pPoolSizes = sizes;
        Check(vkCreateDescriptorPool(handle, &pool, nullptr, &volumePool));
        std::vector<VkDescriptorSetLayout> layouts(count, volumeSetLayout);
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool = volumePool;
        alloc.descriptorSetCount = count;
        alloc.pSetLayouts = layouts.data();
        volumeSets.resize(count);
        Check(vkAllocateDescriptorSets(handle, &alloc, volumeSets.data()));
        const auto buffer = [&](size_t size) {
            return std::make_unique<VKBuffer>(
                device, size, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        };
        for (auto descriptor: volumeSets) {
            auto &frame = volumeBuffers.emplace_back(VolumeFrame{
                buffer(sizeof(VolumeUniforms)), buffer(sizeof(VKShadowPass::Uniforms))
            });
            VkDescriptorImageInfo depth{
                depthSampler, swapchain->getDepthImage()->getImageView(),
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
            };
            VkDescriptorBufferInfo media{frame.media->getBuffer(), 0, frame.media->getSize()};
            VkDescriptorBufferInfo shadows{frame.shadows->getBuffer(), 0, frame.shadows->getSize()};
            VkWriteDescriptorSet writes[] = {
                {
                    VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptor, 0, 0, 1,
                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &depth
                },
                {
                    VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptor, 1, 0, 1,
                    VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &media
                },
                {
                    VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, descriptor, 8, 0, 1,
                    VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &shadows
                }
            };
            vkUpdateDescriptorSets(handle, std::size(writes), writes, 0, nullptr);
        }
        const VkDescriptorSetLayout inputs[] = {hdrSetLayout, volumeSetLayout};
        VkPushConstantRange range{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(BloomDraw::settings)};
        VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layout.setLayoutCount = std::size(inputs);
        layout.pSetLayouts = inputs;
        layout.pushConstantRangeCount = 1;
        layout.pPushConstantRanges = &range;
        Check(vkCreatePipelineLayout(handle, &layout, nullptr, &volumeLayout));
        const char *fragment = swapchain->getSceneSamples() == VK_SAMPLE_COUNT_1_BIT
                                   ? "vulkan/postProcessing/volumetric_FS.spv"
                                   : "vulkan/postProcessing/volumetric_ms_FS.spv";
        volumePipeline = CreateFullscreenPipeline("vulkan/postProcessing/hdr_VS.spv", fragment, volumeLayout,
                                                  bloomPass);
    }

    void VKRenderpass::UpdateVolumeInputs(VKRenderer &renderer) {
        const auto index = swapchain->getAquiredImageIndex();
        auto &frame = volumeBuffers[index];
        const auto *camera = renderer.getCamera();
        VolumeUniforms uniforms{};
        const auto inverse = camera->getViewProjectionMatrix().Invert();
        std::copy_n(inverse.m, 16, uniforms.inverseViewProjection);
        const auto &spheres = renderer.getVolumetricSpheres();
        const auto count = std::min(spheres.size(), MaxVolumeSpheres);
        const auto eye = camera->getPosition();
        uniforms.cameraAndCount = {eye.x, eye.y, eye.z, static_cast<float>(count)};
        for (size_t i = 0; i < count; ++i) {
            const auto &sphere = spheres[i];
            uniforms.bounds[i] = {sphere.center.x, sphere.center.y, sphere.center.z, sphere.radius};
            uniforms.media[i] = {
                sphere.scatteringTint.x, sphere.scatteringTint.y, sphere.scatteringTint.z, sphere.density
            };
            uniforms.anisotropy[i] = sphere.anisotropy;
        }
        auto min = renderer.voxelCenter - Vector3f(renderer.voxelExtent * 0.5f);
        uniforms.voxelBounds[0] = min.x;
        uniforms.voxelBounds[1] = min.y;
        uniforms.voxelBounds[2] = min.z;
        uniforms.voxelBounds[3] = renderer.voxelExtent;
        uniforms.voxelOptions[0] = renderer.voxelSunShadows ? renderer.voxelResolution : 0;
        frame.media->MapMemory();
        frame.media->Store(&uniforms);
        frame.media->UnmapMemory();
        auto shadowUniforms = renderer.GetShadows().GetUniforms();
        frame.shadows->MapMemory();
        frame.shadows->Store(&shadowUniforms);
        frame.shadows->UnmapMemory();

        auto grid = renderer.GetVoxelBuffer();
        VkDescriptorBufferInfo voxels{grid ? grid : frame.media->getBuffer(), 0, VK_WHOLE_SIZE};
        auto irradiance = renderer.getEnvironmentLighting()->getIrradiance();
        auto shadowMap = renderer.GetShadows().GetDepth();
        VkWriteDescriptorSet writes[] = {
            {
                VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, volumeSets[index], 9, 0, 1,
                VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &voxels
            },
            {
                VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, volumeSets[index], 2, 0, 1,
                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &irradiance
            },
            {
                VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, volumeSets[index], 7, 0, 1,
                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &shadowMap
            }
        };
        vkUpdateDescriptorSets(device->getDevice(), std::size(writes), writes, 0, nullptr);
    }

    VKRenderpass::~VKRenderpass() {
        VkDevice handle = device->getDevice();
        presentation.reset();
        temporalPass.reset();
        vkDestroyPipeline(handle, reflectionDepthPipeline, nullptr);
        vkDestroyPipelineLayout(handle, reflectionDepthLayout, nullptr);
        vkDestroyPipeline(handle, tracePipeline, nullptr);
        vkDestroyPipeline(handle, filteredTracePipeline, nullptr);
        vkDestroyPipelineLayout(handle, traceLayout, nullptr);
        vkDestroyPipeline(handle, volumePipeline, nullptr);
        vkDestroyPipelineLayout(handle, volumeLayout, nullptr);
        vkDestroyDescriptorPool(handle, volumePool, nullptr);
        vkDestroyDescriptorSetLayout(handle, volumeSetLayout, nullptr);
        vkDestroySampler(handle, depthSampler, nullptr);
        waterTargets.clear();
        framebuffers.clear();
        vkDestroyRenderPass(handle, reflectionDepthPass, nullptr);
        vkDestroyRenderPass(handle, editorPass, nullptr);
        vkDestroyPipeline(handle, dofPipeline, nullptr);
        vkDestroyPipeline(handle, hdrPipeline, nullptr);
        vkDestroyPipeline(handle, bloomPipeline, nullptr);
        vkDestroyPipelineLayout(handle, hdrLayout, nullptr);
        vkDestroyDescriptorPool(handle, hdrPool, nullptr);
        vkDestroyDescriptorSetLayout(handle, hdrSetLayout, nullptr);
        vkDestroySampler(handle, sampler, nullptr);
        vkDestroyRenderPass(handle, presentPass, nullptr);
        vkDestroyRenderPass(handle, bloomPass, nullptr);
        vkDestroyRenderPass(handle, sceneWithReadableDepth, nullptr);
        vkDestroyRenderPass(handle, sceneWithReceiverDepth, nullptr);
        vkDestroyRenderPass(handle, receiverPass, nullptr);
        vkDestroyRenderPass(handle, renderpass, nullptr);
    }

    void VKRenderpass::BeginRenderpass(VKCommandBuffer* commandBuffer, Vector4f clearColour,
                                       const VKFramebuffer* target, Depth depth) {
        VkClearValue clear[4]{};
        clear[0].color = {clearColour.x, clearColour.y, clearColour.z, clearColour.w};
        clear[1].color.float32[3] = target ? 0.0f : 1.0f; // Emission alpha stores unobstructed sky coverage.
        clear[2].depthStencil = {1, 0};
        VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        const bool receivers = target && target == litReceiverFramebuffer;
        info.renderPass = receivers ? receiverPass : renderpass;
        if (depth == Depth::Sample) info.renderPass = sceneWithReadableDepth;
        if (depth == Depth::LoadReceiver) info.renderPass = sceneWithReceiverDepth;
        const auto *framebuffer = target ? target : sceneFramebuffer;
        info.framebuffer = framebuffer->getFramebuffer();
        info.renderArea.extent = framebuffer->getExtent();
        info.clearValueCount = receivers ? 4 : 3;
        info.pClearValues = clear;
        vkCmdBeginRenderPass(commandBuffer->getCommandBuffer(), &info, VK_SUBPASS_CONTENTS_INLINE);
        const auto extent = info.renderArea.extent;
        VkViewport viewport{0, 0, float(extent.width), float(extent.height), 0, 1};
        vkCmdSetViewport(commandBuffer->getCommandBuffer(), 0, 1, &viewport);
        vkCmdSetScissor(commandBuffer->getCommandBuffer(), 0, 1, &info.renderArea);
    }

    void VKRenderpass::RenderLitHDR(VKCommandBuffer *commandBuffer, VKRenderer &renderer, bool bloomEnabled,
                                    bool underwater) {
        VkCommandBuffer command = commandBuffer->getCommandBuffer();
        vkCmdEndRenderPass(command);
        auto draw = [&](VkRenderPass pass, VkPipeline pipeline, const BloomDraw &draw,
                        VkDescriptorSet volumes = VK_NULL_HANDLE) {
            VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            info.renderPass = pass;
            info.framebuffer = draw.framebuffer;
            info.renderArea.extent = draw.extent;
            vkCmdBeginRenderPass(command, &info, VK_SUBPASS_CONTENTS_INLINE);
            VkViewport viewport{0, 0, float(draw.extent.width), float(draw.extent.height), 0, 1};
            vkCmdSetViewport(command, 0, 1, &viewport);
            vkCmdSetScissor(command, 0, 1, &info.renderArea);
            vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            const VkDescriptorSet sets[] = {draw.inputs, volumes};
            const auto layout = volumes ? volumeLayout : hdrLayout;
            vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, volumes ? 2 : 1, sets, 0,
                                    nullptr);
            vkCmdPushConstants(command, layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(draw.settings),
                               draw.settings);
            vkCmdDraw(command, 3, 1, 0, 0);
        };
        VkImageView temporalSource{};
        if (renderer.UseTemporalEffects()) {
            if (!temporalPass) temporalPass = std::make_unique<VKTemporalPass>(*this);
            temporalSource = temporalPass->Render(renderer);
        } else if (temporalPass) {
            Check(vkDeviceWaitIdle(device->getDevice()));
            temporalPass.reset();
            renderer.temporalBytes = 0;
        }
        if (bloomEnabled) {
            for (const auto &stage: bloomDraws) {
                draw(bloomPass, bloomPipeline, stage);
                vkCmdEndRenderPass(command);
            }
        }
        auto extent = swapchain->getSwapchainExtent();
        auto framebuffer = presentFramebuffers[swapchain->getAquiredImageIndex()];
        auto inputs = hdrInputs[bloomEnabled];
        if (temporalSource) {
            inputs = temporalInputs[swapchain->getAquiredImageIndex()];
            VkDescriptorImageInfo images[] = {
                {sampler, temporalSource, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {sampler, bloomEnabled ? bloomResult : temporalSource, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}
            };
            VkWriteDescriptorSet writes[2]{};
            for (unsigned i = 0; i < 2; ++i) {
                writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[i].dstSet = inputs;
                writes[i].dstBinding = i;
                writes[i].descriptorCount = 1;
                writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[i].pImageInfo = &images[i];
            }
            vkUpdateDescriptorSets(device->getDevice(), 2, writes, 0, nullptr);
        }
        bool addBloom = bloomEnabled;
        if (!renderer.getVolumetricSpheres().empty()) {
            if (!volumePipeline) CreateVolumePass();
            UpdateVolumeInputs(renderer);
            draw(bloomPass, volumePipeline, {
                     volumeFramebuffer, extent, inputs,
                     {
                         bloomEnabled ? renderer.bloomIntensity : 0.0f, float(swapchain->getSceneSamples()),
                         renderer.sunShafts ? renderer.sunShaftStrength : 0.0f
                     }
                 }, volumeSets[swapchain->getAquiredImageIndex()]);
            vkCmdEndRenderPass(command);
            inputs = volumeOutput;
            addBloom = false;
        }
        const auto flare = renderer.GetSunFlare();
        const auto footprint = renderer.GetSunFlareFootprint();
        const auto &lens = renderer.depthOfField;
        const auto &projection = renderer.getCamera()->getProjectionMatrix();
        if (lens.active() && !dofPipeline) {
            const char *fragment = swapchain->getSceneSamples() == VK_SAMPLE_COUNT_1_BIT
                                       ? "vulkan/postProcessing/hdr_dof_FS.spv"
                                       : "vulkan/postProcessing/hdr_dof_ms_FS.spv";
            dofPipeline = CreateFullscreenPipeline("vulkan/postProcessing/hdr_VS.spv", fragment, hdrLayout,
                                                   editorOutput ? editorPass : presentPass);
        }
        draw(editorOutput ? editorPass : presentPass, lens.active() ? dofPipeline : hdrPipeline,
             {
                 editorOutput ? editorFramebuffer : framebuffer, extent,
                 inputs, {
                     __EngineConfig.rendererExposure,
                     VKPBRShaderGamma(swapchain->getSwapchainImageFormat(), __EngineConfig.rendererGamma),
                     addBloom ? renderer.bloomIntensity : 0.0f, float(underwater), float(renderer.hasSelection()),
                     flare.x, flare.y, flare.z, flare.w, footprint.x, footprint.y,
                     lens.focusDistance, 0.25f * extent.height * std::abs(projection.m[5]) * lens.aperture,
                     projection.m[10], projection.m[14]
                 }
             });
    }

    void VKRenderpass::PrepareVoxelScreen(bool traceIndirect, bool withRadiance) {
        const auto extent = swapchain->getSwapchainExtent();
        const auto samples = swapchain->getSceneSamples();
        const bool msaa = samples != VK_SAMPLE_COUNT_1_BIT;
        if (!receiverFramebuffer) {
            for (auto &view: receiverImages)
                view = CreateImage(extent, VK_SAMPLE_COUNT_1_BIT)->getImageView();
            VkImageView views[] = {
                msaa ? swapchain->getColourImage()->getImageView() : receiverImages[0],
                msaa ? emissionTarget->getImageView() : receiverImages[1],
                swapchain->getDepthImage()->getImageView(), receiverImages[0], receiverImages[1]
            };
            receiverFramebuffer = CreateFramebuffer(renderpass, extent, msaa ? 5 : 3, views);
            receiverInputs = CreateInputs(receiverImages[0], receiverImages[1]);
        }
        if (withRadiance && !litReceiverFramebuffer) {
            receiverRadiance = CreateImage(extent, VK_SAMPLE_COUNT_1_BIT)->getImageView();
            // Compatible single-sample opaque draws can reuse this depth attachment in the main pass.
            VkImageView views[] = {
                msaa ? swapchain->getColourImage()->getImageView() : receiverImages[0],
                msaa ? emissionTarget->getImageView() : receiverImages[1],
                swapchain->getDepthImage()->getImageView(),
                msaa ? CreateImage(extent, samples)->getImageView() : receiverRadiance,
                receiverImages[0], receiverImages[1], receiverRadiance
            };
            litReceiverFramebuffer = CreateFramebuffer(receiverPass, extent, msaa ? 7 : 4, views);
            const VkExtent2D size{(extent.width + 7) / 8, (extent.height + 7) / 8};
            images.push_back(std::make_unique<VKImage>(device, size.width, size.height, 1, VK_FORMAT_R32_SFLOAT,
                                                       VK_IMAGE_TILING_OPTIMAL,
                                                       VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                                       VK_SAMPLE_COUNT_1_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                                       VK_IMAGE_ASPECT_COLOR_BIT));
            reflectionDepth = images.back()->getImageView();
            reflectionDepthPass = CreateOutputPass(VK_FORMAT_R32_SFLOAT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            reflectionDepthFrame = CreateFramebuffer(reflectionDepthPass, size, 1, &reflectionDepth)->getFramebuffer();
            VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 64};
            VkPipelineLayoutCreateInfo create{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            create.setLayoutCount = create.pushConstantRangeCount = 1;
            create.pSetLayouts = &hdrSetLayout;
            create.pPushConstantRanges = &push;
            Check(vkCreatePipelineLayout(device->getDevice(), &create, nullptr, &reflectionDepthLayout));
            reflectionDepthPipeline = CreateFullscreenPipeline("vulkan/postProcessing/hdr_VS.spv",
                                                               "vulkan/postProcessing/reflection_depth.spv",
                                                               reflectionDepthLayout, reflectionDepthPass);
        }
        if (!traceIndirect || indirectFrames[0]) return;
        for (unsigned i = 0; i < 2; ++i) {
            VkExtent2D size{(extent.width + i) / (1 + i), (extent.height + i) / (1 + i)};
            indirectImages[i] = CreateImage(size, VK_SAMPLE_COUNT_1_BIT)->getImageView();
            indirectFrames[i] = CreateFramebuffer(bloomPass, size, 1, &indirectImages[i])->getFramebuffer();
        }
    }

    VkDescriptorImageInfo VKRenderpass::VoxelScreenInput(int index, bool half) const {
        return {
            index == 4 ? depthSampler : sampler,
            index == 4
                ? reflectionDepth
                : (index == 3 ? receiverRadiance : (index == 2 ? indirectImages[half] : receiverImages[index])),
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
        };
    }

    void VKRenderpass::BeginVoxelReceivers(VKCommandBuffer *buffer, bool withRadiance) {
        BeginRenderpass(buffer, Vector4f(0.0f), withRadiance ? litReceiverFramebuffer : receiverFramebuffer);
    }

    void VKRenderpass::BoundReflectionDepth(VKCommandBuffer *buffer, VKRenderer &renderer) {
        const auto extent = swapchain->getSwapchainExtent();
        const VkExtent2D size{(extent.width + 7) / 8, (extent.height + 7) / 8};
        const auto cmd = buffer->getCommandBuffer();
        VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        begin.renderPass = reflectionDepthPass;
        begin.framebuffer = reflectionDepthFrame;
        begin.renderArea.extent = size;
        vkCmdBeginRenderPass(cmd, &begin, VK_SUBPASS_CONTENTS_INLINE);
        VkViewport viewport{0, 0, float(size.width), float(size.height), 0, 1};
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &begin.renderArea);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, reflectionDepthPipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, reflectionDepthLayout, 0, 1, &receiverInputs, 0,
                                nullptr);
        const auto view = renderer.getCamera()->getViewMatrix();
        vkCmdPushConstants(cmd, reflectionDepthLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 64, view.m);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRenderPass(cmd);
    }

    void VKRenderpass::TraceVoxelScreen(VKCommandBuffer *buffer, VKRenderer &renderer) {
        if (!traceLayout) {
            VkDescriptorSetLayout sets[] = {hdrSetLayout, voxelPass->GridLayout()};
            VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 32};
            VkPipelineLayoutCreateInfo create{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            create.setLayoutCount = 2;
            create.pSetLayouts = sets;
            create.pushConstantRangeCount = 1;
            create.pPushConstantRanges = &push;
            Check(vkCreatePipelineLayout(device->getDevice(), &create, nullptr, &traceLayout));
        }
        auto& pipeline = filteredTrace ? filteredTracePipeline : tracePipeline;
        if (!pipeline) {
            const char *shader = filteredTrace ? "vulkan/voxel/trace_filtered.spv" : "vulkan/voxel/trace.spv";
            pipeline =
                    CreateFullscreenPipeline("vulkan/postProcessing/hdr_VS.spv", shader, traceLayout, bloomPass);
        }
        bool half = renderer.voxelHalfResolution;
        const auto extent = swapchain->getSwapchainExtent();
        const int stride = half ? 2 : 1;
        VkExtent2D size{(extent.width + half) / stride, (extent.height + half) / stride};
        auto cmd = buffer->getCommandBuffer();
        voxelPass->Mark(cmd, VKVoxelView::Trace, false);
        VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        begin.renderPass = bloomPass;
        begin.framebuffer = indirectFrames[half];
        begin.renderArea.extent = size;
        vkCmdBeginRenderPass(cmd, &begin, VK_SUBPASS_CONTENTS_INLINE);
        VkViewport viewport{0, 0, float(size.width), float(size.height), 0, 1};
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &begin.renderArea);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        VkDescriptorSet sets[] = {receiverInputs, voxelPass->GridSet()};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, traceLayout, 0, 2, sets, 0, nullptr);
        auto min = renderer.voxelCenter - Vector3f(renderer.voxelExtent * 0.5f);
        struct {
            float bounds[4];
            int options[4];
        } params{
            {min.x, min.y, min.z, renderer.voxelExtent},
            {renderer.voxelResolution, int(renderer.voxelDirectional), stride, 0}
        };
        vkCmdPushConstants(cmd, traceLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(params), &params);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRenderPass(cmd);
        voxelPass->Mark(cmd, VKVoxelView::Trace, true);
    }

    VkBuffer VKRenderpass::CascadeBuffer() const {
        return cascadeBuffer ? cascadeBuffer->getBuffer() : VK_NULL_HANDLE;
    }

    void VKRenderpass::EnsureVoxelCascades(VKRenderer &renderer) {
        const auto center = renderer.voxelFollowCamera ? renderer.getCamera()->getPosition() : renderer.voxelCenter;
        const auto bytes = MakeVoxelCascades(cascadeSnapshot, renderer.voxelResolution, renderer.voxelCascadeCount,
                                             {center.x, center.y, center.z}, renderer.voxelExtent,
                                             renderer.voxelDirectional);
        // Near bounds retain manual positioning and the existing scroll cache contract.
        auto minimum = renderer.voxelCenter - Vector3f(renderer.voxelExtent / 2);
        cascadeSnapshot.bounds[0] = {minimum.x, minimum.y, minimum.z, renderer.voxelExtent};
        if (!cascadeBuffer || cascadeBuffer->getSize() != bytes) {
            vkDeviceWaitIdle(device->getDevice());
            cascadeBuffer = std::make_unique<VKBuffer>(device, bytes,
                                                       VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                                       VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                                       VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                                       VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        }
        schedule.Begin(cascadeSnapshot, renderer.voxelIncremental && renderer.voxelGI && !renderer.voxelSunShadows,
                       renderer.voxelGeneration, renderer.voxelGI ? renderer.voxelBounces : 0);
        renderer.voxelScheduled = schedule.selected;
        renderer.voxelPublishedBytes = 0;
        renderer.voxelCascadeBytes = bytes;
        Voxels(renderer.voxelResolution, true);
        for (unsigned i = 1; i < MaxVoxelCascades; ++i) {
            if (i < cascadeSnapshot.meta[0] && !farVoxels[i - 1])
                farVoxels[i - 1] = std::make_unique<VKVoxelView>(device, *this,
                                                                 editorOutput ? editorPass : presentPass, 64, true);
            if (i >= cascadeSnapshot.meta[0] && farVoxels[i - 1]) {
                vkDeviceWaitIdle(device->getDevice());
                farVoxels[i - 1].reset();
            }
            if (farVoxels[i - 1]) {
                farVoxels[i - 1]->reportTimings = false;
                renderer.voxelCascadeBytes += VKVoxelView::GridBytes(64, true);
            }
        }
        renderer.voxelCascadeBytes += VKVoxelView::GridBytes(renderer.voxelResolution, true);
    }

    void VKRenderpass::PrepareVoxelCascades(VkCommandBuffer cmd, VKRenderer &renderer) {
        voxelPass->StartTimings(cmd, renderer);
        voxelPass->Mark(cmd, VKVoxelView::CascadeUpdate, false);
        const auto center = renderer.voxelCenter;
        const auto width = renderer.voxelExtent;
        auto barrier = [&](VkAccessFlags source, VkAccessFlags destination) {
            VkMemoryBarrier memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, source, destination};
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                 0, 1, &memory, 0, nullptr, 0, nullptr);
        };
        unsigned changed = 0;
        renderer.voxelCascadeUpdates = {};
        for (unsigned i = 0; i < cascadeSnapshot.meta[0]; ++i) {
            if (!schedule.Active(i)) continue;
            const auto &bounds = cascadeSnapshot.bounds[i];
            renderer.voxelCenter = Vector3f(bounds[0], bounds[1], bounds[2]) + Vector3f(bounds[3] / 2);
            renderer.voxelExtent = bounds[3];
            renderer.voxelUpdate = {};
            auto &pass = i ? *farVoxels[i - 1] : *voxelPass;
            if (schedule.reset || pass.cascadeSource != cascadeBuffer->getBuffer()) pass.InvalidateLighting();
            pass.cascadeSource = cascadeBuffer->getBuffer();
            pass.cascadeSourceBytes = cascadeBuffer->getSize();
            pass.Prepare(cmd, renderer, true);
            if (pass.lightingChanged) changed |= 1u << i;
            renderer.voxelCascadeUpdates[i] = renderer.voxelUpdate;
        }
        const unsigned work = schedule.Work(changed);
        auto publish = [&](bool geometry, bool light) {
            // Previous-frame feedback must read the old world bounds until every dispatch has finished.
            barrier(VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
            vkCmdUpdateBuffer(cmd, cascadeBuffer->getBuffer(), 0, sizeof(cascadeSnapshot), &cascadeSnapshot);
            for (unsigned i = 0; i < cascadeSnapshot.meta[0]; ++i) {
                if (!(work & (1u << i))) continue;
                auto &pass = i ? *farVoxels[i - 1] : *voxelPass;
                const auto &grid = cascadeSnapshot.grids[i];
                const uint32_t n = grid[0], count = n * n * n, pyramid = VoxelPyramid(n);
                const uint32_t radiance = (pyramid + 2 * count + 1) & ~1u;
                barrier(VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT);
                VkBufferCopy regions[] = {
                    {0, VkDeviceSize(grid[1]) * 4, VkDeviceSize(pyramid) * 4},
                    {
                        VkDeviceSize(radiance) * 4, VkDeviceSize(grid[2]) * 4,
                        VkDeviceSize(2 * pyramid + (renderer.voxelDirectional ? 12 * (pyramid - count) : 0)) * 4
                    }
                };
                const bool occupancy = geometry && (changed & (1u << i));
                renderer.voxelPublishedBytes += (occupancy ? regions[0].size : 0) + (light ? regions[1].size : 0);
                if (occupancy || light)
                    vkCmdCopyBuffer(cmd, pass.Buffer(), cascadeBuffer->getBuffer(), unsigned(occupancy) + unsigned(light),
                                    regions + (occupancy ? 0 : 1));
            }
            barrier(VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
        };
        if (work) {
            const bool feedback = schedule.warm && renderer.voxelBounces > 1;
            if (!schedule.warm) publish(true, false);
            for (unsigned i = 0; renderer.voxelGI && i < cascadeSnapshot.meta[0]; ++i) {
                if (!(work & (1u << i))) continue;
                auto &pass = i ? *farVoxels[i - 1] : *voxelPass;
                const auto &b = cascadeSnapshot.bounds[i];
                renderer.voxelCenter = Vector3f(b[0], b[1], b[2]) + Vector3f(b[3] / 2);
                renderer.voxelExtent = b[3];
                pass.InvalidateLighting();
                pass.Prepare(cmd, renderer, true, true);
            }
            if (!feedback && renderer.voxelGI) publish(schedule.warm, true);
            voxelPass->Mark(cmd, VKVoxelView::Bounces, false);
            const int rounds = feedback ? 2 : renderer.voxelBounces;
            for (int bounce = 1; renderer.voxelGI && bounce < rounds; ++bounce) {
                for (unsigned i = 0; i < cascadeSnapshot.meta[0]; ++i) {
                    if (!(work & (1u << i))) continue;
                    auto &pass = i ? *farVoxels[i - 1] : *voxelPass;
                    pass.CascadeBounce(cmd, bounce, bounce + 1 == rounds);
                }
                publish(feedback, true);
            }
            voxelPass->Mark(cmd, VKVoxelView::Bounces, true);
        }
        renderer.voxelCenter = center;
        renderer.voxelExtent = width;
        renderer.voxelUpdate = renderer.voxelCascadeUpdates[0];
        voxelPass->Mark(cmd, VKVoxelView::CascadeUpdate, true);
        voxelPass->Mark(cmd, VKVoxelView::FilterUpload, false);
        std::array<VkBuffer, MaxVoxelCascades> sources{voxelPass->Buffer()};
        const unsigned count = cascadeSnapshot.meta[0];
        for (unsigned index = 1; index < count; ++index) sources[index] = farVoxels[index - 1]->Buffer();
        const bool filter = renderer.voxelGI && renderer.voxelHardwareFilter && renderer.voxelResolution <= 128;
        filteredTrace = voxelPass->FilterCascades(cmd, filter, work, count, sources);
        renderer.voxelFilterActive = filteredTrace;
        voxelPass->Mark(cmd, VKVoxelView::FilterUpload, true);
        if (voxelPass->textures) {
            renderer.voxelCascadeBytes += VoxelFilterBytes(renderer.voxelResolution) + (count - 1) * VoxelFilterBytes(64);
        }
        barrier(VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
        VkDescriptorBufferInfo grid{cascadeBuffer->getBuffer(), 0, cascadeBuffer->getSize()};
        VkWriteDescriptorSet write{
            VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, voxelPass->GridSet(),
            0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &grid
        };
        vkUpdateDescriptorSets(device->getDevice(), 1, &write, 0, nullptr);
    }

    VKVoxelView &VKRenderpass::Voxels(uint32_t resolution, bool lighting) {
        if (!voxelPass || voxelPass->resolution != resolution || voxelPass->lighting != lighting) {
            if (voxelPass) vkDeviceWaitIdle(device->getDevice());
            vkDestroyPipeline(device->getDevice(), tracePipeline, nullptr);
            vkDestroyPipeline(device->getDevice(), filteredTracePipeline, nullptr);
            vkDestroyPipelineLayout(device->getDevice(), traceLayout, nullptr);
            tracePipeline = filteredTracePipeline = VK_NULL_HANDLE;
            traceLayout = VK_NULL_HANDLE;
            voxelPass = std::make_unique<VKVoxelView>(device, *this, editorOutput ? editorPass : presentPass,
                                                      resolution, lighting);
        }
        return *voxelPass;
    }

    void VKRenderpass::DrawPresentation(VkCommandBuffer command, VKRenderer& renderer, bool foreground)
    {
        auto& frame = renderer.presentation;
        auto& instances = foreground ? frame.foreground : frame.effects;
        if (instances.empty() || (foreground && !foregroundDepth)) return;
        if (!presentation)
        {
            presentation = std::make_unique<VKPresentation>();
            presentation->device = device->getDevice();
            presentation->streams.resize(2 * swapchain->getSwapchainImages().size());
            VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT, 0, 64};
            VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            info.pushConstantRangeCount = 1;
            info.pPushConstantRanges = &range;
            Check(vkCreatePipelineLayout(device->getDevice(), &info, nullptr, &presentation->layout));
        }
        auto& pass = *presentation;
        auto& pipeline = foreground ? pass.model : pass.world;
        if (!pipeline)
            pipeline = CreateFullscreenPipeline("vulkan/presentation/instance.vert.spv",
                foreground ? "vulkan/presentation/model.frag.spv" : "vulkan/presentation/effect.frag.spv",
                pass.layout, foreground ? (editorOutput ? editorPass : presentPass) : VK_NULL_HANDLE, true);

        // Separate uploads for each acquired image and each pass. Never overwrite an in-flight batch.
        auto& stream = pass.streams[2 * swapchain->getAquiredImageIndex() + unsigned(foreground)];
        const size_t bytes = instances.size() * sizeof(PresentationInstance);
        if (!stream || stream->getSize() < bytes)
            stream = std::make_unique<VKBuffer>(device, std::max<size_t>(bytes, 65536), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        stream->MapMemory(0, bytes);
        stream->Store(instances.data());
        stream->UnmapMemory();
        const auto extent = swapchain->getSwapchainExtent();
        VkRect2D rect{{0, 0}, extent};
        VkViewport viewport{0, 0, float(extent.width), float(extent.height), 0, 1};
        auto projection = renderer.getCamera()->getViewProjectionMatrix();
        if (foreground)
        {
            VkClearAttachment clear{};
            clear.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
            clear.clearValue.depthStencil.depth = 1;
            VkClearRect full{rect, 0, 1};
            vkCmdClearAttachments(command, 1, &clear, 1, &full);
            projection = Matrix4f::PerspectiveProjection(frame.fov, viewport.width / viewport.height, 0.015f, 5.0f);
            projection.m[5] *= -1;
        }
        VkDeviceSize offset = 0;
        vkCmdSetViewport(command, 0, 1, &viewport);
        vkCmdSetScissor(command, 0, 1, &rect);
        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindVertexBuffers(command, 0, 1, &stream->getBuffer(), &offset);
        vkCmdPushConstants(command, pass.layout, VK_SHADER_STAGE_VERTEX_BIT, 0, 64, projection.m);
        vkCmdDraw(command, foreground ? 324 : 6, uint32_t(instances.size()), 0, 0);
    }

    void VKRenderpass::RenderHDR(VKCommandBuffer *commandBuffer, VKRenderer &renderer, bool bloomEnabled,
                                 bool underwater) {
        const auto command = commandBuffer->getCommandBuffer();
        const auto extent = swapchain->getSwapchainExtent();
        const auto framebuffer = presentFramebuffers[swapchain->getAquiredImageIndex()];
        if (renderer.voxelView) {
            const auto pass = editorOutput ? editorPass : presentPass;
            const auto center = renderer.voxelCenter;
            const float width = renderer.voxelExtent;
            const unsigned selected = unsigned(std::clamp(renderer.voxelDebugCascade, 0,
                                                          int(renderer.voxelCascadeCount) - 1));
            VoxelCascadeSnapshot snapshot;
            const auto eye = renderer.voxelFollowCamera ? renderer.getCamera()->getPosition() : center;
            MakeVoxelCascades(snapshot, renderer.voxelResolution, renderer.voxelCascadeCount,
                              {eye.x, eye.y, eye.z}, width, false);
            if (selected) {
                const auto &b = snapshot.bounds[selected];
                renderer.voxelCenter = Vector3f(b[0], b[1], b[2]) + Vector3f(b[3] / 2);
                renderer.voxelExtent = b[3];
            }
            Voxels(selected ? 64 : renderer.voxelResolution, false)
                    .Render(command, renderer, pass, editorOutput ? editorFramebuffer : framebuffer, extent);
            renderer.voxelCascadeUpdates[selected] = renderer.voxelUpdate;
            renderer.voxelCenter = center;
            renderer.voxelExtent = width;
        } else {
            RenderLitHDR(commandBuffer, renderer, bloomEnabled, underwater);
            DrawPresentation(command, renderer, true);
        }
        if (editorOutput) {
            vkCmdEndRenderPass(command);
            VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            info.renderPass = presentPass;
            info.framebuffer = framebuffer;
            info.renderArea.extent = extent;
            vkCmdBeginRenderPass(command, &info, VK_SUBPASS_CONTENTS_INLINE);
            // Uncovered areas can occur while docking or moving panels to another window.
            VkClearAttachment clear{};
            clear.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            clear.clearValue.color.float32[3] = 1;
            VkClearRect rect{info.renderArea, 0, 1};
            vkCmdClearAttachments(command, 1, &clear, 1, &rect);
        }
    }
}
