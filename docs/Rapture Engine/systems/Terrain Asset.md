# Terrain Asset

**Source: `Engine/include/rapture/assets/terrains/Terrain.h`, `ATerrain.h`**

A heightfield and the surface layers painted over it, stored as a `.rterrain` file (`ASSET_TERRAIN`, magic `TERR`). Placed in a scene by [[Terrain3D]].

### Layout

`TerrainLayout` is a grid of square tiles: `tileCountX` by `tileCountZ` tiles, each `tileQuads` quads on a side, `sampleSpacing` world units between samples. A tile holds `tileQuads + 1` samples per side, so neighbouring tiles share their border samples. That keeps tile seams closed for rendering and, later, for physics.

Each tile stores its heights as 16 bit values quantised over the tile's own min/max height, so precision follows the local relief rather than the whole terrain's range.

### Surface layers and the control map

A surface layer is a material instance, an ordinary Surface material. The terrain lists up to 256 of them (`TERRAIN_MAX_SURFACE_LAYERS`), and a layer id is an index into that list.

Every height sample also has a control texel (`TerrainControlTexel`): the ids of the four strongest layers there and their weights, 8 bit each, strongest first and summing to 255. It lives in the tile next to the heights, with the same shared border samples, so `setControlTexelAtSample` writes a border sample into every tile holding it. `uploadControlChanges` uploads the tiles that changed. `Terrain::cookControlTexel` reduces any number of per layer weights to a control texel, which is what the edit stack will produce its paint through.

A new terrain is covered by its one layer. The material passed to `createFlat` and `createFromHeightmap` becomes layer 0.

### File

A fixed header, then the surface layer handles, then a tile directory (min height, max height, byte offsets of the heights and the control texels per tile), then each tile's heights followed by its control texels. The directory exists so a single tile can be read without the others, which is what tile streaming will need. Major version 2, version 1 files no longer load.

### GPU side

`TerrainGpuResources` (private, `Engine/src/assets/terrains/`) uploads per tile one `R16` height texture and two `RGBA8` control textures (layer ids, weights), a surface layer buffer (graph id and material instance per layer), and a terrain info buffer: layout, height range, the surface layer buffer, per-level morph distances and a tile table (bindless texture indices and height range per tile). Shaders find everything through the info buffer, so moving to streamed tiles changes what the table points at, not how shaders read it.

### Related

[[Terrain3D]], [[Terrain LOD Tree]]
