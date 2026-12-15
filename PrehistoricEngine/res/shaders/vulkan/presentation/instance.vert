#version 450
#extension GL_GOOGLE_include_directive : require
#define INDEX gl_VertexIndex
layout(push_constant) uniform View { mat4 projection; };
#include "../../shared/presentation/instance.vert.glsl"
