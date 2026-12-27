#include "PracticeSession.h"

namespace FPS
{
    using namespace Prehistoric;

    namespace
    {
        float Ease(float t)
        {
            t = std::clamp(t, 0.f, 1.f);
            return t*t*(3 - 2*t);
        }
    }

    void ViewModel::Draw(PresentationFrame& frame, const PlayerSpawn& spawn, const ShootingController& state,
                         const Camera& camera, const CharacterWorld& world, float dt, float intensity)
    {
        using V = Vector3f;
        const auto look = camera.getForward(), velocity = world.Velocity();
        if (age == 0) lastLook = look;
        const V turn = (look - lastLook) * (1 / std::max(dt, .001f));
        lastLook = look;
        age += dt;
        auto damp = [dt](float& value, float goal, float rate)
        {
            value += (goal - value) * (1 - std::exp(-rate*dt));
        };
        damp(swayX, std::clamp(turn.dot(look.cross(camera.getUp())), -3.f, 3.f), 12);
        damp(swayY, std::clamp(turn.y, -3.f, 3.f), 12);
        const float pace = V(velocity.x,0,velocity.z).length();
        damp(speed, world.Grounded() ? std::min(pace / world.Tuning().run, 1.f) : 0, 10);
        damp(crouch, world.Crouched() ? 1.f : 0.f, 9);
        damp(lift, std::clamp(velocity.y / 5, -1.f, 1.f), 10);
        damp(landing, 0, 11);
        stride = std::fmod(stride + pace*dt*1.848f, 6.283185f);
        const float walk = speed * std::sin(stride), bob = speed * std::cos(2*stride);
        const float breath = .003f * std::sin(2.4f*age);
        const float equip = 1 - Ease(age / .37f);
        const float kick = Ease(state.flash / .12f), dry = std::sin(state.empty * 17.4533f);
        const float t = static_cast<float>(state.duration - state.reload);
        const float tilt = Ease(t/.32f) * (1 - Ease((t-.76f)/.34f));
        const float travel = Ease((t-.17f)/.21f) * (1 - Ease((t-.68f)/.2f));
        const V movement(.012f*walk + .004f*swayX, breath + .007f*bob - .022f*landing - .009f*lift
                         + .004f*swayY - .01f*crouch - .18f*equip + .035f*tilt, .035f*kick - .015f*tilt);
        const V rotation(5*kick - 2*lift - dry - 22*equip, -3*walk + 12*tilt, -3*walk - 5*crouch + 27*tilt);
        const auto pose = Matrix4f::Transformation(spawn.modelOffset + movement*intensity, rotation*intensity, {1,1,1});
        frame.fov = spawn.modelFov;

        const V ink(.022f,.032f,.046f), slate(.095f,.135f,.16f), orange(1,.19f,.018f);
        const V ice(.06f,.85f,.74f), ceramic(.74f,.79f,.76f), rubber(.026f,.024f,.026f);
        auto box = [&](V center, V extent, V tint, float radius = .4f, V angles = {}, float light = 0.f)
        {
            frame.foreground.emplace_back(pose * Matrix4f::Transformation(center, angles, extent),
                                           Vector4f(tint,1), Vector4f(radius,.52f,.28f,light));
        };

        // Twin orange shells around a floating, luminous pulse core.
        box({0,0,-.074f},{.056f,.048f,.18f},ink);
        box({0,.008f,-.2f},{.064f,.055f,.069f},slate);
        box({0,.01f,-.27f},{.068f,.061f,.015f},ink);
        box({0,.011f,-.288f},{.058f,.052f,.007f},ice,.85f,{},1+7*kick);
        box({0,.005f,-.307f},{.065f,.058f,.014f},slate);
        for (float side : {-1.f,1.f})
        {
            box({side*.048f,.008f,-.046f},{.021f,.055f,.144f},orange,.85f);
            box({side*.05f,.042f,-.215f},{.023f,.023f,.053f},orange,.6f);
            box({side*.07f,.012f,-.051f},{.003f,.023f,.095f},ink);
            for (int i = 0; i < 5; ++i)
                box({side*.074f,.01f,-.12f+.031f*i},{.003f,.017f,.006f},slate,.5f,{22,0,0});
            box({side*.044f,.054f,.071f},{.009f,.009f,.038f},ceramic);
        }
        box({0,.048f,-.065f},{.026f,.01f,.159f},slate);
        box({0,.061f,-.125f},{.009f,.004f,.084f},ice,.6f,{},.6f+4*kick);
        box({0,.009f,.095f},{.06f,.05f,.023f},slate,.72f);
        box({0,.029f,.118f},{.049f,.019f,.004f},ink);
        const int charge = state.reload > 0 ? int(12*Ease((t-.38f)/.55f)) : state.ammo;
        for (int i = 0; i < state.capacity; ++i)
            box({-.04125f+.0075f*i,.03f,.123f},{.0024f,.010f,.002f},
                i < charge ? (charge <= 3 ? orange : ice) : slate,.55f,{},i < charge ? 2.f : 0.f);
        box({0,.067f+travel*.026f,-.003f},{.026f,.009f,.042f},ceramic,.85f);
        box({0,.077f+travel*.026f,-.003f},{.012f,.002f,.025f},travel > .1f ? ice : ink,.5f,{},travel*3);

        // Inset seams, twin fasteners and ribbing break up the large top planes.
        for (float side : {-1.f,1.f})
        {
            for (int i = 0; i < 4; ++i)
                box({side*.042f,.063f,-.149f+i*.014f},{.012f,.002f,.003f},ink,.6f);
            box({side*.017f,.078f+travel*.026f,.024f},{.004f,.002f,.004f},slate,.96f);
            box({side*.046f,.008f,.119f},{.005f,.005f,.002f},ink,.94f);
            box({side*.045f,.063f,-.034f},{.002f,.002f,.041f},ceramic);
            box({side*.045f,.066f,-.213f},{.019f,.004f,.007f},ice,.7f,{},.12f+6*kick);
        }
        // Cuffed sleeves and padded palms with segmented fingers.
        box({.078f,-.116f,.134f},{.055f,.061f,.13f},slate,.92f,{20,27,0});
        box({.03f,-.084f,.064f},{.056f,.052f,.061f},rubber,.95f);
        box({-.02f,-.043f,.062f},{.024f,.018f,.052f},ink,.94f,{15,-15,0});
        const V shift(-.042f*travel,.064f*travel,.075f*travel);
        box(shift+V(-.198f,-.127f,-.052f),{.06f,.063f,.176f},slate,.94f,{17,-48,0});
        box(shift+V(-.129f,-.094f,-.128f),{.064f,.058f,.032f},ink,.76f,{17,-48,0});
        box(shift+V(-.105f,-.081f,-.147f),{.055f,.052f,.011f},orange,.64f,{17,-48,0});
        box(shift+V(-.067f,-.059f,-.177f),{.059f,.041f,.068f},rubber,.94f);
        box(shift+V(-.083f,-.012f,-.139f),{.019f,.024f,.057f},ink,.92f,{21,0,0});
        box(shift+V(-.117f,-.048f,-.175f),{.009f,.018f,.053f},slate,.56f,{0,0,-12});
        for (int i = 0; i < 4; ++i)
        {
            const float z = -.225f + .029f*i;
            box(shift+V(-.09f,-.029f,z),{.021f,.031f,.014f},ink,.9f,{0,0,12});
            box(shift+V(-.091f,.004f,z),{.019f,.014f,.013f},slate,.92f,{0,0,-18});
            box({-.022f,-.061f-.016f*i,.044f},{.033f,.009f,.026f},ink,.85f);
        }
    }
}
