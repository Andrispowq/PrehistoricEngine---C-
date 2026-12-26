#include "platform/Platform.h"
#include "prehistoric/application/Application.h"
#include "prehistoric/core/scene/world/WorldSerialiser.h"
#include "prehistoric/core/node/component/physics/WorldComponents.h"
#include "prehistoric/core/node/component/ImpactSurface.h"
#include "prehistoric/core/node/component/VolumetricSphereComponent.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <json.hpp>

namespace
{
    using namespace Prehistoric;
    using Json = nlohmann::json;
    namespace fs = std::filesystem;

    int failures = 0;

    void Check(bool success, const std::string& message)
    {
        if (success) return;
        ++failures;
        std::cerr << "FAIL " << message << std::endl;
    }

    template<typename Operation>
    void ExpectFailure(const std::string& label, Operation operation, const std::string& expected = {})
    {
        try
        {
            operation();
        }
        catch (const std::exception& error)
        {
            Check(std::string(error.what()).find(expected) != std::string::npos, label + ": " + error.what());
            return;
        }
        Check(false, label + " was accepted");
    }

    struct Scratch
    {
        fs::path directory = fs::temp_directory_path() /
            ("prehistoric-world-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

        Scratch()
        {
            if (!fs::create_directory(directory)) throw std::runtime_error("Cannot create world test directory");
        }

        ~Scratch()
        {
            std::error_code error;
            fs::remove_all(directory, error);
        }
    };

    std::string Read(const fs::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input) throw std::runtime_error("Cannot read " + path.string());
        return {std::istreambuf_iterator<char>(input), {}};
    }

    void CheckSky(GameObject& sky)
    {
        ExpectFailure("Sky collider", [&] { sky.AddComponent(BodyCollider::Name, new BodyCollider()); });
        ExpectFailure("Sky spawn", [&] { sky.AddComponent(PlayerSpawn::Name, new PlayerSpawn()); });
        ExpectFailure("Sky impact", [&] { sky.AddComponent(ImpactSurface::Name, new ImpactSurface()); });
    }

    void CheckNames(Scene& scene)
    {
        auto* root = scene.getSceneRoot();
        auto* first = root->AddChild("Empty Entity", new GameObject());
        auto* second = root->AddChild("Empty Entity", new GameObject());
        Check(second->getName() == "Empty Entity 2", "Repeated default name");
        auto* child = first->AddChild("Volumetric Sphere", new GameObject());
        auto* peer = second->AddChild("Volumetric Sphere", new GameObject());
        Check(peer->getName() == "Volumetric Sphere 2", "Default names across parents");
        child->setName("Nested");
        const auto old = peer->getName();
        for (const auto& name : {"", "Nested", "Entry"})
        {
            ExpectFailure("Invalid rename", [&] { peer->setName(name); });
            Check(peer->getName() == old, "Failed rename changed the old name");
            peer->setName(old);
        }
        auto generated = std::make_unique<GameObject>();
        generated->SetGenerated(true);
        generated->AddChild("Reserved", new GameObject());
        root->AddChild("Nested", generated.get());
        generated.release();
        Check(root->AddChild("Reserved", new GameObject())->getName() == "Reserved", "Generated name reserved");
        auto* duplicate = scene.Duplicate(*static_cast<GameObject*>(first));
        Check(duplicate->getChild("Nested copy") != nullptr, "Nested duplicate names");
    }

    void Run()
    {
        Scratch scratch;
        const auto saved = scratch.directory / "saved.json";
        const auto input = scratch.directory / "fixture.json";
        auto* core = Application::Get().getEngineLayer();
        auto* rendering = core->getRenderingEngine();
        auto* manager = core->getAssetManager();
        auto* assets = manager->getAssetManager();
        auto load = [&](const fs::path& path)
        {
            return std::make_unique<Scene>(path.string(), rendering->getWindow(), rendering->getCamera(), manager);
        };
        auto save = [&](Scene& world, const fs::path& path)
        {
            WorldSerialiser(rendering->getWindow(), manager).SerialiseWorldJSON(path.string(), &world);
        };

        const fs::path foundry = "res/world/Foundry.json";
        auto scene = load(foundry);
        core->SetScene(scene.get());
        const auto original = Json::parse(Read(foundry));
        auto counts = [&]
        {
            return std::array<size_t, 5>{manager->get<Material>().size(), manager->get<Pipeline>().size(),
                                         assets->get<Texture>().size(), assets->get<VertexBuffer>().size(),
                                         assets->get<Shader>().size()};
        };
        auto reject = [&](const std::string& label, const Json& data, const std::string& expected = {})
        {
            std::ofstream(input) << data;
            const auto before = counts();
            ExpectFailure(label, [&] { load(input); }, expected);
            Check(counts() == before, label + " changed asset counts");
            Check(core->getScene() == scene.get() && scene->getSceneRoot()->getChild("Entry"),
                  label + " disturbed the live world");
        };
        auto malformed = original;
        auto& children = malformed["root"]["children"];
        children[1]["name"] = "Entry";
        for (int i = 0; i < 3; ++i)
        {
            reject("Duplicate name", malformed);
        }
        children[1]["name"] = "";
        reject("Empty name", malformed);
        children[1]["name"] = "Foundation";
        children[1]["parent"] = "Missing";
        reject("Missing parent", malformed);
        children[1]["parent"] = "Entry";
        children[0]["parent"] = "Foundation";
        reject("Cyclic parent", malformed);

        malformed = original;
        malformed["root"]["children"][1]["transform"]["position"] = {1, 2};
        reject("Short transform", malformed);
        malformed = original;
        malformed["root"]["children"][1]["components"][0]["material"] = "Missing";
        reject("Unknown material", malformed);
        malformed = original;
        malformed["root"]["children"][1]["components"][0]["model"] = "Missing";
        reject("Unknown model", malformed);
        malformed = original;
        malformed["materials"][0]["contents"].push_back({{"type", "texture"}, {"name", "extra"}, {"value", "missing"}});
        reject("Unknown texture", malformed);
        malformed = original;
        malformed["materials"][0]["contents"].push_back({{"type", "vec4"}, {"name", "extra"}, {"value", {1, 2}}});
        reject("Short material vector", malformed);
        malformed = original;
        malformed["root"]["children"][1]["components"][0]["submesh_overrides"] =
            Json::array({{{"index", 0}, {"colour", {1, 1, 1}}, {"mrot", {1, 1}}, {"emission", 0}}});
        reject("Malformed override", malformed);
        malformed = original;
        malformed["environment_map"] = "res/missing-test-environment.hdr";
        malformed["materials"].push_back({{"name", "Unused"}, {"contents", Json::array()}});
        malformed["models"].push_back({{"name", "Unused"}, {"directory", "engine://models/quad.obj"},
                                       {"front-face", 2}});
        reject("Late environment failure", malformed, "Cannot load environment map");
        const auto cached = assets->loadVertexBuffer(std::nullopt, "engine://models/quad.obj").value();
        malformed["root"]["children"][1]["components"][0]["model"] = "Unused";
        reject("Late failure with cached mesh", malformed, "Cannot load environment map");
        const auto again = assets->loadVertexBuffer(std::nullopt, "engine://models/quad.obj").value();
        Check(cached.handle == again.handle && cached.pointer == again.pointer, "Cached mesh was evicted");
        malformed = original;
        malformed["root"]["children"][1]["components"].push_back({{"type", "SphereCollider"}});
        reject("Two collider shapes in one slot", malformed);

        save(*scene, saved);
        const auto control = Read(saved);
        auto skyData = Json::parse(control);
        skyData["world_objects"][0]["components"] = Json::array({{{"type", "PlayerSpawn"}}});
        reject("Authored component on saved sky", skyData);
        skyData = Json::parse(control);
        skyData["world_objects"][0]["name"] = "Entry";
        reject("Duplicate across sky and hierarchy", skyData);
        skyData["world_objects"][0] = {{"name", "Sky"}, {"type", "scattering_atmosphere"}, {"sun", "Entry"}};
        reject("Sun without a light", skyData);
        auto copy = load(saved);
        auto* entry = copy->getSceneRoot()->getChild("Entry");
        entry->setName(std::string(1, char(0xff)));
        ExpectFailure("Invalid UTF-8 save", [&] { save(*copy, saved); });
        Check(Read(saved) == control, "Encoding failure truncated existing file");
        entry->setName("Entry");
        ExpectFailure("Directory as destination", [&] { save(*copy, scratch.directory); });
        save(*scene, saved);
        const auto replaced = Read(saved);

        CheckSky(*copy->GetSky());
        Atmosphere atmosphere;
        CheckSky(atmosphere);
        auto* generated = new VolumetricSphereComponent();
        generated->SetGenerated(true);
        copy->GetSky()->AddComponent("generated", generated);
        generated->SetGenerated(false);
        ExpectFailure("Unsupported existing sky component", [&] { save(*copy, saved); });
        Check(Read(saved) == replaced, "Invalid sky changed destination");

        auto* spawn = dynamic_cast<GameObject*>(scene->getSceneRoot()->getChild("Entry"));
        auto* before = spawn->GetComponent<PlayerSpawn>();
        ExpectFailure("Duplicate live component", [&] { spawn->AddComponent(PlayerSpawn::Name, new PlayerSpawn()); });
        Check(before && spawn->GetComponent<PlayerSpawn>() == before, "Duplicate replaced original component");
        CheckNames(*scene);
        malformed = original;
        malformed["root"]["children"][0]["name"] = "Environment";
        std::ofstream(input) << malformed;
        auto implicit = load(input);
        Check(implicit->GetSky()->getName() == "Environment 2", "Implicit environment collided with object");
        malformed.erase("environment_map");
        malformed["root"]["children"][0]["name"] = "sun";
        malformed["world_objects"].push_back({{"name", "Sky"}, {"type", "scattering_atmosphere"}, {"sun", ""}});
        std::ofstream(input) << malformed;
        auto atmosphereWorld = load(input);
        Check(atmosphereWorld->getSceneRoot()->getChild("sun 2"), "Implicit sun collided with object");
        save(*scene, saved);
        auto reloaded = load(saved);
        auto* parent = reloaded->getSceneRoot()->getChild("Empty Entity copy");
        Check(parent && parent->getChild("Nested copy"), "Round trip lost nested duplicate");
        auto* target = dynamic_cast<GameObject*>(reloaded->getSceneRoot()->getChild("Target West"));
        Check(target && target->HasComponent<BodyCollider>() && target->HasComponent<ImpactSurface>(),
              "Round trip lost authored gameplay components");
    }
}

int main()
{
    try
    {
        Prehistoric::Application app(false, true);
        Run();
        if (failures) return 1;
        std::cout << "World persistence passed" << std::endl;
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "World persistence failed: " << error.what() << std::endl;
        return 1;
    }
}
