# Terrain System Research

Gathered 2026-11-29 before turning [[Terrain3D]] from a parked prototype into a usable system: renderer, heightmap data, layered terrain materials and editor authoring tools. Caves and overhangs are out of scope for the terrain itself, the foundation is a heightfield and anything it cannot represent is user placed geometry.

## What the parked implementation is

A GPU driven chunk window around the camera. A compute pass rebuilds a fixed square grid of chunks every frame, sampling the height textures to get each chunk's vertical bounds, and a cull pass frustum tests them and writes one indirect draw list per LOD. Chunks have no vertex buffer, the vertex shader turns the vertex index into a grid position and samples height. Four LODs (129, 65, 33, 17 vertices per edge) picked by distance from the camera.

The height comes from three noise textures (continentalness, erosion, peaks and valleys) remapped through baked spline curves, the Minecraft style multi-noise approach. A single heightmap mode exists in the shaders and the generator but nothing in [[Terrain3D]] reaches it.

Shading is one material in the terrain graph domain, with height, curvature, LOD and the three noise fields as graph inputs. The fragment shader recomputes the normal and curvature from four height taps per pixel, each tap being the full noise and spline evaluation.

Missing or broken, beyond what [[Terrain3D]] already lists:
- No LOD stitching. The chunk struct has a neighbour LOD field that nothing ever writes, so every boundary between two LODs is a T-junction crack. Likely the "random black triangles" in the old TODO.
- The chunk compute runs in its own command buffer and queue submit every frame, outside the frame's pass structure.
- Terrain is not in the TLAS, so DDGI and anything ray traced does not see it, although every Surface material already generates the diffuse pass a terrain hit would run.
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
- **Werle and Martinez, "Ghost Recon Wildlands: Terrain Tools and Technology", GDC 2017.** A Houdini heightmap pipeline that only one person could maintain, replaced by a custom terrain editor (terraform, carve roads, preserve UVs). Terrain materials come from procedural sets driven by slope, height, flow, density and curvature, which is almost exactly the input set the terrain graph domain already has. Up to 4 foreground textures per procedural material, plus virtual textured decals because blending alone was not enough. Their warning: "procedural and manual don't mix very well", manual edits were lost on the next procedural update unless the data was locked first. https://gdcvault.com/play/1024029/ and the 80.lv write-up https://80.lv/articles/landscape-and-material-pipeline-of-ghost-recon-wildlands/

### Others

- **Christian Nilsendahl, "A Landscape Engine for a New Generation of Open World Games", SIGGRAPH 2015 Talks.** Avalanche, Just Cause 3. Fast authoring of very large landscapes, runtime detail added from materials, roads and vegetation in a compile pipeline. https://history.siggraph.org/wp-content/uploads/2022/10/2015-Talks-Nilsendahl_A-Landscape-Engine-for-A-New-Generation-of-Open-World-Games.pdf
- **Activision, "Large Scale Terrain Rendering", SIGGRAPH 2023 Advances.** Call of Duty. Started with one alpha mask per layer (32 layers, memory heavy, unbounded shader cost) and replaced it with One Material Per Vertex: a 1 byte index map holding the most prominent layer per texel plus a BC1 colour tint map, up to 256 layers. The shader gathers the 4 surrounding texels, merges duplicate layers, and blends with artist authored reveal maps, the lowest index layer is never blended. One id per texel gives hard transitions, worked around with hand authored transition materials and now Multi-Layered Terrain Materials (two layers and a threshold, blended at runtime). Tiling is hidden with a random rotation per vertex (16 angles from world position, which stops duplicate layers merging and roughly quadruples samples), UVs are distorted by a 256² noise map so the texel grid does not show, and vista UVs resample the layer at a larger scale with distance. Roads are spline decals. Skirts blend meshes into the terrain by morphing their vertex height onto it and fading their colour toward the terrain's. The blended result is cached in adaptive virtual textures, where the camera distance vista UVs need had to be faked from the mip level. https://advances.realtimerendering.com/s2023/Etienne%28ATVI%29-Large%20Scale%20Terrain%20Rendering%20with%20notes%20%28Advances%202023%29.pdf
- **Terrain3D (Godot extension).** One 32 bit control value per vertex: base and overlay id (5 bits each, so 32 textures), an 8 bit blend, painted UV angle and scale, hole, navigation and autoshader bits. The shader reads the 4 surrounding vertices, interpolates ids and blends itself, then height blends. Painting is per vertex, which its docs call less intuitive than a multi-layer pixel painter. An autoshader picks layers from slope and height, painting turns it off where painted and a brush turns it back on. Also paintable colour and wetness maps. Debug views for control ids, blend, autoshader areas, the vertex grid and the colour map. https://terrain3d.readthedocs.io/en/latest/docs/texture_painting.html and https://github.com/TokisanGames/Terrain3D/blob/main/doc/docs/shader_design.md
- **Unreal Mesh Terrain, UE 5.8, experimental.** A mesh based terrain alongside the heightfield Landscape, for overhangs, floating islands and tunnels, with a modifier stack and World Partition streaming. Reported as not production ready. https://www.unrealengine.com/news/unreal-engine-5-8-is-now-available
- **Concurrent binary trees.** Dupuy 2020 (crack free 54 km terrain fully on the GPU in Unity), the Unity terrain talk at SIGGRAPH 2021 Advances, and Benyoub and Dupuy 2024 (Intel, generalised to arbitrary base meshes, code at AnisB/large_cbt). Adaptive bisection tessellation instead of fixed chunk LODs. https://www.advances.realtimerendering.com/s2021/Siggraph21%20Terrain%20Tessellation.pdf and https://arxiv.org/abs/2407.02215

### Added 2026-11-29, second pass

- **Marcin Gollent, "Landscape Creation and Rendering in REDengine 3", GDC 2014.** Witcher 3. Clipmap held in a texture array, organised into regions. The Novigrad test used 46x46 tiles of 512², a 1024² window and 5 clipmap levels, aiming at more than 16384² resolution and under 0.5 m vertex spacing. The public slide copy cuts off before the material section, so how they blend layers is not confirmed. https://www.gdcvault.com/play/1020394/Landscape-Creation-and-Rendering-in
- **"Photogrammetry and Star Wars Battlefront", GDC 2016.** Only known second hand through a Polycount thread, which says they adjusted mesh normals and tangents to match the terrain where rocks meet it. Not read. https://gdcvault.com/play/1023272/Photogrammetry-and-Star-Wars-Battlefront
- **Metro Exodus, GTC 2019.** Ray marches the terrain heightmap inside the ray generation shader, then shortens the hardware ray to the terrain hit. https://developer.download.nvidia.com/video/gputechconf/gtc/2019/presentation/s9985-exploring-ray-traced-future-in-metro-exodus.pdf
- **NVIDIA RTX best practices.** Split a BLAS when its world AABB is mostly empty, which matters for tall thin terrain tiles. https://developer.nvidia.com/blog/best-practices-for-using-nvidia-rtx-ray-tracing-updated/

## Design direction

Target is a very large world, tens of kilometres per side, without virtual texturing yet but shaped so it slots in later.

### Scope

The terrain is a tool for large landscapes and nothing more: streaming, LOD, physics, ray tracing, sculpting and painting. Anything with a ceiling (caves, overhangs, arches, floating islands) is a mesh, placed where the terrain is holed and blended into it through the shared surface layers. A heightfield is the wrong tool for those, a floating island would have a flat underside.

There is one terrain per world, owned by the scene the way the environment is, and Terrain mode edits that terrain without a choice of which. Several terrain objects would not connect anyway: separate LOD trees crack where they meet, border samples are not shared, a brush stops at an asset edge, and every consumer asks "the terrain at this XZ", which has no single answer with several.

A volume terrain (a sparse signed distance field per chunk, meshed into triangles) for games that dig tunnels is a possible second terrain kind picked per world, not part of this one. It would share Terrain mode, the brushes and the surface layers (triplanar), and change only the representation under them. It scales worse, 3D chunks cost far more memory and rebuild work than height tiles. Nothing is built for it now, but the heightfield design must not block it: surface layers work triplanar, and Terrain mode's UI does not assume a heightfield.

### World layout and streaming

The world is a grid of fixed size tiles (512 m is a reasonable starting size). The grid is sparse: a tile that is not there is no ground, so islands, gaps and growing the terrain by adding tiles all live inside the one terrain. Each tile holds its height samples, its control map (surface layer ids and weights, below), and a hole mask. Tiles are the streaming unit of the terrain, not assets of their own. Adjacent tiles share their border row and column, so a 512 m tile at 1 m spacing is 513² samples, which also keeps the physics seams closed.

On the GPU the resident tiles live in a physical atlas (a texture array of fixed size pages) addressed through an indirection texture covering the whole world: world XZ goes to a tile, the tile goes to a page and a mip. Distant tiles are only resident at coarse mips. Residency is decided by distance, which the quadtree already knows, so there is no feedback pass and nothing is rendered into pages. This is tile streaming, not virtual texturing: height and control data are unique per texel, so a large world cannot keep them all in memory and has to stream them either way.

Every shader that needs the terrain (gbuffer, shadows, ray hit shading, meshes blending into it, scatter later) goes through one GLSL include that answers height, normal and control data at a world XZ. Nothing outside it knows about tiles or pages.

Each tile also carries a min/max height pyramid, which is what culling and LOD selection read, so chunk bounds stop being resampled from the height texture every frame.

### Mesh and LOD

Keep what the parked version already gets right: no vertex buffers, the vertex shader builds the grid from the vertex index, culling and LOD selection in compute, indirect draws. Replace the camera-centred fixed window with a quadtree over the world, walked on the GPU each frame, with nodes selected by distance and screen error against the min/max pyramid. Seams are closed by morphing vertices toward the coarser neighbour's grid near a LOD boundary (CDLOD style geomorphing), which needs no neighbour information and removes the cracks the current version has.

Positions are computed relative to the camera so precision does not degrade with distance from the origin. Physics is the harder constraint, below.

### Materials and surface layers

"Layer" means two unrelated things in terrain work: a surface type that gets painted (grass, rock), and an entry in the edit stack that builds the terrain (below). Here they are **surface layers** and **edit layers**.

Two separate things, often lumped together:

**A surface layer** is a surface type: grass, mud, rock, snow. It is an ordinary Surface material instance, the same kind a mesh uses, so there is no terrain graph domain. The Surface output has a height pin, read by the blend between layers (unconnected it stays a flat 0.5, which crossfades). The terrain fills the same inputs a mesh does (uv as world XZ, world position, normal, a tangent frame derived from the heights), so a material works on both. Slope is a node computed from the normal, so it works everywhere. Placement by height, slope or curvature is still not a layer's job, rule layers do that.

Which base a layer is an instance of is the choice between cheap and expressive:
- **Standard layer.** An instance of a hidden builtin base, a fixed glTF-like graph: albedo, normal, roughness and AO, and height textures, plus tiling, tint and random rotation. The user fills in the parameters and an instance is created. This is what Call of Duty and Terrain3D layers are.
- **Custom layer.** An instance of any Surface base the user built, with anything the graph can do: world position noise that never repeats, triplanar, procedural detail.

The terrain shader has one switch case per base, not per layer. Every layer of the same base runs the same code on its own parameter slice, so standard layers are one case however many there are, adding one adds data with no recompile, and two of them meeting at a border run identical code. A custom base adds a case and recompiles the terrain shader when it changes.

A layer is an asset, so it can be painted on several terrains and used by meshes and decals, which keeps colour and tiling continuous where a rock mesh meets the ground. Paint mode shows the terrain's materials as a list, every material the terrain uses with its thumbnail. Add material brings one in through the asset picker, and the selected one is what Paint lays down. The list is not a stack and has no order, it is what the control map's ids index, so "layers" in the editor always means edit layers. No graph has to name a layer for it to become paintable, which is the awkward part of Unreal's landscape layer blend workflow.

**Painting and rules live in the edit stack.** Surface paint is a channel of the edit stack, so a paint layer holds per surface layer weights for the tiles it touched. Procedural placement (rock on slopes, snow above a height, sand along a river, gravel around rock) is a rule layer, described under Rule layers below. Hand paint sits in layers above the rules, so changing a rule never wipes paint and there is no lock step, which is the problem Wildlands had. Hiding a layer shows what the rest produce.

The editor composites the stack into full per surface layer weights and cooks them into the control map: the strongest four layers per texel, four 8 bit ids and four 8 bit weights summing to 255, 8 bytes per texel, stored per height sample as two RGBA8 textures per tile. Artists only ever see layers, never ids.

**Blending.** Per pixel the shader reads the layer ids under it, runs at most four layers (their bases' switch cases), and blends them by each layer's height output so rock pokes through sand instead of crossfading.

**Weather is not part of the terrain, and not part of the engine.** Snow, wetness, sandstorms or anything else that comes and goes is content, built by designers in material graphs. The way it is done is reusable graph pieces (material functions, subgraphs): a designer builds "snow on top" or "wet" once and wires it into the few base materials everything is an instance of, so each base decides its own response and terrain materials get it like any other material. This is how Unreal (a Material Parameter Collection read by a material function inside each master material) and Unity 6 (the Production Ready Weather subgraphs: Rain, Puddles, Wet, Snow, added to each shader graph) do it. The engine knows nothing about weather and only provides the means: subgraphs, global material parameters (a set on the world that starts empty, holds whatever named values designers define, is read by one generic node and set by scripts), and later a sky occlusion input so a graph can tell what is sheltered from above. There is no engine weather pass. Permanent snow is a Snow material placed by paint or a rule.

**Distance.** Far terrain reads a low resolution per tile render of the shaded result instead of running the layer graphs, which is material LOD for the terrain. It is redone when the ground under it changes.

**Tiling and variation.** Up close, a random rotation per control texel (from world position) and a low frequency UV distortion so the texel grid does not show. Far away, vista UVs resample the layer at a larger scale, which reads camera distance and so needs a view independent form under the rule below. These belong in the builtin base, a custom base does its own. Over every layer, a paintable tint map for broad colour.

**Debug views.** Layer ids in false colour, blend weights, which edit layer each texel's paint comes from, texels where the cook to four dropped a layer, the tile grid, and LOD levels.

**What this costs.**
- **Control map memory.** 8 bytes per texel against Call of Duty's 1.5 (index byte and BC1 tint). A 512 m tile at 1 m is about 2 MB of control data, a 16 km world about 2 GB in total, so the control map only works because it streams with the tiles.
- **Authoring memory.** The editor keeps per surface layer weights for every paint layer, sparse per tile but large in heavily painted areas, plus the stack itself. Editor only, never shipped.
- **Shading cost.** A pixel reads 4 texels of up to 4 layers each, up to 16 distinct layers before cutting to the strongest few. With random rotation per texel the same layer at neighbouring texels cannot merge, the cost Call of Duty measured even at one id per texel. Triplanar layers triple their samples. Bounding this per pixel is not designed yet.
- **Custom bases.** At a border, pixels running different bases in one GPU wave run all of those bases one after another. The terrain shader is compiled for its heaviest path, so one register hungry custom base lowers occupancy for every terrain pixel, plain grass included.
- **Cook loss.** More than four overlapping layers at a texel loses the weakest, and ids change between neighbouring texels, so transitions can show texel steps. Filtering ids is manual since hardware cannot interpolate them.
- **Paint resolution** is the control map resolution. Detail below it comes from height blending and decals, a 30 cm footpath is a decal, not paint.
- **Rule iteration.** Rules are evaluated in the editor, a change to a rule or to the ground under it recomputes every tile it touches plus a border as wide as its widest radius.

**Rule that keeps virtual texturing and the distance render possible:** a layer material may only depend on world position and the terrain data, never on the view. Then its result for a texel is the same no matter who looks at it, so later it can run once into a virtual texture page and the gbuffer pass just samples the page. Triplanar layers are the exception that cannot be cached in a top-down page, so they keep evaluating per pixel, which is fine because steep faces are where rock meshes take over anyway.

### Ray tracing

The terrain goes into the TLAS as triangle BLASes, one per resident tile, built from the height data in a compute pass that writes a position-only vertex buffer, at a coarser spacing than the raster mesh (around 2 m near, coarser per distance band). Rebuilt when a tile's residency mip changes or it is edited. Tall tiles get split vertically if their AABB is mostly empty.

Hit shading does not need vertex attributes. The hit position is enough to look up everything through the terrain include, so a terrain hit evaluates the terrain material's diffuse pass at that XZ with a coarse mip bias. A texel blends up to four bases, so terrain hits cannot sort under one base like mesh hits. They go to their own bucket, which runs the terrain switch with each base's `GP_DIFFUSE` function.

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

The tools live in their own Terrain mode, not in Edit Mode. They only act on terrain, so other meshes do not respond to them.

- Import heightmaps (16 bit PNG, R32 raw, EXR) from World Machine, Gaea or real elevation data, split into tiles.
- Sculpt: raise, lower, smooth, flatten, ramp, noise, stamp (heightmap brush).
- Paint layers and holes.
- Rule layers authored as field graphs (see Rule layers), previewed live as they recompute.
- Erosion (hydraulic and thermal) as a GPU tool over a region.
- Conform tools for meshes (above).
- Tile management: add, remove, see residency.
- LOD debug view: patches tinted by level, or their node bounds drawn as boxes.
- Undo by snapshotting the touched tile rects before a stroke.

Brushes are compute dispatches that write into a full-precision working copy of the touched tiles, cooked to their stored format on save.

### Destructible and editable terrain

A heightfield can be edited at runtime, but only up and down. That covers craters, mining downward, raising and flattening. Valheim works at this level: its digging lowers the ground and cannot make tunnels. Battlefield 3's terrain data has a destruction depth mask for the same kind of crater. Anything with a ceiling (tunnels, overhangs, a mountain hollowed out) is outside what a heightfield can represent.

These are separate mechanisms, each opt-in, not a stack:

**Runtime height edits.** The runtime edit layer on top of the edit stack (below). Never written into the asset, it is save game or network state. Since the raster mesh is built from the height texture, an edit costs a texture write for rendering, a clone and swap of the tile's Jolt shape, and a refit of the tile's BLAS (an edit keeps the triangle topology, so the BLAS can be updated instead of rebuilt, with an occasional full rebuild after large changes). Cheap enough for player mining.

**Holes.** The hole mask turns a patch of heightfield off for rendering and physics together. It is the seam between the heightfield and anything that replaces it locally.

**Tunnels and overhangs** need the volume terrain kind (see Scope), not a mechanism inside the heightfield. Deep Rock Galactic, Astroneer, Enshrouded and No Man's Sky are games built on that kind of terrain.

**Scripted destruction.** A mountain blowing up is authored, not simulated: a fractured or pre-broken mesh set, a height stamp applied at the moment it happens, and effects. It uses the same edit paths as above, triggered by script instead of a player.

What this asks of the base design now. Edits are layered over cooked data rather than destructive. The hole mask is shared by rendering, physics and ray tracing. The terrain include answers "is this XZ holed" so other systems defer to whatever fills the hole. Surface layers are usable outside the heightfield (meshes, decals, a volume terrain) with triplanar projection.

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

### The terrain data and its edit stack

The terrain is part of the world, not an asset that gets picked. It is stored with the world: its edit stack, its terrain material and the list of surface layer assets it uses, plus per-tile data that streams per tile like the rest of the design.

The edit stack is how the terrain gets built non-destructively, the same idea as Unreal's landscape edit layers. Each edit layer is one kind of operation over the result of everything below it. Kinds:
- **Data**: an absolute heightfield, typically an import. Usually the bottom.
- **Sculpt**: painted height offsets, sparse, only touched tiles are stored.
- **Generator**: a recipe instead of samples, noise or a stamp with parameters. On the paint channel this is a rule layer (see Rule layers).
- **Paint**: surface layer weights painted by hand, sparse like sculpt.
- **Operator**: a process run on what is below, erosion being the main one. Its result is stored, and it is marked stale when anything under it changes, with a re-run.
- **Spline**: roads and rivers, flattening or carving along a curve.
- **Runtime**: gameplay edits. Always on top, empty in the asset, filled from save or network state.

Each layer can carry any of three channels: height, surface layer paint, holes. Each has a blend operation per channel (add, set with a mask, min, max) and can be hidden or locked.

Order matters wherever two operations do not commute. Adding two sculpt offsets gives the same result in either order, but a road that flattens to a height has to sit above the sculpting or the sculpting bumps the road back up, erosion only erodes what is below it, and a set overrides everything under it inside its mask. Bottom to top reads as "start from this, then do this to it".

The stack exists only for authoring. Saving composites it into the cooked tiles the runtime streams, so the frame never pays for stack depth. Editing a layer in the editor recomposites only the dirty tiles above it, on the GPU. The runtime edit layer composites the same way at runtime, over the cooked result.

### Rule layers

**Workflow they serve.** A large world starts from a procedural base and is then edited by hand with the engine's tools. Rules are the procedural part of the paint: they sit low in the stack, hand paint and sculpt sit above, and re-running a rule never wipes hand work.

**Material or rule.** A material decides how a surface looks at a point, per pixel and every frame, with unlimited fine detail. A rule decides which of the terrain's materials sits in an area, per control texel, in the editor. Moss on top of a rock is part of how the rock looks, so it belongs in the Rock material. Rock on cliffs, sand along a river and dirt in hollows are choices of which material goes where, so they are rules. A single big terrain material could compute all placement per pixel, the way Unreal's auto landscape materials do, and is not limited by the control map's resolution. Rules exist anyway because placement has to be data outside the shader: gameplay asks what surface is under a point on the CPU (footsteps, physics friction, tyre grip, scattering grass only where grass is), the shading cost stays capped at the four materials present per pixel instead of every material the big graph might blend, hand paint overrides a rule simply by sitting above it, and the terrain's materials stay the same assets meshes use.

**What a rule layer is.** One material, a mask that says where it goes, and a paintable layer mask that limits where the rule may act, the way a Photoshop layer mask does. "Rock on slopes, only in this valley" is the rule plus a few brush strokes on its layer mask, using the same Paint brushes on the same data. One material per rule is enough because rules read what is below them and combine through the stack, and a layer group keeps a biome's rules together (hidden, reordered and weighted as one).

**The mask is a field graph, not a per point function.** A rule that only sees one sample's slope, height and noise runs out fast: gravel around rock needs the rock weight below expanded outwards, sand along a river needs the distance to the river spline, dirt in hollows needs curvature over a radius, softer snow near cliffs needs a blurred slope. So the mask is a node graph over 2D fields, evaluated per terrain tile with a border, the same idea as the heightfield graphs in Houdini or Gaea.
- **Inputs**, read only, from the stack below the rule's layer: height, slope and curvature (nodes derived from height, curvature at a chosen radius), the weight field of any material, world position, distance to splines, and the layer's own painted mask.
- **Operations**: noise, remap, blur, expand, shrink, combine, and the graph's parameters.
- **Output**: one weight field, the coverage of the rule's material for its layer. The stack composites it with every other layer bottom to top, and only the cook reduces the result to the top four per texel in the control map. Rules never write the control map themselves.

**Authoring.** A mask graph has parameters exposed like a material base's, and a rule layer holds an instance of it, so the simple case needs no graph editing. A builtin Slope and height mask base gives the slope range, height range, edge softness and breakup a rule shows in the panel. Dirt in a noise pattern or sand along a river is a mask graph a designer builds, the engine never learns what either means.

**Evaluation.** The evaluator lives in the engine, next to the material graph compiler: it works on terrain data the engine owns, it is testable without the editor, and runtime terrain edits would need it later. The editor only hosts the graph UI. Nodes are pure C++ functions on the CPU: fields of a tile plus its border and scalars in, a field out, no state. The graph runs as a dataflow per tile on the job system, results are cached per node and tile, and a change recomputes only what depends on it, on the touched tiles plus a border as wide as the widest radius in the graph. A tile is around 66k samples, so most nodes are one cheap pass. GPU compute is an option later if large blurs get slow. Because it runs per tile and in place, there is no world size cap and no export and import step, which is where standalone tools like Gaea and World Machine limit large worlds.

**Contract.** The evaluator reads fields from below and returns a field. The terrain stack provides the inputs ("height below this layer", "Rock's weight below this layer" for a region) and decides which tiles are dirty. Paint coverage is the only output kind in scope now. Height, holes or scatter density would be further output kinds on the same evaluator, which is the path to full procedural world generation if that is ever wanted.

**Limit.** Placement is only as fine as the control map, one value per height sample. Anything finer, like dirt specks within grass, belongs in the material itself, and a material may still blend by slope per pixel when it needs that precision, it just is not visible to gameplay.

**Order of work.** First the editor's node editor gets cleaned up so a graph domain defines its own node set and pin types instead of everything being the surface graph. Then the field evaluator with a first set of nodes (height, slope, noise, remap, blur, material weight), then the Slope and height mask base as the first rule.

### BLAS granularity

One BLAS per streaming tile, not per render chunk. The quadtree's chunks change with every camera move, a BLAS should stay put until its data changes. A 512 m tile at 2 m spacing is about 130k triangles, which builds quickly and refits cheaply on edit. If edits turn out to be frequent in one area, the tile's BLAS can be split into smaller blocks so an edit touches less.

## Still open

- Volume terrain kind, if it is ever built: chunk size, distance field precision, meshing algorithm and how its LOD seams close.
- How shading cost per pixel is bounded: how many layers survive after reading the 4 neighbouring texels, and how random rotation and triplanar fit in it.
- A view independent form of vista UVs.
- Whether the control map's top four per texel holds up at three and four way junctions, or needs more ids.
- Whether operator layers (erosion) re-run automatically when stale, or only on request.
- The field graph's first node set, its pin types, and how curvature at a radius and distance to splines are computed per tile.
- How the node editor is split so the surface material graph and the field mask graph each define their own nodes.
- Physics precision for the target world size: double precision or rebasing.
- Which further world maps the terrain owns beyond colour tint (scatter density, wetness).
- How far the quadtree replaces the current chunk code versus growing out of it.
