#ifndef TERRAIN_COMMON_GLSL
#define TERRAIN_COMMON_GLSL

// Reads a terrain's heights and builds its patch vertices. Samples u_textures, which the including
// shader declares (MaterialCommon.glsl does for fragment shaders).

// Must match TERRAIN_PATCH_QUADS and TERRAIN_MAX_LOD_LEVELS in TerrainLodTree.h
const uint TERRAIN_PATCH_QUADS = 32u;
const uint TERRAIN_MAX_LOD_LEVELS = 16u;

// Must match TerrainTileGpuData in TerrainGpuResources.h
struct TerrainTile {
    uint heightTexture;
    float minHeight;
    float heightRange;
    uint controlLayerTexture;
    uint controlWeightTexture;
    uint padding0;
    uint padding1;
    uint padding2;
};

// Must match TerrainInfoGpuHeader followed by its tiles, in TerrainGpuResources.h
layout(set = 3, binding = 1) readonly buffer TerrainInfoBuffer {
    uint tileCountX;
    uint tileCountZ;
    uint tileQuads;
    uint levelCount;
    float sampleSpacing;
    float minHeight;
    float maxHeight;
    uint surfaceLayerBuffer;
    vec4 lodMorph[TERRAIN_MAX_LOD_LEVELS]; // x = morph start, y = morph end
    TerrainTile tiles[];
} u_terrainInfo[];

// Must match TerrainSurfaceLayerGpuData in TerrainGpuResources.h
struct TerrainSurfaceLayer {
    uint graphId;
    uint materialIndex;
};

layout(set = 3, binding = 1) readonly buffer TerrainSurfaceLayerBuffer {
    TerrainSurfaceLayer layers[];
} u_terrainSurfaceLayers[];

// Must match TerrainDrawList::PatchGpuData
struct TerrainPatch {
    vec2 corner;
    float size;
    uint levelAndQuadrants;
};

layout(set = 3, binding = 1) readonly buffer TerrainPatchBuffer {
    TerrainPatch patches[];
} u_terrainPatches[];

struct TerrainVertex {
    vec2 local; // terrain-local XZ
    float height; // terrain-local height
    bool drawn; // false for the quadrants a finer patch draws instead
};

vec2 Terrain_extent(uint _infoIndex) {
    return vec2(u_terrainInfo[_infoIndex].tileCountX, u_terrainInfo[_infoIndex].tileCountZ) *
           float(u_terrainInfo[_infoIndex].tileQuads) * u_terrainInfo[_infoIndex].sampleSpacing;
}

// Height at a terrain-local position, filtered between the four samples around it
float Terrain_heightAt(uint _infoIndex, vec2 _local) {
    uint tileQuads = u_terrainInfo[_infoIndex].tileQuads;
    uvec2 tileCount = uvec2(u_terrainInfo[_infoIndex].tileCountX, u_terrainInfo[_infoIndex].tileCountZ);

    vec2 sampleCoord = clamp(_local / u_terrainInfo[_infoIndex].sampleSpacing, vec2(0.0), vec2(tileCount * tileQuads));
    uvec2 tile = min(uvec2(sampleCoord / float(tileQuads)), tileCount - 1u);

    // a tile holds its border samples, so the filter never reads past the tile
    vec2 inTile = sampleCoord - vec2(tile * tileQuads);
    vec2 uv = (inTile + 0.5) / float(tileQuads + 1u);

    TerrainTile t = u_terrainInfo[_infoIndex].tiles[tile.y * tileCount.x + tile.x];
    float normalized = textureLod(u_textures[nonuniformEXT(t.heightTexture)], uv, 0.0).r;
    return t.minHeight + t.heightRange * normalized;
}

// The surface layers covering one height sample, weights sum to 1
struct TerrainControlTexel {
    uvec4 layerIds;
    vec4 weights;
};

// The control texel of one sample of the whole terrain, clamped to the terrain
TerrainControlTexel Terrain_controlTexelAt(uint _infoIndex, uvec2 _sample) {
    uint tileQuads = u_terrainInfo[_infoIndex].tileQuads;
    uvec2 tileCount = uvec2(u_terrainInfo[_infoIndex].tileCountX, u_terrainInfo[_infoIndex].tileCountZ);

    uvec2 sampleCoord = min(_sample, tileCount * tileQuads);
    uvec2 tile = min(sampleCoord / tileQuads, tileCount - 1u);
    ivec2 inTile = ivec2(sampleCoord - tile * tileQuads);

    TerrainTile t = u_terrainInfo[_infoIndex].tiles[tile.y * tileCount.x + tile.x];
    TerrainControlTexel texel;
    texel.layerIds = uvec4(round(texelFetch(u_textures[nonuniformEXT(t.controlLayerTexture)], inTile, 0) * 255.0));
    texel.weights = texelFetch(u_textures[nonuniformEXT(t.controlWeightTexture)], inTile, 0);
    return texel;
}

// Every patch is the same grid of quads drawn as a triangle list, two triangles per quad
const uvec2 TERRAIN_QUAD_CORNERS[6] = uvec2[6](uvec2(0, 0), uvec2(0, 1), uvec2(1, 1), uvec2(0, 0), uvec2(1, 1), uvec2(1, 0));

// One vertex of a patch, blended toward the next coarser grid as it nears the end of its level's range
TerrainVertex Terrain_patchVertex(uint _infoIndex, TerrainPatch _patch, uint _vertexIndex, vec3 _origin, vec3 _lodOrigin) {
    uint quad = _vertexIndex / 6u;
    uvec2 quadCoord = uvec2(quad % TERRAIN_PATCH_QUADS, quad / TERRAIN_PATCH_QUADS);
    uvec2 gridCoord = quadCoord + TERRAIN_QUAD_CORNERS[_vertexIndex % 6u];

    uint level = _patch.levelAndQuadrants & 0xFFu;
    uint quadrants = (_patch.levelAndQuadrants >> 8u) & 0xFu;
    uint halfQuads = TERRAIN_PATCH_QUADS / 2u;
    uint quadrant = (quadCoord.x >= halfQuads ? 1u : 0u) | (quadCoord.y >= halfQuads ? 2u : 0u);

    vec2 extent = Terrain_extent(_infoIndex);
    float quadSize = _patch.size / float(TERRAIN_PATCH_QUADS);
    vec2 local = _patch.corner + vec2(gridCoord) * quadSize;

    vec2 unmorphed = min(local, extent);
    float unmorphedHeight = Terrain_heightAt(_infoIndex, unmorphed);
    float distanceToLodOrigin = distance(_lodOrigin, _origin + vec3(unmorphed.x, unmorphedHeight, unmorphed.y));

    vec4 morphRange = u_terrainInfo[_infoIndex].lodMorph[level];
    float morph = clamp((distanceToLodOrigin - morphRange.x) / (morphRange.y - morphRange.x), 0.0, 1.0);

    // odd grid lines slide onto the even ones, which are the coarser level's grid
    local -= vec2(gridCoord & 1u) * quadSize * morph;
    local = min(local, extent);

    TerrainVertex vertex;
    vertex.local = local;
    vertex.height = Terrain_heightAt(_infoIndex, local);
    vertex.drawn = (quadrants & (1u << quadrant)) != 0u;
    return vertex;
}

#endif // TERRAIN_COMMON_GLSL
