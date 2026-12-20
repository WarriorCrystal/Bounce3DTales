#!/usr/bin/env python3
"""Builds the resource folder (romfs) from the game jar.

usage: python -E -P assets.py game.jar outdir fontdir soundfont.sf2 midi2pcm
Also writes the 48x48 launcher icon and, in pcm/, the uncompressed music next to outdir.
Needs Pillow.
"""
import pathlib
import struct
import subprocess
import sys
import tempfile
import zipfile

from PIL import Image, ImageDraw, ImageFont

SIZE = 16
HEIGHT, BASELINE = 20, 15
# Styles in the order the runtime numbers them: italic, bold, plain.
FACES = ['DejaVuSansCondensed-Oblique.ttf', 'DejaVuSansCondensed-Bold.ttf', 'DejaVuSansCondensed.ttf']
# The languages platform_3ds.cpp can ask for, and the game's fallback.
LANGUAGES = ('en-US', 'fr', 'de', 'it', 'es-ES', 'nl-NL', 'pt-PT', 'ru-RU', 'xx')
RANGES = [(0x20, 0x7f), (0xa0, 0x250), (0x370, 0x400), (0x400, 0x500), (0x2010, 0x2060), (0x20ac, 0x20ad),
          (0x2122, 0x2123)]


def metrics(face, ch):
    try:
        return face.getbbox(ch, anchor='ls'), face.getlength(ch)
    except RuntimeError:
        # Pillow's text shaper rejects some control characters (U+2029, for one).
        # They have no ink, so an empty glyph is the right result for them.
        return (0, 0, 0, 0), 0


def font(fontdir, out):
    blob = b''
    for name in FACES:
        face = ImageFont.truetype(str(fontdir / name), SIZE)
        records, pixels = [], bytearray()
        for code in [c for a, b in RANGES for c in range(a, b)]:
            ch = chr(code)
            (left, top, right, bottom), advance = metrics(face, ch)
            w, h = max(0, right - left), max(0, bottom - top)
            if w and h:
                image = Image.new('L', (w, h))
                ImageDraw.Draw(image).text((-left, -top), ch, font=face, fill=255, anchor='ls')
                data = image.tobytes()
            else:
                w = h = 0
                data = b''
            records.append(struct.pack('<HbbBBBBI', code, left, top, w, h, round(advance), 0, len(pixels)))
            pixels += data
        blob += struct.pack('<HHII', HEIGHT, BASELINE, len(records), len(pixels)) + b''.join(records) + bytes(pixels)
    out.write_bytes(blob)


def fnv1a(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xffffffff
    return h


def main():
    jar, out, fontdir, soundfont, synth = sys.argv[1:6]
    out = pathlib.Path(out)
    pcm = out.parent / 'pcm'
    pcm.mkdir(parents=True, exist_ok=True)
    (out / 'music').mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(jar) as z, tempfile.TemporaryDirectory() as tmp:
        for info in z.infolist():
            name = info.filename
            # Only plain relative paths: the jar is untrusted input.
            parts = name.split('/')
            if info.is_dir() or name.endswith('.class') or any(p in ('', '.', '..') or ':' in p or '\\' in p for p in parts):
                continue
            if name.startswith('lang.') and name[5:] not in LANGUAGES:
                continue
            data = z.read(info)
            if data[:4] == b'MThd':
                midi = pathlib.Path(tmp) / 'song.mid'
                midi.write_bytes(data)
                track = '%08x' % fnv1a(data)
                subprocess.run([synth, soundfont, str(midi), str(pcm / (track + '.pcm')),
                                str(out / 'music' / (track + '.dsp'))], check=True)
            target = out.joinpath(*parts)
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
    font(pathlib.Path(fontdir), out / 'font.bin')
    icon = Image.open(out / 'icon.png').convert('RGBA').resize((48, 48), Image.LANCZOS)
    back = Image.new('RGBA', (48, 48), (64, 28, 0, 255))
    back.alpha_composite(icon)
    back.convert('RGB').save(out.parent / 'icon48.png')
    size = sum(f.stat().st_size for f in out.rglob('*') if f.is_file())
    print('assets: %d KB' % (size // 1024))


if __name__ == '__main__':
    main()
