#version 460

#extension GL_EXT_nonuniform_qualifier : require

#include "common/CameraCommon.glsl"
#include "common/GBufferOutput.glsl"
#include "MaterialSurface.glsl"
#include "terrain/terrain_common.glsl"

layout(location = 0) in vec4 inFragPosDepth;
layout(location = 1) in vec2 inTerrainLocal;

// Must match TerrainGBufferPushConstants in GBufferPass.cpp
layout(push_constant) uniform TerrainPushConstants {
    uint cameraSSBOIndex;
    uint cameraSlotIndex;
    uint terrainInfoBufferIndex;
    uint patchBufferIndex;
    uint materialIndex;
    uint padding0;
    uint padding1;
    uint padding2;
    vec4 origin;
    vec4 lodOrigin;
} pc;

struct TerrainGeometry {
    vec3 normal;
    float curvature;
};

// Normal and curvature share the same four height taps one sample apart, the normal is their central
// difference and the curvature their laplacian against the centre height
TerrainGeometry computeTerrainGeometry(vec2 _local, float _height) {
    float step = u_terrainInfo[pc.terrainInfoBufferIndex].sampleSpacing;

    float hL = Terrain_heightAt(pc.terrainInfoBufferIndex, _local + vec2(-step, 0.0));
    float hR = Terrain_heightAt(pc.terrainInfoBufferIndex, _local + vec2(step, 0.0));
    float hD = Terrain_heightAt(pc.terrainInfoBufferIndex, _local + vec2(0.0, -step));
    float hU = Terrain_heightAt(pc.terrainInfoBufferIndex, _local + vec2(0.0, step));

    TerrainGeometry geom;
    geom.normal = normalize(vec3(hL - hR, 2.0 * step, hD - hU));
    geom.curvature = ((hL + hR + hD + hU) * 0.25 - _height) / step;
    return geom;
}

void main() {
    vec3 worldPos = inFragPosDepth.xyz;
    float height = Terrain_heightAt(pc.terrainInfoBufferIndex, inTerrainLocal);
    TerrainGeometry geom = computeTerrainGeometry(inTerrainLocal, height);

    float minHeight = u_terrainInfo[pc.terrainInfoBufferIndex].minHeight;
    float maxHeight = u_terrainInfo[pc.terrainInfoBufferIndex].maxHeight;

    MaterialData mat = getMaterialData(pc.materialIndex);

    TerrainInputs si;
    si.uv = inTerrainLocal / Terrain_extent(pc.terrainInfoBufferIndex);
    si.worldPos = worldPos;
    si.worldNormal = geom.normal;
    si.normalizedHeight = maxHeight > minHeight ? (height - minHeight) / (maxHeight - minHeight) : 0.0;
    si.curvature = geom.curvature;

    TerrainSurfaceData surf = evalMaterialTerrainSurface(si, mat.graphDataOffset);

    CameraGPUData cam = u_cameraSSBO[pc.cameraSSBOIndex].cameras[pc.cameraSlotIndex];

    GBufferSurface gs = defaultGBufferSurface();
    gs.normal = surf.normal;
    gs.motion = cameraMotionUV(cam, worldPos);
    gs.baseColor = surf.albedo;
    gs.emissiveIntensity = surf.emissiveStrength * LinearRGBToLuminance(surf.emission.rgb);
    gs.metallic = surf.metallic;
    gs.roughness = surf.roughness;
    gs.ao = surf.ao;
    gs.specular = surf.specular;
    gs.shadingModelId = surf.shadingModelId;
    writeGBuffer(gs);
}
