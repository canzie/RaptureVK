// Probe ray hits: the scene geometry a probe ray reaches, and the buffers that group the hits by base material graph

#ifndef DDGI_PROBE_HIT_COMMON_GLSL
#define DDGI_PROBE_HIT_COMMON_GLSL

// Added constant to represent an invalid index/offset (all bits set)
const uint UINT32_MAX = 0xFFFFFFFFu;

// Previous probe data (bindless textures in set 3)
layout(set = 3, binding = 0) uniform sampler2D gTextures[];
layout(set = 3, binding = 0) uniform samplerCube gCubemaps[];
layout(set = 3, binding = 0) uniform sampler2DArray gTextureArrays[];
layout(set = 3, binding = 0) uniform usampler2DArray gUintTextureArrays[];

layout(set = 3, binding = 2) uniform accelerationStructureEXT topLevelAS[];

// includes index and vertex buffers, the meshinfo contains the offsets into these buffers
layout(set = 3, binding = 1) readonly buffer gBindlessBuffers {
    uint data[];
} gBuffers[];

// Per-instance geometry info, mirror of RtInstanceInfo (RtInstanceData.h)
struct MeshInfo {
    uint firstGeometry; // where this instance's runs start in the geometry info buffer

    uint iboIndex; // index of the buffer in the bindless buffers array
    uint vboIndex; // index of the buffer in the bindless buffers array

    mat4 modelMatrix;

    uint     positionAttributeOffsetBytes; // Offset of position *within* the stride
    uint     texCoordAttributeOffsetBytes;
    uint     normalAttributeOffsetBytes;
    uint     tangentAttributeOffsetBytes;


    uint     vertexStrideBytes;            // Stride of the vertex buffer in bytes
    uint     indexType;                    // VkIndexType, matched by INDEX_TYPE_UINT16 and INDEX_TYPE_UINT32

};

const uint INDEX_TYPE_UINT16 = 0u;
const uint INDEX_TYPE_UINT32 = 1u;

// Scene info buffer
layout(std430, set=3, binding = 9) readonly buffer SceneInfo {
    MeshInfo MeshInfos[];
} u_sceneInfo;

// One run of a mesh, mirror of RtGeometryInfo (RtInstanceData.h). A mesh is cut into a run per
// material, so the geometry index of a hit says which of them was hit.
struct GeometryInfo {
    uint materialIndex; // bindless index into the material header SSBO
    uint firstIndex;    // where the run starts in its mesh's index data
};

layout(std430, set=3, binding = 10) readonly buffer GeometryInfoBuffer {
    GeometryInfo Geometries[];
} u_geometryInfo;

// Mirror of MAX_GRAPHS (SurfaceGraphManager.h)
const uint MAX_GRAPHS = 4096u;

const uint PROBE_HIT_SHADING_GROUP_SIZE = 64u;

// Where a probe ray's hit goes among the hits of its graph, written for every ray
struct ProbeHitSortKey {
    uint graph;       // MAX_GRAPHS when the trace already stored the ray
    uint rankInGraph; // position among the hits of the same graph
};

layout(std430, set = 3, binding = 1) buffer ProbeHitSortKeyBuffer {
    ProbeHitSortKey keys[];
} gProbeHitSortKeyBuffers[];

// A probe ray hit waiting for its base material's graph to shade it, written only for those rays
struct ProbeRayHit {
    uint instanceCustomIndex;
    uint geometryIndex;
    uint primitiveIndex;
    uint packedBarycentrics;
    float hitDistance;
};

layout(std430, set = 3, binding = 1) buffer ProbeRayHitBuffer {
    ProbeRayHit hits[];
} gProbeRayHitBuffers[];

layout(std430, set = 3, binding = 1) buffer ProbeHitGraphRangeBuffer {
    uint hitCountOfGraph[MAX_GRAPHS];
    uint firstHitOfGraph[MAX_GRAPHS];
} gProbeHitGraphRangeBuffers[];

// The ray index of every hit, grouped by graph
layout(std430, set = 3, binding = 1) buffer ProbeHitRayListBuffer {
    uint rayOfHit[];
} gProbeHitRayListBuffers[];

// One VkDispatchIndirectCommand per graph
layout(std430, set = 3, binding = 1) buffer ProbeHitShadingDispatchBuffer {
    uint workGroupCounts[];
} gProbeHitShadingDispatchBuffers[];

GeometryInfo getGeometryInfoOfHit(ProbeRayHit hit) {
    MeshInfo meshInfo = u_sceneInfo.MeshInfos[hit.instanceCustomIndex];
    return u_geometryInfo.Geometries[meshInfo.firstGeometry + hit.geometryIndex];
}

/**
 * The graph of a material, MAX_GRAPHS when it has none
 */
uint getGraphOfMaterial(uint materialIndex) {
    uint graphId = getMaterialData(materialIndex).graphId;
    return graphId < MAX_GRAPHS ? graphId : MAX_GRAPHS;
}

uint getProbeRayIndex(int probeIndex, int rayIndex, ProbeVolume volume) {
    return uint(probeIndex * volume.probeNumRays + rayIndex);
}

// A vertex's attributes in object space
struct VertexAttributes {
    vec3 position;
    vec2 texCoord;
    vec3 normal;
    vec4 tangent;
};

// Interpolated hit geometry in world space (distinct from MaterialCommon's shading SurfaceData)
struct HitSurface {
    vec3 position;
    vec2 texCoord;
    vec3 normal;
    vec4 tangent;
    vec3 bitangent;
};

/**
 * Fetches triangle indices from the index buffer
 */
uvec3 fetchTriangleIndices(uint primitiveID, uint firstIndex, MeshInfo meshInfo) {
    // the acceleration structure counts primitives from the start of the run that was hit
    uint baseIndex = firstIndex + primitiveID * 3;
    uvec3 indices;
    
    if (meshInfo.indexType == INDEX_TYPE_UINT32) {
        uint indexOffset = baseIndex * 4; // 4 bytes per uint
        indices.x = gBuffers[meshInfo.iboIndex].data[indexOffset / 4];
        indices.y = gBuffers[meshInfo.iboIndex].data[(indexOffset + 4) / 4];
        indices.z = gBuffers[meshInfo.iboIndex].data[(indexOffset + 8) / 4];
    } else {
        uint indexOffset = baseIndex * 2; // 2 bytes per ushort

        // First two uint16_t may straddle a 4-byte boundary
        uint lo = gBuffers[meshInfo.iboIndex].data[indexOffset / 4];
        uint hi = gBuffers[meshInfo.iboIndex].data[indexOffset / 4 + 1];
        uint shift = (indexOffset % 4) * 8; // 0 (aligned) or 16 (misaligned)

        uint pair;
        if (shift == 0) {
            pair = lo;
        } else {
            pair = (lo >> shift) | (hi << (32 - shift));
        }
        indices.x = pair & 0xFFFF;
        indices.y = (pair >> 16) & 0xFFFF;

        // Third uint16_t at indexOffset + 4
        uint tailOff = indexOffset + 4;
        indices.z = (gBuffers[meshInfo.iboIndex].data[tailOff / 4] >> ((tailOff % 4) * 8)) & 0xFFFF;
    }
    
    return indices;
}

/**
 * Fetches the object space attributes of a single vertex
 */
VertexAttributes fetchVertexAttributes(uint vertexIndex, MeshInfo meshInfo) {
    VertexAttributes attrs;
    uint vertexOffset = vertexIndex * meshInfo.vertexStrideBytes;

    // === Position (required) ===
    attrs.position = vec3(0.0);
    if(meshInfo.positionAttributeOffsetBytes != UINT32_MAX) {
        uint posOffset = vertexOffset + meshInfo.positionAttributeOffsetBytes;
        attrs.position = vec3(
            uintBitsToFloat(gBuffers[meshInfo.vboIndex].data[posOffset / 4]),
            uintBitsToFloat(gBuffers[meshInfo.vboIndex].data[(posOffset + 4) / 4]),
            uintBitsToFloat(gBuffers[meshInfo.vboIndex].data[(posOffset + 8) / 4])
        );
    }

    // === Texture coordinates (optional) ===
    attrs.texCoord = vec2(0.0);
    if(meshInfo.texCoordAttributeOffsetBytes != UINT32_MAX) {
        uint texOffset = vertexOffset + meshInfo.texCoordAttributeOffsetBytes;
        attrs.texCoord = vec2(
            uintBitsToFloat(gBuffers[meshInfo.vboIndex].data[texOffset / 4]),
            uintBitsToFloat(gBuffers[meshInfo.vboIndex].data[(texOffset + 4) / 4])
        );
    }

    // === Normal (optional but preferred) ===
    attrs.normal = vec3(0.0, 0.0, 1.0);
    if(meshInfo.normalAttributeOffsetBytes != UINT32_MAX) {
        uint normalOffset = vertexOffset + meshInfo.normalAttributeOffsetBytes;
        attrs.normal = vec3(
            uintBitsToFloat(gBuffers[meshInfo.vboIndex].data[normalOffset / 4]),
            uintBitsToFloat(gBuffers[meshInfo.vboIndex].data[(normalOffset + 4) / 4]),
            uintBitsToFloat(gBuffers[meshInfo.vboIndex].data[(normalOffset + 8) / 4])
        );
    }

    // === Tangent (optional) ===
    attrs.tangent = vec4(1.0, 0.0, 0.0, 1.0);
    if(meshInfo.tangentAttributeOffsetBytes != UINT32_MAX) {
        uint tangentOffset = vertexOffset + meshInfo.tangentAttributeOffsetBytes;
        attrs.tangent = vec4(
            uintBitsToFloat(gBuffers[meshInfo.vboIndex].data[tangentOffset / 4]),
            uintBitsToFloat(gBuffers[meshInfo.vboIndex].data[(tangentOffset + 4) / 4]),
            uintBitsToFloat(gBuffers[meshInfo.vboIndex].data[(tangentOffset + 8) / 4]),
            uintBitsToFloat(gBuffers[meshInfo.vboIndex].data[(tangentOffset + 12) / 4])
        );
    }

    return attrs;
}

/**
 * Interpolates object space vertex attributes using barycentric coordinates, then moves them to world space
 */
HitSurface interpolateVertexAttributes(VertexAttributes v0, VertexAttributes v1, VertexAttributes v2, vec2 barycentrics,
                                       MeshInfo meshInfo) {
    vec3 weights = vec3(1.0 - barycentrics.x - barycentrics.y, barycentrics.x, barycentrics.y);

    vec3 position = v0.position * weights.x + v1.position * weights.y + v2.position * weights.z;
    vec3 normal = v0.normal * weights.x + v1.normal * weights.y + v2.normal * weights.z;
    vec4 tangent = v0.tangent * weights.x + v1.tangent * weights.y + v2.tangent * weights.z;

    HitSurface surface;
    surface.position = (meshInfo.modelMatrix * vec4(position, 1.0)).xyz;
    surface.texCoord = v0.texCoord * weights.x + v1.texCoord * weights.y + v2.texCoord * weights.z;
    surface.normal = normalize(mat3(meshInfo.modelMatrix) * normal);

    // Re-orthogonalize tangent with respect to normal (in world space)
    vec3 worldTangent = mat3(meshInfo.modelMatrix) * tangent.xyz;
    vec3 T = normalize(worldTangent - dot(worldTangent, surface.normal) * surface.normal);
    surface.tangent = vec4(T, tangent.w);

    // Calculate bitangent with proper handedness
    surface.bitangent = normalize(cross(surface.normal, T) * tangent.w);

    return surface;
}

/**
 * Gets complete surface data for a ray hit
 */
HitSurface getSurfaceDataForHit(uint primitiveID, uint firstIndex, vec2 barycentrics, MeshInfo meshInfo) {
    // Fetch triangle indices
    uvec3 indices = fetchTriangleIndices(primitiveID, firstIndex, meshInfo);
    
    // Fetch vertex data for all 3 vertices
    VertexAttributes v0 = fetchVertexAttributes(indices.x, meshInfo);
    VertexAttributes v1 = fetchVertexAttributes(indices.y, meshInfo);
    VertexAttributes v2 = fetchVertexAttributes(indices.z, meshInfo);
    
    // Interpolate attributes
    return interpolateVertexAttributes(v0, v1, v2, barycentrics, meshInfo);
}

#endif // DDGI_PROBE_HIT_COMMON_GLSL
