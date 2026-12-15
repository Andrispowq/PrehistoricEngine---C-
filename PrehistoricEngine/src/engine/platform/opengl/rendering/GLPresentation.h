#pragma once

#include <glad/glad.h>
#include "prehistoric/common/rendering/PresentationFrame.h"

namespace Prehistoric
{
    class GLPresentation
    {
    public:
        GLPresentation();
        ~GLPresentation();
        void Draw(const std::vector<PresentationInstance>& instances, const Matrix4f& projection,
                  GLuint output = 0, unsigned width = 0, unsigned height = 0);
    private:
        GLuint vao{}, buffer{}, world{}, model{}, framebuffer{}, depth{};
        unsigned oldWidth{}, oldHeight{};
    };
}
