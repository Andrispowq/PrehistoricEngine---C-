layout(location = 0) in vec3 local;
layout(location = 1) in vec4 colour;
layout(location = 2) in vec4 params;
layout(location = 3) in vec3 eyePosition;
layout(location = 0) out vec4 result;

void main()
{
    vec3 n = normalize(local), v = normalize(-eyePosition);
    vec3 l = normalize(vec3(-0.55, 0.8, 0.38));
    float ndv = max(dot(n,v), 0.001), ndl = max(dot(n,l), 0.0);
    vec3 h = normalize(v + l);
    float a = params.y * params.y;
    float d = pow(max(dot(n,h), 0.0), 2.0) * (a*a - 1.0) + 1.0;
    float k = (params.y + 1.0) * (params.y + 1.0) / 8.0;
    vec3 f0 = mix(vec3(0.04), colour.rgb, params.z);
    vec3 fresnel = f0 + (1.0 - f0) * pow(1.0 - max(dot(h,v), 0.0), 5.0);
    vec3 spec = fresnel * a*a / max(0.001, 12.566 * d*d * mix(ndv, 1.0, k) * mix(ndl, 1.0, k));
    vec3 lit = colour.rgb * (0.25 + 0.2 * n.y + (1.0 - params.z) * ndl);
    lit += spec * ndl * 3.0 + vec3(0.13,0.22,0.3) * pow(1.0 - ndv, 3.0);
    lit += colour.rgb * params.w;
    result = vec4(pow(lit / (1.0 + lit), vec3(1.0/2.2)), 1.0);
}
