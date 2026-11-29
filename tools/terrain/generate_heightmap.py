import sys

import numpy as np
from PIL import Image

SIZE = 1025  # 4x4 tiles of 256 quads
SEED = 7


def perlin(size, frequency, rng):
    """Gradient noise sampled on a size x size grid, frequency cells across."""
    cells = int(np.ceil(frequency)) + 1
    angles = rng.uniform(0.0, 2.0 * np.pi, (cells + 1, cells + 1))
    gradients = np.stack([np.cos(angles), np.sin(angles)], axis=-1)

    coords = np.linspace(0.0, frequency, size, endpoint=False)
    x, y = np.meshgrid(coords, coords)
    x0 = np.floor(x).astype(int)
    y0 = np.floor(y).astype(int)
    fx = x - x0
    fy = y - y0

    def dot(ix, iy, dx, dy):
        g = gradients[iy, ix]
        return g[..., 0] * dx + g[..., 1] * dy

    n00 = dot(x0, y0, fx, fy)
    n10 = dot(x0 + 1, y0, fx - 1.0, fy)
    n01 = dot(x0, y0 + 1, fx, fy - 1.0)
    n11 = dot(x0 + 1, y0 + 1, fx - 1.0, fy - 1.0)

    ux = fx * fx * fx * (fx * (fx * 6.0 - 15.0) + 10.0)
    uy = fy * fy * fy * (fy * (fy * 6.0 - 15.0) + 10.0)
    return (n00 * (1 - ux) + n10 * ux) * (1 - uy) + (n01 * (1 - ux) + n11 * ux) * uy


def fbm(size, base_frequency, octaves, rng, ridged=False):
    total = np.zeros((size, size))
    amplitude = 1.0
    frequency = base_frequency
    weight = np.ones((size, size))
    for _ in range(octaves):
        n = perlin(size, frequency, rng)
        if ridged:
            n = 1.0 - np.abs(n * 1.6)
            n = n * n * weight
            weight = np.clip(n * 1.5, 0.0, 1.0)
        total += n * amplitude
        amplitude *= 0.5
        frequency *= 2.0
    return total


def warp(field, offset_x, offset_y, strength):
    size = field.shape[0]
    y, x = np.mgrid[0:size, 0:size].astype(float)
    sx = np.clip(x + offset_x * strength, 0, size - 1)
    sy = np.clip(y + offset_y * strength, 0, size - 1)
    x0 = np.floor(sx).astype(int)
    y0 = np.floor(sy).astype(int)
    x1 = np.minimum(x0 + 1, size - 1)
    y1 = np.minimum(y0 + 1, size - 1)
    tx = sx - x0
    ty = sy - y0
    top = field[y0, x0] * (1 - tx) + field[y0, x1] * tx
    bottom = field[y1, x0] * (1 - tx) + field[y1, x1] * tx
    return top * (1 - ty) + bottom * ty


def thermal_erosion(height, iterations, talus):
    """Moves material from cells steeper than talus to their lower neighbours, softening slopes."""
    for _ in range(iterations):
        moved = np.zeros_like(height)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            neighbour = np.roll(np.roll(height, dy, axis=0), dx, axis=1)
            diff = height - neighbour
            excess = np.where(diff > talus, (diff - talus) * 0.12, 0.0)
            moved -= excess
            moved += np.roll(np.roll(excess, -dy, axis=0), -dx, axis=1)
        height = height + moved
    return height


def normalise(field):
    return (field - field.min()) / (field.max() - field.min())


def main(output_path):
    rng = np.random.default_rng(SEED)

    continents = normalise(fbm(SIZE, 2.0, 5, rng))
    mountains = normalise(fbm(SIZE, 3.0, 7, rng, ridged=True))
    hills = normalise(fbm(SIZE, 8.0, 5, rng))

    warp_x = fbm(SIZE, 2.5, 3, rng)
    warp_y = fbm(SIZE, 2.5, 3, rng)
    mountains = warp(mountains, warp_x, warp_y, 60.0)

    # mountains rise only where the continent field is high, valleys and plains elsewhere
    mountain_mask = np.clip((continents - 0.45) / 0.3, 0.0, 1.0) ** 1.5
    height = continents * 0.35 + mountains * mountain_mask * 0.55 + hills * 0.08
    height = normalise(height)

    # flatten the low ground a little so there are plains and a valley floor
    height = np.where(height < 0.25, 0.25 - (0.25 - height) * 0.4, height)
    height = thermal_erosion(normalise(height), 40, 1.2 / SIZE)

    pixels = (normalise(height) * 65535.0).round().astype(np.uint16)
    Image.fromarray(pixels).save(output_path)
    print(f"wrote {output_path} ({SIZE}x{SIZE}, 16 bit)")


if __name__ == "__main__":
    main(sys.argv[1])
