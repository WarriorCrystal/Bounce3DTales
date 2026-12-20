#!/usr/bin/env python3
"""Home Menu presentation, made from the resources assets.py extracted.

usage: python -E -P banner.py romfsdir outdir
Writes icon.png (48x48), banner.png (256x128, transparent) and banner.wav
(under three seconds of the level music, the Home Menu's limit).
"""
import array
import pathlib
import sys
import wave

from PIL import Image, ImageDraw

RATE = 22050
CLIP_SECONDS = 2.9
# The track that plays inside a level, named as assets.py names it.
LEVEL_MUSIC = 'fa1b3eef.pcm'


def cut_logo(romfs):
    """The logo without the white square it ships on (same rule as lower.cpp)."""
    logo = Image.open(romfs / 'j.png').convert('RGBA')
    w, h = logo.size
    px = logo.load()
    white = lambda x, y: min(px[x, y][:3])
    outside = set()
    pending = [(x, y) for x in range(w) for y in (0, h - 1)] + [(x, y) for y in range(h) for x in (0, w - 1)]
    while pending:
        x, y = pending.pop()
        if 0 <= x < w and 0 <= y < h and (x, y) not in outside and white(x, y) >= 235:
            outside.add((x, y))
            pending += [(x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)]
    edge = {}
    for x, y in outside:
        for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
            if 0 <= nx < w and 0 <= ny < h and (nx, ny) not in outside:
                edge[nx, ny] = min(255, (255 - white(nx, ny)) * 2)
    for p in outside:
        px[p] = (0, 0, 0, 0)
    for p, alpha in edge.items():
        px[p] = px[p][:3] + (alpha,)
    return logo.crop(logo.getbbox())


def fit(image, width, height):
    scale = min(width / image.width, height / image.height)
    return image.resize((round(image.width * scale), round(image.height * scale)), Image.LANCZOS)


def banner(romfs, logo):
    canvas = Image.new('RGBA', (256, 128), (0, 0, 0, 0))
    flower = Image.open(romfs / 'af.png').convert('RGBA').crop((123, 0, 185, 96))
    flower = fit(flower, 56, 84)
    canvas.alpha_composite(flower, (0, 128 - flower.height))
    canvas.alpha_composite(flower.transpose(Image.FLIP_LEFT_RIGHT), (256 - flower.width, 128 - flower.height))
    big = fit(logo, 188, 126)
    canvas.alpha_composite(big, ((256 - big.width) // 2, (128 - big.height) // 2))
    return canvas


def icon(logo):
    back = Image.new('RGBA', (48, 48))
    draw = ImageDraw.Draw(back)
    for y in range(48):
        draw.line([(0, y), (47, y)], fill=(74 + y, 146 + y * 3 // 2, 228 + y // 2, 255))
    small = fit(logo, 47, 46)
    back.alpha_composite(small, ((48 - small.width) // 2, (48 - small.height) // 2))
    return back.convert('RGB')


def clip(romfs, out):
    track = romfs.parent / 'pcm' / LEVEL_MUSIC
    if not track.exists():  # a different release of the game: take its longest tune
        track = max(track.parent.glob('*.pcm'), key=lambda f: f.stat().st_size)
    pcm = array.array('h', track.read_bytes())
    start = next((i for i, v in enumerate(pcm) if abs(v) > 200), 0)
    pcm = pcm[start:start + int(RATE * CLIP_SECONDS)]
    fade = int(RATE * 0.5)
    for i in range(fade):
        pcm[len(pcm) - fade + i] = int(pcm[len(pcm) - fade + i] * (fade - i) / fade)
    with wave.open(str(out), 'wb') as w:
        w.setnchannels(2)  # the Home Menu stays silent with a mono clip
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(array.array('h', [v for v in pcm for _ in range(2)]).tobytes())


def main():
    romfs, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    logo = cut_logo(romfs)
    banner(romfs, logo).save(out / 'banner.png')
    icon(logo).save(out / 'icon.png')
    clip(romfs, out / 'banner.wav')
    print('banner, icon and music clip written to %s' % out)


if __name__ == '__main__':
    main()
