#include "Includes.hpp"
#include "WorldValidation.h"
#include "prehistoric/core/node/component/physics/WorldComponents.h"
#include "prehistoric/core/node/component/ImpactSurface.h"
#include "prehistoric/core/node/component/VolumetricSphereComponent.h"

#include <string_view>

namespace Prehistoric
{
    namespace
    {
        using Json = nlohmann::json;
        using Names = std::set<std::string>;

        const Json::array_t& Array(const Json& record, const char* key)
        {
            return record.at(key).get_ref<const Json::array_t&>();
        }

        std::string AddName(Names& names, const Json& record, const std::string& category)
        {
            const auto name = record.at("name").get<std::string>();
            if (name.empty()) throw std::runtime_error("Empty " + category + " name");
            if (!names.insert(name).second) throw std::runtime_error("Duplicate " + category + " name: " + name);
            return name;
        }

        Names ResourceNames(const Json& world, const char* key)
        {
            Names names;
            for (const auto& asset : Array(world, key))
            {
                AddName(names, asset, key);
                asset.at("directory").get_ref<const std::string&>();
                if (std::string_view(key) == "models") asset.at("front-face").get<int>();
            }
            return names;
        }

        void Require(const Names& names, const Json& value, const std::string& category)
        {
            const auto name = value.get<std::string>();
            if (!names.count(name)) throw std::runtime_error("Unknown " + category + ": " + name);
        }

        void Vector(const Json& record, const char* key, size_t length = 3)
        {
            const auto& values = Array(record, key);
            if (values.size() != length || !std::all_of(values.begin(), values.end(), [](const Json& value)
            {
                return value.is_number() && std::isfinite(value.get<float>());
            }))
            {
                throw std::runtime_error(std::string("Invalid vector: ") + key);
            }
        }

        void TransformFields(const Json& record)
        {
            if (!record.contains("transform")) return;
            const auto& transform = record.at("transform");
            if (!transform.is_object()) throw std::runtime_error("Invalid object transform");
            for (const auto* key : {"position", "rotation", "scaling", "scale"})
            {
                if (transform.contains(key)) Vector(transform, key);
            }
        }

        Names MaterialNames(const Json& world, const Names& textures)
        {
            Names names;
            for (const auto& material : Array(world, "materials"))
            {
                AddName(names, material, "material");
                for (const auto& field : Array(material, "contents"))
                {
                    const auto type = field.at("type").get<std::string>();
                    const auto name = field.at("name").get<std::string>();
                    const auto& value = field.at("value");
                    if (type == "texture")
                    {
                        if (name != "DEFAULT_TEX") Require(textures, value, "texture");
                    }
                    else if (type == "vec2" || type == "vec3" || type == "vec4")
                    {
                        Vector(field, "value", type.back() - '0');
                    }
                    else if ((type != "float" && type != "int") || !value.is_number())
                    {
                        throw std::runtime_error("Invalid material field: " + name);
                    }
                }
            }
            return names;
        }

        void RendererFields(const Json& component, const Names& models, const Names& materials)
        {
            Require(models, component.at("model"), "model");
            Require(materials, component.at("material"), "material");
            if (component.value("shader", "pbr") != "pbr") throw std::runtime_error("Unsupported renderer shader");
            if (!component.contains("submesh_overrides")) return;
            for (const auto& part : Array(component, "submesh_overrides"))
            {
                const auto& index = part.at("index");
                if (!index.is_number_integer() || index < 0 || index > UINT32_MAX)
                {
                    throw std::runtime_error("Invalid submesh index");
                }
                Vector(part, "colour");
                Vector(part, "mrot", 4);
                part.at("emission").get<float>();
            }
        }

        Names ComponentSlots(const Json& child, const Names& models, const Names& materials)
        {
            Names slots;
            for (const auto& component : Array(child, "components"))
            {
                const auto type = component.at("type").get<std::string>();
                const bool collider = type == BodyCollider::Box || type == BodyCollider::Sphere;
                const auto slot = collider ? BodyCollider::Name : type;
                if (!slots.insert(slot).second) throw std::runtime_error("Duplicate component slot: " + slot);
                if (type == "Renderer")
                {
                    RendererFields(component, models, materials);
                }
                else if (type == "Light")
                {
                    Vector(component, "colour");
                    component.at("intensity").get<float>();
                    component.at("range").get<float>();
                }
                else if (!collider && type != PlayerSpawn::Name && type != ImpactSurface::Name &&
                         type != VolumetricSphereComponent::Name)
                {
                    throw std::runtime_error("Unknown component: " + type);
                }
                for (const auto* key : {"half_extent", "model_offset", "tint"})
                {
                    if (component.contains(key)) Vector(component, key);
                }
            }
            return slots;
        }
    }

    std::string ReserveObjectName(std::set<std::string>& names, const std::string& base)
    {
        if (base.empty()) throw std::runtime_error("Object names cannot be empty");
        auto name = base;
        for (unsigned suffix = 2; !names.insert(name).second; ++suffix)
        {
            name = base + " " + std::to_string(suffix);
        }
        return name;
    }

    WorldLayout ValidateWorldJSON(const nlohmann::json& world)
    {
        const auto models = ResourceNames(world, "models");
        const auto materials = MaterialNames(world, ResourceNames(world, "textures"));
        if (world.contains("initial_camera"))
        {
            for (const auto* key : {"position", "forward", "up"})
            {
                Vector(world.at("initial_camera"), key);
            }
        }
        Names rootLights;
        WorldLayout layout;
        auto& [names, parents] = layout;
        const auto& children = Array(world.at("root"), "children");
        for (const auto& child : children)
        {
            const auto name = AddName(names, child, "object");
            const auto parent = child.value("parent", std::string{});
            parents.emplace(name, parent);
            TransformFields(child);
            const auto slots = ComponentSlots(child, models, materials);
            if (parent.empty() && slots.count("Light")) rootLights.insert(name);
        }
        Names checked;
        for (const auto& child : children)
        {
            if (child.contains("texture_source"))
            {
                Require(names, child.at("texture_source").at("object"), "texture source");
            }
            Names path;
            auto current = child.at("name").get<std::string>();
            while (!current.empty() && !checked.count(current))
            {
                const auto it = parents.find(current);
                if (it == parents.end()) throw std::runtime_error("Missing parent: " + current);
                if (!path.insert(current).second) throw std::runtime_error("Cyclic parent: " + current);
                current = it->second;
            }
            checked.insert(path.begin(), path.end());
        }

        unsigned skies = world.value("environment_map", std::string{}).empty() ? 0 : 1;
        if (world.contains("world_objects"))
        {
            for (const auto& object : Array(world, "world_objects"))
            {
                AddName(names, object, "object");
                const auto type = object.at("type").get<std::string>();
                if (type == "terrain")
                {
                    object.at("config").get_ref<const std::string&>();
                    continue;
                }
                if (type != "environment_map" && type != "scattering_atmosphere")
                {
                    throw std::runtime_error("Unknown world object: " + type);
                }
                if (!object.value("enabled", true)) throw std::runtime_error("World sky cannot be disabled");
                if (object.contains("components") && !Array(object, "components").empty())
                {
                    throw std::runtime_error("Sky objects cannot own authored components");
                }
                TransformFields(object);
                if (type == "scattering_atmosphere")
                {
                    const auto& sun = object.at("sun").get_ref<const std::string&>();
                    if (!sun.empty()) Require(rootLights, sun, "root sun light");
                }
                else
                {
                    object.at("asset").get_ref<const std::string&>();
                }
                ++skies;
            }
        }
        if (skies > 1 || (world.value("sky_schema", 0) == 1 && skies != 1))
        {
            throw std::runtime_error("World must declare exactly one sky source");
        }
        return layout;
    }
}
