#include "Includes.hpp"
#include "prehistoric/core/resources/EngineResources.h"
#include "WorldLoader.h"
#include "WorldValidation.h"
#include "ProceduralWorld.h"

#include "prehistoric/application/Application.h"
#include "prehistoric/core/node/component/VolumetricSphereComponent.h"
#include "prehistoric/core/node/component/physics/WorldComponents.h"
#include "prehistoric/core/node/component/ImpactSurface.h"

#include <filesystem>
#include <set>
#include <json.hpp>
#include "prehistoric/core/modules/atmosphere/EnvironmentMap.h"

namespace Prehistoric {
    static Vector3f ReadWorldVector(const nlohmann::json &value) {
        const auto components = value.get<std::array<float, 3> >();
        return {components[0], components[1], components[2]};
    }

    void WorldLoader::LoadWorld(const std::string &worldFile, GameObject *root) {
        PR_PROFILE("Loading world from .wrld file");

        std::ifstream file;
        file.open(worldFile.c_str());

        std::string line;
        size_t texIndex = 0;
        size_t meshIndex = 0;

        AssetManager *man = manager->getAssetManager();

        if (file.is_open()) {
            while (file.good()) {
                std::getline(file, line);
                std::vector<std::string> tokens = Util::Split(line, ' ');
                std::vector<std::string> nameTokens = Util::Split(tokens[0], '.');

                if (line.empty() || nameTokens[0][0] == '#')
                    continue;

                //Setting the directories which we'll be using to load models and textures from
                if (nameTokens[0] == "world") {
                    if (nameTokens[1] == "name") {
                        sceneName = tokens[1];
                    }
                }

                if (nameTokens[0] == "directories") {
                    if (nameTokens[1] == "models") {
                        directoryModels = tokens[1];
                    }
                    if (nameTokens[1] == "textures") {
                        directoryTextures = tokens[1];
                    }
                }

                //Loading models and texture
                if (nameTokens[0] == "models") {
                    if (nameTokens[1] == "load") {
                        std::string meshName = tokens[1];
                        modelFaces[meshName] = tokens[3] == "clockwise"
                                                   ? FrontFace::CLOCKWISE
                                                   : (tokens[3] == "counter-clockwise"
                                                          ? FrontFace::COUNTER_CLOCKWISE
                                                          : FrontFace::DOUBLE_SIDED);
                        std::string directory = tokens[2];

                        // In case we already loaded this, don't add it to the queue
                        std::optional<VertexBufferHandle> handle = man->loadVertexBuffer(
                            std::nullopt, JoinAssetReference(directoryModels, directory), BatchSettings::QueuedLoad);
                        if (handle.has_value()) {
                            models.insert(std::make_pair(meshName, handle.value()));
                        } else {
                            meshIndex++;
                            meshNames.push_back(meshName);
                            meshDirectories.push_back(directory);
                        }
                    } else if (nameTokens[1] == "dispatch") {
                        man->getVertexBufferLoader()->ForceLoadQueue();

                        size_t count;
                        VertexBuffer **pointers = (VertexBuffer **) man->getVertexBufferLoader()->GetLoadedPointers(
                            count);

                        if (count != meshIndex) {
                            PR_LOG_ERROR(
                                "The loaded VertexBuffer count isn't equal to the requested VertexBuffer count!\n");
                        }

                        for (int i = 0; i < meshIndex; i++) {
                            models.insert(std::make_pair(meshNames[i],
                                                         man->storeVertexBuffer(
                                                             pointers[i],
                                                             JoinAssetReference(directoryModels, meshDirectories[i]))));
                        }

                        man->getVertexBufferLoader()->FlushPointers();
                    }
                }
                if (nameTokens[0] == "textures") {
                    if (nameTokens[1] == "load") {
                        std::string texName = tokens[1];
                        std::string directory = tokens[2];

                        // In case we already loaded this, don't add it to the queue
                        std::optional<TextureHandle> handle = man->loadTexture(
                            JoinAssetReference(directoryTextures, directory), Anisotropic, Repeat,
                            BatchSettings::QueuedLoad);
                        if (handle.has_value()) {
                            textures.insert(std::make_pair(texName, handle.value()));
                        } else {
                            texIndex++;
                            textureNames.push_back(texName);
                            textureDirectories.push_back(directory);
                        }
                    } else if (nameTokens[1] == "dispatch") {
                        //texIndex++;
                        //textureNames.push_back(EnvironmentMapConfig::environmentMapLocation);
                        //man->loadTexture(EnvironmentMapConfig::environmentMapLocation, Bilinear, ClampToEdge, BatchSettings::QueuedLoad);

                        man->getTextureLoader()->ForceLoadQueue();

                        size_t count;
                        Texture **pointers = (Texture **) man->getTextureLoader()->GetLoadedPointers(count);

                        if (count != texIndex) {
                            PR_LOG_ERROR("The loaded texture count isn't equal to the requested texture count!\n");
                        }

                        for (int i = 0; i < texIndex; i++) {
                            textures.insert(std::make_pair(textureNames[i],
                                                           man->storeTexture(
                                                               pointers[i],
                                                               JoinAssetReference(
                                                                   directoryTextures, textureDirectories[i]))));
                        }

                        man->getTextureLoader()->FlushPointers();
                    }
                }

                //Creating materials from textures and other data
                if (nameTokens[0] == "materials") {
                    if (nameTokens[1] == "add") {
                        MaterialHandle material = manager->storeMaterial(new Material(man));
                        material->setName(tokens[1]);
                        materials.insert(std::make_pair(tokens[1], material));
                    } else {
                        auto index = materials.find(nameTokens[1]);

                        if (index == materials.end()) {
                            PR_LOG_ERROR(
                                "Material (name: %s) does not exist, or haven't been created in the world file!\n",
                                nameTokens[1].c_str());
                            continue;
                        }

                        MaterialHandle material = materials.at(nameTokens[1]);

                        if (nameTokens[2] == "texture") {
                            auto index = textures.find(tokens[2]);

                            if (index == textures.end()) {
                                PR_LOG_ERROR(
                                    "Texture (name: %s) does not exist, or hasn't been created in the world file!\n",
                                    tokens[1].c_str());
                                continue;
                            }

                            material->addTexture(tokens[1] + "Map", textures.at(tokens[2]));
                        }

                        if (nameTokens[2] == "vec4") {
                            std::vector<std::string> compTokens = Util::Split(tokens[2], ',');

                            Vector4f value = Vector4f((float) std::atof(compTokens[0].c_str()),
                                                      (float) std::atof(compTokens[1].c_str()),
                                                      (float) std::atof(compTokens[2].c_str()),
                                                      (float) std::atof(compTokens[3].c_str()));
                            material->addVector4f(tokens[1], value);
                        }
                        if (nameTokens[2] == "vec3") {
                            std::vector<std::string> compTokens = Util::Split(tokens[2], ',');

                            Vector3f value = Vector3f((float) std::atof(compTokens[0].c_str()),
                                                      (float) std::atof(compTokens[1].c_str()),
                                                      (float) std::atof(compTokens[2].c_str()));
                            material->addVector3f(tokens[1], value);
                        }
                        if (nameTokens[2] == "vec2") {
                            std::vector<std::string> compTokens = Util::Split(tokens[2], ',');

                            Vector2f value = Vector2f((float) std::atof(compTokens[0].c_str()),
                                                      (float) std::atof(compTokens[1].c_str()));
                            material->addVector2f(tokens[1], value);
                        }

                        if (nameTokens[2] == "float") {
                            float value = static_cast<float>(std::atof(tokens[2].c_str()));
                            material->addFloat(tokens[1], value);
                        }
                        if (nameTokens[2] == "int") {
                            int value = std::atoi(tokens[2].c_str());
                            material->addInt(tokens[1], value);
                        }
                    }
                }

                //Creating GameObjects
                if (nameTokens[0] == "root") {
                    if (nameTokens[1] == "object") {
                        if (nameTokens.size() < 3) {
                            GameObject *obj = new GameObject();

                            if (tokens.size() > 2) {
                                std::vector<std::string> compTokens = Util::Split(tokens[2], ',');
                                obj->SetPosition({
                                    (float) std::atof(compTokens[0].c_str()), (float) std::atof(compTokens[1].c_str()),
                                    (float) std::atof(compTokens[2].c_str())
                                });
                            }
                            if (tokens.size() > 3) {
                                std::vector<std::string> compTokens = Util::Split(tokens[3], ',');
                                obj->SetRotation({
                                    (float) (float) std::atof(compTokens[0].c_str()),
                                    (float) std::atof(compTokens[1].c_str()), (float) std::atof(compTokens[2].c_str())
                                });
                            }
                            if (tokens.size() > 4) {
                                std::vector<std::string> compTokens = Util::Split(tokens[4], ',');
                                obj->SetScale({
                                    (float) std::atof(compTokens[0].c_str()), (float) std::atof(compTokens[1].c_str()),
                                    (float) std::atof(compTokens[2].c_str())
                                });
                            }

                            root->AddChild(tokens[1], obj);
                        } else {
                            int i = 2;
                            GameObject *objToAdd = root;
                            while (true) {
                                objToAdd = reinterpret_cast<GameObject *>(objToAdd->getChild(nameTokens[i]));
                                i++;

                                if (nameTokens.size() < (size_t(i) + 1)) {
                                    GameObject *obj = new GameObject();

                                    if (tokens.size() > 2) {
                                        std::vector<std::string> compTokens = Util::Split(tokens[2], ',');
                                        obj->SetPosition({
                                            (float) std::atof(compTokens[0].c_str()),
                                            (float) std::atof(compTokens[1].c_str()),
                                            (float) std::atof(compTokens[2].c_str())
                                        });
                                    }
                                    if (tokens.size() > 3) {
                                        std::vector<std::string> compTokens = Util::Split(tokens[3], ',');
                                        obj->SetRotation({
                                            (float) std::atof(compTokens[0].c_str()),
                                            (float) std::atof(compTokens[1].c_str()),
                                            (float) std::atof(compTokens[2].c_str())
                                        });
                                    }
                                    if (tokens.size() > 4) {
                                        std::vector<std::string> compTokens = Util::Split(tokens[4], ',');
                                        obj->SetScale({
                                            (float) std::atof(compTokens[0].c_str()),
                                            (float) std::atof(compTokens[1].c_str()),
                                            (float) std::atof(compTokens[2].c_str())
                                        });
                                    }

                                    objToAdd->AddChild(tokens[1], obj);

                                    break;
                                }
                            }
                        }
                    }
                }

                //Adding components to objects
                if (nameTokens[0] == "object") {
                    auto list = root->getChildren();

                    auto index = list.find(nameTokens[1]);

                    if (index == list.end()) {
                        PR_LOG_ERROR(
                            "GameObject (name: %s) does not exist, or haven't been created in the world file!\n",
                            nameTokens[1].c_str());
                        continue;
                    }

                    GameObject *obj = reinterpret_cast<GameObject *>(list[nameTokens[1]]);

                    if (nameTokens[2] == "component") {
                        if (tokens[1] == "Renderer") {
                            std::vector<std::string> compTokens = Util::Split(tokens[2], ',');

                            VertexBufferHandle vbo = models.at(compTokens[0]);
                            ShaderHandle shader;

                            MaterialHandle material = materials.at(compTokens[2]);
                            PipelineHandle pipeline;

                            auto shaderIndex = shaders.find(compTokens[1]);
                            if (shaderIndex != shaders.end()) {
                                shader = shaderIndex->second;
                            } else {
                                ShaderName name;
                                if (compTokens[1] == "pbr") {
                                    name = ShaderName::PBR;
                                }

                                shader = man->loadShader(name).value();
                                shaders.insert(std::make_pair(compTokens[1], shader));
                            }

                            auto pipelineIndex = pipelines.find(compTokens[0] + "," + compTokens[1]);
                            if (pipelineIndex != pipelines.end()) {
                                pipeline = pipelineIndex->second;
                            } else {
                                pipeline = manager->createPipeline(PipelineTypeHashFlags::Graphics, shader, vbo,
                                                                   modelFaces.at(compTokens[0]));

                                pipelines.emplace(std::make_pair(compTokens[0] + "," + compTokens[1], pipeline));
                            }

                            RendererComponent *renderer = new RendererComponent(window, manager, pipeline, material);

                            obj->AddComponent(tokens[1], renderer);
                        }
                        if (tokens[1] == "Light") {
                            std::vector<std::string> compTokens = Util::Split(tokens[2], ';');

                            Light *light = new Light();

                            std::vector<std::string> posTokens = Util::Split(compTokens[0], ',');
                            light->setColour({
                                (float) std::atof(posTokens[0].c_str()), (float) std::atof(posTokens[1].c_str()),
                                (float) std::atof(posTokens[2].c_str())
                            });
                            light->setIntensity((float) std::atof(compTokens[1].c_str()));
                            light->setRadius((float) std::atof(compTokens[2].c_str()));

                            obj->AddComponent("Light", light);
                        }
                    } else {
                        int i = 2;
                        GameObject *objToAdd = obj;
                        while (true) {
                            auto list = objToAdd->getChildren();

                            auto index = list.find(nameTokens[i]);

                            if (index == list.end()) {
                                PR_LOG_ERROR(
                                    "GameObject (name: %s) does not exist, or haven't been created in the world file!\n",
                                    nameTokens[i].c_str());
                                continue;
                            }

                            objToAdd = reinterpret_cast<GameObject *>(list[nameTokens[1]]);
                            i++;

                            if (nameTokens[i] == "component") {
                                if (tokens[1] == "Renderer") {
                                    std::vector<std::string> compTokens = Util::Split(tokens[2], ',');

                                    VertexBufferHandle vbo = models.at(compTokens[0]);
                                    ShaderHandle shader;

                                    MaterialHandle material = materials.at(compTokens[2]);
                                    PipelineHandle pipeline;

                                    auto shaderIndex = shaders.find(compTokens[1]);
                                    if (shaderIndex != shaders.end()) {
                                        shader = shaderIndex->second;
                                    } else {
                                        ShaderName name;
                                        if (compTokens[1] == "pbr") {
                                            name = ShaderName::PBR;
                                        }

                                        shader = man->loadShader(name).value();
                                        shaders.insert(std::make_pair(compTokens[1], shader));
                                    }

                                    auto pipelineIndex = pipelines.find(compTokens[0] + "," + compTokens[1]);
                                    if (pipelineIndex != pipelines.end()) {
                                        pipeline = pipelineIndex->second;
                                    } else {
                                        pipeline = manager->
                                                createPipeline(PipelineTypeHashFlags::Graphics, shader, vbo,
                                                               modelFaces.at(compTokens[0]));

                                        pipelines.emplace(
                                            std::make_pair(compTokens[0] + "," + compTokens[1], pipeline));
                                    }

                                    RendererComponent *renderer = new RendererComponent(
                                        window, manager, pipeline, material);

                                    obj->AddComponent(tokens[1], renderer);

                                    break;
                                }
                                if (tokens[1] == "Light") {
                                    std::vector<std::string> compTokens = Util::Split(tokens[2], ';');

                                    Light *light = new Light();

                                    std::vector<std::string> posTokens = Util::Split(compTokens[0], ',');
                                    light->setColour({
                                        (float) std::atof(posTokens[0].c_str()),
                                        (float) std::atof(posTokens[1].c_str()), (float) std::atof(posTokens[2].c_str())
                                    });
                                    light->setIntensity((float) std::atof(compTokens[1].c_str()));

                                    obj->AddComponent("Light", light);

                                    break;
                                }
                            } else {
                                continue;
                            }
                        }
                    }
                }
            }
        } else {
            PR_LOG_ERROR("Could not open world file %s!\n", worldFile.c_str());
        }
    }

    static void ReadTransform(const nlohmann::json& record, GameObject& object, const char* scale)
    {
        const auto it = record.find("transform");
        if (it == record.end()) return;
        if (it->contains("position")) object.SetPosition(ReadWorldVector(it->at("position")));
        if (it->contains("rotation")) object.SetRotation(ReadWorldVector(it->at("rotation")));
        if (it->contains(scale)) object.SetScale(ReadWorldVector(it->at(scale)));
    }

    void WorldLoader::LoadWorldJSON(const std::string& worldFile, GameObject* root)
    {
        PR_PROFILE("Loading world from .json file");

        if (std::ifstream file(worldFile); file)
        {
            auto file_json = nlohmann::json::parse(file);
            auto layout = ValidateWorldJSON(file_json);
            auto* man = manager->getAssetManager();
            sceneName = file_json["name"];
            environmentMap = file_json.value("environment_map", std::string{});
            if (auto value = file_json.find("temporal"); value != file_json.end() && value->is_object()) {
                temporal.motionBlur = value->value("motion_blur", false);
                temporal.antialiasing = value->value("antialiasing", false);
                temporal.shutterAngle = std::clamp(value->value("shutter_angle", 180.0f), 0.0f, 360.0f);
                temporal.maxBlurPixels = std::clamp(value->value("max_blur_pixels", 32.0f), 0.0f, 64.0f);
                temporal.samples = std::clamp(value->value("samples", 16), 4, 32);
            }
            screenSpaceReflections = file_json.value("screen_space_reflections", false);
            voxeliseTerrain = file_json.value("voxelise_terrain", false);
            terrainReceivesGI = file_json.value("terrain_receives_gi", false);
            bloomIntensity = std::max(0.0f, file_json.value("bloom_intensity", bloomIntensity));
            if (const auto ao = file_json.find("ambient_occlusion"); ao != file_json.end()) {
                ambientOcclusion.enabled = ao->value("enabled", false);
                ambientOcclusion.radius = std::max(0.01f, ao->value("radius", ambientOcclusion.radius));
                ambientOcclusion.strength = std::max(0.0f, ao->value("strength", ambientOcclusion.strength));
            }
            if (const auto lens = file_json.find("depth_of_field"); lens != file_json.end()) {
                depthOfField.enabled = lens->value("enabled", false);
                depthOfField.focusDistance = std::max(0.01f, lens->value("focus_distance", depthOfField.focusDistance));
                depthOfField.aperture = std::max(0.0f, lens->value("aperture", depthOfField.aperture));
            }
            if (const auto pose = file_json.find("initial_camera"); pose != file_json.end()) {
                initialCamera = WorldCameraPose{
                    ReadWorldVector(pose->at("position")),
                    ReadWorldVector(pose->at("forward")),
                    ReadWorldVector(pose->at("up"))
                };
                if (pose->contains("bloom")) initialCamera->bloom = pose->at("bloom").get<bool>();
                if (const auto exposure = pose->find("exposure"); exposure != pose->end()) {
                    initialCamera->exposure = std::max(0.01f, exposure->get<float>());
                }
            }

            {
                nlohmann::json directories = file_json["directories"];
                directoryModels = directories["models"];
                directoryTextures = directories["textures"];
                directoryConfigs = directories.value("configs", std::string{});
            }

            {
                for (const auto& model : file_json.at("models"))
                {
                    std::string name = model["name"];
                    std::string directory = model["directory"];
                    int front_face = model["front-face"];

                    FrontFace frontFace = FrontFace::DOUBLE_SIDED;
                    if (front_face == 0) {
                        frontFace = FrontFace::CLOCKWISE;
                    } else if (front_face == 1) {
                        frontFace = FrontFace::COUNTER_CLOCKWISE;
                    }

                    modelFaces[name] = frontFace;
                    const std::string reference = JoinAssetReference(directoryModels, directory);
                    // OBJ material parsing loads textures immediately. Keep these uploads on the render thread.
                    const bool synchronous = std::filesystem::path(reference).extension() != ".pmf";
                    std::optional<VertexBufferHandle> handle = man->loadVertexBuffer(
                        std::nullopt, reference, synchronous ? BatchSettings::Load : BatchSettings::QueuedLoad);
                    if (handle.has_value()) {
                        models.insert(std::make_pair(name, handle.value()));
                    } else {
                        meshNames.push_back(name);
                        meshDirectories.push_back(directory);
                    }
                }

                man->getVertexBufferLoader()->ForceLoadQueue();

                size_t count;
                VertexBuffer **pointers = (VertexBuffer **) man->getVertexBufferLoader()->GetLoadedPointers(count);

                if (count != meshNames.size()) throw std::runtime_error("Unexpected world mesh count");

                for (int i = 0; i < meshNames.size(); i++) {
                    models.insert(std::make_pair(meshNames[i],
                                                 man->storeVertexBuffer(
                                                     pointers[i],
                                                     JoinAssetReference(directoryModels, meshDirectories[i]))));
                }

                man->getVertexBufferLoader()->FlushPointers();
            }

            {
                for (const auto& texture : file_json.at("textures"))
                {
                    std::string name = texture["name"];
                    std::string directory = texture["directory"];

                    // In case we already loaded this, don't add it to the queue
                    std::optional<TextureHandle> handle = man->loadTexture(
                        JoinAssetReference(directoryTextures, directory), Anisotropic, Repeat,
                        BatchSettings::QueuedLoad);
                    if (handle.has_value()) {
                        textures.insert(std::make_pair(name, handle.value()));
                    } else {
                        textureNames.push_back(name);
                        textureDirectories.push_back(directory);
                    }
                }

                man->getTextureLoader()->ForceLoadQueue();

                size_t count;
                Texture **pointers = (Texture **) man->getTextureLoader()->GetLoadedPointers(count);

                if (count != textureNames.size()) throw std::runtime_error("Unexpected world texture count");

                for (int i = 0; i < textureNames.size(); i++) {
                    textures.insert(std::make_pair(textureNames[i],
                                                   man->storeTexture(pointers[i],
                                                                     JoinAssetReference(
                                                                         directoryTextures, textureDirectories[i]))));
                }

                man->getTextureLoader()->FlushPointers();
            }

            {
                for (const auto& element : file_json.at("materials"))
                {
                    std::string nameMat = element["name"];

                    auto material = std::make_unique<Material>(man);
                    material->setName(nameMat);

                    for (const auto& content : element.at("contents"))
                    {
                        std::string name = content["name"];
                        std::string type = content["type"];

                        if (type == "texture") {
                            std::string value = content["value"];
                            if (name == "DEFAULT_TEX") continue;
                            if (name.size() < 3 || name.compare(name.size() - 3, 3, "Map") != 0) name += "Map";
                            material->addTexture(name, textures.at(value));
                        } else if (type == "vec4") {
                            const auto value = content.at("value").get<std::array<float, 4>>();
                            material->addVector4f(name, Vector4f(value[0], value[1], value[2], value[3]));
                        } else if (type == "vec3") {
                            material->addVector3f(name, ReadWorldVector(content.at("value")));
                        } else if (type == "vec2") {
                            const auto value = content.at("value").get<std::array<float, 2>>();
                            material->addVector2f(name, Vector2f(value[0], value[1]));
                        } else if (type == "float") {
                            float value = content["value"];
                            material->addFloat(name, value);
                        } else if (type == "int") {
                            int value = content["value"];
                            material->addInt(name, value);
                        }
                    }

                    materials.insert(std::make_pair(nameMat, manager->storeMaterial(material.release())));
                }
            }

            {
                const auto& root_children = file_json.at("root").at("children");
                std::map<std::string, std::unique_ptr<GameObject>> pending;
                std::map<std::string, GameObject*> objects;
                for (const auto& root_child : root_children)
                {
                    const auto name = root_child.at("name").get<std::string>();
                    auto owned = ReadProceduralObject(root_child, window, manager);
                    auto* object = owned.get();
                    objects[name] = object;
                    object->setEnabled(root_child.value("enabled", true));
                    object->setName(name);

                    ReadTransform(root_child, *object, "scaling");

                    for (const auto& component : root_child.at("components"))
                    {
                        const auto type = component.at("type").get<std::string>();

                        if (type == "Renderer") {
                            std::string modelName = component["model"];
                            // Older Vulkan editor saves omitted the PBR shader name.
                            std::string shaderName = component.value("shader", std::string("pbr"));
                            std::string materialName = component["material"];

                            VertexBufferHandle vbo = models.at(modelName);
                            ShaderHandle shader;

                            MaterialHandle material = materials.at(materialName);
                            PipelineHandle pipeline;

                            auto shaderIndex = shaders.find(shaderName);
                            if (shaderIndex != shaders.end()) {
                                shader = shaderIndex->second;
                            } else {
                                shader = man->loadShader(ShaderName::PBR).value();
                                shaders.insert(std::make_pair(shaderName, shader));
                            }

                            auto pipelineIndex = pipelines.find(modelName + "," + shaderName);
                            if (pipelineIndex != pipelines.end()) {
                                pipeline = pipelineIndex->second;
                            } else {
                                pipeline = manager->createPipeline(PipelineTypeHashFlags::Graphics, shader, vbo,
                                                                   modelFaces.at(modelName));

                                pipelines.emplace(std::make_pair(modelName + "," + shaderName, pipeline));
                            }

                            auto rendererComponent = std::make_unique<RendererComponent>(
                                window, manager, pipeline, material);
                            if (auto records = component.find("submesh_overrides"); records != component.end()) {
                                auto *mesh = rendererComponent->getMeshBuffer();
                                for (const auto &record: *records) {
                                    uint32_t index = record.at("index");
                                    const std::string partName = record.value("name", std::string{});
                                    if (!mesh) continue;
                                    if (!partName.empty() && (index >= mesh->getSubmeshCount() ||
                                                              mesh->getModel().getMesh(index).getName() != partName)) {
                                        for (index = 0; index < mesh->getSubmeshCount(); ++index)
                                            if (mesh->getModel().getMesh(index).getName() == partName) break;
                                    }
                                    auto *part = rendererComponent->EditSubmesh(index);
                                    if (!part) continue;
                                    part->getVector3fs()[COLOUR] = ReadWorldVector(record.at("colour"));
                                    const auto &mrot = record.at("mrot");
                                    part->getVector4fs()[MROT] = Vector4f(
                                        mrot.at(0), mrot.at(1), mrot.at(2), mrot.at(3));
                                    part->getFloats()[EMISSION] = record.at("emission");
                                }
                            }
                            object->AddComponent(RENDERER_COMPONENT, rendererComponent.release());
                        } else if (type == "Light") {
                            const auto colour = ReadWorldVector(component.at("colour"));
                            float intensity = component["intensity"];
                            float range = component["range"];

                            auto* light = new Light(colour, intensity, range, component.value("illuminate", true),
                                                    component.value("cast_shadows", false));
                            object->AddComponent(LIGHT_COMPONENT, light);
                        } else if (type == BodyCollider::Box || type == BodyCollider::Sphere) {
                            auto body = std::make_unique<BodyCollider>();
                            body->sphere = type == BodyCollider::Sphere;
                            if (component.contains("half_extent"))
                                body->halfExtent = ReadWorldVector(component.at("half_extent"));
                            body->radius = component.value("radius", body->radius);
                            body->dynamic = component.value("dynamic", false);
                            body->mass = component.value("mass", body->mass);
                            body->friction = component.value("friction", body->friction);
                            body->restitution = component.value("restitution", body->restitution);
                            object->AddComponent(BodyCollider::Name, body.release());
                        } else if (type == ImpactSurface::Name) {
                            auto surface = std::make_unique<ImpactSurface>();
                            auto& v = surface->settings;
                            for (int i = 0; i < std::size(surfaceNames); ++i)
                                if (component.value("surface", "") == surfaceNames[i]) v.kind = SurfaceKind(i);
                            v.count = std::clamp(component.value("count", v.count), 0, 40);
                            v.lifetime = std::clamp(component.value("lifetime", v.lifetime), 0.05f, 2.f);
                            v.radius = std::clamp(component.value("radius", v.radius), 0.01f, 0.4f);
                            v.fade = std::clamp(component.value("fade", v.fade), 0.f, 30.f);
                            v.gain = std::clamp(component.value("gain", v.gain), 0.f, 2.f);
                            v.spatial = component.value("spatial", true);
                            v.pattern = std::clamp(component.value("pattern", 0), 0, 2);
                            v.pulse = std::clamp(component.value("pulse", v.pulse), 0.f, 1.f);
                            object->AddComponent(ImpactSurface::Name, surface.release());
                        } else if (type == PlayerSpawn::Name) {
                            auto spawn = std::make_unique<PlayerSpawn>();
                            spawn->firstPerson = component.value("first_person", false);
                            spawn->modelFov = std::clamp(component.value("model_fov", 58.f), 40.f, 90.f);
                            spawn->motion = std::clamp(component.value("motion", 1.f), 0.f, 2.f);
                            if (component.contains("model_offset"))
                                spawn->modelOffset = ReadWorldVector(component.at("model_offset"));
                            if (component.contains("movement"))
                            {
                                const auto& tuning = component.at("movement");
                                for (const auto& field : movementFields)
                                {
                                    auto& value = spawn->movement.*field.value;
                                    value = std::clamp(tuning.value(field.key, value), field.minimum, field.maximum);
                                }
                            }
                            object->AddComponent(PlayerSpawn::Name, spawn.release());
                        } else if (type == VolumetricSphereComponent::Name) {
                            auto sphere = std::make_unique<VolumetricSphereComponent>();
                            sphere->setRadius(component.value("radius", sphere->getRadius()));
                            sphere->setDensity(component.value("density", sphere->getDensity()));
                            sphere->setAnisotropy(component.value("anisotropy", sphere->getAnisotropy()));
                            if (const auto tint = component.find("tint"); tint != component.end()) {
                                sphere->setTint(ReadWorldVector(*tint));
                            }
                            object->AddComponent(VolumetricSphereComponent::Name, sphere.release());
                        }
                    }

                    pending.emplace(name, std::move(owned));
                }
                for (auto& [name, object] : pending)
                {
                    const auto& parentName = layout.parents.at(name);
                    auto* parent = parentName.empty() ? root : objects.at(parentName);
                    parent->AddChild(name, object.get());
                    object.release();
                }
                ResolveProceduralReferences(*root, root_children);
            }

            for (const auto &world_object: file_json["world_objects"]) {
                std::string name = world_object["name"];
                std::string type = world_object["type"];

                if (type == "scattering_atmosphere") {
                    GameObject *sun = nullptr;

                    std::string sun_name = world_object["sun"];
                    if (sun_name.empty()) {
                        auto orbitingSun = Atmosphere::CreateSun();
                        sun = orbitingSun.get();
                        root->AddChild(ReserveObjectName(layout.names, "sun"), sun);
                        orbitingSun.release();
                    } else {
                        sun = dynamic_cast<GameObject *>(root->getChild(sun_name));
                        if (!sun || !sun->GetComponent<Light>()) {
                            PR_LOG_ERROR("Atmosphere sun '%s' must name a light in the scene root.\n",
                                         sun_name.c_str());
                            throw std::runtime_error("Invalid atmosphere sun: " + sun_name);
                        }
                    }

                    auto atmosphere = std::make_unique<Atmosphere>();
                    atmosphere->setSun(sun->GetComponent<Light>());
                    root->AddChild(name, atmosphere.get());
                    atmosphere.release();
                } else if (type == "environment_map") {
                    auto environment = std::make_unique<EnvironmentMap>(world_object.at("asset").get<std::string>());
                    ReadTransform(world_object, *environment, "scale");
                    root->AddChild(name, environment.get());
                    environment.release();
                } else if (type == "terrain") {
                    std::string config = world_object["config"];

                    Camera *camera = Application::Get().getEngineLayer()->getRenderingEngine()->getCamera();
                    auto terrain = std::make_unique<Terrain>(window, camera, manager, directoryConfigs + config);
                    terrain->UpdateQuadtree();
                    root->AddChild(name, terrain.get());
                    terrain.release();
                }
            }
        }
        else
        {
            throw std::runtime_error("Cannot open world " + worldFile);
        }
    }
};
