"""Rebuild the active heightmap, tiles and textures: python tools/generate_valley_terrain.py.

Requires NumPy and Pillow. Seed and terrain parameters are saved with the maps.
"""
from pathlib import Path
import json

import numpy as np
from PIL import Image


SEED = 73
RESOLUTION = 1025
WORLD_SIZE = 512.0
MAX_HEIGHT = 105.0


def generate(root):
    rng = np.random.default_rng(SEED)
    axis = np.linspace(0, 1, RESOLUTION)
    x, z = np.meshgrid(axis, axis)

    def noise(cells):
        control = rng.random((cells + 1, cells + 1))
        pos = axis * cells
        index = np.minimum(pos.astype(int), cells - 1)
        t = pos - index
        t = t * t * (3 - 2 * t)
        a = control[index[:, None], index[None, :]]
        b = control[index[:, None], index[None, :] + 1]
        c = control[index[:, None] + 1, index[None, :]]
        d = control[index[:, None] + 1, index[None, :] + 1]
        return ((a * (1 - t) + b * t) * (1 - t[:, None])
                + (c * (1 - t) + d * t) * t[:, None])

    broad, detail, fine = noise(5), noise(14), noise(45)
    center = 0.49 + 0.10 * np.sin(z * 6.5 + 0.4)
    valley = 1 - np.exp(-((x - center) / 0.12) ** 2)
    chains = np.exp(-((x - 0.22) / 0.21) ** 2) + np.exp(-((x - 0.79) / 0.19) ** 2)
    ridge = (1 - (2 * detail - 1) ** 2) ** 3
    elevation = (0.12 + 0.88 * valley) * (
        chains * (0.30 + 0.50 * broad + 0.24 * ridge) + 0.055 * fine)
    elevation -= elevation.min()
    elevation /= elevation.max()
    values = np.rint(elevation * 65535).astype('<u2')
    heights = values.astype(float) / 65535 * MAX_HEIGHT

    # World-space Y-up normals must follow the new geometry.
    dz, dx = np.gradient(heights, WORLD_SIZE / (RESOLUTION - 1))
    normals = np.stack((-dx, np.ones_like(dx), -dz), axis=-1)
    normals /= np.linalg.norm(normals, axis=-1, keepdims=True)
    # A simple green/brown material is enough for the laboratory.
    low, high = np.array([65, 103, 53]), np.array([133, 119, 96])
    color = low + (high - low) * elevation[..., None]
    color = np.rint(color * (0.95 + 0.10 * fine)[..., None]).astype('uint8')

    root.mkdir(parents=True, exist_ok=True)
    maps = root / 'maps'
    maps.mkdir(exist_ok=True)
    Image.fromarray(values).save(root / 'Height.png')
    Image.fromarray(color).save(maps / 'Albedo_Out.png')
    Image.fromarray(np.rint((normals * 0.5 + 0.5) * 255).astype('uint8')).save(maps / 'Normals_Out.png')
    tiles = {}
    for tz in range(4):
        for tx in range(4):
            tile = values[tz * 256:tz * 256 + 257, tx * 256:tx * 256 + 257]
            (root / f'height_x{tx}_z{tz}.r16').write_bytes(tile.tobytes())
            tiles[tx, tz] = tile
    for tz in range(4):
        for tx in range(3):
            np.testing.assert_array_equal(tiles[tx, tz][:, -1], tiles[tx + 1, tz][:, 0])
    for tz in range(3):
        for tx in range(4):
            np.testing.assert_array_equal(tiles[tx, tz][-1], tiles[tx, tz + 1][0])
    (root / 'terrain.cfg').write_text(f'4 257 {WORLD_SIZE:g} 0 {MAX_HEIGHT:g}\n')
    (root / 'terrain.json').write_text(json.dumps({
        'generator': 'tools/generate_valley_terrain.py', 'seed': SEED,
        'resolution': RESOLUTION, 'worldSize': WORLD_SIZE,
        'minHeight': 0, 'maxHeight': MAX_HEIGHT,
        'normalSpace': 'world Y-up', 'lowColor': low.tolist(), 'highColor': high.tolist(),
    }, indent=2) + '\n')
    print('Generated mountain valley, 0-105 m. All 24 shared tile edges match.')


if __name__ == '__main__':
    generate(Path(__file__).resolve().parents[1] / 'assets' / 'terrain')
