# Claude TODO

My own list, not the roadmap. Things I broke, spotted, or left half-done and would pick up without being asked. Thomas's plans live in `plans/`; this is the stuff that would otherwise only exist in a session that has ended.

Delete an entry when it is done or turns out not to matter. Add the date when something goes on the list.

**2026-11-15 — engine review findings live in [[Engine Hardening]]**, which is the work list for the hardening pass. Bugs below that are also there are tracked there.

## Bugs I introduced and have not fixed

- **2026-08-17 — `Scene::restoreFrom` use-after-free.** `SceneLoadContext::finish()` runs *after* `s_destroyInstancesNotInSnapshot`, and destroying an object takes its whole subtree with it, so `m_loaded` can hold pointers to freed instances by the time `link`/`ready` walk it. Introduced when the load phases were added. Not observed crashing yet, which is why it is still here.

## Bugs I found but did not chase

- **2026-11-21 — Release builds fail on main.** With `NDEBUG`, `-Werror` trips on variables only used in asserts (`GraphDomain.cpp:92`, `NodeRegistry.cpp:21`, probably more), and `-flto` drops `fiberEntryPointImpl` because only inline asm references it (`Fiber.cpp:76`, needs `__attribute__((used))`). The `bench/material-dispatch` branch works around both.

- **2026-11-21 — rebinding a `SkeletonPose` to another skeleton leaves the old bones behind.** `buildBones` clears `m_bones` but never removes the old `Bone3D` children, which stay bound to joint indices of the old skeleton. The same rebind resets `m_skeletonInstance` while every `SkeletalMesh3D` drawn against the pose still holds the old instance pointer in its `SkeletalMeshComponent::pose` until it next calls `writePose`. Nothing rebinds a live pose today (only the constructor and a load bind one), so neither has fired.
- **2026-11-21 — `Module::deserialize` respawns the module's contents every time**, even when the asset handle is unchanged. Restore relies on that, since the contents are never written, but an undo that reads a Module back will hand its contents new ids, so anything selected or referenced inside them is lost.
- **2026-11-21 — `ScriptComponent` has no round trip test.** Its header is private to the engine, so `Engine/test` cannot set a script on one.

- **2026-11-19 — a GPU test segfaults when a shader fails to compile.** `WindowlessRender.SphereStandsOutWithGlobalIllumination` crashed after `ProbeTrace.cs.glsl` failed, instead of failing cleanly. Looks like a pass carrying on with a pipeline that was never built.
- **2026-11-19 — `LinearToSRGB` in `Tonemapping.glsl` has the wrong curve.** It computes `pow(rgb * 1.055, 1/2.4) - 0.055` instead of `1.055 * pow(rgb, 1/2.4) - 0.055`. Only runs when composite targets an 8-bit UNORM image, which the editor never does, so nobody has seen it.

- **2026-08-17 — command pools are keyed by `std::this_thread::get_id()`.** That was a valid per-recorder key while one job owned a worker for its whole duration. With fibers migrating and interleaving it is not: two jobs on one worker share a pool, and `CommandPool`'s index, `m_needsReset` and `m_pendingSignals` are all non-atomic. Key it by fiber or hand the recorder a pool through the job context.
- **2026-08-17 — glTF joint nodes still become `Node3D`s.** A skin's joints are nodes, so a skeleton appears twice: once as the joint list inside the `Skeleton` asset and once as a tree of `Node3D`s that nothing drives. The joint node indices are known in `loadSkin`; the node walk should skip them.
- **Skinned meshes cull against bind-pose bounds** (`FrustumDrawList`, TODO in place). An animated mesh whose joints leave those bounds pops. Cheap fix is per-clip bounds baked at import.

## Organisation

- **2026-08-23 — the editor's shared UI code has no home that makes sense.** `layers/panels/components/` holds things that are not panels and not components in any consistent sense: whole control classes (`SegmentedControl`), free builder functions (`Asset_iconForType`, `iconTabLayout`), row builders (`property_sections`), pickers, and now a workspace-level mode control. Workspaces have no equivalent folder at all, so anything shared between them lands in the panels tree by default. Two different shapes are in use for the same job — a class deriving from an Amethyst component, and a free `X_addY(parent, ...)` builder — with nothing saying which to reach for. Wants a split by what the thing is rather than by which tree it was first needed in.

## Half-done

- **2026-11-17 — a rigid body ignores its owner's scale changes.** `RigidBody3D::onOwnerWorldTransformChanged` moves the body but keeps the shape it was built with; only `rebuild` rescales it. Character bodies do not follow owner moves at all. Fix right before the physics stress test.
- **`Mobility` and `Ray Traced` still show for skeletal meshes** in the properties panel, via `Mesh3DEditor`, though `SkeletalMesh3D` makes both no-ops.
- **`AnimationComponent.h` is a stub** with an unrelated `FogType` enum next to it. Delete it rather than growing it — the real component shape is in the animation notes.
- **2026-08-29 — shaders have no compiled cache.** `AShader::serialize` returns nothing, so a `.rshader` asset file holds only its metadata and every run recompiles from source. It should write the compiled SPIR-V as its payload, keyed so a source edit invalidates it. Note [[project_no_glslang_on_fibers]]: compilation cannot run on a job fiber, so a cache miss still has to go to the main thread.

## Things I would do next if given the choice

1. **Overlay renderer.** Post-composite phase, instanced solids from `MeshPrimitives` plus a line batch. Unblocks bone rendering and the gizmo leaving Amethyst. See [[Renderer Restructure]], [[Editor Tools and Gizmos]].
2. **`populate` off the critical path** — ~200µs serial on the frame thread that nothing overlaps.
3. **CSM sharing the view's batches** instead of walking the scene itself.
