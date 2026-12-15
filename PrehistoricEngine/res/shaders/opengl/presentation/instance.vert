#version 450 core
#define INDEX gl_VertexID
layout(location = 0) uniform mat4 projection;
#include "shared/presentation/instance.vert.glsl"
