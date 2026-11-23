#version 460 core

// Shades and lights the probe ray hits of one base material, compiled once per base material

#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_ray_tracing : require
#extension GL_EXT_ray_query : require

#define RAY_DATA_TEXTURE
#define DDGI_ENABLE_DIFFUSE_LIGHTING

// Matches PROBE_HIT_SHADING_GROUP_SIZE
layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// Ray data output texture (set 4, binding 0)
layout(set = 4, binding = 0, rgba32f) uniform restrict writeonly image2DArray RayData;

layout(push_constant) uniform PushConstants {
    uint lightDataSSBOIndex;
    uint lightStaticCount;
    uint lightDynamicOffset;
    uint lightDynamicCount;

    uint prevRadianceIndex;      // Previous radiance texture bindless index
    uint prevVisibilityIndex;    // Previous visibility texture bindless index
    uint probeOffsetHandle;       // Probe offset texture bindless index
    uint probeClassificationHandle;

    uint volumeSlot;
    uint probeRayHitBufferIndex;
    uint graphRangeBufferIndex;
    uint rayListBufferIndex;
    uint graph;
} pc;

precision highp float;

#include "common/MaterialCommon.glsl"
#include "MaterialSurface.glsl"
#include "ddgi/ProbeCommon.glsl"
#include "ddgi/ProbeHitCommon.glsl"
#include "ddgi/IrradianceCommon.glsl"

// Input Uniforms / Buffers
layout(std140, set=0, binding = 5) uniform ProbeInfo {
    ProbeVolume volume;
} u_probeInfo[];

ProbeVolume u_volume;

// Evaluates the material's compiled diffuse surface graph at a hit point
SurfaceDataDiffuse evalHitSurface(uint materialIndex, HitSurface hit) {
    MaterialData mat = getMaterialData(materialIndex);

    SurfaceInputs si;
    si.uv = hit.texCoord;
    si.worldPos = hit.position;
    si.worldNormal = hit.normal;
    si.tangent = hit.tangent.xyz;
    si.bitangent = hit.bitangent;
    si.flags = mat.flags;

    return evalMaterialSurfaceDiffuse(si, mat.graphDataOffset);
}

void main() {
    uint hitIndex = gl_GlobalInvocationID.x;
    if (hitIndex >= gProbeHitGraphRangeBuffers[pc.graphRangeBufferIndex].hitCountOfGraph[pc.graph]) {
        return;
    }

    uint listIndex = gProbeHitGraphRangeBuffers[pc.graphRangeBufferIndex].firstHitOfGraph[pc.graph] + hitIndex;
    uint ray = gProbeHitRayListBuffers[pc.rayListBufferIndex].rayOfHit[listIndex];
    ProbeRayHit hit = gProbeRayHitBuffers[pc.probeRayHitBufferIndex].hits[ray];

    u_volume = u_probeInfo[pc.volumeSlot].volume;
    int probeIndex = int(ray) / u_volume.probeNumRays;
    int rayIndex = int(ray) - probeIndex * u_volume.probeNumRays;

    vec3 probeRayDirection = DDGIGetProbeRayDirection(rayIndex, u_volume);
    ivec3 outputCoords = ivec3(DDGIGetRayDataTexelCoords(rayIndex, probeIndex, u_volume));

    // Get mesh info using the instance custom index
    MeshInfo meshInfo = u_sceneInfo.MeshInfos[hit.instanceCustomIndex];
    GeometryInfo geometryInfo = u_geometryInfo.Geometries[meshInfo.firstGeometry + hit.geometryIndex];

    // Get interpolated hit geometry, then run the material's diffuse surface graph
    vec2 barycentrics = unpackUnorm2x16(hit.packedBarycentrics);
    HitSurface surface = getSurfaceDataForHit(hit.primitiveIndex, geometryInfo.firstIndex, barycentrics, meshInfo);
    SurfaceDataDiffuse mat = evalHitSurface(geometryInfo.materialIndex, surface);
    vec3 hitPosition = surface.position;

    vec3 worldShadingNormal = normalize(mat.normal);
    vec3 albedo = mat.albedo;
    vec3 emissiveColor = mat.emission.rgb * mat.emissiveStrength;

    // Indirect Lighting (recursive)
    vec3 irradiance = vec3(0.0);

    // Direction from the hit point back towards the probe (for surface bias calculation)
    // Using -probeRayDirection gives us the direction from hit point to probe origin
    // This is the correct "view" direction for probe tracing (not camera position)
    vec3 hitToProbe = -probeRayDirection;

    vec3 surfaceBias = DDGIGetSurfaceBias(surface.normal, hitToProbe, u_volume);

    vec3 diffuse = DirectDiffuseLighting(albedo, surface.normal, hitPosition,
        pc.lightDataSSBOIndex, pc.lightStaticCount, pc.lightDynamicOffset, pc.lightDynamicCount,
        worldShadingNormal);

    float volumeBlendWeight = DDGIGetVolumeBlendWeight(hitPosition, u_volume);

    if (volumeBlendWeight > 0.0) {
        irradiance = DDGIGetVolumeIrradiance(
            hitPosition,
            surface.normal,
            surfaceBias,
            gTextureArrays[pc.prevRadianceIndex],
            gTextureArrays[pc.prevVisibilityIndex],
            gTextureArrays[pc.probeOffsetHandle],
            gUintTextureArrays[pc.probeClassificationHandle],
            u_volume);

        irradiance *= volumeBlendWeight;
    }

    // Perfectly diffuse reflectors don't exist in the real world.
    // Limit the BRDF albedo to a maximum value to account for the energy loss at each bounce.
    float maxAlbedo = 0.9;

    // Store the final ray radiance and hit distance
    vec3 radiance = emissiveColor + diffuse + ((min(albedo, vec3(maxAlbedo)) / PI) * irradiance);

    DDGIStoreProbeRayFrontfaceHit(outputCoords, radiance, hit.hitDistance);
}
