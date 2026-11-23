#version 460 core

#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_ray_tracing : require
#extension GL_EXT_ray_query : require

#define RAY_DATA_TEXTURE

layout(local_size_x = 16, local_size_y = 16, local_size_z = 1) in;

// Ray data output texture (set 4, binding 0)
layout(set = 4, binding = 0, rgba32f) uniform restrict writeonly image2DArray RayData;

layout(push_constant) uniform PushConstants {
    uint skyboxTextureIndex;     // Index into bindless texture array
    uint tlasIndex;              // TLAS index (if using bindless TLAS)
    uint probeOffsetHandle;       // Probe offset texture bindless index
    uint probeClassificationHandle;
    float skyIntensity;
    uint volumeSlot;
    uint probeHitSortKeyBufferIndex;
    uint probeRayHitBufferIndex;
    uint graphRangeBufferIndex;
} pc;

precision highp float;

#include "common/MaterialCommon.glsl"
#include "ddgi/ProbeCommon.glsl"
#include "ddgi/ProbeHitCommon.glsl"

// Input Uniforms / Buffers
layout(std140, set=0, binding = 5) uniform ProbeInfo {
    ProbeVolume volume;
} u_probeInfo[];

ProbeVolume u_volume;

// Ray query for intersection testing
rayQueryEXT rayQuery;

shared uint s_hitCountOfGraph[MAX_GRAPHS];

/**
 * Traces one probe ray and stores it unless its hit needs its material's graph to be shaded
 * Returns the graph that shades the hit, MAX_GRAPHS when the ray is already stored
 */
uint traceProbeRay(int probeIndex, int rayIndex, inout ProbeRayHit hit) {
    // Get the probe's grid coordinates
    ivec3 probeCoords = DDGIGetProbeCoords(probeIndex, u_volume);

    vec3 probeWorldPosition = DDGIGetProbeWorldPosition(probeCoords, u_volume, gTextureArrays[pc.probeOffsetHandle]);
    vec3 probeRayDirection = DDGIGetProbeRayDirection(rayIndex, u_volume);
    ivec3 outputCoords = ivec3(DDGIGetRayDataTexelCoords(rayIndex, probeIndex, u_volume));

    rayQueryInitializeEXT(rayQuery, topLevelAS[pc.tlasIndex], gl_RayFlagsOpaqueEXT, 0xFF,
        probeWorldPosition, 0.0, probeRayDirection, u_volume.probeMaxRayDistance);

    rayQueryProceedEXT(rayQuery);

    if (rayQueryGetIntersectionTypeEXT(rayQuery, true) != gl_RayQueryCommittedIntersectionTriangleEXT) {
        // Miss - sample skybox
        vec3 skyboxColor = textureLod(gCubemaps[pc.skyboxTextureIndex], probeRayDirection, 0.0).rgb;
        DDGIStoreProbeRayMiss(outputCoords, skyboxColor * pc.skyIntensity);
        return MAX_GRAPHS;
    }

    float hitT = rayQueryGetIntersectionTEXT(rayQuery, true);

    if (!rayQueryGetIntersectionFrontFaceEXT(rayQuery, true)) {
        // Back face hit - store negative distance
        DDGIStoreProbeRayBackfaceHit(outputCoords, hitT);
        return MAX_GRAPHS;
    }

    if (rayIndex < int(u_volume.probeStaticRayCount)) {
        DDGIStoreProbeRayFrontfaceHit(outputCoords, vec3(0.0), hitT);
        return MAX_GRAPHS;
    }

    hit.instanceCustomIndex = rayQueryGetIntersectionInstanceCustomIndexEXT(rayQuery, true);
    hit.geometryIndex = rayQueryGetIntersectionGeometryIndexEXT(rayQuery, true);
    hit.primitiveIndex = rayQueryGetIntersectionPrimitiveIndexEXT(rayQuery, true);
    hit.packedBarycentrics = packUnorm2x16(rayQueryGetIntersectionBarycentricsEXT(rayQuery, true));
    hit.hitDistance = hitT;

    uint graph = getGraphOfMaterial(getGeometryInfoOfHit(hit).materialIndex);
    if (graph == MAX_GRAPHS) {
        DDGIStoreProbeRayFrontfaceHit(outputCoords, vec3(0.0), hitT);
    }
    return graph;
}

/**
 * The position of this invocation's hit among every hit of its graph, counting the hit
 * Called by every invocation of the workgroup
 */
uint rankHitInGraph(uint graph) {
    bool counted = graph < MAX_GRAPHS;
    if (counted) {
        s_hitCountOfGraph[graph] = 0u;
    }
    barrier();

    uint rankInWorkgroup = 0u;
    if (counted) {
        rankInWorkgroup = atomicAdd(s_hitCountOfGraph[graph], 1u);
    }
    barrier();

    // one global add per graph per workgroup, its result is where this workgroup's hits of the graph start
    if (counted && rankInWorkgroup == 0u) {
        s_hitCountOfGraph[graph] = atomicAdd(gProbeHitGraphRangeBuffers[pc.graphRangeBufferIndex].hitCountOfGraph[graph],
                                             s_hitCountOfGraph[graph]);
    }
    barrier();

    return counted ? s_hitCountOfGraph[graph] + rankInWorkgroup : 0u;
}

void main() {
    u_volume = u_probeInfo[pc.volumeSlot].volume;
    // Compute the probe index for this thread (RTXGI-style)
    int rayIndex = int(gl_LocalInvocationID.y * gl_WorkGroupSize.x + gl_LocalInvocationID.x);  // index of the ray to trace for this probe
    int probePlaneIndex = int(gl_WorkGroupID.x + u_volume.gridDimensions.x * gl_WorkGroupID.y); // index of this probe within the plane of probes
    int planeIndex = int(gl_WorkGroupID.z);                                                    // index of the plane this probe is part of
    int probesPerPlane = DDGIGetProbesPerPlane(ivec3(u_volume.gridDimensions));

    int probeIndex = (planeIndex * probesPerPlane) + probePlaneIndex;

    uvec3 probeTexelCoords = DDGIGetProbeTexelCoords(probeIndex, u_volume);
    uint probeState = texelFetch(gUintTextureArrays[pc.probeClassificationHandle], ivec3(probeTexelCoords), 0).r;

    const uint PROBE_STATE_ACTIVE = 0u;
    bool skipped = u_volume.probeClassificationEnabled > 0.0 && probeState != PROBE_STATE_ACTIVE && rayIndex >= int(u_volume.probeStaticRayCount);

    ProbeRayHit hit;
    hit.instanceCustomIndex = 0u;
    hit.geometryIndex = 0u;
    hit.primitiveIndex = 0u;
    hit.packedBarycentrics = 0u;
    hit.hitDistance = 0.0;

    uint graph = MAX_GRAPHS;
    if (!skipped) {
        graph = traceProbeRay(probeIndex, rayIndex, hit);
    }

    uint ray = getProbeRayIndex(probeIndex, rayIndex, u_volume);
    ProbeHitSortKey key;
    key.graph = graph;
    key.rankInGraph = rankHitInGraph(graph);
    gProbeHitSortKeyBuffers[pc.probeHitSortKeyBufferIndex].keys[ray] = key;
    if (graph < MAX_GRAPHS) {
        gProbeRayHitBuffers[pc.probeRayHitBufferIndex].hits[ray] = hit;
    }
}
