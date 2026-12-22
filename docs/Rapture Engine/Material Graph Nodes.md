# Material Graph Nodes

**Parent: [[Material Graph Compiler]], [[Material System Overhaul]], [[Node Graph]]. Source of truth: `Engine/src/assets/materials/graph/MaterialNodeRegistry.cpp` (`registerBuiltins`).**

Reference for the built-in surface graph nodes. Every node is a `NodeDefinition` (plain data, not code), so the set grows by adding registry entries, never by editing the compiler.

Pins are typed `float`, `int`, `vec2`, `vec3`, or `vec4`. Nodes come in typed variants (`multiply_vec3`, `multiply_float`, ...) so pins line up by type; the compiler only inserts a conversion when you deliberately cross types (a `float` into a `vec3` splats, a `vec4` into a `float` takes `.x`).

---

## Input

### position
Fragment world-space position.

| | Name | Type |
|--------|------|------|
| Output | `out` | vec3 |

### normal
Interpolated world normal, not normalized.

| | Name | Type |
|--------|------|------|
| Output | `out` | vec3 |

### texcoord
Mesh UV coordinates.

| | Name | Type |
|--------|------|------|
| Output | `out` | vec2 |

---

## Value

Each holds a value in the instance pool, editable at runtime with no recompile. One constant slot each.

### constant_float
| | Name | Type |
|--------|------|------|
| Output | `out` | float |

### constant_int
| | Name | Type |
|--------|------|------|
| Output | `out` | int |

### constant_vec3
| | Name | Type |
|--------|------|------|
| Output | `out` | vec3 |

### constant_vec4
| | Name | Type |
|--------|------|------|
| Output | `out` | vec4 |

---

## Texture

### image
A texture asset picked in the node's settings, sampled at the mesh UV unless one is wired in.

| | Name | Type |
|--------|------|------|
| Input | `UV` | vec2 |
| Output | `Color` | vec3 |
| Output | `Alpha` | float |

### texture_white_noise, texture_perlin, texture_simplex, texture_ridged
Same pins as image. The texture is generated from the node's settings when the graph compiles, by `NoiseNodeTexture`. The settings are listed in the order of the generator shader's push constants, and a test checks the two match.

Known issue: every noise node gets its own 1024x1024 texture, also when another one has the same settings. Sharing them is an optimisation for later.

### texture_sample
Samples the node's bound texture at a UV. One texture slot, holds the bound texture's bindless index.

| | Name | Type |
|--------|------|------|
| Input | `uv` | vec2 |
| Output | `out` | vec4 |

---

## Vector Math

### multiply_vec3
Component-wise multiply.

| | Name | Type |
|--------|------|------|
| Input | `a` | vec3 |
| Input | `b` | vec3 |
| Output | `out` | vec3 |

### add_vec3
Component-wise add.

| | Name | Type |
|--------|------|------|
| Input | `a` | vec3 |
| Input | `b` | vec3 |
| Output | `out` | vec3 |

### mix_vec3
Linear blend `mix(a, b, t)`, `t` a scalar factor.

| | Name | Type |
|--------|------|------|
| Input | `a` | vec3 |
| Input | `b` | vec3 |
| Input | `t` | float |
| Output | `out` | vec3 |

### fract_vec3
Fractional part, turns a rising value into a repeating 0..1 ramp.

| | Name | Type |
|--------|------|------|
| Input | `a` | vec3 |
| Output | `out` | vec3 |

---

## Scalar Math

### multiply_float
| | Name | Type |
|--------|------|------|
| Input | `a` | float |
| Input | `b` | float |
| Output | `out` | float |

### mix_float
Linear blend `mix(a, b, t)`.

| | Name | Type |
|--------|------|------|
| Input | `a` | float |
| Input | `b` | float |
| Input | `t` | float |
| Output | `out` | float |

---

## Integer Math

### multiply_int
| | Name | Type |
|--------|------|------|
| Input | `a` | int |
| Input | `b` | int |
| Output | `out` | int |

### add_int
| | Name | Type |
|--------|------|------|
| Input | `a` | int |
| Input | `b` | int |
| Output | `out` | int |

---

## Output

### surface_output
The required sink. Each connected pin writes the matching G-buffer field; unconnected pins take a default (albedo white, normal `normalize(si.worldNormal)`, roughness 0.5, metallic 0.0, ao 1.0). The shading model is always `SM_OPENPBR_STANDARD` for now.

| | Name | Type |
|--------|------|------|
| Input | `albedo` | vec3 |
| Input | `normal` | vec3 |
| Input | `roughness` | float |
| Input | `metallic` | float |
| Input | `ao` | float |

---

## Adding a node

Add an `MNT_` enumerator to `MaterialNodeType` and its name to `RP_MATERIAL_NODE_TYPES`, then register it in `MaterialNodeRegistry.cpp`. A registration is the `NodeDefinition` (type, name, category, description, pins) followed by one GLSL expression per output, where `{pinName}` reads an input pin `{$inputName}` a domain input and `{texture}` the texture the node's settings pick or describe. An input marked `suppliedByNode` also needs an expression for the value it takes when nothing is wired in. The add node menu and the compiler pick it up from there.
