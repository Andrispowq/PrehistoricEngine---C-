#define SHADOW_SET 0
#include "../shadow/cascades.glsl"

layout(std430, set = 0, binding = 9) readonly buffer VoxelGrid { uint cells[]; };
layout(std140, set = 0, binding = 10) uniform VoxelSettings { vec4 voxelBounds; vec4 voxelOptions; ivec4 traceOptions; vec4 aoSettings; };
int voxelGridSize() { return int(voxelOptions.x); }
#define voxelOcclusionMin voxelBounds.xyz
#define voxelOcclusionExtent voxelBounds.w
#define directionalMips (voxelOptions.z != 0.0)
#include "../voxel/grid.glsl"
#include "../../shared/voxel/reflection.glsl"
#define cascadeWords cells
#include "../../shared/voxel/cascades.glsl"

#ifndef VOXEL_RECEIVER
// Only the ordered depth/stencil replay pipeline guarantees the same opaque winner.
layout(constant_id = 0) const bool visibleReceiver = false;
#define SSR_DEPTH_BOUNDS
layout(binding = 15) uniform sampler2D reflectionDepth;
layout(binding = 14) uniform sampler2D screenRadiance;
layout(binding = 11) uniform sampler2D positionMetallic;
layout(binding = 12) uniform sampler2D normals;
layout(binding = 13) uniform sampler2D indirectImage;
#include "../../shared/voxel/filter.glsl"

bool occluderPosition(ivec2 pixel, ivec2 size, out vec3 position)
{
    if (texelFetch(normals, pixel, 0).a < 0.99) return false;
    position = (m_view * vec4(texelFetch(positionMetallic, pixel, 0).xyz, 1.0)).xyz;
    return true;
}
// VXGI cone irradiance already integrates off-screen visibility when active.
#define HAS_AO_VOXELS (voxelOptions.x > 0.0 && traceOptions.y == 0)
#include "../../shared/postProcessing/ambient_occlusion.glsl"

#include "../../shared/postProcessing/screen_reflection.glsl"
#endif

#ifdef VX_VISIBILITY_COUNTS
layout(early_fragment_tests) in;
layout(std430, binding = 16) buffer VisibilityCounts { uint counts[16]; };
#ifdef LIT_RECEIVER
const int counterBase = 0;
#else
const int counterBase = 8;
#endif
void countVisibility(int slot, uint amount)
{
    if (waterView.eyeAndCapture.w == 0.0) atomicAdd(counts[counterBase + slot], amount);
}
#endif

bool pointOccluded(vec3 normal, vec3 direction, float distanceToLight)
{
    #ifdef VX_VISIBILITY_COUNTS
    vxIterations = 0u;
    vxExhausted = false;
    #endif
    bool occluded = voxelVisibility(position_FS, normal, direction, distanceToLight) == 0.0;
    #ifdef VX_VISIBILITY_COUNTS
    countVisibility(5, 1u);
    countVisibility(6, vxIterations);
    if (vxExhausted) countVisibility(7, 1u);
    #endif
    return occluded;
}

void shadeSurface(vec3 albedoColour, float metallic, float roughness, float occlusion, vec3 N, float emission)
{
    #ifdef VX_VISIBILITY_COUNTS
    countVisibility(0, 1u);
    if (any(isnan(N)) || any(isinf(N))) countVisibility(1, 1u);
    #endif
	vec3 V = normalize((waterView.eyeAndCapture.w != 0.0 ? waterView.eyeAndCapture.xyz : cameraPosition) - position_FS);
	vec3 R = reflect(-V, N);

	vec3 F0 = vec3(0.04);
    F0 = mix(F0, albedoColour, metallic);

    vec3 Lo = vec3(0);

    if (any(greaterThan(sunRadiance.rgb, vec3(0))))
    {
        float visibility = voxelOptions.x > 0 && voxelOptions.w > 0
        ? voxelVisibility(position_FS, N, sunDirection.xyz, 2.0 * vxCascadeBounds(vxCascadeCount() - 1).w)
        : cascadeSunVisibility(position_FS, N, 0.65, false);
        Lo = visibility * directPbrLight(N, V, sunDirection.xyz, F0, albedoColour, metallic, roughness, sunRadiance.rgb);
    }

    const int maskLights = 10;
    int blocked = 0;
    #ifndef VOXEL_RECEIVER
    bool reuseVisibility = visibleReceiver ||
        (aoSettings.w > 0.0 && waterView.eyeAndCapture.w == 0.0 && numberOfLights > 0);
    if (reuseVisibility)
    {
        ivec2 pixel = ivec2(gl_FragCoord.xy);
        blocked = int(texelFetch(screenRadiance, pixel, 0).a) - 1;
        if (!visibleReceiver)
        {
            vec3 receiver = texelFetch(positionMetallic, pixel, 0).xyz;
            vec3 normal = texelFetch(normals, pixel, 0).xyz;
            reuseVisibility = blocked >= 0 && packHalf2x16(receiver.xy) == packHalf2x16(position_FS.xy) &&
                packHalf2x16(vec2(receiver.z, normal.x)) == packHalf2x16(vec2(position_FS.z, N.x)) &&
                packHalf2x16(normal.yz) == packHalf2x16(N.yz);
            #ifdef VX_VISIBILITY_COUNTS
            bool samePosition = packHalf2x16(receiver.xy) == packHalf2x16(position_FS.xy) &&
                packHalf2x16(vec2(receiver.z, 0)) == packHalf2x16(vec2(position_FS.z, 0));
            if (!reuseVisibility && blocked >= 0) countVisibility(samePosition ? 4 : 3, 1u);
            #endif
        }
        #ifdef VX_VISIBILITY_COUNTS
        if (reuseVisibility && numberOfLights > 0) countVisibility(2, 1u);
        #endif
    }
    #endif
    // reflectance equation
	for(int i = 0; i < numberOfLights; ++i)
    {
        #ifndef VOXEL_RECEIVER
        bool masked = reuseVisibility && i < maskLights;
        if (masked && (blocked & (1 << i)) != 0) continue;
        #endif
        // calculate per-light radiance
        vec3 L = normalize(lights.position[i].xyz - position_FS);

        float dist = length(lights.position[i].xyz - position_FS);
        if (dist > lights.intensity[i].g || dot(N, L) <= 0.0) continue;
        float attenuation = 1 / pow(dist, 2);
        vec3 radiance = lights.colour[i].rgb * lights.intensity[i].r * attenuation;

        if (traceOptions.y != 0)
        {
            #ifdef LIT_RECEIVER
            if (pointOccluded(N, L, dist))
            {
                if (i < maskLights) blocked |= 1 << i;
                continue;
            }
            #else
            if (!masked && pointOccluded(N, L, dist)) continue;
            #endif
        }
        Lo += directPbrLight(N, V, L, F0, albedoColour, metallic, roughness, radiance);
    }

	vec3 F = FresnelSchlickRoughness(max(dot(N, V), 0), F0, roughness);

	vec3 kS = F;
	vec3 kD = 1.0 - kS;
	kD *= 1.0 - metallic;

    #ifndef VOXEL_RECEIVER
    if (aoSettings.y > 0.0 && waterView.eyeAndCapture.w == 0.0)
    occlusion = min(occlusion, screenSpaceVisibility(position_FS, normalize(normal_FS), aoSettings.xy, textureSize(normals, 0)));
    #endif
	vec3 irradiance = texture(irradianceMap, N).rgb;
	vec3 diffuse = irradiance * albedoColour * occlusion;

	vec3 prefilteredColor = textureLod(prefilterMap, R, roughness * maxReflectionLOD).rgb;
	vec2 envBRDF = texture(brdfLUT, vec2(max(dot(N, V), 0.01), roughness)).rg;
	vec3 specular = prefilteredColor * (F * envBRDF.x + envBRDF.y);

	vec3 ambient = kD * diffuse + specular;
    #ifndef VOXEL_RECEIVER
    vec4 screen = vec4(0);
    if (aoSettings.z > 0.0 && waterView.eyeAndCapture.w == 0.0 && roughness < 0.55)
    screen = traceScreenReflection(position_FS, N, R, roughness);
    ambient += screen.a * (screen.rgb - prefilteredColor) * (F * envBRDF.x + envBRDF.y);
    vec3 origin = (position_FS - voxelBounds.xyz) / voxelBounds.w;
    if (traceOptions.y != 0 && waterView.eyeAndCapture.w == 0.0 &&
        inside(origin))
    {
        float weight = voxelReflectionWeight(metallic, roughness, voxelOptions.y);
        if (vxAdaptive()) weight *= mix(1.0 - smoothstep(.45, .65, roughness), 1.0, metallic);
        if (screen.a < 1.0 && weight > 0.0 && voxelOptions.x > 0.0)
        {
            vec4 reflected = traceReflection(origin, N, R, roughness);
            ambient += reflectionCorrection(reflected, prefilteredColor, F * envBRDF.x + envBRDF.y, weight * (1.0 - screen.a));
        }
        ivec2 pixel = ivec2(gl_FragCoord.xy);
        vec4 receiver = texelFetch(normals, pixel, 0);
        float cellSize = voxelBounds.w / voxelOptions.x;
        vec3 offset = (texelFetch(positionMetallic, pixel, 0).xyz - position_FS) / cellSize;
        if (receiver.a >= 0.99 && dot(receiver.xyz, N) > 0.85 && abs(dot(offset, N)) < 0.22)
        {
            vec4 indirect = filteredIndirect(pixel, textureSize(normals, 0), position_FS, N,
                    traceOptions.x, cellSize, voxelBounds.xyz, voxelBounds.w);
            ambient += diffuseTraceCorrection(indirect, irradiance, voxelOptions.y) * kD * albedoColour * occlusion;
        }
    }

    #endif
	// Match OpenGL: scalar emission strength tinted by the material albedo.
	vec3 emissive = clamp(albedoColour, vec3(0.05), vec3(1.0)) * emission * emissionFactor;

	outColour = vec4(ambient + Lo + emissive, 1);
    #ifdef LIT_RECEIVER
    outColour.a = float(blocked + 1);
    #endif
	outBloom = vec4(emissive, 0);
}
