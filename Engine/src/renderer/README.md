Related files: [`FrustumDrawList.h`](../../include/rapture/renderer/FrustumDrawList.h), [`FrustumDrawList.cpp`](./FrustumDrawList.cpp), [`RenderPassDrawList.h`](../../include/rapture/renderer/RenderPassDrawList.h), [`RenderPassDrawList.cpp`](./RenderPassDrawList.cpp)

# Multi-Draw Indirect (MDI) Draw Lists

This document provides an overview of how meshes are drawn with Multi-Draw Indirect, designed to efficiently render large numbers of objects by minimizing CPU overhead and API calls. The system is tightly integrated with the `BufferPool` to leverage memory locality for optimal performance.

## Core Concepts

The primary goal of this system is to group individual draws into runs that can be submitted to the GPU with a single `vkCmdDrawIndexedIndirect` command. This is ideal for scenes with many meshes, as it significantly reduces the number of state changes and draw calls the CPU needs to issue per frame. The systems utilising this went from over 1ms of cpu time to less than 300microseconds. preparing 1 entity for drawing went from ~25 mircoseconds to < 1 mircoseconds. GPU timers also got reduced by more than 1ms 

(these measurements were made in debug mode with validation layers enabled, and single buffering, on the batching system the draw lists replaced)

Drawing is split in two: what a frustum sees, collected once, and how each render pass draws it.

## Key Components

### `FrustumDrawList`
- **Purpose**: The draws of every mesh a frustum sees, collected once per frame in flight. One per frustum: the camera's (`RenderPassContext::cameraDrawList`), the shadow cascades' combined light frustum, and the scene query's pick region.
- **Role**:
    - `collect()` walks the scene, culls against the frustum, and writes one `DrawPacket` per material slot of every visible mesh.
    - Uploads one object info buffer for the frame (mesh slot and material index per packet), which every render pass drawing these packets shares.

### `FrustumDrawList::DrawPacket`
- Everything needed to issue one draw: the `VkDrawIndexedIndirectCommand`, the index of its vertex input, and the graph id of its base material.
- The command's `firstInstance` is the packet's own index, so the shader reads its object info with `gl_InstanceIndex`.

### `FrustumDrawList::VertexInput`
- Where a draw's vertices and indices come from and how they are laid out: the vertex arena, the index arena, the index type and the vertex attributes, plus whether the vertices carry joints.
- Packets in the same arenas with the same layout share one, so one bind serves all of them.

### `RenderPassDrawList`
- **Purpose**: One render pass's draws of a frustum draw list.
- **Role**:
    - `build()` takes the pipeline the pass draws every packet with, and orders the packets so packets sharing a pipeline and vertex input sit next to each other in one indirect buffer.
    - Each run becomes an `IndirectDrawCall`: the pipeline, the vertex input, the index of the run's first draw and the number of draws.
    - The ordering is a counting pass, a prefix sum and a scatter, linear in the number of packets.

## Rendering Workflow

1.  **Collect**: the owner of a frustum calls `FrustumDrawList::collect()` once per frame. For the camera that is `DrawManager`.
2.  **Pipeline per packet**: each render pass picks a pipeline for every packet. The G-buffer picks the packet's base material pipeline, the depth prepass and shadows pick their single depth pipeline (skinned or not).
3.  **Build**: the pass calls `RenderPassDrawList::build()`, which orders the packets into indirect draw calls and uploads its indirect buffer.
4.  **Draw**: for each `IndirectDrawCall`:
    a. Bind the call's pipeline if it changed, and push the constants holding the object info buffer index.
    b. Bind the call's vertex input with `FrustumDrawList::bindVertexInput()`.
    c. Issue one `vkCmdDrawIndexedIndirect` over the call's run with `recordIndirectDrawCall()`.

## Features

- **Synergy with `BufferPool`**: The entire system's efficiency relies on the `BufferPool`. Draws are grouped by buffer arena, so draws using data that is already close together in memory are rendered together, maximizing cache hits on the GPU.
- **Bindless Rendering Support**: The object info buffer is registered with the `DescriptorManager`, which places it in a descriptor array. The shader uses `gl_InstanceIndex` to index into the correct object info and fetch its mesh/material data.


## Notes

The current system does the ordering and culling on the CPU. The reason for this is that the current implementation is not a bottleneck, when the time comes to render larger open worlds, this system can be moved to a compute shader pass. No other systems will be majorly affected by this change, allowing for a smooth transition.
