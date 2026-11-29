# Terrain LOD Tree

**Source: `Engine/src/assets/terrains/TerrainLodTree.cpp`, `Engine/src/renderer/terrain/TerrainDrawList.cpp`**

A terrain's quadtree of patches, CDLOD style (Strugar 2009). Level 0 nodes are 32x32 quads at full sample spacing. Each level up doubles a node's side, up to one root covering the terrain (padded to a power of two). Every node stores the min/max height under it, which is what culling and range tests read.

### Selection

Per view, from the root down:
- A node too far for its level (its box does not touch the sphere of that level's range around the camera) is left to its parent.
- A node outside the frustum is skipped.
- A node within the next finer level's range splits into its four children. The children that are too far for their level are drawn by this node, as quadrants of its patch.

The patch records which of its four quadrants it draws, and the vertex shader collapses the rest.

### Ranges and morphing

A level's range is 4 node sides. Vertices blend from their own grid to the next coarser grid between 70% and 100% of that range, odd grid lines sliding onto even ones. With those numbers a drawn node never reaches the distance where its coarser neighbour starts morphing, so every edge between two levels lines up and there are no cracks. The ratio was picked to keep that true, changing either number can break it: a drawn node reaches at most `range + node diagonal`, which has to stay below the next level's morph start.

Distances are 3D from the camera to the vertex, so flying high coarsens everything below.

### Related

[[Terrain3D]], [[Terrain Asset]]
