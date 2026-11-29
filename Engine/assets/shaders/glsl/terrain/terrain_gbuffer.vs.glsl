#version 460

#extension GL_EXT_nonuniform_qualifier : require

#include "common/CameraCommon.glsl"

layout(set = 3, binding = 0) uniform sampler2D u_textures[];

#include "terrain/terrain_common.glsl"

layout(location = 0) out vec4 outFragPosDepth;
layout(location = 1) out vec2 outTerrainLocal;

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

void main() {
    TerrainPatch terrainPatch = u_terrainPatches[pc.patchBufferIndex].patches[gl_InstanceIndex];
    TerrainVertex vertex = Terrain_patchVertex(pc.terrainInfoBufferIndex, terrainPatch, uint(gl_VertexIndex), pc.origin.xyz, pc.lodOrigin.xyz);

    if (!vertex.drawn) {
        gl_Position = vec4(0.0);
        return;
    }

    vec3 worldPos = pc.origin.xyz + vec3(vertex.local.x, vertex.height, vertex.local.y);

    CameraGPUData cam = u_cameraSSBO[pc.cameraSSBOIndex].cameras[pc.cameraSlotIndex];
    vec4 viewPos = cam.view * vec4(worldPos, 1.0);
    gl_Position = cam.proj * viewPos;

    outFragPosDepth = vec4(worldPos, -viewPos.z);
    outTerrainLocal = vertex.local;
}
