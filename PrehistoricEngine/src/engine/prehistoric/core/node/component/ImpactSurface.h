#pragma once

#include "prehistoric/core/node/component/Component.h"

namespace Prehistoric
{
    enum class SurfaceKind { Concrete, Metal, Wood, Glass, Target };
    inline constexpr const char* surfaceNames[] = {"Concrete", "Metal", "Wood", "Glass", "Target"};

    struct ImpactSettings
    {
        SurfaceKind kind = SurfaceKind::Concrete;
        int count = 10;
        float lifetime = 0.34f;
        float radius = 0.085f;
        float fade = 8.0f;
        float gain = 1.0f;
        bool spatial = true;
        int pattern = 0;
        float pulse = 0.2f;
    };

    class ImpactSurface final : public Component
    {
    public:
        static constexpr const char* Name = "ImpactSurface";
        static ComponentType getStaticComponentType() { return ComponentType::ImpactSurface; }
        ImpactSurface() { type = getStaticComponentType(); }
        ImpactSettings settings;
        std::unique_ptr<Component> Clone() const override { return std::make_unique<ImpactSurface>(*this); }
    };
}
