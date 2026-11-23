#version 460 core

// Groups the probe ray hits by graph, so every graph shades only its own hits.
// DDGI_PROBE_HIT_RANGES: where each graph's hits start, and the size of each graph's shading dispatch
// DDGI_PROBE_HIT_SCATTER: every hit's ray written into its graph's range

#extension GL_GOOGLE_include_directive : enable
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_ray_tracing : require
#extension GL_EXT_ray_query : require

#ifdef DDGI_PROBE_HIT_RANGES
const uint RANGE_GROUP_SIZE = 1024u;
layout(local_size_x = 1024, local_size_y = 1, local_size_z = 1) in;
#else
layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;
#endif

layout(push_constant) uniform PushConstants {
    uint probeHitSortKeyBufferIndex;
    uint graphRangeBufferIndex;
    uint rayListBufferIndex;
    uint shadingDispatchBufferIndex;
    uint rayCount;
} pc;

#include "common/MaterialCommon.glsl"
#include "ddgi/ProbeCommon.glsl"
#include "ddgi/ProbeHitCommon.glsl"

#ifdef DDGI_PROBE_HIT_RANGES
const uint GRAPHS_PER_INVOCATION = MAX_GRAPHS / RANGE_GROUP_SIZE;

shared uint s_hitCountOfInvocation[RANGE_GROUP_SIZE];

void main() {
    uint invocation = gl_LocalInvocationID.x;
    uint firstGraph = invocation * GRAPHS_PER_INVOCATION;

    uint firstHitWithinInvocation[GRAPHS_PER_INVOCATION];
    uint invocationHitCount = 0u;
    for (uint i = 0u; i < GRAPHS_PER_INVOCATION; ++i) {
        firstHitWithinInvocation[i] = invocationHitCount;
        invocationHitCount += gProbeHitGraphRangeBuffers[pc.graphRangeBufferIndex].hitCountOfGraph[firstGraph + i];
    }

    s_hitCountOfInvocation[invocation] = invocationHitCount;
    barrier();
    for (uint stride = 1u; stride < RANGE_GROUP_SIZE; stride <<= 1u) {
        uint added = invocation >= stride ? s_hitCountOfInvocation[invocation - stride] : 0u;
        barrier();
        s_hitCountOfInvocation[invocation] += added;
        barrier();
    }
    uint firstHitOfInvocation = s_hitCountOfInvocation[invocation] - invocationHitCount;

    for (uint i = 0u; i < GRAPHS_PER_INVOCATION; ++i) {
        uint graph = firstGraph + i;
        uint hitCount = gProbeHitGraphRangeBuffers[pc.graphRangeBufferIndex].hitCountOfGraph[graph];
        gProbeHitGraphRangeBuffers[pc.graphRangeBufferIndex].firstHitOfGraph[graph] = firstHitOfInvocation + firstHitWithinInvocation[i];
        gProbeHitShadingDispatchBuffers[pc.shadingDispatchBufferIndex].workGroupCounts[graph * 3u] =
            (hitCount + PROBE_HIT_SHADING_GROUP_SIZE - 1u) / PROBE_HIT_SHADING_GROUP_SIZE;
        gProbeHitShadingDispatchBuffers[pc.shadingDispatchBufferIndex].workGroupCounts[graph * 3u + 1u] = 1u;
        gProbeHitShadingDispatchBuffers[pc.shadingDispatchBufferIndex].workGroupCounts[graph * 3u + 2u] = 1u;
    }
}
#endif // DDGI_PROBE_HIT_RANGES

#ifdef DDGI_PROBE_HIT_SCATTER
void main() {
    uint ray = gl_GlobalInvocationID.x;
    if (ray >= pc.rayCount) {
        return;
    }

    ProbeHitSortKey key = gProbeHitSortKeyBuffers[pc.probeHitSortKeyBufferIndex].keys[ray];
    if (key.graph >= MAX_GRAPHS) {
        return;
    }

    uint listIndex = gProbeHitGraphRangeBuffers[pc.graphRangeBufferIndex].firstHitOfGraph[key.graph] + key.rankInGraph;
    gProbeHitRayListBuffers[pc.rayListBufferIndex].rayOfHit[listIndex] = ray;
}
#endif // DDGI_PROBE_HIT_SCATTER
