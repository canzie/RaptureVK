# Terrain Asset

**Source: `Engine/include/rapture/assets/terrains/Terrain.h`, `ATerrain.h`**

A heightfield and the material it is shaded with, stored as a `.rterrain` file (`ASSET_TERRAIN`, magic `TERR`). Placed in a scene by [[Terrain3D]].

### Layout

`TerrainLayout` is a grid of square tiles: `tileCountX` by `tileCountZ` tiles, each `tileQuads` quads on a side, `sampleSpacing` world units between samples. A tile holds `tileQuads + 1` samples per side, so neighbouring tiles share their border samples. That keeps tile seams closed for rendering and, later, for physics.

Each tile stores its heights as 16 bit values quantised over the tile's own min/max height, so precision follows the local relief rather than the whole terrain's range.

### File

A fixed header, then a tile directory (min height, max height, byte offset per tile), then the height blocks. The directory exists so a single tile can be read without the others, which is what tile streaming will need.

### GPU side

`TerrainGpuResources` (private, `Engine/src/assets/terrains/`) uploads one `R16` texture per tile and a terrain info buffer: layout, height range, per-level morph distances and a tile table (bindless texture index and height range per tile). Shaders find everything through the info buffer, so moving to streamed tiles changes what the table points at, not how shaders read it.

### Related

[[Terrain3D]], [[Terrain LOD Tree]]
