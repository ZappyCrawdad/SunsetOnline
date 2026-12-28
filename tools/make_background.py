#!/usr/bin/env python3
"""Convierte una imagen al fondo de la pestaña de Pelotón Caos.

    python3 tools/make_background.py imagen.jpg salida.bc7 [vista_previa.png]

El juego guarda sus imágenes en BC7: bloques de 4x4 píxeles de 16 bytes cada uno.
Aquí usamos solo el "modo 6": dos colores por bloque y 16 mezclas entre ellos.
"""
import sys

import numpy as np
from PIL import Image

WIDTH, HEIGHT = 1920, 1080
TOP_SHADE, BOTTOM_SHADE = 190, 130  # Píxeles que se oscurecen para leer las pestañas y los botones.
WEIGHTS = np.array([0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64])


def load(path):
    image = Image.open(path).convert("RGB")
    scale = max(WIDTH / image.width, HEIGHT / image.height)
    image = image.resize((round(image.width * scale), round(image.height * scale)), Image.LANCZOS)
    left, top = (image.width - WIDTH) // 2, (image.height - HEIGHT) // 2
    pixels = np.asarray(image.crop((left, top, left + WIDTH, top + HEIGHT)), dtype=np.float64)
    y = np.arange(HEIGHT)
    shade = np.clip(np.minimum(0.25 + 0.75 * y / TOP_SHADE, 0.35 + 0.65 * (HEIGHT - 1 - y) / BOTTOM_SHADE), 0, 1)
    return pixels * shade[:, None, None]


def quantize(color):
    """8 bits con el último siempre en 1 (así la opacidad puede ser 255)."""
    return np.clip(np.round((color - 1) / 2), 0, 127).astype(np.int64)


def expand(first, second):
    a, b = first * 2 + 1, second * 2 + 1
    return ((64 - WEIGHTS)[None, :, None] * a[:, None, :] + WEIGHTS[None, :, None] * b[:, None, :] + 32) >> 6


def choose(blocks, first, second):
    palette = expand(first, second)
    error = ((blocks[:, :, None, :] - palette[:, None, :, :]) ** 2).sum(-1)
    return error.argmin(-1), error.min(-1).sum(-1)


def encode(pixels):
    blocks = pixels.reshape(HEIGHT // 4, 4, WIDTH // 4, 4, 3).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 3)
    mean = blocks.mean(1, keepdims=True)
    centered = blocks - mean
    _, vectors = np.linalg.eigh(np.einsum("nij,nik->njk", centered, centered))
    axis = vectors[:, :, 2]
    along = np.einsum("nij,nj->ni", centered, axis)
    first = quantize(mean[:, 0] + axis * along.min(1, keepdims=True))
    second = quantize(mean[:, 0] + axis * along.max(1, keepdims=True))
    indices, error = choose(blocks, first, second)
    for _ in range(3):  # Ajuste por mínimos cuadrados: mejores colores para esas mezclas.
        w = WEIGHTS[indices] / 64
        aa, ab, bb = ((1 - w) ** 2).sum(1), ((1 - w) * w).sum(1), (w**2).sum(1)
        det = aa * bb - ab * ab
        ok = det > 1e-6
        safe = np.where(ok, det, 1)[:, None]
        pa, pb = np.einsum("ni,nij->nj", 1 - w, blocks), np.einsum("ni,nij->nj", w, blocks)
        new_first = quantize((pa * bb[:, None] - pb * ab[:, None]) / safe)
        new_second = quantize((pb * aa[:, None] - pa * ab[:, None]) / safe)
        new_indices, new_error = choose(blocks, new_first, new_second)
        better = ok & (new_error < error)
        first[better], second[better] = new_first[better], new_second[better]
        indices[better], error[better] = new_indices[better], new_error[better]
    flip = indices[:, 0] >= 8  # El primer índice se guarda sin su bit más alto.
    first[flip], second[flip] = second[flip].copy(), first[flip].copy()
    indices[flip] = 15 - indices[flip]
    print("error medio por canal:", round(float(np.sqrt(error.mean() / 48)), 2))
    return pack(first, second, indices)


def pack(first, second, indices):
    low = np.full(len(first), 1 << 6, dtype=np.uint64)
    high = np.zeros(len(first), dtype=np.uint64)
    position = 7
    fields = [(e[:, c], 7) for c in range(3) for e in (first, second)]
    opaque = np.full(len(first), 127)
    ones = np.ones(len(first), dtype=np.int64)
    fields += [(opaque, 7), (opaque, 7), (ones, 1), (ones, 1)]
    fields += [(indices[:, i], 3 if i == 0 else 4) for i in range(16)]
    for value, bits in fields:
        value = value.astype(np.uint64)
        if position < 64:
            low |= value << np.uint64(position)
            if position + bits > 64:
                high |= value >> np.uint64(64 - position)
        else:
            high |= value << np.uint64(position - 64)
        position += bits
    assert position == 128
    return np.stack([low, high], 1).astype("<u8").tobytes()


def main():
    pixels = load(sys.argv[1])
    data = encode(pixels)
    assert len(data) == WIDTH * HEIGHT
    with open(sys.argv[2], "wb") as output:
        output.write(data)
    if len(sys.argv) > 3:
        Image.fromarray(np.round(pixels).astype(np.uint8)).save(sys.argv[3])


if __name__ == "__main__":
    main()
