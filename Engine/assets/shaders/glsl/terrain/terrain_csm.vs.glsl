#version 460

#extension GL_EXT_multiview : require
#extension GL_EXT_nonuniform_qualifier : require

layout(set = 3, binding = 0) uniform sampler2D u_textures[];

#include "terrain/terrain_common.glsl"

layout(set = 0, binding = 3) uniform CascadeMatrices {
    mat4 lightViewProjection[4];
} u_cascades[];

// Must match TerrainCSMPushConstants in CascadedShadowMapping.cpp
layout(push_constant) uniform TerrainCSMPushConstants {
    uint cascadeMatricesIndex;
    uint terrainInfoBufferIndex;
    uint patchBufferIndex;
    uint padding;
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
    gl_Position = u_cascades[pc.cascadeMatricesIndex].lightViewProjection[gl_ViewIndex] * vec4(worldPos, 1.0);
}
