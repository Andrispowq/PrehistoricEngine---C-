layout(location = 0) in mat4 model;
layout(location = 4) in vec4 tint;
layout(location = 5) in vec4 parameters;
layout(location = 0) out vec3 local;
layout(location = 1) out vec4 colour;
layout(location = 2) out vec4 params;
layout(location = 3) out vec3 eyePosition;

void main()
{
    const ivec2 quad[6] = ivec2[](ivec2(0,0), ivec2(1,0), ivec2(1,1),
                                  ivec2(1,1), ivec2(0,1), ivec2(0,0));
    int index = INDEX;
    ivec2 corner = quad[index % 6];
    colour = tint;
    params = parameters;
    if (parameters.x < 0.0)
    {
        local = vec3(vec2(corner) * 2.0 - 1.0, 0.0);
        eyePosition = (model * vec4(local, 1.0)).xyz;
    }
    else
    {
        // Six 3x3 patches. Offset the edge rings onto a rounded box of constant bevel width.
        int face = index / 54;
        int cell = (index / 6) % 9;
        ivec2 grid = ivec2(cell % 3, cell / 3) + corner;
        int a = face / 2, b = (a + 1) % 3, c = (a + 2) % 3;
        vec3 extent = vec3(length(model[0].xyz), length(model[1].xyz), length(model[2].xyz));
        float r = min(min(extent.x, extent.y), extent.z) * parameters.x;
        vec3 p;
        p[a] = (face % 2 == 0 ? 1.0 : -1.0) * extent[a];
        p[b] = (grid.x < 2 ? -1.0 : 1.0) * (extent[b] - (grid.x == 1 || grid.x == 2 ? r : 0.0));
        p[c] = (grid.y < 2 ? -1.0 : 1.0) * (extent[c] - (grid.y == 1 || grid.y == 2 ? r : 0.0));
        vec3 core = clamp(p, -extent + r, extent - r);
        vec3 n = normalize(p - core);
        local = mat3(model) * (n / extent);
        eyePosition = (model * vec4((core + n * r) / extent, 1.0)).xyz;
    }
    gl_Position = projection * vec4(eyePosition, 1.0);
}
