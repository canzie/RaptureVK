# Math Library

**Source: `Engine/include/rapture/core/math/`, namespace `Rapture::math`**

Math the engine needs that glm does not have. Check glm first, it already has things like `smoothstep`, and add here what it lacks.

- **`Noise.h`**: `perlinNoise2D` and `ridgedNoise2D`, and `layeredPerlinNoise2D` and `layeredRidgedNoise2D`, which stack the same functions as a `NoiseLayering` says. One feature is about one unit wide, so divide a position by the size a feature should have. These run on the CPU and give other values than the noise textures, which compute shaders make.

### Related

[[Terrain Graph]]
