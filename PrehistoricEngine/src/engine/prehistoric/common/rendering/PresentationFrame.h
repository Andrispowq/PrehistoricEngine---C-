#pragma once

#include "prehistoric/core/util/math/Math.h"
#include <vector>
#include <algorithm>

namespace Prehistoric
{
    // Instance attributes shared by the GL and Vulkan presentation passes.
    struct PresentationInstance
    {
        float transform[16];
        float tint[4];
        float parameters[4];

        PresentationInstance(const Matrix4f& matrix, const Vector4f& colour, const Vector4f& options)
            : tint{colour.x, colour.y, colour.z, colour.w}, parameters{options.x, options.y, options.z, options.w}
        {
            std::copy_n(matrix.m, 16, transform);
        }
    };
    static_assert(sizeof(PresentationInstance) == 96);

    struct PresentationFrame
    {
        std::vector<PresentationInstance> effects;
        std::vector<PresentationInstance> foreground;
        float fov = 58.0f;

        void Clear()
        {
            effects.clear();
            foreground.clear();
        }
    };
}
