#!/usr/bin/env python3
"""Convierte un póster en la imagen de la pestaña de Pelotón Caos.

    python3 tools/make_background.py imagen.jpg salida.bc7 [vista_previa.png]

El juego guarda sus imágenes en BC7: bloques de 4x4 píxeles de 16 bytes cada uno.
Aquí usamos solo el "modo 6": dos colores (con su opacidad) por bloque y 16 mezclas.
"""
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

WIDTH, HEIGHT = 1920, 1080
SCALE = 2  # Se dibuja al doble y se reduce al final, para que los bordes queden suaves.
POSTER_HEIGHT = 760
PAPER_BORDER = 12
PAPER_COLOR = (236, 230, 216)
CENTER = (1330, 490)  # Entre la barra de pestañas y la de los botones, a la derecha del texto.
TILT = 3  # Grados: la misma inclinación que los textos del menú.
WEIGHTS = np.array([0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64])


def paper_mask(size, margin, seed):
    """Un papel con los bordes un poco irregulares, como recortado a mano."""
    width, height = size
    rng = np.random.default_rng(seed)
    points = []
    corners = [(margin, margin), (width - margin, margin), (width - margin, height - margin), (margin, height - margin)]
    for (x0, y0), (x1, y1) in zip(corners, corners[1:] + corners[:1]):
        steps = max(abs(x1 - x0), abs(y1 - y0)) // 28
        for t in np.arange(steps) / steps:
            points.append((x0 + (x1 - x0) * t + rng.uniform(-3, 3), y0 + (y1 - y0) * t + rng.uniform(-3, 3)))
    mask = Image.new("L", size, 0)
    ImageDraw.Draw(mask).polygon(points, fill=255)
    return mask


def compose(path):
    """El póster pegado a la derecha, inclinado como el resto del menú. Lo demás queda transparente."""
    art = Image.open(path).convert("RGB")
    width = round(POSTER_HEIGHT * art.width / art.height)
    art = art.resize((width * SCALE, POSTER_HEIGHT * SCALE), Image.LANCZOS)
    border = PAPER_BORDER * SCALE
    size = (art.width + 4 * border, art.height + 4 * border)
    sheet = Image.new("RGB", size, PAPER_COLOR)
    sheet.paste(art, (2 * border, 2 * border))
    mask = paper_mask(size, border, seed=7)

    canvas_size = (WIDTH * SCALE, HEIGHT * SCALE)
    angle = dict(expand=True, resample=Image.BICUBIC)
    sheet, mask = sheet.rotate(TILT, fillcolor=PAPER_COLOR, **angle), mask.rotate(TILT, **angle)
    corner = (CENTER[0] * SCALE - sheet.width // 2, CENTER[1] * SCALE - sheet.height // 2)
    shadow = Image.new("L", canvas_size, 0)
    shadow.paste(mask, (corner[0] + 14 * SCALE, corner[1] + 18 * SCALE))
    shadow = shadow.filter(ImageFilter.GaussianBlur(16 * SCALE)).point(lambda v: round(v * 0.75))
    canvas = Image.merge("RGBA", (Image.new("L", canvas_size, 0),) * 3 + (shadow,))
    layer = Image.new("RGBA", canvas_size, (0, 0, 0, 0))
    layer.paste(sheet, corner)
    alpha = Image.new("L", canvas_size, 0)
    alpha.paste(mask, corner)
    layer.putalpha(alpha)
    canvas.alpha_composite(layer)
    return np.asarray(canvas.resize((WIDTH, HEIGHT), Image.LANCZOS), dtype=np.float64)


def quantize(color):
    """8 bits con el último siempre en 1 (así la opacidad puede ser 255; el mínimo, 1, no se nota)."""
    return np.clip(np.round((color - 1) / 2), 0, 127).astype(np.int64)


def expand(first, second):
    a, b = first * 2 + 1, second * 2 + 1
    return ((64 - WEIGHTS)[None, :, None] * a[:, None, :] + WEIGHTS[None, :, None] * b[:, None, :] + 32) >> 6


def choose(blocks, first, second):
    palette = expand(first, second)
    error = ((blocks[:, :, None, :] - palette[:, None, :, :]) ** 2).sum(-1)
    return error.argmin(-1), error.min(-1).sum(-1)


def encode(pixels):
    blocks = pixels.reshape(HEIGHT // 4, 4, WIDTH // 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 4)
    mean = blocks.mean(1, keepdims=True)
    centered = blocks - mean
    _, vectors = np.linalg.eigh(np.einsum("nij,nik->njk", centered, centered))
    axis = vectors[:, :, 3]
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
    print("error medio por canal:", round(float(np.sqrt(error.mean() / 64)), 2))
    return pack(first, second, indices)


def pack(first, second, indices):
    low = np.full(len(first), 1 << 6, dtype=np.uint64)
    high = np.zeros(len(first), dtype=np.uint64)
    position = 7
    fields = [(e[:, c], 7) for c in range(4) for e in (first, second)]
    ones = np.ones(len(first), dtype=np.int64)
    fields += [(ones, 1), (ones, 1)]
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
    pixels = compose(sys.argv[1])
    data = encode(pixels)
    assert len(data) == WIDTH * HEIGHT
    with open(sys.argv[2], "wb") as output:
        output.write(data)
    if len(sys.argv) > 3:
        Image.fromarray(np.round(pixels).astype(np.uint8)).save(sys.argv[3])


if __name__ == "__main__":
    main()
