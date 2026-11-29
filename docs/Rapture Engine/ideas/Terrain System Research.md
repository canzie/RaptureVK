# Terrain System Research

Gathered 2026-11-29 before turning [[Terrain3D]] from a parked prototype into a usable system: renderer, heightmap data, layered terrain materials and editor authoring tools. Caves and overhangs are out of scope for the terrain itself, the foundation is a heightfield and anything it cannot represent is user placed geometry.

## What the parked implementation is

A GPU driven chunk window around the camera. A compute pass rebuilds a fixed square grid of chunks every frame, sampling the height textures to get each chunk's vertical bounds, and a cull pass frustum tests them and writes one indirect draw list per LOD. Chunks have no vertex buffer, the vertex shader turns the vertex index into a grid position and samples height. Four LODs (129, 65, 33, 17 vertices per edge) picked by distance from the camera.

The height comes from three noise textures (continentalness, erosion, peaks and valleys) remapped through baked spline curves, the Minecraft style multi-noise approach. A single heightmap mode exists in the shaders and the generator but nothing in [[Terrain3D]] reaches it.

Shading is one material in the terrain graph domain, with height, curvature, LOD and the three noise fields as graph inputs. The fragment shader recomputes the normal and curvature from four height taps per pixel, each tap being the full noise and spline evaluation.

Missing or broken, beyond what [[Terrain3D]] already lists:
- No LOD stitching. The chunk struct has a neighbour LOD field that nothing ever writes, so every boundary between two LODs is a T-junction crack. Likely the "random black triangles" in the old TODO.
- The chunk compute runs in its own command buffer and queue submit every frame, outside the frame's pass structure.
- Terrain is not in the TLAS, so DDGI and anything ray traced does not see it, although the terrain domain already generates a diffuse pass.
- The CSM terrain path allocates its cull buffers lazily inside per-frame recording.
- Height is not data. It is regenerated from noise on construction and the scene stores only grid settings, so nothing can be sculpted, painted or saved.
- No layers, splat weights or per-layer textures, and no editor tools at all.

## Resources

### Frostbite

- **Johan Andersson, "Terrain Rendering in Frostbite Using Procedural Shader Splatting", SIGGRAPH 2007 course.** Frostbite 1. Artists write a shader per terrain material with arbitrary texture compositing, and the terrain splats those shaders by procedural masks (slope, height, painted). The origin of the material model most engines still use. https://www.advances.realtimerendering.com/s2007/Andersson-TerrainRendering(Siggraph07)-CourseNotes.pdf
- **Mattias Widmark, "Terrain in Battlefield 3: A Modern, Complete and Scalable System", GDC 2012.** Frostbite 2. Shader splatting did not scale with view distance and was slow, so the splatted result is cached into a procedural virtual texture. Also covers the terrain's data layers (splat masks, colour maps, physics materials, destruction depth) and automatic decoration placement from masks. The most complete "whole system" talk on the list. https://media.contentapi.ea.com/content/dam/eacom/frostbite/files/gdc12-terrain-in-battlefield3.pdf
- **Frostbite, "Adaptive Terrain Tessellation".** Turned up in the same search, not read yet. https://media.contentapi.ea.com/content/dam/eacom/frostbite/files/adaptive-terrain-tessellation.pdf

### Decima (Guerrilla)

No terrain rendering talk from Guerrilla turned up. What exists is adjacent:
- **Jaap van Muijden, "GPU-Based Run-Time Procedural Placement in Horizon Zero Dawn", GDC 2017.** All vegetation is placed at runtime on the GPU from a stack of 2D world maps, streamed in sections, generated and then paintable, about 32 bits per square metre. "Ecotopes" bundle an environment's assets, distribution and colourisation. Deterministic and locally stable. This is the scatter layer a terrain system grows into, and it says a lot about which maps a terrain should own. https://www.guerrilla-games.com/read/gpu-based-procedural-placement-in-horizon-zero-dawn
- **James McLaren, "Adventures with Deferred Texturing in Horizon Forbidden West", GDC 2022.** Foliage and alpha tested geometry, not terrain, but relevant once scattered vegetation lands on the terrain. https://www.guerrilla-games.com/read/adventures-with-deferred-texturing-in-horizon-forbidden-west
- The Horizon Zero Dawn Remastered blog says the remaster replaced all terrain materials with the Forbidden West library, so a terrain material system exists there, it is just not presented anywhere public. https://blog.playstation.com/2024/10/17/horizon-zero-dawn-remastered-a-deep-dive-into-its-enhancements/

### RAGE (Rockstar)

No terrain talk found. The one public rendering talk is Fabian Bauer's "Creating the Atmospheric World of Red Dead Redemption 2" (SIGGRAPH 2019 Advances), which is clouds, fog and atmosphere, so it belongs to the volumetrics track, not this one. https://advances.realtimerendering.com/s2019/index.htm

### Ubisoft

- **Jeremy Moore, "Terrain Rendering in Far Cry 5", GDC 2018.** GPU compute pipeline for LOD selection, culling, stitching and rendering of the heightfield. The same shape as the parked implementation, done fully, including the stitching it lacks. https://gdcvault.com/play/1025480/Terrain-Rendering-in-Far-Cry
- **Etienne Carrier, "Procedural World Generation of Far Cry 5", GDC 2018.** The authoring side: Houdini driven terrain and biome tools. https://gdcvault.com/play/1025557/Procedural-World-Generation-of-Far
- **"The Challenges of Rendering an Open World in Far Cry 5", SIGGRAPH 2018 Advances.** https://www.advances.realtimerendering.com/s2018/The%20Challenges%20of%20Rendering%20an%20Open%20World%20in%20Far%20Cry%205%20(With%20Notes).pdf
- **Ka Chen, "Adaptive Virtual Texture Rendering in Far Cry 4", GDC 2015.** Terrain virtual texturing with adaptive resolution near the camera. https://gdcvault.com/play/1021760/
- **Werle and Martinez, "Ghost Recon Wildlands: Terrain Tools and Technology", GDC 2017.** A Houdini heightmap pipeline that only one person could maintain, replaced by a custom terrain editor (terraform, carve roads, preserve UVs). Terrain materials come from procedural sets driven by slope, height, flow, density and curvature, which is almost exactly the input set the terrain graph domain already has. https://gdcvault.com/play/1024029/ and the 80.lv write-up https://80.lv/articles/landscape-and-material-pipeline-of-ghost-recon-wildlands/

### Others

- **Christian Nilsendahl, "A Landscape Engine for a New Generation of Open World Games", SIGGRAPH 2015 Talks.** Avalanche, Just Cause 3. Fast authoring of very large landscapes, runtime detail added from materials, roads and vegetation in a compile pipeline. https://history.siggraph.org/wp-content/uploads/2022/10/2015-Talks-Nilsendahl_A-Landscape-Engine-for-A-New-Generation-of-Open-World-Games.pdf
- **Activision, "Large Scale Terrain Rendering", SIGGRAPH 2023 Advances.** Not read yet. https://advances.realtimerendering.com/s2023/Etienne%28ATVI%29-Large%20Scale%20Terrain%20Rendering%20with%20notes%20%28Advances%202023%29.pdf
- **Concurrent binary trees.** Dupuy 2020 (crack free 54 km terrain fully on the GPU in Unity), the Unity terrain talk at SIGGRAPH 2021 Advances, and Benyoub and Dupuy 2024 (Intel, generalised to arbitrary base meshes, code at AnisB/large_cbt). Adaptive bisection tessellation instead of fixed chunk LODs. https://www.advances.realtimerendering.com/s2021/Siggraph21%20Terrain%20Tessellation.pdf and https://arxiv.org/abs/2407.02215

### Added 2026-11-29, second pass

- **Marcin Gollent, "Landscape Creation and Rendering in REDengine 3", GDC 2014.** Witcher 3. Clipmap held in a texture array, organised into regions. The Novigrad test used 46x46 tiles of 512², a 1024² window and 5 clipmap levels, aiming at more than 16384² resolution and under 0.5 m vertex spacing. The public slide copy cuts off before the material section, so how they blend layers is not confirmed. https://www.gdcvault.com/play/1020394/Landscape-Creation-and-Rendering-in
- **"Photogrammetry and Star Wars Battlefront", GDC 2016.** Only known second hand through a Polycount thread, which says they adjusted mesh normals and tangents to match the terrain where rocks meet it. Not read. https://gdcvault.com/play/1023272/Photogrammetry-and-Star-Wars-Battlefront
- **Metro Exodus, GTC 2019.** Ray marches the terrain heightmap inside the ray generation shader, then shortens the hardware ray to the terrain hit. https://developer.download.nvidia.com/video/gputechconf/gtc/2019/presentation/s9985-exploring-ray-traced-future-in-metro-exodus.pdf
- **NVIDIA RTX best practices.** Split a BLAS when its world AABB is mostly empty, which matters for tall thin terrain tiles. https://developer.nvidia.com/blog/best-practices-for-using-nvidia-rtx-ray-tracing-updated/

## Design direction

Target is a very large world, tens of kilometres per side, without virtual texturing yet but shaped so it slots in later.

### World layout and streaming

The world is a grid of fixed size tiles (512 m is a reasonable starting size). Each tile holds its height samples, its control map (surface layer ids and weights, below), and a hole mask. Tiles are the streaming unit inside one terrain asset, not assets of their own. Adjacent tiles share their border row and column, so a 512 m tile at 1 m spacing is 513² samples, which also keeps the physics seams closed.

On the GPU the resident tiles live in a physical atlas (a texture array of fixed size pages) addressed through an indirection texture covering the whole world: world XZ goes to a tile, the tile goes to a page and a mip. Distant tiles are only resident at coarse mips. Residency is decided by distance, which the quadtree already knows, so there is no feedback pass and nothing is rendered into pages. This is tile streaming, not virtual texturing: height and control data are unique per texel, so a large world cannot keep them all in memory and has to stream them either way.

Every shader that needs the terrain (gbuffer, shadows, ray hit shading, meshes blending into it, scatter later) goes through one GLSL include that answers height, normal and control data at a world XZ. Nothing outside it knows about tiles or pages.

Each tile also carries a min/max height pyramid, which is what culling and LOD selection read, so chunk bounds stop being resampled from the height texture every frame.

### Mesh and LOD

Keep what the parked version already gets right: no vertex buffers, the vertex shader builds the grid from the vertex index, culling and LOD selection in compute, indirect draws. Replace the camera-centred fixed window with a quadtree over the world, walked on the GPU each frame, with nodes selected by distance and screen error against the min/max pyramid. Seams are closed by morphing vertices toward the coarser neighbour's grid near a LOD boundary (CDLOD style geomorphing), which needs no neighbour information and removes the cracks the current version has.

Positions are computed relative to the camera so precision does not degrade with distance from the origin. Physics is the harder constraint, below.

### Materials and surface layers

"Layer" means two unrelated things in terrain work: a surface type that gets painted (grass, rock), and an entry in the edit stack that builds the terrain (below). Here they are **surface layers** and **edit layers**.

Two separate things, often lumped together:

**A surface layer** is a surface type: grass, mud, rock, snow. It is data, not shader code: a texture set (albedo, normal, packed roughness/AO/height), tiling, a height blend contrast, a triplanar flag for steep layers, and a physics material. All surface layers share one evaluation function, so a terrain can have dozens of them and the pipeline count does not change. Their textures are just bindless handles in a surface layer buffer. Surface layers live inside the terrain asset, they are not assets. What is reusable across terrains is the textures, which already are assets.

**The terrain material** is the terrain domain graph. Its job is composition: which surface layers appear where. Painted weights come in through the control map, and procedural rules (slope, height, curvature, flow, noise) add to or replace them, the Ghost Recon Wildlands "procedural sets" idea. It also adds global variation on top: tint, macro colour, distance blending. The graph outputs a surface the same way a surface domain graph does.

The control map stores the strongest four layers per texel: four 8 bit ids and three 8 bit weights (the fourth is the remainder), 8 bytes per texel. The editor paints full per-layer weight maps as authoring data and cooks them down to the top four on save. Blending between the four uses each layer's height texture so rock pokes through sand instead of crossfading.

**Rule that keeps virtual texturing possible:** the terrain material may only depend on world position and the terrain data, never on the view. Then its result for a texel is the same no matter who looks at it, so later it can run once into a virtual texture page and the gbuffer pass just samples the page. The current domain's `chunkLod` input breaks this rule and goes. Triplanar layers are the exception that cannot be cached in a top-down page, so they keep evaluating per pixel, which is fine because steep faces are where rock meshes take over anyway.

### Ray tracing

The terrain goes into the TLAS as triangle BLASes, one per resident tile, built from the height data in a compute pass that writes a position-only vertex buffer, at a coarser spacing than the raster mesh (around 2 m near, coarser per distance band). Rebuilt when a tile's residency mip changes or it is edited. Tall tiles get split vertically if their AABB is mostly empty.

Hit shading does not need vertex attributes. The hit position is enough to look up everything through the terrain include, so a terrain hit evaluates the terrain material's diffuse pass at that XZ with a coarse mip bias. DDGI already registers material pipeline kinds per domain (`GD_SURFACE` + `GP_DIFFUSE`), terrain registers the `GD_TERRAIN` one next to it, and its hits sort and shade like any other base.

The traced surface is coarser than the drawn one. For diffuse GI that only matters at contact, handled with the ray origin bias already in use. Ray traced shadows on the terrain would need the near BLAS to match the raster LOD, so terrain keeps casting through cascaded shadows until then.

Beyond the furthest BLAS band, the Metro Exodus approach covers the far field: march the coarse height mips in the trace shader and clamp the hardware ray to that hit.

Today the terrain is invisible to DDGI, so probes under and around it see sky. Putting it in the TLAS fixes outdoor GI by itself.

### Meshes blending into the terrain

Three pieces, all built on the terrain include being usable from any surface shader:

- **Material blend.** Surface domain graph nodes for terrain height delta (mesh world Y minus terrain height at its XZ) and terrain surface (the terrain material at that XZ). A rock graph lerps from its own surface to the terrain's by height delta and up-facing normal, so the bottom of the rock takes on the ground it sits in. Without virtual texturing this re-evaluates the terrain material per pixel, which is acceptable for the subset of meshes that opt in. With virtual texturing it would become a page sample.
- **Normal blend.** In the same band, blend the mesh normal toward the terrain normal so lighting is continuous across the seam. The colour blend alone still shows a lighting crease.
- **Editor conforming.** Tools that work the other way: flatten or lower terrain under a selected mesh's footprint, and paint a layer around its base. Scatter placement later reads the same footprints to keep grass out from under rocks.

### Physics

Jolt has a heightfield shape (`HeightFieldShape`). What it does, from the vendored header:
- Static only, never a dynamic body.
- A square grid of `mSampleCount²` samples, with offset and scale mapping it to world space. The sub-shape id packs X and Y into 14 bits each, so one shape is at most 16384 samples per side. A very large world is many shapes regardless.
- Heights are compressed per block relative to the block's min/max, 1 to 16 bits per sample, with a helper that picks the bit count for a maximum error.
- One material index per quad, up to 256 materials per shape, which is where the terrain layer's physics material goes (footsteps, friction, dust).
- Holes: a sample set to `cNoCollisionValue` has no collision. This is what user-made cave entrances need, so the hole mask feeds both rendering and physics.
- Runtime edits: `SetHeights` and `SetMaterials` update a block in place but race with queries running at the same time. The safe path is `Clone`, edit the clone, then `BodyInterface::SetShape`.

So physics gets one static body per tile, streamed in around the things that need collision rather than around the camera. Tile assets keep their heights readable on the CPU for this. Sculpting runs on the GPU, so edits read the dirty rect back without blocking (`submitGpuWait`, never a fence wait on a job) and push it through clone and swap.

Jolt here is built without double precision (`DOUBLE_PRECISION=OFF` in the build cache). Single-precision physics is comfortable within roughly ten kilometres of the origin, so a world of tens of kilometres needs either `JPH_DOUBLE_PRECISION` or origin rebasing for physics.

### Editor tools

- Import heightmaps (16 bit PNG, R32 raw, EXR) from World Machine, Gaea or real elevation data, split into tiles.
- Sculpt: raise, lower, smooth, flatten, ramp, noise, stamp (heightmap brush).
- Paint layers and holes.
- Procedural rules authored in the terrain material graph, previewed live.
- Erosion (hydraulic and thermal) as a GPU tool over a region.
- Conform tools for meshes (above).
- Tile management: add, remove, see residency.
- Undo by snapshotting the touched tile rects before a stroke.

Brushes are compute dispatches that write into a full-precision working copy of the touched tiles, cooked to their stored format on save.

### Destructible and editable terrain

A heightfield can be edited at runtime, but only up and down. That covers craters, mining downward, raising and flattening. Valheim works at this level: its digging lowers the ground and cannot make tunnels. Battlefield 3's terrain data has a destruction depth mask for the same kind of crater. Anything with a ceiling (tunnels, overhangs, a mountain hollowed out) is outside what a heightfield can represent.

These are four separate mechanisms, each opt-in, not a stack:

**Runtime height edits.** The runtime edit layer on top of the edit stack (below). Never written into the asset, it is save game or network state. Since the raster mesh is built from the height texture, an edit costs a texture write for rendering, a clone and swap of the tile's Jolt shape, and a refit of the tile's BLAS (an edit keeps the triangle topology, so the BLAS can be updated instead of rebuilt, with an occasional full rebuild after large changes). Cheap enough for player mining.

**Holes.** The hole mask turns a patch of heightfield off for rendering and physics together. It is the seam between the heightfield and anything that replaces it locally.

**Volume regions.** Separate placed objects in the scene, not edit layers, because they are 3D and the edit stack is 2D. The hole they cut is applied as a mask at runtime, not baked into the terrain. A placed region where the ground is a sparse signed distance field instead of a height. It is seeded from the heightfield it covers so the edges line up, the heightfield is holed underneath it, and it is meshed per chunk (surface nets or dual contouring) into ordinary meshes: they draw, go into the TLAS, and become static Jolt mesh shapes, all rebuilt per chunk on edit. Its material ids are the same surface layers, projected triplanar since a volume has no UVs. A cave system, a mineable mountain, or the whole world if the game is a digging game, all the same feature at different sizes. Deep Rock Galactic, Astroneer, Enshrouded and No Man's Sky are games built on this kind of terrain.

**Scripted destruction.** A mountain blowing up is authored, not simulated: a fractured or pre-broken mesh set, a height stamp (or volume edit) applied at the moment it happens, and effects. It uses the same edit paths as above, triggered by script instead of a player.

What this asks of the base design now. Edits are layered over cooked data rather than destructive. The hole mask is shared by rendering, physics and ray tracing. The terrain include answers "is this XZ holed" so other systems defer to whatever fills the hole. Surface layers are usable outside the heightfield (meshes, volumes) with triplanar projection.

### Virtual texturing

What it consists of:
- **Page table**: an indirection texture with a mip chain, mapping a virtual texel to a page in the cache, or to the nearest coarser page that is resident.
- **Physical cache**: a fixed set of texture pages (one atlas per channel, block compressed), each with a border so filtering never reads a neighbour page.
- **Feedback**: shaders that sample the virtual texture also record which pages and mips they wanted, at low resolution. The CPU or a compute pass turns that into requests and evictions (least recently used).
- **Producers**: what fills a requested page. For streamed textures it is a disk read. For terrain it is rendering the terrain material into the page and compressing it, which the engine's existing compute block compression can do.
- **Sampling**: one extra dependent fetch through the page table before the real sample.
- **Invalidation**: an edit marks the pages under its dirty rect for re-rendering.

It is per consumer, not engine-wide. A terrain virtual texture caches the composited terrain material and nothing else. Regular material textures are a separate problem, solved by mip streaming (load only the mips the screen needs), which is far simpler and what most material textures get even in engines that have virtual texturing.

For terrain, memory is not the argument. Splatting memory is the surface layer textures, which tile and do not grow with the world, plus the control map, which streams with the tiles. The argument is shading cost: one cached sample per channel instead of four surface layers' texture sets, the rules and the blend for every pixel, every frame. It also makes the terrain surface cheap to read from other shaders (meshes blending in, decals).

Against it:
- **Complexity**: feedback, request prioritisation, eviction, borders, invalidation, and debugging pop-in.
- **Latency**: feedback is at least a frame behind. Fast movement, camera cuts and teleports show blurry coarse mips until pages are produced.
- **Fixed texel density**: a page holds a set texel density, so close up it is blurrier than splatting tiling textures directly, which has no density limit. Engines end up adding a near detail pass on top, or adapting density near the camera (Far Cry 4), which is more complexity.
- **Production spikes**: rendering and compressing pages costs GPU time in bursts, worst exactly when the camera moves fast. Editing invalidates pages continuously.
- **Constant overhead**: the cache has to be sized for the worst view or it thrashes, and that memory is paid even for a small terrain that splatting would handle with less.
- **Filtering**: anisotropic filtering is limited by border width, and borders waste cache space (a 4 texel border on a 128 page is about 13%).
- **Per-sample cost**: one extra dependent fetch per sample.
- **Doesn't cover everything**: triplanar steep surfaces can't be cached top-down, view-dependent or animated effects (wetness, snow build-up) either invalidate pages or get applied after, and ray hits produce no feedback.

Where it could earn its place: very large, complex terrain materials whose per-pixel cost is the bottleneck, and possibly clipmap-style caches. So it is a measured fix for a measured problem: if profiling shows the terrain gbuffer cost is the bottleneck, or mesh blending gets too expensive, build it. Until then splatting is the shipping path, and the world-position-only rule on the terrain material keeps the option open.

### The terrain asset and its edit stack

A terrain is an asset, referenced by a `Terrain3D` in the scene, so two scenes can share one (a level and its test copy, a day and night version). It owns its surface layers, its terrain material, and its edit stack. On disk it is a description plus per-tile data, so it streams per tile like the rest of the design.

The edit stack is how the terrain gets built non-destructively, the same idea as Unreal's landscape edit layers. Each edit layer is one kind of operation over the result of everything below it. Kinds:
- **Data**: an absolute heightfield, typically an import. Usually the bottom.
- **Sculpt**: painted height offsets, sparse, only touched tiles are stored.
- **Generator**: a recipe instead of samples, noise or a stamp with parameters.
- **Operator**: a process run on what is below, erosion being the main one. Its result is stored, and it is marked stale when anything under it changes, with a re-run.
- **Spline**: roads and rivers, flattening or carving along a curve.
- **Runtime**: gameplay edits. Always on top, empty in the asset, filled from save or network state.

Each layer can carry any of three channels: height, surface layer paint, holes. Each has a blend operation per channel (add, set with a mask, min, max) and can be hidden or locked.

Order matters wherever two operations do not commute. Adding two sculpt offsets gives the same result in either order, but a road that flattens to a height has to sit above the sculpting or the sculpting bumps the road back up, erosion only erodes what is below it, and a set overrides everything under it inside its mask. Bottom to top reads as "start from this, then do this to it".

The stack exists only for authoring. Saving composites it into the cooked tiles the runtime streams, so the frame never pays for stack depth. Editing a layer in the editor recomposites only the dirty tiles above it, on the GPU. The runtime edit layer composites the same way at runtime, over the cooked result.

### BLAS granularity

One BLAS per streaming tile, not per render chunk. The quadtree's chunks change with every camera move, a BLAS should stay put until its data changes. A 512 m tile at 2 m spacing is about 130k triangles, which builds quickly and refits cheaply on edit. If edits turn out to be frequent in one area, the tile's BLAS can be split into smaller blocks so an edit touches less.

## Still open

- Volume region representation: chunk size, distance field precision, meshing algorithm and how its LOD seams close.
- Tile size, sample spacing and height format (R16 with per-tile range, or R32F).
- Whether the control map's top four per texel holds up at three and four way junctions, or needs more ids.
- Whether operator layers (erosion) re-run automatically when stale, or only on request.
- Whether surface layer paint and height want the same stack or separate ones.
- Physics precision for the target world size: double precision or rebasing.
- Which further world maps the terrain owns (colour tint, scatter density, wetness).
- How far the quadtree replaces the current chunk code versus growing out of it.
