#include "PracticeSession.h"
#include "prehistoric/application/Application.h"
#include "prehistoric/core/engines/RenderingEngine.h"
#include "prehistoric/core/scene/Scene.h"
#include "prehistoric/core/resources/EngineResources.h"
#include <filesystem>
#include <imgui.h>

namespace FPS
{
    using namespace Prehistoric;

    ShootingController::Event ShootingController::Advance(float dt, bool fire, bool refill)
    {
        for (auto timer : {&flash, &confirm, &empty}) *timer = std::max(0.f, *timer - dt);
        if (reload > 0)
        {
            const auto previous = reload;
            reload = std::max(0.0, reload - dt);
            if (!reload)
            {
                ammo = capacity;
                return Event::Ready;
            }
            return previous > .72f && reload <= .72f ? Event::Charge : Event::None;
        }
        if (refill && ammo < capacity)
        {
            reload = duration;
            return Event::Recharge;
        }
        if (!fire || flash > 0 || empty > 0) return Event::None;
        if (!ammo)
        {
            empty = .18f;
            return Event::Empty;
        }
        --ammo;
        flash = .12f;
        return Event::Fire;
    }

    namespace
    {
        ImpactSettings SurfaceOf(const RaycastHit& hit)
        {
            if (auto* surface = hit.object->GetComponent<ImpactSurface>()) return surface->settings;
            ImpactSettings settings;
            if (hit.material)
            {
                auto name = hit.material->getName();
                for (int i = 0; i < int(SurfaceKind::Target); ++i)
                    if (name == surfaceNames[i]) settings.kind = SurfaceKind(i);
            }
            return settings;
        }

        Matrix4f Quad(Vector3f origin, Vector3f right, Vector3f up)
        {
            auto m = Matrix4f::Identity();
            m.m[0] = right.x; m.m[1] = right.y; m.m[2] = right.z;
            m.m[4] = up.x; m.m[5] = up.y; m.m[6] = up.z;
            m.m[12] = origin.x; m.m[13] = origin.y; m.m[14] = origin.z;
            return m;
        }
    }

    // Presentation pipelines are created lazily, after the loading screen has gone away.
    // Resolve their files while the map picker or editor can still report a missing package.
    void PracticeSession::CheckResources() {
        try
        {
            for (const std::string stage : {"instance.vert", "model.frag", "effect.frag"})
            {
                if (__FrameworkConfig.api == Vulkan)
                    EngineResourcePath("shaders/vulkan/presentation/" + stage + ".spv");
                else
                {
                    EngineResourcePath("shaders/opengl/presentation/" + stage);
                    EngineResourcePath("shaders/shared/presentation/" + stage + ".glsl");
                }
            }
        }
        catch (const std::runtime_error& error)
        {
            throw std::runtime_error(std::string("Rebuild EngineResources for this configuration. ") + error.what());
        }
    }

    PracticeSession::PracticeSession(PlayerSpawn& spawn, bool editor) : profile(spawn)
    {
        std::string folder = "res/sounds/";
        if (editor && !std::filesystem::exists(folder + "pulse.wav")) folder = "../FPSGame/res/sounds/";
        const char* names[] = {"pulse", "empty", "lift", "charge", "lock", "confirm", "land", "step"};
        static_assert(std::size(names) == Surface);
        for (size_t i = 0; i < cues.size(); ++i)
        {
            const auto path = folder + (i < Surface ? names[i] : surfaceNames[i - Surface]) + ".wav";
            if (std::filesystem::exists(path)) cues[i] = sounds.Load(path);
        }
    }

    float PracticeSession::Noise()
    {
        return std::uniform_real_distribution<float>(-1, 1)(random);
    }

    void PracticeSession::Impact(const RaycastHit& hit)
    {
        const auto v = SurfaceOf(hit);
        const bool target = v.kind == SurfaceKind::Target;
        const int kind = int(v.kind);
        lastSurface = surfaceNames[kind];
        sounds.Play(cues[Surface + kind], .75f * v.gain, 1 + .08f * Noise(), 0, v.spatial ? &hit.position : nullptr);
        if (target)
        {
            ++shooting.hits;
            shooting.confirm = .19f;
            sounds.Play(cues[Confirm], .55f, 1, 2);
        }

        const auto n = hit.normal;
        const auto x = n.cross(std::abs(n.y) < .95f ? Vec(0, 1, 0) : Vec(1, 0, 0)).normalise();
        const auto y = n.cross(x);
        const auto point = hit.position + n * .008f;
        const auto quad = Quad(point, x * v.radius, y * v.radius);
        const bool ring = target || v.kind == SurfaceKind::Glass;
        // The session ends before the scene or its preview objects can be removed.
        auto& m = marks[nextMark++ % marks.size()];
        m = {hit.object, hit.object->getWorldTransform().getTransformationMatrix().Invert() * quad,
             0, v.fade, target ? v.pulse : 0, float(v.pattern ? v.pattern : ring ? 2 : 1), Noise() * 3};

        static const Vec colours[] = {{.7f,.63f,.54f}, {6,2,.4f}, {.74f,.33f,.08f}, {.4f,1.8f,3}, {.2f,4,2}};
        const bool glow = target || v.kind == SurfaceKind::Metal || v.kind == SurfaceKind::Glass;
        for (int i = 0; i < v.count; ++i)
        {
            auto& p = particles[nextParticle++ % particles.size()];
            const Vec velocity = n * (2 + Noise()) + x * (Noise() * 2) + y * (Noise() * 2);
            p = {point, velocity * (glow ? 1.5f : .65f), colours[kind], 0,
                 v.lifetime * (1 + Noise() * .32f), (glow ? .042f : .09f) * (1 + .4f * Noise()), glow};
        }
    }

    void PracticeSession::Effects(PresentationFrame& frame, const Camera& camera, float dt)
    {
        for (auto& m : marks)
        {
            if (!m.owner) continue;
            if (m.time >= std::max(m.fade, m.pulse)) { m.owner = nullptr; continue; }
            const auto matrix = m.owner->getWorldTransform().getTransformationMatrix() * m.local;
            if (m.time < m.fade)
                frame.effects.emplace_back(matrix, Vector4f(.018f,.012f,.01f,std::min(.9f, 4*(1-m.time/m.fade))),
                                           Vector4f(-1, m.pattern, 0, m.seed));
            if (m.time < m.pulse)
            {
                const float f = m.time / m.pulse, scale = 1 + 5*f;
                frame.effects.emplace_back(matrix * Matrix4f::Transformation({}, {}, {scale,scale,1}),
                                           Vector4f(.3f,4,2,1-f), Vector4f(-1,2,1,m.seed));
            }
            m.time += dt;
        }
        const Vec up = camera.getUp(), right = camera.getForward().cross(up);
        for (auto& p : particles)
        {
            if (p.time >= p.life) continue;
            const float t = p.time / p.life, r = p.size * (p.glow ? 1 - t : 1 + t);
            frame.effects.emplace_back(Quad(p.position, right * r, up * r), Vector4f(p.colour, 1-t),
                                       Vector4f(-1, 0, p.glow ? 1.f : 0.f, 0));
            p.time += dt;
            p.position = p.position + p.velocity * dt;
            p.velocity = p.velocity * std::exp(-3 * dt);
            p.velocity.y -= (p.glow ? 8 : 3) * dt;
        }
        draws = frame.effects.size();
    }

    void PracticeSession::Update(Scene& scene, RenderingEngine& rendering, CharacterWorld& world, float dt)
    {
        auto& frame = rendering.getRenderer()->presentation;
        frame.Clear();
        const auto& camera = *rendering.getCamera();
        using Event = ShootingController::Event;
        if (!started) sounds.Play(cues[Lift], .45f, .8f, 0);
        const auto event = shooting.Advance(dt, InputInstance.IsButtonPushed(PR_MOUSE_LEFT_BUTTON),
                                            InputInstance.IsKeyPushed(PR_KEY_R));
        switch (event)
        {
        case Event::Fire:
        {
            sounds.Play(cues[Pulse], .95f, 1 + .045f * Noise(), 0);
            auto hit = scene.Raycast(camera.getPosition(), camera.getForward() * -1.f, 150.f);
            if (hit) Impact(*hit);
            else lastSurface = "Miss";
            break;
        }
        case Event::Empty: sounds.Play(cues[Empty], .5f, 1, 0); break;
        case Event::Recharge: sounds.Play(cues[Lift], .6f, 1, 0); break;
        case Event::Charge: sounds.Play(cues[Charge], .4f, 1, 0); break;
        case Event::Ready: sounds.Play(cues[Lock], .65f, 1, 0); break;
        default: break;
        }

        const auto velocity = world.Velocity();
        const bool landed = started && !grounded && world.Grounded() && fall > 1;
        grounded = world.Grounded();
        started = true;
        if (!grounded) fall = std::max(fall, -velocity.y);
        else
        {
            distance += Vec(velocity.x, 0, velocity.z).length() * dt;
            if (landed || distance >= (world.Crouched() ? 1.1f : 1.7f))
            {
                if (landed) model.landing = std::min(1.f, fall / 5);
                const float gain = landed ? .8f : world.Crouched() ? .18f : .42f;
                sounds.Play(cues[landed ? Land : Step], gain, 1 + .1f * Noise(), 1);
                if (auto ground = scene.Raycast(world.Feet() + Vec(0,.1f,0), {0,-1,0}, .45f))
                    sounds.Play(cues[Surface + int(SurfaceOf(*ground).kind)], .3f * gain, .6f + .06f*Noise(), 1);
                distance = 0;
            }
            fall = 0;
        }
        active = sounds.Update(camera, master, mix);
        Effects(frame, camera, dt);
        if (profile.firstPerson) model.Draw(frame, profile, shooting, camera, world, dt, motion * profile.motion);
    }

    void PracticeSession::DrawHUD(float x, float y, bool debug) const
    {
        auto* draw = ImGui::GetForegroundDrawList();
        const float gap = 4 + 5 * model.speed + 50 * shooting.flash + 15 * shooting.empty;
        const auto ink = shooting.ammo ? IM_COL32_WHITE : IM_COL32(255,135,58,255);
        for (float a : {-1.f,1.f})
        {
            draw->AddLine({x+a*gap,y},{x+a*(gap+7),y},ink,2);
            draw->AddLine({x,y+a*gap},{x,y+a*(gap+7)},ink,2);
            if (shooting.confirm > 0)
                for (float b : {-1.f,1.f})
                    draw->AddLine({x+a*6,y+b*6},{x+a*13,y+b*13},IM_COL32(90,255,190,int(255*shooting.confirm/.19f)),2);
        }
        if (shooting.reload > 0)
        {
            draw->AddRectFilled({x-45,y+32},{x+45,y+36},IM_COL32(20,25,30,225));
            const float remaining = static_cast<float>(shooting.reload / shooting.duration);
            draw->AddRectFilled({x - 45, y + 32}, {x + 45 - 90 * remaining, y + 36}, IM_COL32(90, 255, 190, 255));
        }
        if (debug)
        {
            std::string label = lastSurface + "   FX " + std::to_string(draws) + "   Voices " + std::to_string(active);
            draw->AddText({x-85,y+50},IM_COL32_WHITE,label.c_str());
        }
    }
}
