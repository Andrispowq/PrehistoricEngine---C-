layout(location = 0) in vec3 local;
layout(location = 1) in vec4 colour;
layout(location = 2) in vec4 params;
layout(location = 3) in vec3 eyePosition;
layout(location = 0) out vec4 result;
layout(location = 1) out vec4 glow;
void main()
{
    float r = length(local.xy);
    float mask = 1.0 - smoothstep(0.1, 1.0, r);
    if (params.y > 0.5)
    {
        float edge = r + 0.06 * sin(atan(local.y, local.x) * 7.0 + params.w);
        mask = 1.0 - smoothstep(0.72, 0.94, edge);
        if (params.y > 1.5) mask *= smoothstep(0.42, 0.65, edge);
    }
    float alpha = colour.a * mask;
    result = vec4(colour.rgb * alpha, alpha * (1.0 - params.z));
    glow = vec4(result.rgb * params.z, 0.0);
}
