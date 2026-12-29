# Terrain Graph

**Source: `Engine/src/assets/terrains/graph/`, node types in `Engine/include/rapture/assets/terrains/graph/TerrainNodeRegistry.h`**

A [[Node Graph]] that makes terrain. Every wire carries one number per height sample. The output node has a pin per thing a graph can make: Height in meters and Coverage from zero to one. A pin left alone makes nothing, so one graph can shape the ground, place a material, or do both.

A graph belongs to the terrain it is in. It is not an asset and no other [[Terrain Asset]] can use it, so a node can name one of the terrain's materials by its layer id.

## Running

`CompiledTerrainGraph::compile` checks the graph and orders its nodes. Nodes that do not lead to the output are ignored, so a half drawn graph still runs. `evaluate` then runs it for any rectangle of samples, reading the terrain through a `TerrainGraphSource`. It has no state, so several regions can run at the same time.

Some nodes read past the samples they fill: Slope by one, Blur by its radius, Warp by its strength. The compiler adds this up along the wires and has each node fill a border wide enough for the ones after it. `getReach` is the total, which is also how far a change to the ground below can be felt. It is limited to `MAX_TERRAIN_GRAPH_REACH` samples.

A **region** is which samples, a rectangle like 65 by 65 samples starting at column 64. A **field** is a region with a number for each of those samples, like their heights.

## Rules for a node

- The result at a sample depends only on where that sample is on the terrain, never on the region being filled. Neighbouring tiles share their border samples, and this is what makes both get exactly the same value.
- Inputs are always finite numbers. A node may produce infinity or an invalid number, it is stored as zero.
- Distances are in meters, so a terrain with another sample spacing keeps its look.
- How far a node reads comes from its settings, not its inputs, because it has to be known before running.

Adding a node is a value in `TerrainNodeType` and a `registerNode` call with the name saved graphs use for it, its pins and its `TerrainNodeCallbacks`.

## What does not fit

Erosion moves material across the whole terrain, so no border is wide enough. It has to run over the whole terrain and store its result, as an operator layer in the edit stack.

## Not there yet

Nothing uses the graph yet, the edit stack will. Expand, shrink, curvature at a radius and distance to splines are still missing.

### Related

[[Terrain Asset]], [[Node Graph]], [[Terrain System Research]]
