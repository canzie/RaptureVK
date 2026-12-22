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
    vec4 origin;
    vec4 lodOrigin;
} pc;

// Central difference of the four height taps one sample apart
vec3 computeTerrainNormal(vec2 _local) {
    float step = u_terrainInfo[pc.terrainInfoBufferIndex].sampleSpacing;

    float hL = Terrain_heightAt(pc.terrainInfoBufferIndex, _local + vec2(-step, 0.0));
    float hR = Terrain_heightAt(pc.terrainInfoBufferIndex, _local + vec2(step, 0.0));
    float hD = Terrain_heightAt(pc.terrainInfoBufferIndex, _local + vec2(0.0, -step));
    float hU = Terrain_heightAt(pc.terrainInfoBufferIndex, _local + vec2(0.0, step));

    return normalize(vec3(hL - hR, 2.0 * step, hD - hU));
}

// Must match TERRAIN_CONTROL_TEXEL_LAYERS in Terrain.h
const uint TERRAIN_BLENDED_LAYERS = 4u;
// Four control texels of up to four layers each
const uint TERRAIN_GATHERED_LAYERS = 16u;
// How far below the highest layer another layer still shows, in the 0..1 height of a layer plus its weight
const float TERRAIN_HEIGHT_BLEND_DEPTH = 0.2;

struct TerrainLayerCoverage {
    uint count;
    uint layerIds[TERRAIN_BLENDED_LAYERS];
    float weights[TERRAIN_BLENDED_LAYERS]; // sum to 1
};

// The strongest layers at a terrain-local position, filtered between the four control texels around it.
// Ids cannot be interpolated, so each texel's weights are scaled by its bilinear weight and summed per layer.
TerrainLayerCoverage gatherTerrainLayers(vec2 _local) {
    vec2 sampleCoord = max(_local / u_terrainInfo[pc.terrainInfoBufferIndex].sampleSpacing, vec2(0.0));
    vec2 cell = floor(sampleCoord);
    vec2 f = sampleCoord - cell;

    uint gatheredIds[TERRAIN_GATHERED_LAYERS];
    float gatheredWeights[TERRAIN_GATHERED_LAYERS];
    uint gatheredCount = 0u;

    for (uint corner = 0u; corner < 4u; corner++) {
        uvec2 offset = uvec2(corner & 1u, corner >> 1u);
        vec2 axisWeights = mix(1.0 - f, f, vec2(offset));
        float bilinear = axisWeights.x * axisWeights.y;
        if (bilinear <= 0.0) {
            continue;
        }

        TerrainControlTexel texel = Terrain_controlTexelAt(pc.terrainInfoBufferIndex, uvec2(cell) + offset);
        for (uint k = 0u; k < TERRAIN_BLENDED_LAYERS; k++) {
            float weight = texel.weights[k] * bilinear;
            if (weight <= 0.0) {
                continue;
            }
            uint slot = 0u;
            while (slot < gatheredCount && gatheredIds[slot] != texel.layerIds[k]) {
                slot++;
            }
            if (slot == gatheredCount) {
                gatheredIds[slot] = texel.layerIds[k];
                gatheredWeights[slot] = 0.0;
                gatheredCount++;
            }
            gatheredWeights[slot] += weight;
        }
    }

    TerrainLayerCoverage coverage;
    coverage.count = min(gatheredCount, TERRAIN_BLENDED_LAYERS);
    float total = 0.0;
    for (uint i = 0u; i < coverage.count; i++) {
        uint strongest = i;
        for (uint j = i + 1u; j < gatheredCount; j++) {
            if (gatheredWeights[j] > gatheredWeights[strongest]) {
                strongest = j;
            }
        }
        coverage.layerIds[i] = gatheredIds[strongest];
        coverage.weights[i] = gatheredWeights[strongest];
        gatheredIds[strongest] = gatheredIds[i];
        gatheredWeights[strongest] = gatheredWeights[i];
        total += coverage.weights[i];
    }
    for (uint i = 0u; i < coverage.count; i++) {
        coverage.weights[i] /= max(total, 1e-5);
    }
    return coverage;
}

void main() {
    vec3 worldPos = inFragPosDepth.xyz;
    vec3 normal = computeTerrainNormal(inTerrainLocal);

    // The uv is world XZ in meters, so the tangent runs along +X and the bitangent follows the mesh
    // convention of cross(normal, tangent)
    vec3 tangent = normalize(vec3(1.0, 0.0, 0.0) - normal * normal.x);

    SurfaceInputs si;
    si.uv = worldPos.xz;
    si.worldPos = worldPos;
    si.worldNormal = normal;
    si.tangent = tangent;
    si.bitangent = cross(normal, tangent);

    TerrainLayerCoverage coverage = gatherTerrainLayers(inTerrainLocal);
    uint layerBuffer = u_terrainInfo[pc.terrainInfoBufferIndex].surfaceLayerBuffer;

    SurfaceData layers[TERRAIN_BLENDED_LAYERS];
    float layerHeights[TERRAIN_BLENDED_LAYERS];
    float highest = -1e9;
    for (uint i = 0u; i < coverage.count; i++) {
        TerrainSurfaceLayer layer = u_terrainSurfaceLayers[layerBuffer].layers[coverage.layerIds[i]];
        MaterialData mat = getMaterialData(layer.materialIndex);
        si.flags = mat.flags | MAT_FLAG_HAS_NORMALS | MAT_FLAG_HAS_TANGENTS | MAT_FLAG_HAS_BITANGENTS | MAT_FLAG_HAS_TEXCOORDS;

        layers[i] = evalMaterialSurface(layer.graphId, si, mat.graphDataOffset);
        layerHeights[i] = layers[i].height + coverage.weights[i];
        highest = max(highest, layerHeights[i]);
    }

    // Height blending: a layer shows where its height plus its painted weight comes within the blend depth of the highest
    SurfaceData surf = layers[0];
    vec3 albedo = vec3(0.0);
    vec3 blendedNormal = vec3(0.0);
    float roughness = 0.0;
    float metallic = 0.0;
    float ao = 0.0;
    float specular = 0.0;
    vec4 emission = vec4(0.0);
    float emissiveStrength = 0.0;
    float total = 0.0;
    float heaviest = -1.0;
    for (uint i = 0u; i < coverage.count; i++) {
        float blend = max(layerHeights[i] - (highest - TERRAIN_HEIGHT_BLEND_DEPTH), 0.0);
        albedo += layers[i].albedo * blend;
        blendedNormal += layers[i].normal * blend;
        roughness += layers[i].roughness * blend;
        metallic += layers[i].metallic * blend;
        ao += layers[i].ao * blend;
        specular += layers[i].specular * blend;
        emission += layers[i].emission * blend;
        emissiveStrength += layers[i].emissiveStrength * blend;
        total += blend;
        if (blend > heaviest) {
            heaviest = blend;
            surf.shadingModelId = layers[i].shadingModelId;
        }
    }
    float inverseTotal = 1.0 / max(total, 1e-5);
    surf.albedo = albedo * inverseTotal;
    surf.normal = normalize(blendedNormal);
    surf.roughness = roughness * inverseTotal;
    surf.metallic = metallic * inverseTotal;
    surf.ao = ao * inverseTotal;
    surf.specular = specular * inverseTotal;
    surf.emission = emission * inverseTotal;
    surf.emissiveStrength = emissiveStrength * inverseTotal;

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
