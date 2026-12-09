#!/usr/bin/env python3
"""
Converts the official game files (the assets submodule) into what the 3DS build reads from the SD card:

  python3 3ds/tools/convert_assets.py                     # tutorial and week 1
  python3 3ds/tools/convert_assets.py --songs bopeebo,fresh
  python3 3ds/tools/convert_assets.py --out <folder>      # default: 3ds/build-data/funkin3ds

Output (copy the folder to sdmc:/3ds/funkin3ds/):
  songs.txt                  one line per song version: id|name|difficulties|player|opponent|girlfriend|stage|variation|song|note style
  songs/<id>/<diff>.chart    notes, tempo changes and camera events (binary, see source/chart.c)
  songs/<id>/music.ogg       instrumental mixed with the opponent's vocals (Vorbis, 32 kHz)
  songs/<id>/voices.ogg      the player's vocals, muted on a miss like in the game
  gfx/<name>.atl + .N.t3x    texture atlases: characters, stages and the HUD (see source/atlas.c)

Nothing here is committed: the game files stay The Funkin' Crew's and are generated locally from the submodule.
Everything is pre-scaled to the 3DS top screen (400x240; the game's 1280x720 world at 1/3 times the stage zoom),
and Adobe Animate characters are baked into plain frames (animate_atlas.py).
"""
import argparse
import hashlib
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET

from PIL import Image, ImageChops

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from animate_atlas import AnimateAtlas  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
ASSETS = os.path.join(ROOT, 'assets')
DEVKITPRO = os.environ.get('DEVKITPRO', '/opt/devkitpro')
TEX3DS = os.path.join(DEVKITPRO, 'tools', 'bin', 'tex3ds')

SCREEN_SCALE = 400 / 1280  # game world pixels -> 3DS top screen pixels (same horizontal view as the game)
PAGE_MAX = 1024           # largest texture the 3DS GPU takes
BPP = {'rgba8': 32, 'rgba4': 16, 'rgb565': 16, 'etc1a4': 8, 'etc1': 4}
ART_FORMAT = 'etc1a4'     # characters and stages: 8 bits per pixel, a quarter of RGBA8
DEFAULT_SONGS = ['tutorial', 'bopeebo', 'fresh', 'dadbattle']
DIFFS = ['easy', 'normal', 'hard']
DIRS = ['Left', 'Down', 'Up', 'Right']


def asset_path(ref, ext, libraries=None):
    """'shared:characters/bf' -> assets/shared/images/characters/bf<ext>; plain paths look in `libraries`, shared and
    preload."""
    lib, _, path = ref.rpartition(':')
    for library in ([lib] if lib else (libraries or []) + ['shared', 'preload']):
        p = os.path.join(ASSETS, library, 'images', path + ext)
        if os.path.exists(p):
            return p
    return None


# ------------------------------------------------------------------ atlases


class AtlasBuilder:
    """Collects frames and named animations, packs them into texture pages and writes <name>.atl + pages."""

    def __init__(self, name, fmt='rgba4'):
        self.name = name
        self.fmt = fmt
        self.frames = []   # (image, left, top)
        self.hashes = {}
        self.anims = []    # (name, [frame ids], fps, loop, offx, offy)
        self.meta = {}

    def add_frame(self, img, left=0, top=0):
        # Crop to the visible pixels (exports often keep transparent margins): less texture memory, and layouts
        # measure what is really drawn. The frame's position moves with the crop.
        if img.mode == 'RGBA':
            box = img.getchannel('A').getbbox()
            if box and box != (0, 0, img.width, img.height):
                img = img.crop(box)
                left, top = left + box[0], top + box[1]
        key = hashlib.sha1(img.tobytes() + struct.pack('<ii', left, top) + struct.pack('<ii', *img.size)).digest()
        if key in self.hashes:
            return self.hashes[key]
        self.hashes[key] = len(self.frames)
        self.frames.append((img, int(left), int(top)))
        return len(self.frames) - 1

    def add_anim(self, name, ids, fps=24, loop=False, offset=(0, 0)):
        self.anims.append((name, ids, fps, loop, int(round(offset[0])), int(round(offset[1]))))

    def _pack_width(self, width):
        order = sorted(range(len(self.frames)), key=lambda i: (-self.frames[i][0].height, -self.frames[i][0].width))
        pages, place = [], {}
        for i in order:
            w, h = self.frames[i][0].size
            w, h = w + 2, h + 2  # 1px padding so linear filtering does not bleed
            if w > width or h > PAGE_MAX:
                return None, None
            for p, page in enumerate(pages):
                spot = page.fit(w, h)
                if spot:
                    place[i] = (p,) + spot
                    break
            else:
                pages.append(_Shelf(width))
                place[i] = (len(pages) - 1,) + pages[-1].fit(w, h)
        return pages, place

    def _pack(self):
        # Every page is padded to powers of two on the GPU, so try several page widths and keep the layout that
        # wastes the least texture memory.
        best = None
        for width in (128, 256, 512, 1024):
            pages, place = self._pack_width(width)
            if pages is None:
                continue
            area = sum(_pot(pg.width) * _pot(pg.height) for pg in pages)
            if best is None or area < best[0]:
                best = (area, pages, place)
        if best is None:
            raise SystemExit(f'[convert] {self.name}: a frame is larger than a texture page')
        return best[1], best[2]

    def write(self, out_dir):
        pages, place = self._pack()
        os.makedirs(out_dir, exist_ok=True)
        sizes = []
        for p, page in enumerate(pages):
            w, h = _pot(page.width), _pot(page.height)
            sheet = Image.new('RGBA', (w, h), (0, 0, 0, 0))
            for i, (pp, x, y) in place.items():
                if pp == p:
                    sheet.alpha_composite(self.frames[i][0], (x + 1, y + 1))
            png = os.path.join(out_dir, f'{self.name}.{p}.png')
            sheet.save(png)
            subprocess.run([TEX3DS, '-f', self.fmt, '-z', 'none', '-o', os.path.join(out_dir, f'{self.name}.{p}.t3x'), png],
                           check=True, capture_output=True)
            os.remove(png)
            sizes.append((w, h))
        blob = bytearray(b'FAT2')
        meta = self.meta
        blob += struct.pack('<HHH', len(pages), len(self.frames), len(self.anims))
        blob += struct.pack('<hhhh', meta.get('originX', 0), meta.get('originY', 0), meta.get('camX', 0), meta.get('camY', 0))
        blob += struct.pack('<HH', meta.get('singSteps', 32), meta.get('danceEvery', 4))  # sing steps in 1/4 step units
        # Scale the engine draws at (art the game enlarges is stored at its own size) and flags (1: pixel art).
        blob += struct.pack('<HH', round(meta.get('drawScale', 1.0) * 1000), 1 if meta.get('pixel') else 0)
        for w, h in sizes:
            blob += struct.pack('<HH', w, h)
        for i, (img, left, top) in enumerate(self.frames):
            p, x, y = place[i]
            blob += struct.pack('<BxHHHHhh', p, x + 1, y + 1, img.width, img.height, left, top)
        for name, ids, fps, loop, ox, oy in self.anims:
            nb = name.encode()[:23]
            blob += nb + b'\0' * (24 - len(nb))
            blob += struct.pack('<HBBhh', len(ids), fps, 1 if loop else 0, ox, oy)
            blob += struct.pack(f'<{len(ids)}H', *ids)
        with open(os.path.join(out_dir, f'{self.name}.atl'), 'wb') as f:
            f.write(blob)
        px = sum(w * h for w, h in sizes)
        print(f'[convert] {self.name}: {len(self.frames)} frames, {len(self.anims)} anims, {len(pages)} page(s) {sizes}, '
              f'{px * BPP[self.fmt] // 8 // 1024} KB of texture')


class _Shelf:
    def __init__(self, limit=PAGE_MAX):
        self.limit = limit
        self.shelves = []  # [y, height, x]
        self.width = 0
        self.height = 0

    def fit(self, w, h):
        for s in self.shelves:
            if h <= s[1] and s[2] + w <= self.limit:
                x = s[2]
                s[2] += w
                self.width = max(self.width, s[2])
                return x, s[0]
        y = self.height
        if y + h > PAGE_MAX:
            return None
        self.shelves.append([y, h, w])
        self.height = y + h
        self.width = max(self.width, w)
        return 0, y


def _pot(n):
    p = 8
    while p < n:
        p *= 2
    return p


def up_to_date(dst, *sources):
    """True when `dst` exists and is newer than every source (audio and video are only re-encoded when needed)."""
    if not os.path.exists(dst):
        return False
    t = os.path.getmtime(dst)
    return all(os.path.getmtime(src) <= t for src in sources if src and os.path.exists(src))


def downscale(img, factor, pixel=False):
    w, h = max(1, round(img.width * factor)), max(1, round(img.height * factor))
    return img.resize((w, h), Image.NEAREST if pixel else Image.LANCZOS)


class Sparrow:
    def __init__(self, png, xml):
        self.image = Image.open(png).convert('RGBA')
        self.frames = []
        for st in ET.parse(xml).getroot().iter('SubTexture'):
            a = st.attrib
            x, y, w, h = (int(float(a[k])) for k in ('x', 'y', 'width', 'height'))
            crop = self.image.crop((x, y, x + w, y + h))
            if a.get('rotated') == 'true':
                crop = crop.rotate(90, expand=True)
            self.frames.append((a['name'], crop, -int(float(a.get('frameX', 0))), -int(float(a.get('frameY', 0)))))

    def prefix(self, prefix):
        out = [f for f in self.frames if f[0].startswith(prefix)]
        return sorted(out, key=lambda f: f[0])


class Packer(Sparrow):
    """Sprite-sheet packer atlas: png + txt lines 'name = x y w h' (the game's spirit)."""

    def __init__(self, png, txt):
        self.image = Image.open(png).convert('RGBA')
        self.frames = []
        for line in open(txt, encoding='utf-8'):
            if '=' not in line:
                continue
            name, rect = line.split('=', 1)
            x, y, w, h = (int(v) for v in rect.split())
            self.frames.append((name.strip(), self.image.crop((x, y, x + w, y + h)), 0, 0))


# ------------------------------------------------------------------ characters


SPEAKERS = 'speakers'  # the symbol of Girlfriend's speakers in her Animate atlases (gf, gfCar, gf-christmas, ...)


def split_speakers(atlas, ref, scale, full):
    """The parts of a frame drawn in order: [back, speakers, front], each (image, left, top) or None (Girlfriend's
    hair goes behind her speakers, the rest of her in front). None when drawing the parts in that order would not
    give the same picture."""
    parts = [atlas.render(ref, scale, {SPEAKERS}, part) for part in ('back', 'mark', 'front')]
    if not parts[1]:
        return None
    img, left, top = full
    canvas = Image.new('RGBA', img.size, (0, 0, 0, 0))
    for p in parts:
        if p:
            canvas.alpha_composite(p[0], (p[1] - left, p[2] - top))
    diff = ImageChops.difference(canvas, img).getextrema()
    if max(hi for _, hi in diff) > 8:
        return None
    return [even(*p) if p else None for p in parts]


EMPTY = Image.new('RGBA', (1, 1), (0, 0, 0, 0))


def merge_layers(layers):
    """Draws (image, left, top) layers (None skipped) in order onto one image: (image, left, top)."""
    layers = [l for l in layers if l]
    x0 = min(math.floor(l) for _, l, _ in layers)
    y0 = min(math.floor(t) for _, _, t in layers)
    x1 = max(math.ceil(l + im.width) for im, l, _ in layers)
    y1 = max(math.ceil(t + im.height) for im, _, t in layers)
    canvas = Image.new('RGBA', (x1 - x0, y1 - y0), (0, 0, 0, 0))
    for im, l, t in layers:
        canvas.alpha_composite(im, (round(l - x0), round(t - y0)))
    return canvas, x0, y0


def even(img, left, top):
    """Pads a supersampled part to even coordinates, so both parts land on the same pixels once halved."""
    px, py = left % 2, top % 2
    if px or py:
        pad = Image.new('RGBA', (img.width + px, img.height + py), (0, 0, 0, 0))
        pad.paste(img, (px, py))
        img, left, top = pad, left - px, top - py
    return img, left, top


def add_flipped(atl, img, left, top, flip):
    if flip:
        img = img.transpose(Image.FLIP_LEFT_RIGHT)
        left = -(left + img.width)
    return atl.add_frame(img, round(left), round(top))


def bake_character(char_id, zoom, out_dir):
    path = os.path.join(ASSETS, 'preload', 'data', 'characters', char_id + '.json')
    data = json.load(open(path, encoding='utf-8'))
    full = SCREEN_SCALE * zoom * float(data.get('scale', 1.0))
    # Stage.addCharacter: the player gets flipX = !data.flipX (Boyfriend's art faces the other way), the others data.flipX.
    flip = bool(data.get('flipX', False)) != (char_id in PLAYERS)
    pixel = bool(data.get('isPixel', False))
    # Art the game enlarges (pixel characters at 6x) is stored at its own size and scaled by the GPU when drawn.
    scale = min(full, 1.0)
    draw_scale = full / scale
    atl = AtlasBuilder('char-' + char_id, fmt=ART_FORMAT)
    render = data.get('renderType', 'sparrow')
    main_ref = data.get('assetPath', '')
    sources = {}

    def frames_for(anim, split=False):
        """[(image, left, top, under)]: under is None, or (back, speakers) when the speakers are baked apart; each
        (image, left, top), back None when nothing is drawn behind them."""
        ref = anim.get('assetPath') or main_ref
        if render in ('animateatlas', 'multianimateatlas'):
            folder = asset_path(ref, '')
            if folder is None or not os.path.isdir(folder):
                return []
            atlas = sources.setdefault(folder, AnimateAtlas(folder))
            refs = atlas.label_frames(anim['prefix'])
            if anim.get('frameIndices'):
                refs = [refs[i] for i in anim['frameIndices'] if i < len(refs)]
            out = []
            for r in refs:
                got = atlas.render(r, scale * 2)  # supersampled, then halved for smooth edges
                if not got:
                    continue
                img, left, top = got
                layers = split_speakers(atlas, r, scale * 2, got) if split and SPEAKERS in atlas.symbols else None
                if layers and layers[2]:
                    half = [(downscale(p[0], 0.5), p[1] / 2, p[2] / 2) if p else None for p in layers]
                    out.append(half[2] + ((half[0], half[1]),))
                else:
                    out.append((downscale(img, 0.5), left / 2, top / 2, None))
            return out
        png = asset_path(ref, '.png')
        xml = asset_path(ref, '.txt' if render == 'packer' else '.xml')
        if not png or not xml:
            return []
        if png not in sources:
            sources[png] = Packer(png, xml) if render == 'packer' else Sparrow(png, xml)
        sp = sources[png]
        fr = sp.prefix(anim['prefix'])
        if anim.get('frameIndices'):
            fr = [fr[i] for i in anim['frameIndices'] if i < len(fr)]
        return [(downscale(img, scale, pixel), fx * scale, fy * scale, None) for _, img, fx, fy in fr]

    wanted = re.compile(r'^(idle|danceLeft|danceRight|sing(LEFT|DOWN|UP|RIGHT)(miss)?|hey|cheer|scared|hairBlow|hairFall|shoot[1-4]|combo\d+|drop\d+)$')
    origin = None
    # Like Flixel's animation.add, a later animation with the same name replaces an earlier one (bf-holding-gf
    # defines singUP twice: first as its death loop, then as the real one).
    latest = {}
    for anim in data['animations']:
        latest[anim['name']] = anim
    for anim in data['animations']:
        if not wanted.match(anim['name']) or latest[anim['name']] is not anim:
            continue
        frames = frames_for(anim, split=True)
        if not frames:
            continue
        fps = int(anim.get('frameRate', 24))
        if len(frames) > 8 and fps >= 24:  # long animations at 12 fps: half the texture memory, hardly visible at 240p
            frames, fps = frames[::2], fps // 2
        # Reactions (scared, hair, combo, drop, hey, cheer) play now and then: at most 8 frames, spread evenly.
        if not re.match(r'^(idle|danceLeft|danceRight|sing)', anim['name']) and len(frames) > 8:
            step = len(frames) / 8
            fps = max(1, round(fps / step))
            frames = [frames[int(i * step)] for i in range(8)]
        # Speakers baked apart (Girlfriend's): "~<name>" holds the speakers drawn under each frame of <name> and
        # "~~<name>" what goes behind them (her hair). The speakers repeat across her animations, so they are stored
        # once instead of inside every frame of hers. All or none of an animation's frames are split.
        split = all(f[3] for f in frames)
        ids, spk_ids, back_ids = [], [], []
        for img, left, top, under in frames:
            if under and not split:
                img, left, top = merge_layers([under[0], under[1], (img, left, top)])
            ids.append(add_flipped(atl, img, left, top, flip))
            if split:
                spk_ids.append(add_flipped(atl, *under[1], flip))
                back_ids.append(add_flipped(atl, *under[0], flip) if under[0] else atl.add_frame(EMPTY))
        off = anim.get('offsets') or [0, 0]
        loop = bool(anim.get('looped', False))
        atl.add_anim(anim['name'], ids, fps, loop, (off[0] * scale, off[1] * scale))
        if split:
            atl.add_anim('~' + anim['name'], spk_ids, fps, loop, (off[0] * scale, off[1] * scale))
            if any(f[3][0] for f in frames):
                atl.add_anim('~~' + anim['name'], back_ids, fps, loop, (off[0] * scale, off[1] * scale))
        if origin is None and anim['name'] in ('idle', 'danceLeft'):
            boxes = [atl.frames[ids[0]]] + ([atl.frames[spk_ids[0]]] if split else []) + \
                    ([atl.frames[back_ids[0]]] if split and frames[0][3][0] else [])
            x0 = min(l for _, l, _ in boxes)
            x1 = max(l + im.width for im, l, _ in boxes)
            y1 = max(t + im.height for im, _, t in boxes)
            origin = ((x0 + x1) / 2, y1)
    if origin is None:
        print(f'[convert] WARNING {char_id}: no idle animation could be baked, character skipped')
        return False
    # Death animations go to their own atlas (death-<id>), loaded only on a game over.
    death = AtlasBuilder('death-' + char_id, fmt=ART_FORMAT)
    for anim in data['animations']:
        if anim['name'] not in ('firstDeath', 'deathLoop', 'deathConfirm'):
            continue
        frames = frames_for(anim)
        if not frames:
            continue
        fps = int(anim.get('frameRate', 24))
        if len(frames) > 8 and fps >= 24:
            frames, fps = frames[::2], fps // 2
        ids = [add_flipped(death, img, left, top, flip) for img, left, top, _ in frames[:40]]
        off = anim.get('offsets') or [0, 0]
        death.add_anim(anim['name'], ids, fps, anim['name'] == 'deathLoop', (off[0] * scale, off[1] * scale))
    goff = data.get('offsets') or [0, 0]
    cam = data.get('cameraOffsets') or [0, 0]
    # The game puts a character's feet (centre bottom of its idle frame) on the stage position, plus its offsets.
    atl.meta = {'originX': int(round(origin[0] - goff[0] * scale)), 'originY': int(round(origin[1] - goff[1] * scale)),
                'camX': int(round(cam[0] * scale)), 'camY': int(round(cam[1] * scale)),  # baked units, times drawScale
                'singSteps': int(float(data.get('singTime', 8.0)) * 4), 'danceEvery': int(float(data.get('danceEvery', 1)) * 4),
                'drawScale': draw_scale, 'pixel': pixel}
    atl.write(out_dir)
    if death.anims:
        death.meta = dict(atl.meta)
        death.write(out_dir)
    return True


# ------------------------------------------------------------------ stages


ANIM_PROP_MAX_FRAMES = 12
ANIM_PROP_MAX_PIXELS = 600_000  # a prop whose frames need more texture than this stays static


def bake_animated_prop(atl, lines, key, prop, sp, pos, s, full, baked, pixel):
    """Bakes a stage prop's animation(s): danceLeft/danceRight when it dances on the beat, else its starting one.
    At most 12 frames at 12 fps; returns False if a frame does not fit a texture page."""
    anims = {a['name']: a for a in prop['animations']}
    if 'danceLeft' in anims and 'danceRight' in anims:
        names = ['danceLeft', 'danceRight']
    else:
        start = prop.get('startingAnimation') or prop['animations'][0]['name']
        names = [start if start in anims else prop['animations'][0]['name']]
    baked_anims = []
    for name in names:
        an = anims[name]
        frames = sp.prefix(an.get('prefix') or '') if an.get('prefix') else list(sp.frames)
        if an.get('frameIndices'):
            frames = [frames[i] for i in an['frameIndices'] if i < len(frames)]
        if not frames:
            return False
        fps = int(an.get('frameRate', 24))
        if len(frames) > 8 and fps >= 24:
            frames, fps = frames[::2], fps // 2
        if len(frames) > ANIM_PROP_MAX_FRAMES:
            step = len(frames) / ANIM_PROP_MAX_FRAMES
            fps = max(1, round(fps / step))
            frames = [frames[int(i * step)] for i in range(ANIM_PROP_MAX_FRAMES)]
        out = []
        for _, img, ox, oy in frames:
            small = img.resize((max(1, round(img.width * baked[0])), max(1, round(img.height * baked[1]))),
                               Image.NEAREST if pixel else Image.LANCZOS)
            if small.width + 2 > PAGE_MAX or small.height + 2 > PAGE_MAX:
                return False
            out.append((small, round(ox * baked[0]), round(oy * baked[1])))
        baked_anims.append((name, out, fps, bool(an.get('looped', False))))
    pixels = sum(img.width * img.height for _, out, _, _ in baked_anims for img, _, _ in out)
    if pixels > ANIM_PROP_MAX_PIXELS * (2 if pixel else 1):  # pixel art is stored at its own (small) size
        return False
    names_out = []
    for name, out, fps, looped in baked_anims:
        ids = [atl.add_frame(img, left, top) for img, left, top in out]
        anim_name = f'p{key}-{name}'
        atl.add_anim(anim_name, ids, fps, looped)
        names_out.append(anim_name)
    dance = float(prop.get('danceEvery') or 0)
    scroll = prop.get('scroll', [1, 1])
    lines.append(f"aprop|{';'.join(names_out)}|{round(pos[0] * s)}|{round(pos[1] * s)}|{scroll[0]}|{scroll[1]}|{prop.get('zIndex', 0)}"
                 f"|{full[0] / baked[0]:.4f}|{full[1] / baked[1]:.4f}|{dance}")
    return True



def bake_stage(stage_id, out_dir):
    data = json.load(open(os.path.join(ASSETS, 'preload', 'data', 'stages', stage_id + '.json'), encoding='utf-8'))
    zoom = float(data.get('cameraZoom', 1.0))
    s = SCREEN_SCALE * zoom
    libs = [data['directory']] if data.get('directory') else []
    atl = AtlasBuilder('stage-' + stage_id, fmt=ART_FORMAT)
    lines = []
    for prop in sorted(data.get('props', []), key=lambda p: p.get('zIndex', 0)):
        ref = prop.get('assetPath', '')
        sc = prop.get('scale', [1, 1])
        sc = sc if isinstance(sc, list) else [sc, sc]
        pos = prop.get('position', [0, 0])
        scroll = prop.get('scroll', [1, 1])
        z = prop.get('zIndex', 0)
        pixel = bool(prop.get('isPixel', False))
        if ref.startswith('#'):
            # A solid colour: a 1x1 graphic scaled up by the game.
            lines.append(f"rect|{ref[1:]}|{round(pos[0] * s)}|{round(pos[1] * s)}|{round(sc[0] * s)}|{round(sc[1] * s)}|{scroll[0]}|{scroll[1]}|{z}")
            continue
        img = None
        draw = (1.0, 1.0)
        if prop.get('animType') == 'animateatlas':
            folder = asset_path(ref, '', libs)
            if folder and os.path.isdir(folder):
                aa = AnimateAtlas(folder)
                start = prop.get('startingAnimation')
                prefix = next((an['prefix'] for an in prop.get('animations', []) if an['name'] == start), None)
                refs = aa.label_frames(prefix) if prefix else []
                refs = refs or aa.label_frames(next(iter(aa.labels), '')) or [('main', 0)]
                got = aa.render(refs[0], s * max(sc))
                if got:
                    img, left, top = got
                    pos = [pos[0] + left / s, pos[1] + top / s]
        else:
            png = asset_path(ref, '.png', libs)
            if not png:
                print(f'[convert] stage {stage_id}: {ref} not found, skipped')
                continue
            img = Image.open(png).convert('RGBA')
            fx, fy = s * sc[0], s * sc[1]
            bx, by = min(fx, 1.0), min(fy, 1.0)  # never enlarge in the file: the GPU scales by (fx / bx, fy / by)
            sp = None
            if prop.get('animations') or prop.get('animType') in ('sparrow', 'packer'):
                xml, txt = asset_path(ref, '.xml', libs), asset_path(ref, '.txt', libs)
                sp = Sparrow(png, xml) if xml else Packer(png, txt) if txt else None
            if sp and sp.frames and prop.get('animations'):
                if bake_animated_prop(atl, lines, len(lines), prop, sp, pos, s, (fx, fy), (bx, by), pixel):
                    continue
                # Too big to animate: its first frame, static.
                first = prop['animations'][0].get('prefix') or ''
                frames = sp.prefix(first) or sp.frames
                img = frames[0][1]
            elif sp and sp.frames:
                img = sp.frames[0][1]
            img = img.resize((max(1, round(img.width * bx)), max(1, round(img.height * by))), Image.NEAREST if pixel else Image.LANCZOS)
            draw = (fx / bx, fy / by)
        if img is None:
            continue
        tile = PAGE_MAX - 8  # wider props are cut into tiles that each fit a texture page
        for x0 in range(0, img.width, tile):
            for y0 in range(0, img.height, tile):
                piece = img.crop((x0, y0, min(img.width, x0 + tile), min(img.height, y0 + tile)))
                if not piece.getbbox():
                    continue
                fid = atl.add_frame(piece, 0, 0)
                lines.append(f"prop|{fid}|{round(pos[0] * s + x0 * draw[0])}|{round(pos[1] * s + y0 * draw[1])}|{scroll[0]}|{scroll[1]}|{z}"
                             f"|{draw[0]:.4f}|{draw[1]:.4f}|{1 if pixel else 0}|{prop.get('name', '')}")
    atl.meta = {'pixel': any(pr.get('isPixel') for pr in data.get('props', []))}
    for role, c in data.get('characters', {}).items():
        pos = c.get('position', [0, 0])
        cam = c.get('cameraOffsets', [0, 0])
        lines.append(f"char|{role}|{round(pos[0] * s)}|{round(pos[1] * s)}|{round(cam[0] * s)}|{round(cam[1] * s)}|{c.get('zIndex', 0)}")
    atl.write(out_dir)
    with open(os.path.join(out_dir, f'stage-{stage_id}.txt'), 'w') as f:
        f.write(f'zoom|{zoom}\n' + '\n'.join(lines) + '\n')
    return zoom


# ------------------------------------------------------------------ HUD


def _style_asset(style, fallback, key):
    """(path without extension, scale, isPixel) of a note style asset, from the style or its fallback."""
    for st in (style, fallback):
        a = st.get('assets', {}).get(key) if st else None
        if a and a.get('assetPath'):
            ref = a['assetPath'].replace('default:', 'preload:')
            return ref, float(a.get('scale', 1.0)), bool(a.get('isPixel', False)), a.get('data', {})
    return None, 1.0, False, {}


def bake_hud(out_dir, style_id='funkin'):
    """The play HUD of a note style (data/notestyles/<id>.json): notes, strumline, holds, splashes, judgements,
    combo numbers and countdown, plus the health bar. Pixel styles are scaled with nearest neighbour."""
    styles = os.path.join(ASSETS, 'preload', 'data', 'notestyles')
    style = json.load(open(os.path.join(styles, style_id + '.json'), encoding='utf-8'))
    fallback = json.load(open(os.path.join(styles, 'funkin.json'), encoding='utf-8')) if style_id != 'funkin' else None
    note_ref, note_scale, pixel, note_data = _style_asset(style, fallback, 'note')
    atl = AtlasBuilder('hud-' + style_id, fmt='rgba8')
    atl.meta = {'pixel': pixel}

    def sparrow(ref):
        return Sparrow(asset_path(ref, '.png', ['week6']), asset_path(ref, '.xml', ['week6']))

    def put(name, frames, scale, fps=24, limit=None):
        ids = []
        for _, img, fx, fy in frames[:limit]:
            img = downscale(img, scale, pixel)
            ids.append(atl.add_frame(img, -img.width // 2, -img.height // 2))
        if ids:
            atl.add_anim(name, ids, fps)

    s_note = note_scale * SCREEN_SCALE
    notes = sparrow(note_ref)
    strum_ref, strum_scale, _, strum_data = _style_asset(style, fallback, 'noteStrumline')
    strum = sparrow(strum_ref)
    for d in DIRS:
        low = d.lower()
        put('note' + d, notes.prefix(note_data.get(low, {}).get('prefix', 'note' + d))[:1], s_note)
        for kind, key in (('static', 'Static'), ('press', 'Press'), ('confirm', 'Confirm')):
            prefix = strum_data.get(low + key, {}).get('prefix', kind + d)
            put(kind + d, strum.prefix(prefix), strum_scale * SCREEN_SCALE, limit=4 if kind == 'confirm' else None)
    hold_ref, hold_scale, _, _ = _style_asset(style, fallback, 'holdNote')
    hold = Image.open(asset_path(hold_ref, '.png', ['week6'])).convert('RGBA')
    cw = hold.width // 8
    for i, d in enumerate(DIRS):
        for j, part in enumerate(('hold', 'end')):
            col = hold.crop(((i * 2 + j) * cw, 0, (i * 2 + j + 1) * cw, hold.height))
            col = downscale(col, hold_scale * SCREEN_SCALE, pixel)
            atl.add_anim(part + d, [atl.add_frame(col, -col.width // 2, 0)], 1)
    splash_ref, splash_scale, _, splash_data = _style_asset(style, fallback, 'noteSplash')
    if splash_ref:
        splashes = sparrow(splash_ref)
        for d in DIRS:
            first = (splash_data.get(d.lower() + 'Splashes') or [{}])[0].get('prefix')
            if first:
                put('splash' + d, splashes.prefix(first), splash_scale * SCREEN_SCALE)
    popup = os.path.join(ASSETS, 'preload', 'images', 'ui', 'popup', 'pixel' if pixel else 'funkin')
    judge_scale = 4.2 if pixel else 0.65
    for r in ('sick', 'good', 'bad', 'shit'):
        img = downscale(Image.open(os.path.join(popup, r + '.png')).convert('RGBA'), judge_scale * SCREEN_SCALE, pixel)
        atl.add_anim(r, [atl.add_frame(img, -img.width // 2, -img.height // 2)], 1)
    num_scale = 4.2 if pixel else 0.45
    for n in range(10):
        img = downscale(Image.open(os.path.join(popup, f'num{n}.png')).convert('RGBA'), num_scale * SCREEN_SCALE, pixel)
        atl.add_anim(f'num{n}', [atl.add_frame(img, -img.width // 2, -img.height // 2)], 1)
    countdown = os.path.join(ASSETS, 'shared', 'images', 'ui', 'countdown', 'pixel' if pixel else 'funkin')
    for name in ('ready', 'set', 'go'):
        p = os.path.join(countdown, name + '.png')
        if os.path.exists(p):
            img = downscale(Image.open(p).convert('RGBA'), (6.0 if pixel else 0.8) * SCREEN_SCALE, pixel)
            atl.add_anim(name, [atl.add_frame(img, -img.width // 2, -img.height // 2)], 1)
    bar = downscale(Image.open(os.path.join(ASSETS, 'shared', 'images', 'healthBar.png')).convert('RGBA'), SCREEN_SCALE)
    atl.add_anim('healthBar', [atl.add_frame(bar, -bar.width // 2, -bar.height // 2)], 1)
    atl.write(out_dir)


# ------------------------------------------------------------------ menus, sounds and weeks


def _sparrow_anim(atl, sp, name, prefix, scale, fps=24, indices=None, half_fps=True, origin='topleft', loop=False):
    """Adds a Sparrow animation; frames keep their position inside the animation's frame box."""
    frames = sp.prefix(prefix)
    if indices:
        frames = [frames[i] for i in indices if i < len(frames)]
    if half_fps and len(frames) > 8 and fps >= 24:
        frames, fps = frames[::2], fps // 2
    ids = []
    for _, img, fx, fy in frames:
        small = downscale(img, scale)
        left, top = round(fx * scale), round(fy * scale)
        if origin == 'center':
            left, top = -small.width // 2, -small.height // 2
        ids.append(atl.add_frame(small, left, top))
    atl.add_anim(name, ids, fps, loop)
    return ids


def _image_anim(atl, name, path, scale, origin='center', size=None):
    img = Image.open(path).convert('RGBA')
    img = img.resize(size, Image.LANCZOS) if size else downscale(img, scale)
    left, top = (-img.width // 2, -img.height // 2) if origin == 'center' else (0, 0)
    atl.add_anim(name, [atl.add_frame(img, left, top)], 1)


def bake_title(gfx):
    s = SCREEN_SCALE
    img = os.path.join(ASSETS, 'preload', 'images')
    atl = AtlasBuilder('title', fmt=ART_FORMAT)
    logo = Sparrow(os.path.join(img, 'logoBumpin.png'), os.path.join(img, 'logoBumpin.xml'))
    _sparrow_anim(atl, logo, 'logo', 'logo bumpin', s * 0.85)
    gf = Sparrow(os.path.join(img, 'gfDanceTitle.png'), os.path.join(img, 'gfDanceTitle.xml'))
    _sparrow_anim(atl, gf, 'danceLeft', 'gfDance', s * 0.85, indices=[30] + list(range(0, 15)))
    _sparrow_anim(atl, gf, 'danceRight', 'gfDance', s * 0.85, indices=list(range(15, 30)))
    _image_anim(atl, 'ngLogo', os.path.join(img, 'newgrounds_logo.png'), s * 0.55)
    text = AnimateAtlas(os.path.join(img, 'title-screen-text'))
    for name, label in (('pressIdle', 'Idle'), ('pressConfirm', 'Confirm')):
        refs = text.label_frames(label)[::3]  # the "press" text pulses slowly; 8 fps is enough
        ids = []
        for r in refs:
            got = text.render(r, s * 2)
            if got:
                im, left, top = got
                ids.append(atl.add_frame(downscale(im, 0.5), round(left / 2), round(top / 2)))
        atl.add_anim(name, ids, 8, True)
    atl.write(gfx)


MAIN_ITEMS = [('storymode', 'Story Mode'), ('freeplay', 'Freeplay'), ('options', 'Options'), ('credits', 'Credits')]


def bake_mainmenu(gfx):
    img = os.path.join(ASSETS, 'preload', 'images')
    atl = AtlasBuilder('mainmenu', fmt=ART_FORMAT)
    # Backgrounds sized to the top screen, slightly larger so they can scroll like the game's.
    for name in ('menuBG', 'menuBGMagenta', 'menuDesat'):
        _image_anim(atl, name, os.path.join(img, name + '.png'), 0, size=(440, 264))
    for item, _ in MAIN_ITEMS:
        sp = Sparrow(os.path.join(img, 'mainmenu', item + '.png'), os.path.join(img, 'mainmenu', item + '.xml'))
        _sparrow_anim(atl, sp, item + 'Idle', item + ' idle', SCREEN_SCALE * 0.8, origin='center', loop=True)
        _sparrow_anim(atl, sp, item + 'Selected', item + ' selected', SCREEN_SCALE * 0.8, origin='center', loop=True)
    atl.write(gfx)


def bake_freeplay(gfx, out):
    """Freeplay per player: the DJ (intro, idle, confirm), the backing card and the background art."""
    img = os.path.join(ASSETS, 'preload', 'images', 'freeplay')
    texts = []
    for player, dj, card_tint in (('bf', 'freeplay-boyfriend', (0xFF, 0xD4, 0xE9)), ('pico', 'freeplay-pico', (0xC8, 0xF0, 0xA8))):
        atl = AtlasBuilder('freeplay-' + player, fmt=ART_FORMAT)
        aa = AnimateAtlas(os.path.join(img, dj))
        for name, label, loop in (('djIntro', 'Intro', False), ('djIdle', 'Idle', True), ('djConfirm', 'Confirm', False)):
            refs = aa.label_frames(label)
            refs = refs[::2] if len(refs) > 8 else refs
            refs = refs[:24]
            ids = []
            for r in refs:
                got = aa.render(r, SCREEN_SCALE * 2)
                if got:
                    im, left, top = got
                    ids.append(atl.add_frame(downscale(im, 0.5), round(left / 2), round(top / 2)))
            atl.add_anim(name, ids, 12, loop)
        # The song capsules (SongMenuItem), sized for the bottom screen list.
        cap_name = 'freeplayCapsule_pico' if player == 'pico' else 'freeplayCapsule'
        cap_png = os.path.join(img, 'freeplayCapsule', 'capsule', cap_name + '.png')
        if os.path.exists(cap_png):
            caps = Sparrow(cap_png, cap_png[:-4] + '.xml')
            for name, prefix in (('capsuleSel', 'mp3 capsule w backing0'), ('capsuleUnsel', 'mp3 capsule w backing NOT SELECTED')):
                fr = caps.prefix(prefix)
                if fr:
                    _, im, fx, fy = fr[0]
                    im = downscale(im, 300 / im.width)
                    atl.add_anim(name, [atl.add_frame(im, 0, 0)], 1)
        bg = os.path.join(img, f'freeplayBGweek1-{player}.png')
        if os.path.exists(bg):
            _image_anim(atl, 'bgArt', bg, 0, origin='topleft', size=(300, 188))
        back = Image.open(os.path.join(img, 'pinkBack.png')).convert('RGBA')
        back = back.resize((150, 240), Image.LANCZOS)
        # BackingCard: pinkBack.color = 0xFFFFD4E9 (a multiply tint); Pico's card in green.
        r, g, b, a = back.split()
        back = Image.merge('RGBA', [ch.point(lambda v, k=k: v * k // 255) for ch, k in zip((r, g, b), card_tint)] + [a])
        atl.add_anim('card', [atl.add_frame(back, 0, 0)], 1)
        atl.write(gfx)
        data = json.load(open(os.path.join(ASSETS, 'preload', 'data', 'players', player + '.json'), encoding='utf-8')).get('freeplayDJ', {})
        texts.append('|'.join([player, data.get('text1', ''), data.get('text2', ''), data.get('text3', '')]))
    with open(os.path.join(out, 'freeplay.txt'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(texts) + '\n')


def bake_stickers(gfx, out):
    """The sticker transition (StickerSubState): the stickers of set 1 and the key click sounds."""
    folder = os.path.join(ASSETS, 'shared', 'images', 'transitionSwag', 'stickers-set-1')
    if not os.path.isdir(folder):
        return
    atl = AtlasBuilder('stickers', fmt=ART_FORMAT)
    for k, name in enumerate(sorted(n for n in os.listdir(folder) if n.endswith('.png'))):
        img = downscale(Image.open(os.path.join(folder, name)).convert('RGBA'), SCREEN_SCALE)
        atl.add_anim(f's{k}', [atl.add_frame(img, -img.width // 2, -img.height // 2)], 1)
    atl.write(gfx)
    keys = os.path.join(ASSETS, 'shared', 'sounds', 'stickersounds', 'keys')
    for k in range(1, 6):
        src = os.path.join(keys, f'keyClick{k}.ogg')
        if os.path.exists(src):
            pcm = subprocess.run(['ffmpeg', '-v', 'error', '-i', src, '-f', 's16le', '-ac', '1', '-ar', '22050', '-'],
                                 check=True, capture_output=True).stdout
            with open(os.path.join(out, 'sfx', f'sticker{k}.pcm'), 'wb') as f:
                f.write(b'SFX1' + struct.pack('<II', 22050, len(pcm) // 2) + pcm)


DIALOGUES = ['senpai', 'roses', 'thorns']  # story conversations (startConversation in the songs' scripts)


def bake_dialogue(gfx, out, songs):
    """Week 6 conversations: the boxes and portraits (pixel art) and the lines, for the dialogue before the song."""
    base = os.path.join(ASSETS, 'preload', 'data', 'dialogue')
    for conv in DIALOGUES:
        if conv not in songs:
            continue
        data = json.load(open(os.path.join(base, 'conversations', conv + '.json'), encoding='utf-8'))
        atl = AtlasBuilder('dialogue-' + conv, fmt='rgba4')
        # Pixel art at its own size; the GPU draws it at 5.4 x 400/1280 with nearest filtering.
        draw = 5.4 * SCREEN_SCALE
        atl.meta = {'pixel': True, 'drawScale': draw}
        boxes, speakers, lines = set(), set(), []
        for entry in data['dialogue']:
            boxes.add(entry['box'])
            speakers.add(entry['speaker'])
        box_text = {}
        for b in sorted(boxes):
            bd = json.load(open(os.path.join(base, 'boxes', b + '.json'), encoding='utf-8'))
            sp = Sparrow(asset_path(bd['assetPath'], '.png', ['week6']), asset_path(bd['assetPath'], '.xml', ['week6']))
            sc = float(bd.get('scale', 1)) * SCREEN_SCALE / draw
            for an in bd['animations']:
                frames = sp.prefix(an['prefix'])
                ids = [atl.add_frame(downscale(img, sc, True), round(fx * sc), round(fy * sc)) for _, img, fx, fy in frames[:16]]
                if ids:
                    atl.add_anim(f'box-{b}-{an["name"]}', ids, int(an.get('frameRate', 24)), an['name'] in ('speaking', 'idle'))
            box_text[b] = bd.get('text', {}).get('color', '#3F2021')
        sides = {}
        for spk in sorted(speakers):
            sd = json.load(open(os.path.join(base, 'speakers', spk + '.json'), encoding='utf-8'))
            sp = Sparrow(asset_path(sd['assetPath'], '.png', ['week6']), asset_path(sd['assetPath'], '.xml', ['week6']))
            sc = float(sd.get('scale', 1)) * SCREEN_SCALE / draw
            for an in sd['animations']:
                frames = sp.prefix(an['prefix'])
                ids = []
                for _, img, fx, fy in frames[:12]:
                    img = downscale(img, sc, True)
                    if sd.get('flipX'):
                        img = img.transpose(Image.FLIP_LEFT_RIGHT)
                    ids.append(atl.add_frame(img, round(fx * sc), round(fy * sc)))
                if ids:
                    atl.add_anim(f'sp-{spk}-{an["name"]}', ids, int(an.get('frameRate', 24)), False)
            sides[spk] = 'L' if (sd.get('offsets') or [0, 0])[0] < 0 else 'R'
        atl.write(gfx)
        music = (data.get('music') or {}).get('asset', '')
        backdrop = (data.get('backdrop') or {}).get('color', '#00000000')
        text_lines = [f"{backdrop}|{music}"]
        for entry in data['dialogue']:
            txt = ' '.join(entry.get('text', [])).replace('|', '/').replace('\n', ' ')
            text_lines.append('|'.join([entry['speaker'], entry.get('speakerAnimation', 'talk'), entry['box'],
                                        entry.get('boxAnimation', 'speaking'), sides.get(entry['speaker'], 'L'),
                                        box_text.get(entry['box'], '#3F2021'), txt]))
        with open(os.path.join(gfx, f'dialogue-{conv}.txt'), 'w', encoding='utf-8') as f:
            f.write('\n'.join(text_lines) + '\n')
        if music:
            src = os.path.join(ASSETS, 'week6', 'music', music + '.ogg')
            dst = os.path.join(out, 'music', music + '.ogg')
            if os.path.exists(src) and not up_to_date(dst, src):
                subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src, '-c:a', 'libvorbis', '-q:a', '2', '-ar', '32000', '-ac', '2', dst],
                               check=True)
    for name, rel in (('pixelText', 'week6/sounds/pixelText.ogg'), ('clickText', 'shared/sounds/clickText.ogg')):
        src = os.path.join(ASSETS, rel)
        if os.path.exists(src):
            pcm = subprocess.run(['ffmpeg', '-v', 'error', '-i', src, '-f', 's16le', '-ac', '1', '-ar', '22050', '-'],
                                 check=True, capture_output=True).stdout
            with open(os.path.join(out, 'sfx', name + '.pcm'), 'wb') as f:
                f.write(b'SFX1' + struct.pack('<II', 22050, len(pcm) // 2) + pcm)


def bake_charselect(gfx):
    img = os.path.join(ASSETS, 'preload', 'images', 'charSelect')
    atl = AtlasBuilder('charselect', fmt=ART_FORMAT)
    for name in ('bfChill', 'picoChill'):
        p = os.path.join(img, name + '.png')
        if os.path.exists(p):
            _image_anim(atl, name, p, 0.55)
    atl.write(gfx)


def bake_story(gfx, out):
    img = os.path.join(ASSETS, 'preload', 'images')
    levels = os.path.join(ASSETS, 'preload', 'data', 'levels')
    ui = AtlasBuilder('storyui', fmt='rgba4')
    for d in DIFFS:
        _image_anim(ui, 'diff-' + d, os.path.join(img, 'storymenu', 'difficulties', d + '.png'), SCREEN_SCALE * 0.9)
    arrows = Sparrow(os.path.join(img, 'storymenu', 'ui', 'arrows.png'), os.path.join(img, 'storymenu', 'ui', 'arrows.xml'))
    for f in sorted({n.rstrip('0123456789') for n, *_ in arrows.frames}):
        _sparrow_anim(ui, arrows, f.replace(' ', ''), f, SCREEN_SCALE * 0.9, origin='center')
    ui.write(gfx)
    lines = []
    order = ['tutorial', 'week1', 'week2', 'week3', 'week4', 'week5', 'week6', 'week7', 'weekend1']
    for wid in order:
        path = os.path.join(levels, wid + '.json')
        if not os.path.exists(path):
            continue
        lv = json.load(open(path, encoding='utf-8'))
        atl = AtlasBuilder('week-' + wid, fmt=ART_FORMAT)
        title = os.path.join(img, lv['titleAsset'] + '.png')
        if os.path.exists(title):
            _image_anim(atl, 'title', title, SCREEN_SCALE)
        props = []
        for k, prop in enumerate(lv.get('props', [])):
            png = os.path.join(img, prop['assetPath'] + '.png')
            xml = os.path.join(img, prop['assetPath'] + '.xml')
            if not (os.path.exists(png) and os.path.exists(xml)):
                continue
            sp = Sparrow(png, xml)
            sc = SCREEN_SCALE * float(prop.get('scale', 1.0))
            for an in prop.get('animations', []):
                _sparrow_anim(atl, sp, f'p{k}-{an["name"]}', an['prefix'], sc, int(an.get('frameRate', 24)), an.get('frameIndices'))
            off = prop.get('offsets', [0, 0])
            props.append(f'{k}:{round(off[0] * SCREEN_SCALE)}:{round(off[1] * SCREEN_SCALE)}')
        atl.write(gfx)
        bg = lv.get('background', '#F9CF51')
        bg = bg if bg.startswith('#') else '#F9CF51'
        lines.append('|'.join([wid, lv.get('name', wid), bg, ','.join(lv.get('songs', [])), ';'.join(props)]))
    with open(os.path.join(out, 'weeks.txt'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')
    return [song for line in lines for song in line.split('|')[3].split(',') if song]


def bake_icons(gfx, chars):
    """Health icons of every converted character: icon-<character id>, two frames (normal, losing)."""
    folder = os.path.join(ASSETS, 'preload', 'images', 'icons')
    atl = AtlasBuilder('icons', fmt='rgba4')
    for c in sorted(chars):
        path = os.path.join(ASSETS, 'preload', 'data', 'characters', c + '.json')
        data = json.load(open(path, encoding='utf-8')) if os.path.exists(path) else {}
        icon = (data.get('healthIcon') or {}).get('id', c)
        pixel = (data.get('healthIcon') or {}).get('isPixel', False)
        # Like the game's HealthIcon: drop "-suffix" parts until an icon exists (bf-car -> bf), else "face".
        while not os.path.exists(os.path.join(folder, f'icon-{icon}.png')) and '-' in icon:
            icon = icon.rsplit('-', 1)[0]
        png = os.path.join(folder, f'icon-{icon}.png')
        if not os.path.exists(png):
            png = os.path.join(folder, 'icon-face.png')
        img = Image.open(png).convert('RGBA')
        frames = max(1, img.width // img.height)
        size = img.height
        scale = 50 / size  # about 50 px, like the game's 150 px icons at 1/3
        ids = []
        for k in range(min(frames, 2)):
            piece = downscale(img.crop((k * size, 0, (k + 1) * size, size)), scale, pixel)
            ids.append(atl.add_frame(piece, -piece.width // 2, -piece.height // 2))
        atl.add_anim('icon-' + c, ids, 1)
    atl.write(gfx)

SOUNDS = {
    'scrollMenu': 'preload/sounds/scrollMenu.ogg', 'confirmMenu': 'preload/sounds/confirmMenu.ogg',
    'cancelMenu': 'preload/sounds/cancelMenu.ogg', 'missnote1': 'shared/sounds/missnote1.ogg',
    'missnote2': 'shared/sounds/missnote2.ogg', 'missnote3': 'shared/sounds/missnote3.ogg',
    'intro3': 'shared/sounds/gameplay/countdown/funkin/introTHREE.ogg',
    'intro2': 'shared/sounds/gameplay/countdown/funkin/introTWO.ogg',
    'intro1': 'shared/sounds/gameplay/countdown/funkin/introONE.ogg',
    'introGo': 'shared/sounds/gameplay/countdown/funkin/introGO.ogg',
    'intro3-pixel': 'shared/sounds/gameplay/countdown/pixel/introTHREE.ogg',
    'intro2-pixel': 'shared/sounds/gameplay/countdown/pixel/introTWO.ogg',
    'intro1-pixel': 'shared/sounds/gameplay/countdown/pixel/introONE.ogg',
    'introGo-pixel': 'shared/sounds/gameplay/countdown/pixel/introGO.ogg',
    'thunder_1': 'week2/sounds/thunder_1.ogg', 'thunder_2': 'week2/sounds/thunder_2.ogg',
    'train_passes': 'week3/sounds/train_passes.ogg',
    'carPass0': 'week4/sounds/carPass0.ogg', 'carPass1': 'week4/sounds/carPass1.ogg',
}


def bake_sounds(out):
    """Short sounds as raw 16-bit mono PCM at 22 kHz: no decoding at all when they play."""
    dst = os.path.join(out, 'sfx')
    os.makedirs(dst, exist_ok=True)
    total = 0
    for name, rel in SOUNDS.items():
        src = os.path.join(ASSETS, rel)
        if not os.path.exists(src):
            continue
        pcm = subprocess.run(['ffmpeg', '-v', 'error', '-i', src, '-f', 's16le', '-ac', '1', '-ar', '22050', '-'],
                             check=True, capture_output=True).stdout
        with open(os.path.join(dst, name + '.pcm'), 'wb') as f:
            f.write(b'SFX1' + struct.pack('<II', 22050, len(pcm) // 2) + pcm)
        total += len(pcm)
    music = os.path.join(out, 'music')
    os.makedirs(music, exist_ok=True)
    menu_src = os.path.join(ASSETS, 'preload', 'music', 'freakyMenu', 'freakyMenu.ogg')
    if not up_to_date(os.path.join(music, 'freakyMenu.ogg'), menu_src):
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', menu_src, '-c:a', 'libvorbis', '-q:a', '2', '-ar', '32000', '-ac', '2',
                        os.path.join(music, 'freakyMenu.ogg')], check=True)
    # Game over: music, end music and the loss sound, in the game's four versions.
    go_music = os.path.join(ASSETS, 'shared', 'music', 'gameplay', 'gameover')
    go_sound = os.path.join(ASSETS, 'shared', 'sounds', 'gameplay', 'gameover')
    for suffix in ('', '-pico', '-pixel', '-pixel-pico'):
        for name in ('gameOver', 'gameOverEnd'):
            src = os.path.join(go_music, f'{name}{suffix}.ogg')
            dst_music = os.path.join(music, f'{name}{suffix}.ogg')
            if os.path.exists(src) and not up_to_date(dst_music, src):
                subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src, '-c:a', 'libvorbis', '-q:a', '2', '-ar', '32000', '-ac', '2',
                                dst_music], check=True)
        src = os.path.join(go_sound, f'fnf_loss_sfx{suffix}.ogg')
        if os.path.exists(src):
            pcm = subprocess.run(['ffmpeg', '-v', 'error', '-i', src, '-f', 's16le', '-ac', '1', '-ar', '22050', '-'],
                                 check=True, capture_output=True).stdout
            with open(os.path.join(dst, f'loss{suffix}.pcm'), 'wb') as f:
                f.write(b'SFX1' + struct.pack('<II', 22050, len(pcm) // 2) + pcm)
    print(f'[convert] sounds: {len(SOUNDS)} effects, {total // 1024} KB of PCM; menu and game over music')


def copy_intro_text(out):
    src = os.path.join(ASSETS, 'preload', 'data', 'introText.txt')
    if os.path.exists(src):
        shutil.copy(src, os.path.join(out, 'introText.txt'))


def bake_credits(out):
    path = os.path.join(ASSETS, 'exclude', 'data', 'credits.json')
    if not os.path.exists(path):
        return
    lines = []
    for e in json.load(open(path, encoding='utf-8'))['entries']:
        lines.append('#' + e.get('header', ''))
        lines += [b.get('line', '') for b in e.get('body', [])]
        lines.append('')
    with open(os.path.join(out, 'credits.txt'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines))


# Story-mode cutscenes (from the songs' scripts: ugh, guns, stress, darnell, 2hot, blazin .hxc): song, video, when.
CUTSCENES = [('ugh', 'ughCutscene', 'start'), ('guns', 'gunsCutscene', 'start'), ('stress', 'stressCutscene', 'start'),
             ('darnell', 'darnellCutscene', 'start'), ('2hot', '2hotCutscene', 'end'), ('blazin', 'blazinCutscene', 'end')]
VIDEO_SIZE = (512, 288)  # 16:9, multiples of 16 (MPEG macroblocks) and of 8 (the console's YUV converter)


def bake_videos(out, songs):
    """Cutscenes as MPEG-1 video (decoded by pl_mpeg, converted to a texture by the Y2R hardware) + Vorbis sound."""
    dst = os.path.join(out, 'videos')
    lines = []
    for song, video, when in CUTSCENES:
        src = next((p for p in (os.path.join(ASSETS, 'videos', 'videos', video + ext) for ext in ('.mp4', '.mkv')) if os.path.exists(p)), None)
        if song not in songs or not src:
            continue
        os.makedirs(dst, exist_ok=True)
        w, h = VIDEO_SIZE
        if up_to_date(os.path.join(dst, video + '.mpg'), src) and up_to_date(os.path.join(dst, video + '.ogg'), src):
            lines.append(f'{song}|{video}|{when}')
            continue
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src, '-an', '-vf', f'scale={w}:{h}:flags=lanczos,fps=24',
                        '-c:v', 'mpeg1video', '-b:v', '900k', '-maxrate', '1400k', '-bufsize', '1000k', '-g', '24', '-f', 'mpeg',
                        os.path.join(dst, video + '.mpg')], check=True)
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src, '-vn', '-c:a', 'libvorbis', '-q:a', '2', '-ar', '32000', '-ac', '2',
                        os.path.join(dst, video + '.ogg')], check=True)
        lines.append(f'{song}|{video}|{when}')
        size = sum(os.path.getsize(os.path.join(dst, video + e)) for e in ('.mpg', '.ogg'))
        print(f'[convert] cutscene {video}: {size // 1024} KB')
    with open(os.path.join(out, 'cutscenes.txt'), 'w') as f:
        f.write('\n'.join(lines) + ('\n' if lines else ''))


# Results screens as short looping videos: the game's animated results (data/players/<player>.json "results",
# Animate atlases with delays and loop points) are composed here and played like a cutscene, which costs one
# 512x512 texture whatever the animation.
RESULT_SCRIPTS = {
    'BFBedPerfectResults': 'shared:resultScreen/results-bf/resultsPERFECT/bed',
    'BFShitResults': 'shared:resultScreen/results-bf/resultsSHIT',
    'PicoPerfectResults': 'shared:resultScreen/results-pico/resultsPERFECT',
    'PicoGreatResults': 'shared:resultScreen/results-pico/resultsGREAT',
    'PicoGoodResults': 'shared:resultScreen/results-pico/resultsGOOD',
}
RESULT_RANKS = ['perfect', 'excellent', 'great', 'good', 'loss']
RESULT_SECONDS, RESULT_LOOP_FROM, RESULT_FPS = 8.0, 4.0, 24
RESULT_BG = (0xFE, 0xCC, 0x5C)


class _ResultPart:
    def __init__(self, part, scale):
        ref = part.get('assetPath') or RESULT_SCRIPTS.get(part.get('scriptClass', ''), '')
        self.ok = bool(ref)
        if not self.ok:
            return
        self.scale = scale * float(part.get('scale', 1.0))
        self.offsets = part.get('offsets', [0, 0])
        self.delay = float(part.get('delay') or 0.0)
        if part.get('renderType') == 'sparrow':
            png, xml = asset_path(ref, '.png'), asset_path(ref, '.xml')
            sp = Sparrow(png, xml)
            self.frames = [('sparrow', f) for f in sp.frames]
            self.shift = (scale * self.offsets[0], scale * self.offsets[1])
        else:
            folder = asset_path(ref, '')
            self.atlas = AnimateAtlas(folder)
            start = part.get('startFrameLabel')
            refs = []
            if start and start in self.atlas.labels:
                s0, _ = self.atlas.labels[start]
                n = self.atlas._length(self.atlas.main)
                refs = [('main', i) for i in range(s0, n)]
            else:
                refs = [('main', i) for i in range(self.atlas._length(self.atlas.main))]
            self.frames = [('atlas', r) for r in refs]
            # flixel-animate: the whole timeline's box starts at the sprite position; scale is around its centre.
            bx, by, bx2, by2 = self.atlas.bounds()
            ps = float(part.get('scale', 1.0))
            ox, oy = (bx2 - bx) / 2, (by2 - by) / 2
            self.shift = (scale * (self.offsets[0] - ps * bx + ox * (1 - ps)), scale * (self.offsets[1] - ps * by + oy * (1 - ps)))
        loop_label = part.get('loopFrameLabel')
        if loop_label and getattr(self, 'atlas', None) and loop_label in self.atlas.labels:
            first = self.frames[0][1][1]
            self.loop = max(0, self.atlas.labels[loop_label][0] - first)
        else:
            self.loop = int(part.get('loopFrame', 0) or 0)
        self.cache = {}

    def frame_at(self, t):
        """Image and top-left for time t (seconds), or None before the part's delay."""
        if t < self.delay or not self.frames:
            return None
        i = int((t - self.delay) * RESULT_FPS)
        n = len(self.frames)
        if i >= n:
            span = max(1, n - min(self.loop, n - 1))
            i = min(self.loop, n - 1) + (i - n) % span
        if i in self.cache:
            return self.cache[i]
        kind, f = self.frames[i]
        if kind == 'sparrow':
            _, img, fx, fy = f
            img = downscale(img, self.scale)
            got = (img, fx * self.scale, fy * self.scale)
        else:
            got = self.atlas.render(f, self.scale)
        self.cache[i] = got
        return got


def bake_results(out):
    dst = os.path.join(out, 'videos')
    os.makedirs(dst, exist_ok=True)
    w, h = VIDEO_SIZE
    scale = w / 1280
    for player in ('bf', 'pico'):
        path = os.path.join(ASSETS, 'preload', 'data', 'players', player + '.json')
        if not os.path.exists(path):
            continue
        data = json.load(open(path, encoding='utf-8'))['results']
        for rank in RESULT_RANKS:
            name = f'results-{player}-{rank}'
            target = os.path.join(dst, name + '.mpg')
            parts = [p for p in data.get(rank, []) if p.get('filter', 'naughty') != 'safe']
            sources = [path]
            if up_to_date(target, *sources):
                continue
            built = [_ResultPart(p, scale) for p in sorted(parts, key=lambda p: p.get('zIndex', 0))]
            built = [b for b in built if b.ok]
            import tempfile
            with tempfile.TemporaryDirectory() as tmp:
                frames = int(RESULT_SECONDS * RESULT_FPS)
                for k in range(frames):
                    t = k / RESULT_FPS
                    canvas = Image.new('RGBA', (w, h), RESULT_BG + (255,))
                    for b in built:
                        got = b.frame_at(t)
                        if got:
                            img, left, top = got
                            canvas.alpha_composite(img, (int(b.shift[0] + left), int(b.shift[1] + top)))
                    canvas.convert('RGB').save(os.path.join(tmp, f'{k:04d}.png'))
                subprocess.run(['ffmpeg', '-v', 'error', '-y', '-framerate', str(RESULT_FPS), '-i', os.path.join(tmp, '%04d.png'),
                                '-c:v', 'mpeg1video', '-b:v', '700k', '-g', '24', '-f', 'mpeg', target], check=True)
            print(f'[convert] results video {name}: {os.path.getsize(target) // 1024} KB')
    # The results music of each rank (the loop part).
    music = os.path.join(out, 'music')
    os.makedirs(music, exist_ok=True)
    for name in ('resultsNORMAL', 'resultsEXCELLENT', 'resultsPERFECT', 'resultsSHIT'):
        for suffix in ('', '-pico'):
            src = os.path.join(ASSETS, 'shared', 'music', name + suffix, name + suffix + '.ogg')
            dst_music = os.path.join(music, name + suffix + '.ogg')
            if os.path.exists(src) and not up_to_date(dst_music, src):
                subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src, '-c:a', 'libvorbis', '-q:a', '2', '-ar', '32000', '-ac', '2',
                                dst_music], check=True)


# ------------------------------------------------------------------ songs


EVENT_TYPES = {'FocusCamera': 0, 'PlayAnimation': 1, 'ZoomCamera': 2, 'SetCameraBop': 3}
STYLES = {'funkin'}  # note styles used by the converted songs
PLAYERS = set()  # characters that play as the player: Stage.hx flips them the other way (flipX = !data.flipX)
TARGETS = {'bf': 0, 'boyfriend': 0, 'player': 0, 'dad': 1, 'opponent': 1, 'gf': 2, 'girlfriend': 2}


def pack_event(e):
    """Chart event: time, type, target, two numbers and a name (see source/chart.c)."""
    kind = EVENT_TYPES[e['e']]
    v = e.get('v', 0)
    target, a, b, name = 0, 0.0, 0.0, ''
    if kind == 0:  # FocusCamera: 0 player, 1 opponent, 2 girlfriend
        target = int(v.get('char', 0) if isinstance(v, dict) else v)
    elif kind == 1:  # PlayAnimation
        target = TARGETS.get(str(v.get('target', 'bf')).lower(), 0)
        name = v.get('anim', '')
    elif kind == 2:  # ZoomCamera: zoom, duration in steps; target 1 = relative to the stage's zoom
        a, b = float(v.get('zoom', 1.0)), float(v.get('duration', 4.0))
        target = 1 if v.get('mode', 'direct') == 'stage' else 0
        name = 'INSTANT' if str(v.get('ease', '')).upper() == 'INSTANT' else 'tween'
    elif kind == 3:  # SetCameraBop
        a, b = float(v.get('intensity', 1.0)), float(v.get('rate', 4))
    return struct.pack('<fBBxxff16s', float(e['t']), kind, target & 0xFF, a, b, name.encode()[:15])


def convert_song(song_id, out_dir, chars, stages, variation=None):
    """One song variation (None: the default one) -> songs/<id>[-<variation>]/: charts per difficulty + audio."""
    sdir = os.path.join(ASSETS, 'preload', 'data', 'songs', song_id)
    suffix = f'-{variation}' if variation else ''
    meta_path = os.path.join(sdir, f'{song_id}-metadata{suffix}.json')
    chart_path = os.path.join(sdir, f'{song_id}-chart{suffix}.json')
    if not (os.path.exists(meta_path) and os.path.exists(chart_path)):
        return None
    meta = json.load(open(meta_path, encoding='utf-8'))
    chart = json.load(open(chart_path, encoding='utf-8'))
    play = meta['playData']
    ch = play['characters']
    stage = play.get('stage', 'mainStage')
    entry = song_id + suffix
    dst = os.path.join(out_dir, 'songs', entry)
    os.makedirs(dst, exist_ok=True)
    tc = meta.get('timeChanges') or [{'t': 0, 'bpm': 100}]
    order = ['easy', 'normal', 'hard', 'erect', 'nightmare']
    # 'picospeaker' is not a difficulty: pico-speaker.hxc reads it to time Pico's shots (Stress).
    diffs = [d for d in order if d in chart['notes']] + [d for d in chart['notes'] if d not in order and d != 'picospeaker']
    shots = []
    if 'picospeaker' in chart['notes']:
        import random
        rnd = random.Random(7)  # the script adds a random 0 or 1 to each direction; fixed here so builds match
        for n in sorted(chart['notes']['picospeaker'], key=lambda n: n['t']):
            d = int(n['d']) % 4
            d = d - rnd.randint(0, 1) if d == 3 else d + rnd.randint(0, 1)
            shots.append({'t': n['t'], 'e': 'PlayAnimation', 'v': {'anim': f'shoot{d + 1}', 'target': 'gf'}})
    for d in diffs:
        notes = sorted(chart['notes'][d], key=lambda n: (n['t'], n['d']))
        events = sorted([e for e in chart.get('events', []) if e.get('e') in EVENT_TYPES] + shots, key=lambda e: e['t'])
        speed = chart['scrollSpeed'].get(d, chart['scrollSpeed'].get('default', 1.0)) if isinstance(chart['scrollSpeed'], dict) else chart['scrollSpeed']
        blob = bytearray(b'FCH2')
        blob += struct.pack('<fHII', float(speed), len(tc), len(notes), len(events))
        for t in tc:
            blob += struct.pack('<ff', float(t.get('t', 0)), float(t['bpm']))
        for n in notes:
            blob += struct.pack('<ffBBxx', float(n['t']), float(n.get('l', 0) or 0), int(n['d']) % 8, 1 if n.get('k') else 0)
        for e in events:
            blob += pack_event(e)
        with open(os.path.join(dst, f'{d}.chart'), 'wb') as f:
            f.write(blob)
    audio = os.path.join(ASSETS, 'songs', song_id)
    inst = os.path.join(audio, f'Inst{suffix}.ogg')
    if not os.path.exists(inst):
        inst = os.path.join(audio, 'Inst.ogg')
    vocals = lambda names: [p for p in (os.path.join(audio, f'Voices-{c}{suffix}.ogg') for c in names) if os.path.exists(p)]
    opp = vocals(ch.get('opponentVocals', [ch['opponent']]))
    ply = vocals(ch.get('playerVocals', [ch['player']]))
    if not ply and os.path.exists(os.path.join(audio, f'Voices{suffix}.ogg')):
        ply = [os.path.join(audio, f'Voices{suffix}.ogg')]
    enc = ['-c:a', 'libvorbis', '-q:a', '2', '-ar', '32000', '-ac', '2']
    music = [inst] + opp
    mix = ['-filter_complex', f'amix=inputs={len(music)}:normalize=0'] if len(music) > 1 else []
    if not up_to_date(os.path.join(dst, 'music.ogg'), *music):
        subprocess.run(['ffmpeg', '-v', 'error', '-y'] + sum((['-i', p] for p in music), []) + mix + enc
                       + [os.path.join(dst, 'music.ogg')], check=True)
    if ply and not up_to_date(os.path.join(dst, 'voices.ogg'), ply[0]):
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', ply[0]] + enc + [os.path.join(dst, 'voices.ogg')], check=True)
    chars.update([ch['player'], ch['opponent'], ch.get('girlfriend', 'gf')])
    PLAYERS.add(ch['player'])
    stages.add(stage)
    size = sum(os.path.getsize(os.path.join(dst, f)) for f in os.listdir(dst))
    print(f'[convert] song {entry}: {", ".join(diffs)}, {size // 1024} KB')
    STYLES.add(play.get('noteStyle', 'funkin'))
    return '|'.join([entry, meta.get('songName', song_id), ','.join(diffs), ch['player'], ch['opponent'],
                     ch.get('girlfriend', 'gf'), stage, variation or 'default', song_id, play.get('noteStyle', 'funkin')])


def song_variations(song_id):
    path = os.path.join(ASSETS, 'preload', 'data', 'songs', song_id, f'{song_id}-metadata.json')
    if not os.path.exists(path):
        return []
    return json.load(open(path, encoding='utf-8'))['playData'].get('songVariations', [])


def make_app_icon(out):
    """48x48 icon for the Homebrew Launcher (3ds/build-data/icon.png, used by the Makefile when present)."""
    src = os.path.join(ASSETS, 'preload', 'images', 'icons', 'icon-bf.png')
    if not os.path.exists(src):
        return
    img = Image.open(src).convert('RGBA')
    face = img.crop((0, 0, img.height, img.height)).resize((44, 44), Image.LANCZOS)
    icon = Image.new('RGBA', (48, 48), (0x2B, 0x12, 0x5A, 255))
    icon.alpha_composite(face, (2, 2))
    icon.save(os.path.join(os.path.dirname(out), 'icon.png'))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--songs', default=','.join(DEFAULT_SONGS))
    ap.add_argument('--out', default=os.path.join(ROOT, '3ds', 'build-data', 'funkin3ds'))
    ap.add_argument('--no-variations', action='store_true', help='skip the erect and pico versions of the songs')
    ap.add_argument('--no-results', action='store_true', help='skip the results screen videos (slow to compose)')
    ap.add_argument('--clean', action='store_true', help='delete the output folder first (re-encodes all audio and video)')
    args = ap.parse_args()
    if not os.path.exists(TEX3DS):
        sys.exit(f'[convert] tex3ds not found at {TEX3DS} (install 3ds-dev)')
    out = args.out
    # Graphics and lists are always rebuilt; converted audio and video are kept when they are newer than the
    # official files (--clean starts from nothing).
    if args.clean and os.path.isdir(out):
        shutil.rmtree(out)
    gfx = os.path.join(out, 'gfx')
    if os.path.isdir(gfx):
        shutil.rmtree(gfx)
    os.makedirs(gfx)
    chars, stages, lines = set(), set(), []
    week_songs = bake_story(gfx, out)
    wanted = [x for x in args.songs.split(',') if x] if args.songs != 'weeks' else week_songs
    for song in wanted:
        for variation in [None] + ([] if args.no_variations else song_variations(song)):
            line = convert_song(song, out, chars, stages, variation)
            if line:
                lines.append(line)
    bake_title(gfx)
    bake_mainmenu(gfx)
    bake_charselect(gfx)
    bake_freeplay(gfx, out)
    bake_sounds(out)
    bake_stickers(gfx, out)
    bake_credits(out)
    make_app_icon(out)
    copy_intro_text(out)
    bake_videos(out, wanted)
    bake_dialogue(gfx, out, wanted)
    if not args.no_results:
        bake_results(out)
    for st in sorted(stages):
        bake_stage(st, gfx)
    # Characters are baked at zoom 1; the engine applies each stage's camera zoom when it draws them.
    for c in sorted(chars):
        bake_character(c, 1.0, gfx)
    bake_icons(gfx, chars)
    for style in sorted(STYLES):
        bake_hud(gfx, style)
    with open(os.path.join(out, 'songs.txt'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')
    total = sum(os.path.getsize(os.path.join(dp, n)) for dp, _, fs in os.walk(out) for n in fs)
    print(f'[convert] done: {out} ({total / 1048576:.1f} MB)')


if __name__ == '__main__':
    main()
