# Material Graph Compiler

**Related: [[Node Graph]], [[Unified Material Graph]], [[Material System Overhaul]], [[MaterialData]], [[SurfaceGraphManager]]**

Compiles an authored [[MaterialGraph]] into straight-line GLSL. This note describes the
post-overhaul structure (2026-07-10): the compiler is organised around **graph domains**, not a
hardcoded surface sink with two bolted-on variants.

## The domain abstraction

A **graph domain** is what a material describes and the output node it feeds, the way Blender has a Material Output, a World Output and a Light Output. It owns a **sink node type** (`SURFACE_OUTPUT`), the **input struct** its generated functions take (`SurfaceInputs`), and a list of **passes**.

Where a material gets used is not a domain. Meshes, skinned meshes and the terrain all shade a surface into the G-buffer, so they are all consumers of the **Surface** domain, and the terrain fills `SurfaceInputs` like a mesh does (uv as world XZ, a tangent frame derived from the heights). Values like slope are nodes computed from the inputs, so they work on every consumer. The only domain is Surface until volumetrics needs a different output.

A **pass** is one generated GLSL function per graph, a reduced view of the same material for a consumer that needs less. Its output struct (`SurfaceData`) and function name (`evalMaterialSurface`) come from the pass definition, which declares its **output fields** (name, type, fallback, plus constant fields like `shadingModelId`). The G-buffer pass and the diffuse pass DDGI hit shading uses are the two passes of the Surface domain.

`GraphDomainRegistry` holds domains keyed by id. A graph names its domain, and `SurfaceGraphManager` emits the source of every pass.

## Graph sets

Consumers register **pipeline kinds** with `MaterialPipelineManager`, each built either around one graph (`MPS_GRAPH`, meshes and DDGI) or around a **graph set** (`MPS_GRAPH_SET`, the terrain). A graph set is a list of graphs one pipeline switches between, because a terrain pixel blends several materials. Its source holds every member's function under its own name (`evalMaterialSurface_<graphId>`) and a pass function taking the graph id to run, with the last member as the default case. The set rebuilds when its members change or any member recompiles, and draws with the domain's fallback set (the default material alone) while a build that has to replace it compiles.

## Codegen phases (one indexed pass over the graph)

`compile()` builds a `GraphContext` **once** and shares it across every phase, so there are no
repeated linear scans (the old code re-scanned all connections per input pin, per node, per
variant):

- `nodeIndex` — node id -> index, replaces linear `findNode`.
- `incoming` — (dstNode,dstPin) -> connection, replaces linear `findInputConnection`.
- `deps` — node -> source node ids, the topo adjacency, built once.
- `usedOutputs` — (srcNode,srcPin) consumed by some wire, so only live outputs get a local.

Phases: resolve domain/sink -> validate (structural + required-texture) -> topo sort from the sink
(cycle + dead-node reporting) -> assign the instance-slice layout (shared by all passes) -> for each
pass, DCE from that pass's output roots and emit one function. The reduced diffuse pass prunes any
node feeding only dropped channels for free, because its topo roots are the smaller field set.

## Output fields vs sink pins

The sink's **input pins** (in [[Material Graph Nodes|MaterialNodeRegistry]]) are the channels the author
wires. A pass's **output fields** are the struct the renderer consumes. They match by name; the
binding (field -> sink pin index) is resolved once per compile. A field with no matching sink pin is
a **constant** (e.g. `shadingModelId = SM_OPENPBR_STANDARD`). Domain registration asserts every
bound field has a sink pin of the same type, so the two lists cannot silently drift.

The output structs are **generated** into each pass file (single source of truth) and no longer live
in `MaterialCommon.glsl`. `SurfaceInputs` stays hand-written — it is the input contract each pass
shader fills.
