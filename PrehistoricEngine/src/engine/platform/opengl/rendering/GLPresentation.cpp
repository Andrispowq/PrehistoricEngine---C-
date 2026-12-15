#include "Includes.hpp"
#include "GLPresentation.h"
#include "prehistoric/common/rendering/shaders/Shader.h"

namespace Prehistoric
{
    namespace
    {
        GLuint Program(const char* fragment)
        {
            GLuint program = glCreateProgram();
            for (GLenum stage : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER})
            {
                auto source = ResourceLoader::LoadShaderGL(stage == GL_VERTEX_SHADER ?
                    "opengl/presentation/instance.vert" : fragment);
                const char* data = source.data();
                GLint length = GLint(source.size());
                GLuint shader = glCreateShader(stage);
                glShaderSource(shader, 1, &data, &length);
                glCompileShader(shader);
                GLint success;
                glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
                if (!success)
                {
                    char log[2048]{};
                    glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
                    PR_LOG_RUNTIME_ERROR("Presentation shader: %s\n", log);
                }
                glAttachShader(program, shader);
                glDeleteShader(shader);
            }
            glLinkProgram(program);
            GLint linked;
            glGetProgramiv(program, GL_LINK_STATUS, &linked);
            if (!linked) PR_LOG_RUNTIME_ERROR("Cannot link presentation program %s\n", fragment);
            return program;
        }
    }

    GLPresentation::GLPresentation()
    {
        world = Program("opengl/presentation/effect.frag");
        model = Program("opengl/presentation/model.frag");
        glCreateBuffers(1, &buffer);
        glCreateVertexArrays(1, &vao);
        glCreateFramebuffers(1, &framebuffer);
        glCreateRenderbuffers(1, &depth);
        glVertexArrayVertexBuffer(vao, 0, buffer, 0, sizeof(PresentationInstance));
        glVertexArrayBindingDivisor(vao, 0, 1);
        for (GLuint i = 0; i < 6; ++i)
        {
            glEnableVertexArrayAttrib(vao, i);
            glVertexArrayAttribFormat(vao, i, 4, GL_FLOAT, GL_FALSE, i * 16);
            glVertexArrayAttribBinding(vao, i, 0);
        }
    }

    GLPresentation::~GLPresentation()
    {
        glDeleteFramebuffers(1, &framebuffer);
        glDeleteRenderbuffers(1, &depth);
        glDeleteVertexArrays(1, &vao);
        glDeleteBuffers(1, &buffer);
        glDeleteProgram(model);
        glDeleteProgram(world);
    }

    void GLPresentation::Draw(const std::vector<PresentationInstance>& instances, const Matrix4f& projection,
                              GLuint output, unsigned width, unsigned height)
    {
        GLint previous, view[4], active, array, func, src, dst, srcA, dstA;
        GLboolean write;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previous);
        glGetIntegerv(GL_VIEWPORT, view);
        glGetIntegerv(GL_CURRENT_PROGRAM, &active);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &array);
        glGetIntegerv(GL_DEPTH_FUNC, &func);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &write);
        glGetIntegerv(GL_BLEND_SRC_RGB, &src);
        glGetIntegerv(GL_BLEND_DST_RGB, &dst);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &srcA);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &dstA);
        const auto blend = glIsEnabled(GL_BLEND), cull = glIsEnabled(GL_CULL_FACE), test = glIsEnabled(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(output != 0);
        if (output)
        {
            if (width != oldWidth || height != oldHeight)
            {
                glNamedRenderbufferStorage(depth, GL_DEPTH_COMPONENT24, width, height);
                glNamedFramebufferRenderbuffer(framebuffer, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
                oldWidth = width;
                oldHeight = height;
            }
            glMemoryBarrier(GL_FRAMEBUFFER_BARRIER_BIT);
            glNamedFramebufferTexture(framebuffer, GL_COLOR_ATTACHMENT0, output, 0);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
            glViewport(0, 0, width, height);
            glClear(GL_DEPTH_BUFFER_BIT);
            glDisable(GL_BLEND);
        }
        else
        {
            const GLenum outputs[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT4};
            glDrawBuffers(2, outputs);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        }
        glNamedBufferData(buffer, instances.size() * sizeof(PresentationInstance), instances.data(), GL_STREAM_DRAW);
        glUseProgram(output ? model : world);
        glUniformMatrix4fv(0, 1, GL_FALSE, projection.m);
        glBindVertexArray(vao);
        glDrawArraysInstanced(GL_TRIANGLES, 0, output ? 324 : 6, GLsizei(instances.size()));
        glBindVertexArray(array);
        glUseProgram(active);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, previous);
        glViewport(view[0], view[1], view[2], view[3]);
        glDepthMask(write);
        glDepthFunc(func);
        glBlendFuncSeparate(src, dst, srcA, dstA);
        if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
        if (cull) glEnable(GL_CULL_FACE);
        if (!test) glDisable(GL_DEPTH_TEST);
    }
}
