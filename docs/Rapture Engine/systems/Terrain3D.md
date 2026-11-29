# Terrain3D

**Source: `Engine/src/scene/instances/Terrain3D.cpp`**

The [[Scene Object]] class that places a [[Terrain Asset]] in a scene. It holds the asset handle and attaches a `TerrainComponent` (a `Ref<ATerrain>`). Only the node's position applies: the terrain's ground starts at the node and runs along +X and +Z. Rotation and scale are ignored.

Several `Terrain3D`s can be in one scene, each drawn with its own asset and origin.

### How it is drawn

`TerrainDrawList` (`Engine/src/renderer/terrain/`) walks each terrain's [[Terrain LOD Tree]] on the CPU per view and per frame in flight, and uploads the chosen patches. Every patch is the same 32x32 quad grid with no vertex buffer, so one terrain is one instanced `vkCmdDraw`. The camera's draw list lives in `DrawManager` and reaches `GBufferPass` through `RenderPassContext::cameraTerrainDrawList`. Each `CascadedShadowMap` owns its own, culled by the combined shadow frustum but picking detail from the camera position, so the shadow surface matches the drawn surface.

Shaders reach the terrain through `terrain/terrain_common.glsl`: `Terrain_heightAt` (height at a terrain-local XZ) and `Terrain_patchVertex` (one geomorphed patch vertex).

### Shading

The terrain is shaded with the material instance its asset names, a base in the terrain graph domain (`GD_TERRAIN`). Its inputs are `uv` (0..1 across the terrain), `worldPos`, `worldNormal`, `normalizedHeight` (0 at the terrain's lowest point, 1 at its highest) and `curvature`. The default is `RE_TERRAIN_MATERIAL_INSTANCE`.

### Editor

- Content browser, Add → Terrain: a flat 1 km terrain.
- Import an image (png, tga, bmp, jpg) and tick "Import as a terrain heightmap": sample spacing and the height range the image's black and white map to.
- Properties panel, Terrain section: pick the terrain asset.

### Related

[[Terrain Asset]], [[Terrain LOD Tree]], [[CascadedShadowMapping]], [[Terrain System Research]]
