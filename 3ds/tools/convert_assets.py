#!/usr/bin/env python3
"""
Converts the official game files (the assets submodule) into what the 3DS build reads from the SD card:

  python3 3ds/tools/convert_assets.py                     # tutorial and week 1
  python3 3ds/tools/convert_assets.py --songs bopeebo,fresh
  python3 3ds/tools/convert_assets.py --out <folder>      # default: 3ds/build-data/funkin3ds

Output (copy the folder to sdmc:/3ds/funkin3ds/):
  songs.txt                  one line per song version: id|name|difficulties|player|opponent|girlfriend|stage|variation|song|note style
                             |artist|bpm|difficulty:rating,...
  songs/<id>/preview.ogg     the instrumental's preview for Freeplay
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

from PIL import Image, ImageFilter, ImageChops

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
        self.shade = None  # AdjustColorShader parameters (brightness, hue, contrast, saturation) baked into new frames

    def add_frame(self, img, left=0, top=0):
        if self.shade:
            img = multiply_color(img, self.shade[1]) if self.shade[0] == 'mul' else adjust_color(img, *self.shade)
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
        blob = bytearray(b'FAT3')
        meta = self.meta
        blob += struct.pack('<HHH', len(pages), len(self.frames), len(self.anims))
        blob += struct.pack('<hhhh', meta.get('originX', 0), meta.get('originY', 0), meta.get('camX', 0), meta.get('camY', 0))
        blob += struct.pack('<HH', meta.get('singSteps', 32), meta.get('danceEvery', 4))  # sing steps in 1/4 step units
        # Scale the engine draws at (art the game enlarges is stored at its own size) and flags (1: pixel art).
        blob += struct.pack('<HH', round(meta.get('drawScale', 1.0) * 1000), 1 if meta.get('pixel') else 0)
        # Characters: the global offsets and the frame's height, apart, since a stage's scale applies to neither
        # the offsets (Stage.addCharacter adds them after scaling) nor... only to the frame (baked units).
        blob += struct.pack('<hhh', meta.get('goffX', 0), meta.get('goffY', 0), meta.get('frameH', 0))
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


def up_to_date(dst, *sources, recipe=False):
    """True when `dst` exists, is newer than every source and was made from the same list of sources (audio and
    video are only re-encoded when needed). The list is remembered next to the output folder (<out>/../.stamps), so
    a mix that gains an input (a voice found by a newer lookup rule) is rebuilt even when every file is older
    (recipe=True, used for the song mixes)."""
    if not os.path.exists(dst):
        return False
    t = os.path.getmtime(dst)
    if not all(os.path.getmtime(src) <= t for src in sources if src and os.path.exists(src)):
        return False
    return not recipe or _stamp(dst) == _recipe(sources)


def _recipe(sources):
    return '\n'.join(os.path.relpath(s, ROOT) for s in sources if s)


def _stamp_path(dst):
    out = os.path.abspath(OUT_ROOT[0])
    return os.path.join(os.path.dirname(out), '.stamps', os.path.relpath(os.path.abspath(dst), out) + '.src')


def _stamp(dst):
    try:
        with open(_stamp_path(dst)) as f:
            return f.read()
    except OSError:
        return None


def remember(dst, *sources):
    """Records which sources made `dst` (see up_to_date)."""
    path = _stamp_path(dst)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w') as f:
        f.write(_recipe(sources))


OUT_ROOT = [os.path.join(ROOT, '3ds', 'build-data', 'funkin3ds')]


def downscale(img, factor, pixel=False):
    w, h = max(1, round(img.width * factor)), max(1, round(img.height * factor))
    return img.resize((w, h), Image.NEAREST if pixel else Image.LANCZOS)


class Sparrow:
    def __init__(self, png, xml):
        self.image = Image.open(png).convert('RGBA')
        self.frames = []
        self.sizes = {}
        # Flixel's parser takes a bare "&" or "<" in a frame name (fonts/default.xml: "&0000", "<0000"); ElementTree
        # does not, so the names are escaped first.
        import html
        with open(xml, encoding='utf-8') as f:
            source = re.sub(r'name="([^"]*)"', lambda m: 'name="' + html.escape(html.unescape(m.group(1)), quote=False) + '"', f.read())
        for st in ET.fromstring(source).iter('SubTexture'):
            a = st.attrib
            x, y, w, h = (int(float(a[k])) for k in ('x', 'y', 'width', 'height'))
            crop = self.image.crop((x, y, x + w, y + h))
            if a.get('rotated') == 'true':
                crop = crop.rotate(90, expand=True)
            self.frames.append((a['name'], crop, -int(float(a.get('frameX', 0))), -int(float(a.get('frameY', 0)))))
            # The frame's full size, transparent margins included (Flixel's frameWidth / frameHeight).
            self.sizes[a['name']] = (int(float(a.get('frameWidth', w))), int(float(a.get('frameHeight', h))))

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


class LipSyncRig:
    """Spaghetti's lip sync (SserafimLipSyncSprite): a mouth atlas played at 24 fps from the song position, pinned on
    the "mouth ..." symbol of each frame with an offset and angle per animation (the character's script). The mouths
    are baked once (mouth-<variant>: the distinct mouths, plus a track of which one shows on each 1/24 s), and each
    character frame gets the affine matrix from lip sync space to the frame (char-<id>.mth)."""
    baked = set()

    def __init__(self, script, char_id):
        self.keyword = re.search(r'getFramesWithKeyword\("([^"]+)"\)', script).group(1)
        m = re.search(r"new SserafimLipSyncSprite\(0, 0(?:, '([^']+)')?\)", script)
        self.variant = 'sserafim-lipsync' + ('-' + m.group(1) if m and m.group(1) else '')
        self.flip = 'lipSyncSprite.flipX = true' in script
        self.offsets = {k: (float(x), float(y), float(a)) for k, x, y, a in re.findall(
            r"'([\w-]+)' => \{\s*offset: \[(-?[\d.]+), (-?[\d.]+)\],\s*angle: (-?[\d.]+)", script)}
        self.lips = AnimateAtlas(asset_path('sserafim:' + self.variant, ''))
        b = self.lips.bounds()
        self.b0 = (b[0], b[1])
        self.origin = ((b[2] - b[0]) / 2, (b[3] - b[1]) / 2)

    @staticmethod
    def for_character(char_id):
        path = os.path.join(ASSETS, 'preload', 'scripts', 'characters', char_id + '.hxc')
        if not os.path.exists(path):
            return None
        script = open(path, encoding='utf-8').read()
        if 'SserafimLipSyncSprite' not in script or 'getFramesWithKeyword' not in script:
            return None
        return LipSyncRig(script, char_id)

    def anchor(self, src, anim_name, scale, flip):
        """Matrix from lip sync space to the baked frame (None: no mouth in this frame). flixel-animate's
        FlxSpriteElement takes only the position of the symbol it sits in and adds that symbol's rotation to the
        sprite's angle (no scale, no mirror); the sprite then draws its timeline from its bounds corner, flipped inside
        that box, rotated around its centre, at that position minus its offset (FlxAnimate.prepareDrawMatrix)."""
        atlas, ref = src
        found = atlas.instances(ref, 1.0, self.keyword)
        if not found:
            return None
        a, b, c, d, px, py = found[0]
        if flip:  # the character is mirrored (baked frames: x -> -x), and so is the parent matrix
            a, c, px = -a, -c, -px
        ox, oy, ang = self.offsets.get(anim_name, self.offsets.get('idle', (0, 0, 0)))
        t = math.radians(ang) + math.atan2(b, a)
        cs, sn = math.cos(t), math.sin(t)
        bw, bh = self.origin[0] * 2, self.origin[1] * 2
        ux, uy = self.origin
        # p -> q = p - B0 -> flipX: (bw - q.x, q.y) -> R(t) about the origin -> + position + origin - offset.
        fx = -1.0 if self.flip else 1.0
        lin = (cs * fx, sn * fx, -sn, cs)  # (a, b, c, d) of R * F
        qx0 = (bw if self.flip else 0.0) - fx * self.b0[0]  # F(-B0) x part (constant)
        qy0 = -self.b0[1]
        # R * ((qx0, qy0) - origin) + position + origin - offset
        rx, ry = qx0 - ux, qy0 - uy
        tx = cs * rx - sn * ry + px + ux - ox
        ty = sn * rx + cs * ry + py + uy - oy
        g = (lin[0], lin[1], lin[2], lin[3], tx, ty)
        return tuple(v * scale for v in g)

    def bake(self, out_dir, scale):
        key = (self.variant, round(scale, 4))
        if key in LipSyncRig.baked:
            return
        LipSyncRig.baked.add(key)
        atl = AtlasBuilder(f'mouth-{self.variant}', fmt='rgba4')
        track = []
        for i in range(self.lips._length(self.lips.main)):
            got = self.lips.render(('main', i), scale * 2)
            if not got:
                track.append(0xFFFF)
                continue
            img, left, top = got
            track.append(atl.add_frame(downscale(img, 0.5), round(left / 2), round(top / 2)))
        atl.meta = {'drawScale': 1.0 / scale}  # lip sync units per baked pixel
        atl.write(out_dir)
        with open(os.path.join(out_dir, f'mouth-{self.variant}.trk'), 'wb') as f:
            f.write(struct.pack(f'<{len(track)}H', *track))  # u16 per 1/24 s
        print(f'[convert] {self.variant}: {len(atl.frames)} mouths for {len(track)} lip sync frames')


def _mul_affine(p, c):
    a1, b1, c1, d1, x1, y1 = p
    a2, b2, c2, d2, x2, y2 = c
    return (a1 * a2 + c1 * b2, b1 * a2 + d1 * b2, a1 * c2 + c1 * d2, b1 * c2 + d1 * d2,
            a1 * x2 + c1 * y2 + x1, b1 * x2 + d1 * y2 + y1)


# Nene's A-Bot (nene.hxc / NeneBaseCharacter): the speaker she sits on, added by her script. Its parts go into her
# atlas as "ab-*" animations, placed in her animation space the way the script places them on her sprite.
# Layers a character's script hides in its Animate atlas (getAtlasSettings / onSymbolCreate): drawn by nobody and left
# out of the bounds, like flixel-animate's hidden layers.
HIDDEN_LAYERS = {'monster': ('HAT',)}
# Characters standing or sitting on an A-Bot (their scripts' setupAbot): where it goes from the character's corner
# ('at', game px), and the colour changes of their scripts (AdjustColor: brightness, hue, contrast, saturation).
ABOT_CHARS = {
    'nene': {'at': (-95, 384)}, 'nene-christmas': {'at': (-95, 384)}, 'nene-tankmen': {'at': (-95, 384)},
    # nene-dark.hxc: the body from abot/dark, the stereo background 0x616785, the eyes' white 0x6F96CE
    'nene-dark': {'at': (-95, 384), 'dark': True, 'viz': (-12, -26, 0, -45)},
    # otis-speaker.hxc (Stress Pico Mix): Otis stands on it; body, pupils and background through one shader
    'otis-speaker': {'at': (170, 455), 'shade': (-40, -40, -25, -20), 'viz': (-12, -30, 0, -10)},
}
ABOT_DIR = os.path.join(ASSETS, 'shared', 'images', 'characters', 'abot')
ABOT_VIZ_X = [0, 59, 56, 66, 54, 52, 51]  # ABotVis: the bars' steps from left to right
ABOT_VIZ_Y = [0, -8, -3.5, -0.4, 0.5, 4.7, 7]


# The Erect stages' AdjustColorShader / DropShadowShader.setAdjustColor on their characters and some props, as
# (brightness, hue, contrast, saturation), or ('mul', 0xRRGGBB) for a plain FlxSprite.color. Characters by role (bf, dad, gf) or '*' for all; 'props' by name.
# The shaders are baked into the pictures: per stage, a character gets its own copy (char-<id>@<stage>).
STAGE_SHADES = {
    # mainStageErect.hxc: one shader per role
    'mainStageErect': {'bf': (-23, 12, 7, 0), 'dad': (-33, -32, -23, 0), 'gf': (-30, -9, -4, 0)},
    # limoRideErect.hxc: the characters, the dancers and the fast car
    'limoRideErect': {'*': (-30, -30, 0, -20),
                      'props': {n: (-30, -30, 0, -20) for n in ('limoDancer1', 'limoDancer2', 'limoDancer3', 'limoDancer4', 'limoDancer5', 'fastCar')}},
    # mallXmasErect.hxc: the characters and Santa (hue 5, saturation 20); the bottom boppers brighter
    'mallXmasErect': {'*': (0, 5, 0, 20), 'props': {'santa': (0, 5, 0, 20), 'bottomBoppers': (20, 15, 0, 0)}},
    # phillyTrainErect.hxc: the characters and the train
    'phillyTrainErect': {'*': (-5, -26, 0, -16), 'props': {'train': (-5, -26, 0, -16)}},
    # phillyStreetsErect.hxc
    'phillyStreetsErect': {'*': (-20, -5, -25, -40)},
    # schoolErect.hxc: DropShadowShader's colour part (its rim light is not drawn)
    'schoolErect': {'bf': (-66, -10, 24, -23), 'gf': (-42, -10, 5, -25), 'dad': (-66, -10, 24, -23)},
    # tankmanBattlefieldErect.hxc: DropShadowShader's colour part
    'tankmanBattlefieldErect': {'*': (-46, -38, -25, -20)},
    # phillyBlazin.hxc: the fighters' colour 0xDEDEDE, Nene's and her A-Bot's 0x888888 (FlxSprite.color, a multiply;
    # the lightning's short dip to 0x606060 is not drawn)
    'phillyBlazin': {'bf': ('mul', 0xDEDEDE), 'dad': ('mul', 0xDEDEDE), 'gf': ('mul', 0x888888)},
}
SHADED = {}  # (character id, stage id) -> shade, filled while converting the songs


def stage_shade(stage_id, role):
    t = STAGE_SHADES.get(stage_id, {})
    return t.get(role) or t.get('*')


CHAR_BOX = {}  # character id -> (Flixel width, height in game px, global offsets), filled by bake_character


def dark_twin(char_id):
    """The "-dark" characters' scripts (bf-dark.hxc, gf-dark.hxc, ...) keep a normal, lit copy of the character behind
    them: normalChar = fetchCharacter('<id>'), moved on every animation to setPosition(this.x + dx, this.y + dy) and
    shown while the dark one is not fully opaque (Spooky Erect's lightning). Returns (id, dx, dy) or None."""
    path = os.path.join(ASSETS, 'preload', 'scripts', 'characters', char_id + '.hxc')
    if not os.path.exists(path):
        return None
    src = open(path, encoding='utf-8').read()
    m = re.search(r"normalChar\s*=\s*CharacterDataParser\.fetchCharacter\('([\w-]+)'\)", src)
    if not m:
        return None
    pos = re.search(r'normalChar\.setPosition\(\s*this\.x\s*(?:([-+])\s*([\d.]+))?\s*,\s*this\.y\s*(?:([-+])\s*([\d.]+))?\s*\)', src)
    dx = dy = 0.0
    if pos:
        dx = float(pos.group(2) or 0) * (-1 if pos.group(1) == '-' else 1)
        dy = float(pos.group(4) or 0) * (-1 if pos.group(3) == '-' else 1)
    return m.group(1), dx, dy


def write_twin(char_id, out_dir):
    """char-<id>.twin: "twin|<id>|<dx>|<dy>", the lit copy's stage position minus the dark one's (screen px at zoom
    1). Both are Flixel sprites placed by their corner: x = position - width / 2 + global offset x, y = position -
    height + global offset y (Stage.addCharacter), and the copy's corner is the dark one's + (dx, dy), so its stage
    position is the dark one's + (dx, dy) + its half width / height difference - its global offsets difference."""
    twin = dark_twin(char_id)
    if not twin or twin[0] not in CHAR_BOX or char_id not in CHAR_BOX:
        return
    tid, dx, dy = twin
    wd, hd, gd = CHAR_BOX[char_id]
    wn, hn, gn = CHAR_BOX[tid]
    px = dx + (wn - wd) / 2 + gd[0] - gn[0]
    py = dy + (hn - hd) + gd[1] - gn[1]
    with open(os.path.join(out_dir, f'char-{char_id}.twin'), 'w') as f:
        f.write(f'twin|{tid}|{px * SCREEN_SCALE:.2f}|{py * SCREEN_SCALE:.2f}\n')


def bake_doppelganger(gfx, out):
    """phillyTrainErect.hxc's cutscene before Pico (Pico Mix): the two Picos (PicoDopplegangerSprite) at the player's
    corner - (402, 144) and the opponent's - (333, 144.5), each from its timeline's bounds corner, with the stage's
    colour shader; one shoots ("shoot<Who>") and the other spits ("cigarette<Who>"), 50/50. Four atlases
    (char-dop-<label>, one animation "a" at 8 fps), placed from the owner's stage position, so the engine draws them like
    characters standing there. The sounds (picoGasp from both at 0.3 s, picoCigarette at 3.7, picoShoot at 6.29,
    picoSpin at 10.33) are the same whoever shoots, so they are mixed into the music: music/doppelganger.ogg.
    The rare explosion ending (8 %) is not baked."""
    folder = asset_path('philly/erect/pico_doppleganger', '', ['week3'])
    if not folder or not os.path.isdir(folder) or 'pico-playable' not in CHAR_BOX or 'pico' not in CHAR_BOX:
        return
    aa = AnimateAtlas(folder)
    b0 = aa.bounds()
    s = SCREEN_SCALE
    shade = STAGE_SHADES['phillyTrainErect']['*']
    for who, owner, dx, dy in (('Player', 'pico-playable', -402, -144), ('Opponent', 'pico', -333, -144.5)):
        w, h, goff = CHAR_BOX[owner]
        # The owner's Flixel corner from its stage position (Stage.addCharacter), then the script's offset.
        cx, cy = -w / 2 + goff[0] + dx, -h + goff[1] + dy
        for kind in ('shoot', 'cigarette'):
            refs = aa.label_frames(kind + who)[::3]  # 24 -> 8 fps
            atl = AtlasBuilder(f'char-dop-{kind}{who}', fmt=ART_FORMAT)
            atl.shade = shade
            ids = []
            for r in refs:
                got = aa.render(r, s * 2)
                if not got:
                    ids.append(atl.add_frame(EMPTY))
                    continue
                img, left, top = got
                ids.append(atl.add_frame(downscale(img, 0.5), round(left / 2 + (cx - b0[0]) * s), round(top / 2 + (cy - b0[1]) * s)))
            atl.add_anim('a', ids, 8, False)
            atl.meta = {'danceEvery': 0}
            atl.write(gfx)
    music = os.path.join(ASSETS, 'week3', 'music', 'cutscene', 'cutscene.ogg')
    snd = os.path.join(ASSETS, 'week3', 'sounds', 'cutscene')
    parts = [(music, 0)] + [(os.path.join(snd, n + '.ogg'), t) for n, t in
                            (('picoGasp', 0.3), ('picoGasp', 0.3), ('picoCigarette', 3.7), ('picoShoot', 6.29), ('picoSpin', 10.33))]
    parts = [(p, t) for p, t in parts if os.path.exists(p)]
    dst = os.path.join(out, 'music', 'doppelganger.ogg')
    if parts and not up_to_date(dst, *[p for p, _ in parts], recipe=True):
        inputs = sum((['-i', p] for p, _ in parts), [])
        chains = ''.join(f'[{i}:a]adelay={int(t * 1000)}|{int(t * 1000)}[a{i}];' for i, (_, t) in enumerate(parts))
        mix = ''.join(f'[a{i}]' for i in range(len(parts))) + f'amix=inputs={len(parts)}:normalize=0:duration=first'
        subprocess.run(['ffmpeg', '-v', 'error', '-y'] + inputs + ['-filter_complex', chains + mix, '-t', '13',
                        '-c:a', 'libvorbis', '-q:a', '2', '-ar', '32000', '-ac', '2', dst], check=True)
        remember(dst, *[p for p, _ in parts])


def bake_spraycan(gfx):
    """2hot's cans (2hot.hxc, SpraycanAtlasSprite.hxc): the can at the pile - (10, 550) from its timeline's bounds
    corner, "Can Start" (kicked up), "Hit Pico" (not shot) or "Can Shot"; the shot's explosion at the can + (150, -250)
    from frame 3, the one on Pico at + (750, -100). One atlas (spraycan), frames placed from the can's corner at zoom 1
    (the engine scales them by the stage's zoom)."""
    folder = asset_path('spraycanAtlas', '', ['weekend1'])
    if not folder or not os.path.isdir(folder):
        return
    aa = AnimateAtlas(folder)
    b0 = aa.bounds()
    s = SCREEN_SCALE
    atl = AtlasBuilder('spraycan', fmt=ART_FORMAT)
    for name, label in (('start', 'Can Start'), ('hit', 'Hit Pico'), ('shot', 'Can Shot')):
        ids = []
        for r in aa.label_frames(label):
            got = aa.render(r, s * 2)
            if got:
                img, left, top = got
                ids.append(atl.add_frame(downscale(img, 0.5), round(left / 2 - b0[0] * s), round(top / 2 - b0[1] * s)))
            else:
                ids.append(atl.add_frame(EMPTY))
        atl.add_anim(name, ids, 24, False)
    images = os.path.join(ASSETS, 'weekend1', 'images')
    for name, sheet, prefix, ox, oy in (('boom', 'SpraypaintExplosion', 'Explosion 1 movie0', 150, -250),
                                        ('boomEZ', 'spraypaintExplosionEZ', 'explosion round 1 short0', 750, -100)):
        png, xml = os.path.join(images, sheet + '.png'), os.path.join(images, sheet + '.xml')
        if not (os.path.exists(png) and os.path.exists(xml)):
            continue
        frames = Sparrow(png, xml).prefix(prefix)
        fps = 24
        if len(frames) > 8:
            frames, fps = frames[::2], 12
        ids = [atl.add_frame(downscale(img, s), round((ox + fx) * s), round((oy + fy) * s)) for _, img, fx, fy in frames]
        atl.add_anim(name, ids, fps, False)
    atl.write(gfx)


def bake_casing(gfx):
    """pico-playable.hxc / CasingSprite.hxc (2hot): on the 3rd frame of "cock" a bullet casing pops at Pico's corner +
    (250, 100) ("Pop", 24 fps); at its 40th frame it becomes the lone "Bullet" frame, moved to where that frame was
    (+ offset - 1, + 1), and rolls to a stop on the floor (the engine does the roll). casing.atl: "pop" placed from the
    player's stage position (like a character standing there, zoom 1), "bullet" centred on its own middle."""
    png = os.path.join(ASSETS, 'weekend1', 'images', 'PicoBullet.png')
    if not os.path.exists(png) or 'pico-playable' not in CHAR_BOX:
        return
    sp = Sparrow(png, png[:-4] + '.xml')
    w, h, goff = CHAR_BOX['pico-playable']
    cx, cy = -w / 2 + goff[0] + 250, -h + goff[1] + 100
    s = SCREEN_SCALE
    atl = AtlasBuilder('casing', fmt='rgba4')
    pops = sp.prefix('Pop0')[:41]
    atl.add_anim('pop', [atl.add_frame(downscale(img, s), round((cx + fx) * s), round((cy + fy) * s)) for _, img, fx, fy in pops], 24, False)
    _, img, _, _ = sp.prefix('Bullet0')[0]
    small = downscale(img, s)
    atl.add_anim('bullet', [atl.add_frame(small, -small.width // 2, -small.height // 2)], 24, False)
    # Where the roll starts (frame 40's position + (-1, +1)), from the player's stage position (screen px, zoom 1).
    fx, fy = pops[-1][2], pops[-1][3]
    bw, bh = img.size
    atl.meta = {'originX': round((cx + fx - 1 + bw / 2) * s), 'originY': round((cy + fy + 1 + bh / 2) * s)}
    atl.write(gfx)


def bake_tankmen(gfx):
    """TankmanSprite.hxc: tankmanKilled1's "tankman running" (looping) and "John Shot 1" / "2", at their own size
    (the group's scale 1), frames placed in their frame box from the sprite's position; the "F" copies are flipped
    (flipX = !goingRight) inside the box. 12 fps."""
    png = os.path.join(ASSETS, 'week7', 'images', 'tankmanKilled1.png')
    xml = png[:-4] + '.xml'
    if not (os.path.exists(png) and os.path.exists(xml)):
        return
    sp = Sparrow(png, xml)
    s = SCREEN_SCALE
    atl = AtlasBuilder('tankmen', fmt=ART_FORMAT)
    for name, prefix in (('run', 'tankman running'), ('shot1', 'John Shot 1'), ('shot2', 'John Shot 2')):
        frames = sp.prefix(prefix)[::2]
        for flip in (False, True):
            ids = []
            for fname, img, fx, fy in frames:
                fw = sp.sizes.get(fname, img.size)[0]
                small = downscale(img, s)
                if flip:
                    small = small.transpose(Image.FLIP_LEFT_RIGHT)
                    fx = fw - (fx + img.width)
                ids.append(atl.add_frame(small, round(fx * s), round(fy * s)))
            atl.add_anim(name + ('F' if flip else ''), ids, 12, name == 'run')
    atl.write(gfx)


def adjust_color(img, brightness=0.0, hue=0.0, contrast=0.0, saturation=0.0):
    """AdjustColorShader (adjustColor.frag) on an RGBA picture: ((brightness / 255 + rgb) * hue matrix - 0.25) *
    contrast + 0.25, then * saturation matrix, on the straight (not premultiplied) colour; the same parameter
    curves as AdjustColorShader.hx (saturation > 0 counts x3, contrast > 0 on its exponential curve)."""
    import numpy as np
    if not (brightness or hue or contrast or saturation):
        return img
    h = math.radians(hue)
    c, s = math.cos(h), math.sin(h)
    wr, wg, wb = 0.299, 0.587, 0.114
    hm = np.array([[wr + (1 - wr) * c - wr * s, wg - wg * c - wg * s, wb - wb * c + (1 - wb) * s],
                   [wr - wr * c + 0.143 * s, wg + (1 - wg) * c + 0.140 * s, wb - wb * c - 0.283 * s],
                   [wr - wr * c - (1 - wr) * s, wg - wg * c + wg * s, wb + (1 - wb) * c + wb * s]])
    sv = saturation * 3 if saturation > 0 else saturation
    sv = 1 + sv / 100
    lr, lg, lb = 0.2126, 0.7152, 0.0722
    inv = 1 - sv
    sm = np.array([[lr * inv + sv, lg * inv, lb * inv], [lr * inv, lg * inv + sv, lb * inv], [lr * inv, lg * inv, lb * inv + sv]])
    cv = 1 + contrast / 100
    if cv > 1:
        cv = ((0.00852259 * math.exp(4.76454 * (cv - 1)) * 1.01) - 0.0086078159) * 10 + 1
    a = np.asarray(img.convert('RGBA'), dtype=np.float32) / 255
    rgb = a[..., :3]
    # GLSL "vec3 * mat3" with the matrix filled column by column from the array: out_j = dot(v, row j of the array)
    bh = (rgb + brightness / 255) @ hm.T
    cc = (bh - 0.25) * cv + 0.25
    out = np.clip(cc @ sm.T, 0, 1)
    res = np.concatenate([out, a[..., 3:]], axis=-1)
    return Image.fromarray((res * 255 + 0.5).astype(np.uint8), 'RGBA')


def multiply_color(img, rgb):
    """FlxSprite.color: the picture's colour multiplied by rgb (0xRRGGBB)."""
    r, g, b, a = img.convert('RGBA').split()
    cr, cg, cb = (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF
    return Image.merge('RGBA', [r.point(lambda v: v * cr // 255), g.point(lambda v: v * cg // 255), b.point(lambda v: v * cb // 255), a])


def bake_abot(atl, data, sources, folder, scale, flip, cfg):
    """nene.hxc: abot = (Nene's x - 95, y + 384) + her global offsets x her scale (other characters: cfg['at']);
    around it the eyes' white box (40, 250), the pupils (50, 238), the stereo background (150, 30) and the 7
    visualiser bars (207, 84), drawn under her in that order. Nene is drawn at x + her global offsets x scale too
    (Bopper.getScreenPosition), from her timeline's bounds corner (flixel-animate), so the A-Bot is (-95, 384) from
    that corner in her own atlas units: her global offsets are not added again (the engine moves the whole atlas).
    cfg (ABOT_CHARS): 'at', where the A-Bot goes from the character's corner; 'dark' (nene-dark.hxc): the body from
    abot/dark's texture, the stereo background coloured 0x616785 and the eyes' white 0x6F96CE; 'shade': AdjustColor on
    the body, pupils and stereo background; 'viz': AdjustColor on the bars."""
    if folder is None or not os.path.isdir(os.path.join(ABOT_DIR, 'abotSystem')):
        return
    nene = sources.get(folder) or AnimateAtlas(folder)
    b0 = nene.bounds()
    ax, ay = b0[0] + cfg['at'][0], b0[1] + cfg['at'][1]
    dark, shade, viz_shade = cfg.get('dark', False), cfg.get('shade'), cfg.get('viz')

    def put(name, frames):
        ids = []
        for img, left, top in frames:
            ids.append(add_flipped(atl, img, left * scale, top * scale, flip))
        atl.add_anim(name, ids, 24, False)

    eye = Image.new('RGBA', (max(1, round(160 * scale)), max(1, round(60 * scale))), (0x6F, 0x96, 0xCE, 255) if dark else (255, 255, 255, 255))
    put('ab-eyes', [(eye, ax + 40, ay + 250)])
    bg = Image.open(os.path.join(ABOT_DIR, 'stereoBG.png')).convert('RGBA')
    if dark:
        bg = multiply_color(bg, 0x616785)
    if shade:
        bg = adjust_color(bg, *shade)
    put('ab-bg', [(downscale(bg, scale), ax + 150, ay + 30)])
    for name, sub, x, y in (('ab-pupil', 'systemEyes', 50, 238), ('ab-body', 'abotSystem', 0, 0)):
        aa = AnimateAtlas(os.path.join(ABOT_DIR, 'dark', sub) if dark and sub == 'abotSystem' else os.path.join(ABOT_DIR, sub))
        sb = aa.bounds()
        frames = []
        for f in range(aa._length(aa.main)):
            got = aa.render(('main', f), scale * 2)
            if got:
                img, left, top = got
                if shade:
                    img = adjust_color(img, *shade)
                frames.append((downscale(img, 0.5), ax + x + left / 2 / scale - sb[0], ay + y + top / 2 / scale - sb[1]))
        put(name, frames)
    viz = Sparrow(os.path.join(ABOT_DIR, 'aBotViz.png'), os.path.join(ABOT_DIR, 'aBotViz.xml'))
    px = py = 0.0
    for i in range(7):
        px += ABOT_VIZ_X[i]
        py += ABOT_VIZ_Y[i]
        frames = [(downscale(adjust_color(img, *viz_shade) if viz_shade else img, scale), ax + 207 + px + fx, ay + 84 + py + fy)
                  for _, img, fx, fy in viz.prefix(f'viz{i + 1}0')]
        put(f'ab-viz{i + 1}', frames)


def bake_abot_pixel(atl, data, scale, flip):
    """nene-pixel.hxc's A-Bot: sprites at x6 (scaled around their centre, no updateHitbox), placed from Nene's corner:
    body at (296, 430) + 6 x her global offsets; back -55, speaker (-78, 9), head (-325, 72), bars (-162, 16) from it.
    Her baked frames are her own pixels (1 unit = 6 game px), with the frame box's corner at 0, 0."""
    folder = os.path.join(ASSETS, 'shared', 'images', 'characters', 'abotPixel')
    if not os.path.isdir(folder):
        return
    unit = float(data.get('scale', 6.0))  # game px per baked unit
    # abot.x = Nene's x + 296 + her global offsets x 6; she is drawn at x + the same offsets, so from her frame's
    # corner the A-Bot is at (296, 430); the engine moves the whole atlas by her offsets already.
    ax, ay = 296, 430

    def frames_of(sp, prefix, px, py, sx=6.0, sy=6.0):
        out = []
        for name, img, fx, fy in sp.prefix(prefix):
            fw, fh = sp.sizes.get(name, img.size)
            ox, oy = round(fw / 2), round(fh / 2)
            # top-left of the drawn picture = position + origin * (1 - scale) + trim offset * scale (game px)
            gx, gy = px + ox * (1 - sx) + fx * sx, py + oy * (1 - sy) + fy * sy
            im = img if sx == sy == unit else img.resize((max(1, round(img.width * sx / unit)), max(1, round(img.height * sy / unit))),
                                                          Image.NEAREST)
            out.append((im, gx / unit, gy / unit))
        return out

    def put(name, frames):
        if frames:
            atl.add_anim(name, [add_flipped(atl, im, l * scale, t * scale, flip) for im, l, t in frames], 24, False)

    head = Sparrow(os.path.join(folder, 'abotHead.png'), os.path.join(folder, 'abotHead.xml'))
    put('ab-pupilL', frames_of(head, 'toleft0', ax - 325, ay + 72))
    put('ab-pupilR', frames_of(head, 'toright0', ax - 325, ay + 72))
    speaker = Sparrow(os.path.join(folder, 'aBotPixelSpeaker.png'), os.path.join(folder, 'aBotPixelSpeaker.xml'))
    put('ab-speaker', frames_of(speaker, 'danceLeft', ax - 78, ay + 9))
    back = Image.open(os.path.join(folder, 'aBotPixelBack.png')).convert('RGBA')
    bw, bh = back.size
    put('ab-back', [(back.resize((round(bw * 6.1 / unit), bh), Image.NEAREST),
                     (ax - 55 + bw / 2 * (1 - 6.1)) / unit, (ay + bh / 2 * (1 - 6)) / unit)])
    body = Sparrow(os.path.join(folder, 'aBotPixelBody.png'), os.path.join(folder, 'aBotPixelBody.xml'))
    put('ab-body', frames_of(body, 'danceLeft', ax, ay))
    put('ab-bodyR', frames_of(body, 'danceRight', ax, ay))
    viz = Sparrow(os.path.join(folder, 'aBotVizPixel.png'), os.path.join(folder, 'aBotVizPixel.xml'))
    steps_x, steps_y = [0, 7, 8, 9, 10, 6, 7], [0, -2, -1, 0, 0, 1, 2]  # ABotVis (pixel), x6
    px = py = 0.0
    for i in range(7):
        px += steps_x[i] * 6
        py += steps_y[i] * 6
        put(f'ab-viz{i + 1}', frames_of(viz, f'viz{i + 1}0', ax - 162 + px, ay + 16 + py))


def abot_track(audio, dst):
    """ABotVis levels for a song, precomputed: 7 bars per 1/24 s (0: hidden, else the bar's frame + 1), from the
    instrumental like funkin.vis's SpectralAnalyzer (log-spaced bands 10 Hz - 22 kHz, -65..-25 dB)."""
    import numpy as np
    target = os.path.join(dst, 'viz.bin')
    if up_to_date(target, audio):
        return
    pcm = subprocess.run(['ffmpeg', '-v', 'error', '-i', audio, '-f', 's16le', '-ac', '1', '-ar', '44100', '-'],
                         check=True, capture_output=True).stdout
    x = np.frombuffer(pcm, dtype=np.int16).astype(np.float32) / 32768.0
    n, hop = 1024, 44100 / 24
    window = np.hanning(n).astype(np.float32)
    freqs = np.fft.rfftfreq(n, 1 / 44100)
    edges = np.logspace(np.log10(10), np.log10(22000), 8)
    out = bytearray()
    for k in range(int(len(x) / hop)):
        seg = x[int(k * hop):int(k * hop) + n]
        if len(seg) < n:
            seg = np.pad(seg, (0, n - len(seg)))
        mag = np.abs(np.fft.rfft(seg * window)) / (window.sum() / 2)
        for b in range(7):
            band = mag[(freqs >= edges[b]) & (freqs < edges[b + 1])]
            db = 20 * np.log10(max(float(band.max()) if band.size else 0.0, 1e-9))
            level = min(max((db + 65) / 40, 0.0), 1.0)
            v = round(level * 6)
            out.append(0 if v <= 0 else 1 + (5 - min(max(v - 1, 0), 5)))
    with open(target, 'wb') as f:
        f.write(bytes(out))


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


def bake_character(char_id, zoom, out_dir, stage=None, shade=None):
    """stage / shade: a copy for one stage, its shader baked in (char-<id>@<stage>; no death or lip sync files)."""
    path = os.path.join(ASSETS, 'preload', 'data', 'characters', char_id + '.json')
    data = json.load(open(path, encoding='utf-8'))
    full = SCREEN_SCALE * zoom * float(data.get('scale', 1.0))
    # Stage.addCharacter: the player gets flipX = !data.flipX (Boyfriend's art faces the other way), the others data.flipX.
    flip = bool(data.get('flipX', False)) != (char_id in PLAYERS)
    pixel = bool(data.get('isPixel', False))
    # Art the game enlarges (pixel characters at 6x) is stored at its own size and scaled by the GPU when drawn.
    scale = min(full, 1.0)
    draw_scale = full / scale
    atl = AtlasBuilder('char-' + char_id + (f'@{stage}' if stage else ''), fmt=ART_FORMAT)
    atl.shade = shade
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
            atlas = sources.setdefault(folder, AnimateAtlas(folder, HIDDEN_LAYERS.get(char_id, ())))
            # flixel-animate draws each animation's own timeline from that timeline's bounds corner (the playing
            # animation's timeline replaces the sprite's: FlxAnimateController), mirrored inside its own width when
            # flipped. An animation from another atlas (Pico's death, Boyfriend's) is moved into the main atlas'
            # units: its corner where the main timeline's corner is (its right edge on the main one's when flipped).
            shift = (0.0, 0.0)
            main_folder = asset_path(main_ref, '')
            if folder != main_folder and main_folder and os.path.isdir(main_folder):
                main_atlas = sources.setdefault(main_folder, AnimateAtlas(main_folder, HIDDEN_LAYERS.get(char_id, ())))
                mb, sb = main_atlas.bounds(), atlas.bounds()
                shift = ((mb[2] - sb[2]) if flip else (mb[0] - sb[0]), mb[1] - sb[1])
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
                dx, dy = shift[0] * scale, shift[1] * scale
                if layers and layers[2]:
                    half = [(downscale(p[0], 0.5), p[1] / 2 + dx, p[2] / 2 + dy) if p else None for p in layers]
                    out.append(half[2] + ((half[0], half[1]), (atlas, r)))
                else:
                    out.append((downscale(img, 0.5), left / 2 + dx, top / 2 + dy, None, (atlas, r)))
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
        sizes = getattr(sp, 'sizes', {})
        return [(downscale(img, scale, pixel), fx * scale, fy * scale, None,
                 ('box',) + tuple(v * scale for v in sizes.get(name, img.size))) for name, img, fx, fy in fr]

    # Sing variants: "-<suffix>" poses chosen by note kinds or events (Spaghetti: Sakura's -joint / -bf1 / -bf2, GF's
    # -beautiful); doorclosed / kick1 / kick2: Yunjin's door kick in Spaghetti.
    rig = LipSyncRig.for_character(char_id)
    rig_lines = []
    wanted = re.compile(r'^((idle|danceLeft|danceRight|sing(LEFT|DOWN|UP|RIGHT)(miss)?)(-[a-z0-9]+)?|hey|cheer|scared|hairBlow|hairFall'
                        r'|shoot[1-4]|combo\d+|drop\d+|doorclosed|kick[12]'
                        # Blazin's fight (pico-blazin / darnell-blazin)
                        r'|block|dodge|fakeout|taunt|punch(High|Low)[12]|hit(High|Low|Spin)|uppercut(Prep|Hit)?|pissed|cringe'
                        # PlayAnimation events and Pico's gun (pico-playable: burpSmile in Guns Pico Mix, cock / shoot)
                        r'|burp\w*|cock|shoot|shootMISS|lightCan|kickCan|kneeCan|laugh)$')
    origin = None
    frame_h = box_w = 0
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
        # Reactions (scared, combo, drop, hey, cheer) play now and then: at most 8 frames, spread evenly. Long ones that
        # are watched whole keep every frame at 12 fps: Girlfriend's hair while the train passes, Pico's shots in
        # Stress (shoot1-4, the gun spin) and Weekend 1's can and gun moves.
        long_move = re.match(r'^(hairBlow|hairFall|shoot[1-4]?|shootMISS|cock|lightCan|kickCan|kneeCan)$', anim['name'])
        if not long_move and not re.match(r'^(idle|danceLeft|danceRight|sing|kick|doorclosed)', anim['name']) and len(frames) > 8:
            step = len(frames) / 8
            fps = max(1, round(fps / step))
            frames = [frames[int(i * step)] for i in range(8)]
        # Speakers baked apart (Girlfriend's): "~<name>" holds the speakers drawn under each frame of <name> and
        # "~~<name>" what goes behind them (her hair). The speakers repeat across her animations, so they are stored
        # once instead of inside every frame of hers. All or none of an animation's frames are split.
        split = all(f[3] for f in frames)
        ids, spk_ids, back_ids = [], [], []
        mouth = []
        for img, left, top, under, src in frames:
            if rig and src:
                mouth.append(rig.anchor(src, anim['name'], scale, flip))
            if under and not split:
                img, left, top = merge_layers([under[0], under[1], (img, left, top)])
            ids.append(add_flipped(atl, img, left, top, flip))
            if split:
                spk_ids.append(add_flipped(atl, *under[1], flip))
                back_ids.append(add_flipped(atl, *under[0], flip) if under[0] else atl.add_frame(EMPTY))
        off = anim.get('offsets') or [0, 0]
        loop = bool(anim.get('looped', False))
        atl.add_anim(anim['name'], ids, fps, loop, (off[0] * scale, off[1] * scale))
        if rig and mouth:
            rig_lines.append(f"anim|{anim['name']}|{len(mouth)}")
            rig_lines += ['|'.join(f'{v:.4f}' for v in g) if g else '-' for g in mouth]
        if split:
            atl.add_anim('~' + anim['name'], spk_ids, fps, loop, (off[0] * scale, off[1] * scale))
            if any(f[3][0] for f in frames):
                atl.add_anim('~~' + anim['name'], back_ids, fps, loop, (off[0] * scale, off[1] * scale))
        if origin is None and anim['name'] in ('idle', 'danceLeft') and frames[0][4] and frames[0][4][0] == 'box':
            # Sparrow / packer: Flixel's characterOrigin is the bottom centre of the whole frame (margins included).
            fw, fh = frames[0][4][1], frames[0][4][2]
            origin = (-fw / 2 if flip else fw / 2, fh)
            frame_h = fh
            box_w = fw
        if origin is None and anim['name'] in ('idle', 'danceLeft') and render in ('animateatlas', 'multianimateatlas'):
            # flixel-animate: the sprite's frame is the box of the whole main timeline, so Flixel's characterOrigin
            # (centre bottom of the frame) is the centre bottom of that box (checked against the game's own numbers).
            folder = asset_path(main_ref, '')
            aa = sources.get(folder) or (AnimateAtlas(folder, HIDDEN_LAYERS.get(char_id, ())) if folder and os.path.isdir(folder) else None)
            if aa is not None:
                bx0, by0, bx1, by1 = aa.bounds()
                ox = (bx0 + bx1) / 2 * scale
                origin = (-ox if flip else ox, by1 * scale)
                frame_h = (by1 - by0) * scale
                box_w = (bx1 - bx0) * scale
        if origin is None and anim['name'] in ('idle', 'danceLeft'):
            boxes = [atl.frames[ids[0]]] + ([atl.frames[spk_ids[0]]] if split else []) + \
                    ([atl.frames[back_ids[0]]] if split and frames[0][3][0] else [])
            x0 = min(l for _, l, _ in boxes)
            x1 = max(l + im.width for im, l, _ in boxes)
            y1 = max(t + im.height for im, _, t in boxes)
            origin = ((x0 + x1) / 2, y1)
            y0 = min(t for _, _, t in boxes)
            frame_h = y1 - y0
            box_w = x1 - x0
    if char_id in ABOT_CHARS and render in ('animateatlas', 'multianimateatlas'):
        # Nene's A-Bot takes her shader (nene.hxc: abot.shader = currentShader); an A-Bot with its own colours
        # (Otis's) keeps them and is not changed by the stage's shader.
        stage_shade_kept = atl.shade
        if ABOT_CHARS[char_id].get('shade'):
            atl.shade = None
        bake_abot(atl, data, sources, asset_path(main_ref, ''), scale, flip, ABOT_CHARS[char_id])
        atl.shade = stage_shade_kept
    if char_id == 'nene-pixel':
        bake_abot_pixel(atl, data, scale, flip)
    if origin is None:
        print(f'[convert] WARNING {char_id}: no idle animation could be baked, character skipped')
        return False
    # Death animations go to their own atlas (death-<id>), loaded only on a game over.
    death = AtlasBuilder('death-' + char_id, fmt=ART_FORMAT)
    if stage:
        data = dict(data, animations=[])  # the stage copy has none
    for anim in data['animations']:
        if anim['name'] not in ('firstDeath', 'deathLoop', 'deathConfirm'):
            continue
        frames = frames_for(anim)
        if not frames:
            continue
        fps = int(anim.get('frameRate', 24))
        if len(frames) > 8 and fps >= 24:
            frames, fps = frames[::2], fps // 2
        ids = [add_flipped(death, img, left, top, flip) for img, left, top, _, _ in frames[:40]]
        off = anim.get('offsets') or [0, 0]
        death.add_anim(anim['name'], ids, fps, anim['name'] == 'deathLoop', (off[0] * scale, off[1] * scale))
    goff = data.get('offsets') or [0, 0]
    cam = data.get('cameraOffsets') or [0, 0]
    # Game pixels -> baked units: the global offsets and camera offsets are not scaled by the character's own scale.
    g = scale / float(data.get('scale', 1.0))
    # Flixel's hitbox (width / height, game px) and global offsets, for the lit twins of the "-dark" characters.
    if not stage:
        CHAR_BOX[char_id] = (box_w / g, frame_h / g, goff)
    # Stage.addCharacter / BaseCharacter.setScale: the feet (centre bottom of the frame) go on the stage position,
    # then the global offsets are added. resetCameraFocusPoint: the camera looks at the frame's centre plus the
    # character's camera offsets, i.e. feet + global offsets + camera offsets - half the frame's height.
    # The global offsets count twice in the game: Stage.addCharacter adds them to x / y (not scaled), and
    # Bopper.getScreenPosition subtracts (animOffsets - globalOffsets) * scale when drawing (scaled with the sprite).
    # originX/Y: the frame's centre bottom minus the second, scaled one (baked units, drawn at the full scale);
    # goffX/Y: the first one (game px x g, not scaled by the stage); camX/Y: global + camera offsets (the camera
    # focus only counts them once); frameH: the frame's height.
    atl.meta = {'originX': int(round(origin[0] - goff[0] * scale)), 'originY': int(round(origin[1] - goff[1] * scale)),
                'goffX': int(round(goff[0] * g)), 'goffY': int(round(goff[1] * g)), 'frameH': int(round(frame_h)),
                'camX': int(round((goff[0] + cam[0]) * g)), 'camY': int(round((goff[1] + cam[1]) * g)),
                'singSteps': int(float(data.get('singTime', 8.0)) * 4), 'danceEvery': int(float(data.get('danceEvery', 1)) * 4),
                'drawScale': draw_scale, 'pixel': pixel}
    atl.write(out_dir)
    if rig and rig_lines and not stage:
        with open(os.path.join(out_dir, f'char-{char_id}.mth'), 'w') as f:
            f.write(f'mouth|{rig.variant}\n' + '\n'.join(rig_lines) + '\n')
        rig.bake(out_dir, scale)
    if death.anims:
        # GameOverSubState: the camera looks at the character's centre plus its death camera offsets (the normal
        # camera offsets, the character's and the stage's, are taken out).
        dcam = (data.get('death') or {}).get('cameraOffsets') or [0, 0]
        death.meta = dict(atl.meta, camX=int(round((goff[0] + dcam[0]) * g)), camY=int(round((goff[1] + dcam[1]) * g)))
        death.write(out_dir)
    return True


# ------------------------------------------------------------------ stages


ANIM_PROP_MAX_FRAMES = 12
ANIM_PROP_MAX_PIXELS = 600_000  # a prop whose frames need more texture than this stays static


def stage_matrix(aa):
    """The symbol instance's matrix on Animate's stage (AN.STI.SI): "MX" [a, b, c, d, tx, ty], or "M3D", the same
    affine matrix as a column-major 4x4 (some exports, e.g. Character Select's crowd, stage and speakers)."""
    si = ((aa.anim.get('AN', {}).get('STI') or {}).get('SI')) or {}
    if si.get('MX'):
        return [float(v) for v in si['MX']]
    m3 = si.get('M3D')
    if m3 and len(m3) == 16:
        return [float(m3[0]), float(m3[1]), float(m3[4]), float(m3[5]), float(m3[12]), float(m3[13])]
    return [1.0, 0.0, 0.0, 1.0, 0.0, 0.0]


class AnimateFrames:
    """An Animate atlas seen as Sparrow frames for bake_animated_prop: prefix() gives an animation's frames at the
    atlas' own size, placed from the sprite's position the way flixel-animate draws them (with updateHitbox, so a
    scale S multiplies everything after the position):
      - an animation of type "symbol" (or the exported symbol's name) plays that symbol's own timeline; a frame
        label plays those frames of the main timeline; anything else, the whole main timeline;
      - without atlasSettings.applyStageMatrix the timeline's bounds corner sits on the position (screen = pos +
        S * (u - corner));
      - with it, the symbol instance's matrix on Animate's stage (AN.STI.MX, a translation t here) is applied
        instead: screen = pos + t + S * u (Week 5 Erect's crowd, Week 7 Erect's sniper and "rando").
    Offsets are returned in the atlas' pixels (bake_animated_prop scales them by S with the picture)."""

    def __init__(self, aa, prop=None):
        self.aa = aa
        prop = prop or {}
        self.stage_matrix = bool((prop.get('atlasSettings') or {}).get('applyStageMatrix'))
        sc = prop.get('scale', [1, 1])
        sc = sc if isinstance(sc, list) else [sc, sc]
        self.scale = (float(sc[0]) or 1.0, float(sc[1]) or 1.0)
        an = aa.anim.get('AN', {})
        mx = stage_matrix(aa)
        self.translate = (float(mx[4]), float(mx[5]))
        self.exported = an.get('SN', '')

    @property
    def frames(self):
        return self.prefix('')

    def _refs(self, name):
        if name and name in self.aa.symbols and name != self.exported:
            sym = self.aa.symbols[name]
            return [(name, f) for f in range(self.aa._length(sym))]
        refs = self.aa.label_frames(name) if name and name != self.exported else []
        return refs or [('main', f) for f in range(self.aa._length(self.aa.main))]

    def prefix(self, name):
        rendered = []
        for r in self._refs(name):
            got = self.aa.render(r, 1.0)
            if got:
                rendered.append((str(r),) + got)
        if not rendered:
            return []
        if self.stage_matrix:
            bx, by = -self.translate[0] / self.scale[0], -self.translate[1] / self.scale[1]
        elif all(r[0].startswith("('main'") for r in rendered):
            bx, by = self.aa.bounds()[:2]
        else:  # a symbol's timeline: the corner of everything it draws
            bx = min(l for _, _, l, _ in rendered)
            by = min(t for _, _, _, t in rendered)
        return [(n, img, left - bx, top - by) for n, img, left, top in rendered]


def bake_animated_prop(atl, lines, key, prop, sp, pos, s, full, baked, pixel, alpha=1.0, max_pixels=None):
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
    if pixels > (max_pixels or ANIM_PROP_MAX_PIXELS) * (2 if pixel else 1):  # pixel art is stored at its own (small) size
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
                 f"|{full[0] / baked[0]:.4f}|{full[1] / baked[1]:.4f}|{dance}|{prop.get('name', '')}|{alpha:g}")
    return True



# What a stage's script (data/stages/<id>.hxc) changes in its props, for stages the engine knows:
#  hide: props the script hides during the song; alpha: props the script starts invisible (it shows them later);
#  add: props the script creates; overlay: screen-space pictures (400x240, centre x, centre y, scale);
#  extra: characters the script adds (id, feet x, feet y, scroll x, scroll y, zIndex).
STAGE_SCRIPTS = {
    'spookyMansionErect': {
        # spookyMansionErect.hxc: the lit background and stairs only show during a lightning strike.
        'alpha': {'bgLight': 0.0, 'stairsLight': 0.0},
    },
    'phillyBlazin': {
        # phillyBlazin.hxc: the sky glow, the multiply layer, the white glow and the bolt only show during lightning.
        'alpha': {'skyAdditive': 0.0, 'lightning': 0.0, 'foregroundMultiply': 0.0, 'additionalLighten': 0.0},
        # buildStage's scrollingSky: a FlxTiledSprite of skyBlur, 4000 x 495 at (-700, -120), scroll 0, zIndex 10
        # (1387 px wide, so three copies side by side; its slow 35 px/s drift is not drawn).
        'add': [{'name': f'scrollingSky{i}', 'assetPath': 'phillyBlazin/skyBlur', 'position': [-700 + 1387 * i, -120],
                 'scroll': [0, 0], 'zIndex': 10} for i in range(3)],
    },
    'sserafim': {
        # sserafim.hxc: cutscene-only props, the placeholder floor; the door appears when Yunjin kicks it open.
        'hide': {'backTablesCutscene', 'burgerCutscene', 'fucker'},
        'alpha': {'truckDoor': 0.0},
        # PerspectiveSprite 'floor': bottom centre at (760, 1375), scroll 1.05 there and 0.93 at the top.
        'add': [{'name': 'floor', 'assetPath': 'floor', 'position': [760 - 2681, 1375 - 754], 'scroll': [0.99, 0.99],
                 'zIndex': 11}],
        # SEEYOU1 centred, SEEYOU2 40 px from the bottom right corner, both at 0.67 on the cutscene camera.
        'overlay': [('end1', 'end/end1', 0.5, 0.5), ('end2', 'end/end2', -40, -40)],
        # The dust (FlxBackdrop, repeated sideways) as resetClear() leaves it: image, x, y, scroll, scale, velocity,
        # colour; startClear() then moves it down by dy and fades it out over the given seconds.
        'backdrop': [('dust/dustMid', -650, -400, 1.1, 1.5, 350, 0x98847d, 100, 20),
                     ('dust/dustBack', -650, -450, 1.15, 1.5, -300, 0x8b6c63, 200, 16),
                     ('dust/dustMid', -650, -600, 1.2, 2.0, -200, 0x6e645c, 150, 24),
                     ('dust/dustBack', -650, -1500, 1.25, 3.5, -150, 0x886a60, 100, 16)],
        'extra': [('sserafim-yunjin', -621, 154, 0.95, 0.95, 1000), ('sserafim-chaewon', 687, 98, 0.95, 0.95, 1000),
                  ('sserafim-eunchae', 770, 675, 0.97, 0.97, 1000)],
    },
}


def bake_stage(stage_id, out_dir):
    data = json.load(open(os.path.join(ASSETS, 'preload', 'data', 'stages', stage_id + '.json'), encoding='utf-8'))
    zoom = float(data.get('cameraZoom', 1.0))
    s = SCREEN_SCALE * zoom
    libs = [data['directory']] if data.get('directory') else []
    atl = AtlasBuilder('stage-' + stage_id, fmt=ART_FORMAT)
    lines = []
    script = STAGE_SCRIPTS.get(stage_id, {})
    props = [p for p in data.get('props', []) if p.get('name') not in script.get('hide', ())] + script.get('add', [])
    prop_shades = STAGE_SHADES.get(stage_id, {}).get('props', {})
    for prop in sorted(props, key=lambda p: p.get('zIndex', 0)):
        atl.shade = prop_shades.get(prop.get('name'))  # the stage script's shader on this prop, baked in
        alpha = float(script.get('alpha', {}).get(prop.get('name'), prop.get('alpha', 1.0)))
        ref = prop.get('assetPath', '')
        sc = prop.get('scale', [1, 1])
        sc = sc if isinstance(sc, list) else [sc, sc]
        pos = prop.get('position', [0, 0])
        scroll = prop.get('scroll', [1, 1])
        z = prop.get('zIndex', 0)
        pixel = bool(prop.get('isPixel', False))
        if ref.startswith('#'):
            # A solid colour: a 1x1 graphic scaled up by the game.
            lines.append(f"rect|{ref[1:]}|{round(pos[0] * s)}|{round(pos[1] * s)}|{round(sc[0] * s)}|{round(sc[1] * s)}|{scroll[0]}|{scroll[1]}|{z}"
                         f"|{prop.get('name', '')}|{alpha:g}")
            continue
        img = None
        draw = (1.0, 1.0)
        if prop.get('animType') == 'animateatlas':
            folder = asset_path(ref, '', libs)
            if folder and os.path.isdir(folder):
                aa = AnimateAtlas(folder)
                fx, fy = s * sc[0], s * sc[1]
                # Animated (Week 5 Erect's crowd bops on the beat): its timeline's frames, like a Sparrow prop's.
                if prop.get('animations') and bake_animated_prop(atl, lines, len(lines), prop, AnimateFrames(aa, prop), pos, s, (fx, fy),
                                                                 (min(fx, 1.0), min(fy, 1.0)), pixel, alpha, max_pixels=ANIM_PROP_MAX_PIXELS * 3):
                    continue
                start = prop.get('startingAnimation')
                prefix = next((an['prefix'] for an in prop.get('animations', []) if an['name'] == start), None)
                refs = aa.label_frames(prefix) if prefix else []
                refs = refs or aa.label_frames(next(iter(aa.labels), '')) or [('main', 0)]
                got = aa.render(refs[0], s * max(sc))
                if got:
                    img, left, top = got
                    # flixel-animate puts the timeline's bounds corner on the sprite's position
                    b0 = aa.bounds()
                    pos = [pos[0] + left / s - b0[0] * sc[0], pos[1] + top / s - b0[1] * sc[1]]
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
                if bake_animated_prop(atl, lines, len(lines), prop, sp, pos, s, (fx, fy), (bx, by), pixel, alpha):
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
                             f"|{draw[0]:.4f}|{draw[1]:.4f}|{1 if pixel else 0}|{prop.get('name', '')}|{alpha:g}")
    atl.shade = None
    atl.meta = {'pixel': any(pr.get('isPixel') for pr in data.get('props', []))}
    for role, c in data.get('characters', {}).items():
        pos = c.get('position', [0, 0])
        cam = c.get('cameraOffsets', [0, 0])
        scroll = c.get('scroll', [1, 1])
        # "scale": the stage scales this character (Blazin: Pico and Darnell at 1.75)
        lines.append(f"char|{role}|{round(pos[0] * s)}|{round(pos[1] * s)}|{round(cam[0] * s)}|{round(cam[1] * s)}|{c.get('zIndex', 0)}"
                     f"|{scroll[0]}|{scroll[1]}|{float(c.get('scale', 1.0)):g}")
    for cid, x, y, sx, sy, z in script.get('extra', []):
        # The script sets these characters' position itself (feet at x, y): unlike the stage's own characters they
        # get no global offsets, which the engine adds to every character, so they are taken out here.
        cpath = os.path.join(ASSETS, 'preload', 'data', 'characters', cid + '.json')
        cgoff = (json.load(open(cpath, encoding='utf-8')).get('offsets') or [0, 0]) if os.path.exists(cpath) else [0, 0]
        lines.append(f"extra|{cid}|{round((x - cgoff[0]) * s)}|{round((y - cgoff[1]) * s)}|{sx}|{sy}|{z}")
    dust = {}
    for ref, x, y, scroll, scale, vel, rgb, dy, secs in script.get('backdrop', []):
        png = asset_path(ref, '.png', libs)
        if not png:
            continue
        key = (ref, rgb)
        if key not in dust:  # at the smallest scale it is drawn at, coloured (FlxBackdrop.color) here
            img = downscale(Image.open(png).convert('RGBA'), s * 1.5)
            r, g, b = (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF
            lum = img.convert('L')
            tinted = Image.merge('RGB', [lum.point(lambda v, c=c: v * c // 255) for c in (r, g, b)])
            tinted.putalpha(img.getchannel('A'))
            dust[key] = (atl.add_frame(tinted, 0, 0), img.width)
        fid, w = dust[key]
        lines.append(f"backdrop|{fid}|{round(x * s)}|{round(y * s)}|{scroll}|{scale / 1.5:.4f}|{vel * s:.2f}|{rgb:06x}|{dy * s:.1f}|{secs}|{w}")
    for name, ref, ox, oy in script.get('overlay', []):
        png = asset_path(ref, '.png', libs)
        if not png:
            continue
        img = downscale(Image.open(png).convert('RGBA'), SCREEN_SCALE * 0.67)
        # ox, oy: a fraction of the free space (0.5 centres it), or a negative margin (game pixels) from the far side.
        x = round((400 - img.width) * ox) if ox >= 0 else round(400 + ox * SCREEN_SCALE - img.width)
        y = round((240 - img.height) * oy) if oy >= 0 else round(240 + oy * SCREEN_SCALE - img.height)
        lines.append(f"overlay|{atl.add_frame(img, 0, 0)}|{x}|{y}|{name}")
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


# Freeplay is drawn at 400/1280 of the original layout (menus.c FP_K).
FREEPLAY_SCALE = 400 / 1280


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
    # The prompt is TitleState's Switch one ("PRESS A TO BEGIN" in the bold font, drawn by the engine), not the
    # "Press Enter to Begin" animation.
    atl.write(gfx)




MAIN_ITEMS = [('storymode', 'Story Mode'), ('freeplay', 'Freeplay'), ('options', 'Options'), ('credits', 'Credits')]


# AtlasText (funkin.ui.AtlasText): characters whose frames are named after a word instead of the character itself.
ATLAS_TEXT_NAMES = {'&': '-andpersand-', "'": '-apostraphie-', '\\': '-back slash-', ',': '-comma-', '-': '-dash-',
                    '"': '-end quote-', '!': '-exclamation point-', '/': '-forward slash-', '>': '-greater than-',
                    '<': '-less than-', '*': '-multiply x-', '.': '-period-', '?': '-question mark-'}
RESULTS_FONT_LETTERS = 'AaBbCcDdEeFfGgHhiIJjKkLlMmNnOoPpQqRrSsTtUuVvWwXxYyZz:1234567890().-'


def bake_fonts(gfx):
    """The game's fonts as one atlas (fonts.atl) for the engine's text: per font a prefix and one animation per
    character, "<prefix><code>" (decimal), whose offX is the advance and offY the drop from the line's top; "<prefix>_"
    holds the space's advance (offX) and the line height (offY). Sizes are the game's at the 3DS scale.
      b  AtlasText BOLD (fonts/bold: menus, the title's intro lines and its Switch prompt), upper case, 4 frames at
         24 fps; letters stand on a common bottom line, a space is 40 px (AtlasText)
      d  AtlasText DEFAULT (fonts/default: option values)
      v  vcr.ttf at 32 px, white with a black outline (FlxText OUTLINE: score, pause, story tracks)
      c  5by7.ttf at 32 px, white with a blue glow (Freeplay capsules, CapsuleText)
      f  5by7.ttf at 48 px, plain white (Freeplay's scrolling texts, BGScrollingText)
      r  ResultState's song name (resultScreen/tardlingSpritesheet, 49 x 61 cells)"""
    from PIL import ImageFont, ImageFilter
    s = SCREEN_SCALE
    atl = AtlasBuilder('fonts', fmt='rgba4')
    img = os.path.join(ASSETS, 'preload', 'images', 'fonts')

    def put(prefix, code, frames, advance, drop, fps=24):
        atl.add_anim(f'{prefix}{code}', [atl.add_frame(*f) for f in frames], fps, True, (round(advance), round(drop)))

    for prefix, name, space in (('b', 'bold', 40), ('d', 'default', 40)):
        sp = Sparrow(os.path.join(img, name + '.png'), os.path.join(img, name + '.xml'))
        max_h = max(sp.sizes.get(n, im.size)[1] for n, im, _, _ in sp.frames)
        for code in range(33, 127):
            ch = chr(code)
            frames = sp.prefix(ATLAS_TEXT_NAMES.get(ch, ch))
            frames = [f for f in frames if f[0][len(ATLAS_TEXT_NAMES.get(ch, ch)):].isdigit()]
            if not frames:
                continue
            fw, fh = sp.sizes.get(frames[0][0], frames[0][1].size)
            put(prefix, code, [(downscale(im, s), round(fx * s), round(fy * s)) for _, im, fx, fy in frames[:4]],
                fw * s, (max_h - fh) * s)
        atl.add_anim(prefix + '_', [], 24, False, (round(space * s), round(max_h * s)))

    fonts = os.path.join(ASSETS, 'fonts')
    for prefix, file, size, glow in (('v', 'vcr.ttf', 32, None), ('c', '5by7.ttf', 32, (0x00, 0xCC, 0xFF)), ('f', '5by7.ttf', 48, False)):
        path = os.path.join(fonts, file)
        if not os.path.exists(path):
            continue
        font = ImageFont.truetype(path, max(6, round(size * s)))
        ascent, descent = font.getmetrics()
        for code in range(32, 127):
            ch = chr(code)
            advance = font.getlength(ch)
            if ch == ' ':
                atl.add_anim(prefix + '_', [], 24, False, (round(advance), ascent + descent + 2))
                continue
            w, h = round(advance) + 4, ascent + descent + 4
            glyph = Image.new('RGBA', (w, h), (0, 0, 0, 0))
            from PIL import ImageDraw
            d = ImageDraw.Draw(glyph)
            if glow:  # CapsuleText: a blurred copy in the style's colour behind the white letters
                d.text((2, 2), ch, font=font, fill=glow + (255,))
                glyph = glyph.filter(ImageFilter.GaussianBlur(1.2))
                d = ImageDraw.Draw(glyph)
                d.text((2, 2), ch, font=font, fill=(255, 255, 255, 255))
            elif glow is False:  # BGScrollingText: plain letters, coloured by the engine
                d.text((2, 2), ch, font=font, fill=(255, 255, 255, 255))
            else:
                d.text((2, 2), ch, font=font, fill=(255, 255, 255, 255), stroke_width=1, stroke_fill=(0, 0, 0, 255))
            if glyph.getbbox():
                put(prefix, code, [(glyph, -2, -2)], advance, 0, 1)

    sheet = asset_path('resultScreen/tardlingSpritesheet', '.png', ['shared'])
    if sheet:
        im = Image.open(sheet).convert('RGBA')
        cols = im.width // 49
        for i, ch in enumerate(RESULTS_FONT_LETTERS):
            cell = im.crop(((i % cols) * 49, (i // cols) * 61, (i % cols) * 49 + 49, (i // cols) * 61 + 61))
            if cell.getbbox():
                put('r', ord(ch), [(downscale(cell, s), 0, 0)], 49 * s, 0, 1)
        atl.add_anim('r_', [], 24, False, (round(49 * s), round(61 * s)))
    atl.write(gfx)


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
    # The card's colour once the DJ's intro is over: BackingCard.introDone (pinkBack.color = 0xFFFFD863, yellow) for
    # Boyfriend; backcard-pico.hxc sets 0xFF98A2F3. (0xFFFFD4E9, pink, is only shown during the intro.)
    for player, dj, card_tint in (('bf', 'freeplay-boyfriend', (0xFF, 0xD8, 0x63)), ('pico', 'freeplay-pico', (0x98, 0xA2, 0xF3))):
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
            # FreeplayState.backingImage: setGraphicSize(0, FlxG.height + 1) at x = pinkBack.width * 0.74; the right
            # part of the picture stays off screen, as in the original.
            # AngleMask (endPosition 90): the part left of the line from the top-left corner to x = 90 texture pixels
            # at the bottom is transparent, so the card and its texts show through a diagonal edge.
            art_img = Image.open(bg).convert('RGBA')
            w, h = round(art_img.width * 721 / art_img.height * FREEPLAY_SCALE), round(721 * FREEPLAY_SCALE)
            art = art_img.resize((w, h), Image.LANCZOS)
            cut = 90 * w / art_img.width
            px = art.load()
            for y in range(h):
                edge = cut * (y + 0.5) / h
                for x in range(min(w, int(edge) + 2)):
                    cover = max(0.0, min(1.0, x + 1 - edge))  # anti-aliased edge
                    r_, g_, b_, a_ = px[x, y]
                    px[x, y] = (r_, g_, b_, round(a_ * cover))
            atl.add_anim('bgArt', [atl.add_frame(art, 0, 0)], 1)
        back = Image.open(os.path.join(img, 'pinkBack.png')).convert('RGBA')
        back = back.resize((150, 240), Image.LANCZOS)
        # pinkBack.color is a multiply tint.
        r, g, b, a = back.split()
        back = Image.merge('RGBA', [ch.point(lambda v, k=k: v * k // 255) for ch, k in zip((r, g, b), card_tint)] + [a])
        atl.add_anim('card', [atl.add_frame(back, 0, 0)], 1)
        if player == 'pico':
            # backcard-pico.hxc: scrolling bands (FlxBackdrop) instead of Boyfriend's texts, at the menu's scale.
            pico = os.path.join(img, 'backingCards', 'pico')
            for name, file in (('picoLower', 'lowerLoop.png'), ('picoMiddle', 'middleLoop.png')):
                _image_anim(atl, name, os.path.join(pico, file), FREEPLAY_SCALE, origin='topleft')
            top = Sparrow(os.path.join(pico, 'topLoop.png'), os.path.join(pico, 'topLoop.xml')).prefix('base')
            if top:
                atl.add_anim('picoTop', [atl.add_frame(downscale(top[0][1], FREEPLAY_SCALE), 0, 0)], 1)
        atl.write(gfx)
        data = json.load(open(os.path.join(ASSETS, 'preload', 'data', 'players', player + '.json'), encoding='utf-8')).get('freeplayDJ', {})
        texts.append('|'.join([player, data.get('text1', ''), data.get('text2', ''), data.get('text3', '')]))
    bake_freeplay_ui(gfx, texts)
    with open(os.path.join(out, 'freeplay.txt'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(texts) + '\n')


def bake_freeplay_ui(gfx, texts):
    """FreeplayState's top-right pieces: the HIGH SCORE label with digital numbers, the clear box, the difficulty
    pictures between the selector arrows, and each album's cover and title (AlbumRoll); "album|<song>|<album>" lines
    go to freeplay.txt."""
    img = os.path.join(ASSETS, 'preload', 'images')
    fp = os.path.join(img, 'freeplay')
    atl = AtlasBuilder('freeplayui', fmt='rgba4')

    def put(name, im, left=0, top=0):
        atl.add_anim(name, [atl.add_frame(im, round(left), round(top))], 1)

    hs = Sparrow(os.path.join(fp, 'highscore.png'), os.path.join(fp, 'highscore.xml')).prefix('highscore small instance')
    if hs:
        _, im, fx, fy = hs[-1]
        put('hs', downscale(im, SCREEN_SCALE), fx * SCREEN_SCALE, fy * SCREEN_SCALE)
    dn = Sparrow(os.path.join(img, 'digital_numbers.png'), os.path.join(img, 'digital_numbers.xml'))
    for d, word in enumerate(['ZERO', 'ONE', 'TWO', 'THREE', 'FOUR', 'FIVE', 'SIX', 'SEVEN', 'EIGHT', 'NINE']):
        fr = dn.prefix(word + ' DIGITAL')
        if fr:
            _, im, fx, fy = fr[-1]
            put(f'n{d}', downscale(im, SCREEN_SCALE), fx * SCREEN_SCALE, fy * SCREEN_SCALE)
    put('clearbox', downscale(Image.open(os.path.join(fp, 'clearBox.png')).convert('RGBA'), SCREEN_SCALE))
    sel = Sparrow(os.path.join(fp, 'freeplaySelector.png'), os.path.join(fp, 'freeplaySelector.xml')).prefix('arrow pointer loop')
    if sel:
        put('arrow', downscale(sel[0][1], SCREEN_SCALE))
    for d in ('easy', 'normal', 'hard', 'erect', 'nightmare'):
        png = os.path.join(fp, f'freeplay{d}.png')
        xml = png[:-4] + '.xml'
        if os.path.exists(xml):
            fr = Sparrow(png, xml).frames
            im = fr[0][1] if fr else None
        else:
            im = Image.open(png).convert('RGBA') if os.path.exists(png) else None
        if im is not None:
            put('d' + d, downscale(im, SCREEN_SCALE), -im.width * SCREEN_SCALE / 2, -im.height * SCREEN_SCALE / 2)
    albums = set()
    songs_dir = os.path.join(ASSETS, 'preload', 'data', 'songs')
    for song in sorted(os.listdir(songs_dir)):
        meta = os.path.join(songs_dir, song, f'{song}-metadata.json')
        if os.path.exists(meta):
            album = json.load(open(meta, encoding='utf-8'))['playData'].get('album')
            if album:
                albums.add(album)
                texts.append(f'album|{song}|{album}')
    roll = os.path.join(fp, 'albumRoll')
    for album in sorted(albums):
        cover = os.path.join(roll, album + '.png')
        if os.path.exists(cover):
            put('a' + album, downscale(Image.open(cover).convert('RGBA'), SCREEN_SCALE * 1.05))
        title = os.path.join(roll, album + '-text')
        if os.path.exists(title + '.xml'):
            fr = Sparrow(title + '.png', title + '.xml').prefix('idle0')
            if fr:
                _, im, fx, fy = fr[0]
                put('t' + album, downscale(im, SCREEN_SCALE), fx * SCREEN_SCALE, fy * SCREEN_SCALE)
    bake_freeplay_capsules(atl, fp)
    atl.write(gfx)


# LetterSort's filters (FreeplayLetter.regexLetters) and the sortedLetters labels that draw them.
FREEPLAY_FILTERS = ['#', 'fav', 'ALL', 'A-B', 'C-D', 'E-H', 'I-L', 'M-N', 'O-R', 'S', 'T', 'U-Z']


def bake_freeplay_capsules(atl, fp):
    """SongMenuItem's pieces at the top screen's scale, placed in the capsule group's own coordinates (x 0.3125):
    the capsule (selected / not, scaled 0.8 around its centre), the "BPM" and "DIFFICULTY" labels, the big (rating) and
    small (BPM) numbers, each opponent's pixel icon (PixelatedIcon: x2 around (100, centre), so at (60, 19)); and
    LetterSort's filters (sortedLetters), separator and arrow, and the completion digits (fonts/freeplay-clear)."""
    s = SCREEN_SCALE

    def put(name, im, left=0, top=0):
        atl.add_anim(name, [atl.add_frame(im, round(left), round(top))], 1)

    # SongMenuItem.favIcon: the last frame of "favorite heart", 50x50 at (380, 40) in the capsule group.
    heart = Sparrow(os.path.join(fp, 'favHeart.png'), os.path.join(fp, 'favHeart.xml')).prefix('favorite heart')
    if heart:
        put('favHeart', heart[-1][1].resize((round(50 * FREEPLAY_SCALE), round(50 * FREEPLAY_SCALE)), Image.LANCZOS),
            380 * FREEPLAY_SCALE, 40 * FREEPLAY_SCALE)
    cap = os.path.join(fp, 'freeplayCapsule')
    sp = Sparrow(os.path.join(cap, 'capsule', 'freeplayCapsule.png'), os.path.join(cap, 'capsule', 'freeplayCapsule.xml'))
    for name, prefix in (('capS', 'mp3 capsule w backing0'), ('capU', 'mp3 capsule w backing NOT SELECTED')):
        fr = sp.prefix(prefix)
        if fr:
            fname, im, fx, fy = fr[0]
            fw, fh = sp.sizes.get(fname, im.size)
            k = s * 0.8  # scaled around the frame's centre: the corner moves by (1 - 0.8) / 2 of the frame
            put(name, downscale(im, k), (fw * 0.1 + fx * 0.8) * s, (fh * 0.1 + fy * 0.8) * s)
    for name, file, x, y in (('bpmtext', 'bpmtext.png', 144, 87), ('difftext', 'difficultytext.png', 414, 87)):
        put(name, downscale(Image.open(os.path.join(cap, file)).convert('RGBA'), s), x * s, y * s)
    words = ['ZERO', 'ONE', 'TWO', 'THREE', 'FOUR', 'FIVE', 'SIX', 'SEVEN', 'EIGHT', 'NINE']
    for prefix, file in (('B', 'bignumbers'), ('S', 'smallnumbers')):
        num = Sparrow(os.path.join(cap, file + '.png'), os.path.join(cap, file + '.xml'))
        for d, word in enumerate(words):
            fr = num.prefix(word)
            if fr:
                _, im, fx, fy = fr[0]
                put(f'{prefix}{d}', downscale(im, s), fx * s, fy * s)
    icons = os.path.join(fp, 'icons')
    for png in sorted(os.listdir(icons)):
        if not png.endswith('pixel.png'):
            continue
        xml = os.path.join(icons, png[:-4] + '.xml')
        if os.path.exists(xml):
            fr = Sparrow(os.path.join(icons, png), xml).prefix('idle0')
            im = fr[0][1] if fr else None
        else:
            im = Image.open(os.path.join(icons, png)).convert('RGBA')
        if im is not None:
            big = im.resize((im.width * 2, im.height * 2), Image.NEAREST)  # PixelatedIcon: x2, nearest
            put('px' + png[:-len('pixel.png')], downscale(big, s, pixel=True), 60 * s, (35 - im.height / 2) * s)
    letters = AnimateAtlas(os.path.join(fp, 'sortedLetters'))
    for f in FREEPLAY_FILTERS:
        label = f.replace('-', '')
        refs = letters.label_frames(label + ' move') or letters.label_frames(label.lower() + ' move')
        got = letters.render(refs[0], s) if refs else None
        if got:
            im = got[0]
            put('L' + f, im, -im.width / 2, -im.height / 2)  # centred on the letter's place
    for name, file in (('sep', 'seperator.png'), ('mini', 'miniArrow.png')):
        put(name, downscale(Image.open(os.path.join(fp, file)).convert('RGBA'), s))
    clear = Sparrow(os.path.join(ASSETS, 'preload', 'images', 'fonts', 'freeplay-clear.png'),
                    os.path.join(ASSETS, 'preload', 'images', 'fonts', 'freeplay-clear.xml'))
    for d in range(10):
        fr = clear.prefix(f'{d}0')
        if fr:
            _, im, fx, fy = fr[0]
            put(f'c{d}', downscale(im, s), fx * s, fy * s)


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
    """CharSelectSubState at the top screen's scale (400/1280, centred in the 240 px with 24 px of the original above).
    The pieces behind the characters (charSelectBG, the crowd and stage atlases on their first frame, the curtains and
    both charLights) are composed into one picture; on top, animated: GF on the speakers (gfChill) and each player's
    chill pose (bfChill, picoChill, "idle"); then the speakers, foregroundBlur (multiply), the CHOOSE banner, the 3x3
    grid (pixel icons of the players at their charSelect.position, the lock elsewhere), the cursor and the nametags."""
    img = os.path.join(ASSETS, 'preload', 'images', 'charSelect')
    k = FREEPLAY_SCALE
    top = 24  # original pixels above y = 0 that the 240 px screen shows
    canvas = Image.new('RGBA', (1280, 768), (0, 0, 0, 255))
    stage = {'atlasSettings': {'applyStageMatrix': True}}

    def paste(im, x, y):
        layer = Image.new('RGBA', canvas.size, (0, 0, 0, 0))
        layer.paste(im, (round(x), round(y + top)), im)
        canvas.alpha_composite(layer)

    def stage_frames(folder, label=''):
        """Frames of an atlas drawn with applyStageMatrix from (0, 0): flixel-animate concatenates the stage matrix
        after the timeline's bounds, so a pixel at u (symbol space) lands at M * u."""
        aa = AnimateAtlas(os.path.join(img, folder))
        a, _, _, d, tx, ty = stage_matrix(aa)
        refs = aa.label_frames(label) if label else [('main', f) for f in range(aa._length(aa.main))]
        out = []
        for r in refs:
            got = aa.render(r, 1.0)
            if got:
                im, left, top = got
                im = im.resize((max(1, round(im.width * a)), max(1, round(im.height * d))), Image.LANCZOS)
                out.append((None, im, tx + a * left, ty + d * top))
        return out

    def first_frame(folder):
        fr = stage_frames(folder)
        return fr[0] if fr else None

    paste(Image.open(os.path.join(img, 'charSelectBG.png')).convert('RGBA'), -153, -140)
    for folder, x, y in (('crowd', 0, 0), ('charSelectStage', -2, 1)):
        fr = first_frame(folder)
        if fr:
            paste(fr[1], x + fr[2], y + fr[3])
    paste(Image.open(os.path.join(img, 'curtains.png')).convert('RGBA'), -212, -99)
    light = Image.open(os.path.join(img, 'charLight.png')).convert('RGBA')
    paste(light, 800, 250)
    paste(light, 180, 240)
    atl = AtlasBuilder('charselect', fmt='rgba8')
    atl.add_anim('back', [atl.add_frame(canvas.resize((400, 240), Image.LANCZOS), 0, 0)], 1)

    def put(name, im, x, y):
        im = downscale(im, k)
        atl.add_anim(name, [atl.add_frame(im, round(x * k), round((y + top) * k))], 1)

    # Characters: the "idle" label of each atlas at 12 fps, placed by the stage matrix from (0, 0).
    for name, folder in (('gf', 'gfChill'), ('bf', 'bfChill'), ('pico', 'picoChill')):
        path = os.path.join(img, folder)
        if not os.path.isdir(path):
            continue
        frames = stage_frames(folder, 'idle')[::2][:16]
        ids = [atl.add_frame(downscale(im, k), round(l * k), round((t + top) * k)) for _, im, l, t in frames]
        if ids:
            atl.add_anim(name, ids, 12, True)
    fr = first_frame('charSelectSpeakers')
    if fr:
        # speakers.scale 1.05 (around the position: flixel-animate with the stage matrix scales after it)
        im = fr[1].resize((round(fr[1].width * 1.05), round(fr[1].height * 1.05)), Image.LANCZOS)
        put('speakers', im, -10 + fr[2] * 1.05, fr[3] * 1.05)
    put('fgBlur', Image.open(os.path.join(img, 'foregroundBlur.png')).convert('RGBA'), -125, 170)
    backing = Sparrow(os.path.join(img, 'dipshitBacking.png'), os.path.join(img, 'dipshitBacking.xml')).prefix('CHOOSE horizontal offset instance 1')
    if backing:
        put('chooseBacking', backing[0][1], 423, -17)
    put('choose', Image.open(os.path.join(img, 'chooseDipshit.png')).convert('RGBA'), 426, -13)
    # Nametag: midpoint (1008, 100), scale 0.77.
    for name in ('boyfriend', 'pico'):
        p = os.path.join(img, name + 'Nametag.png')
        if os.path.exists(p):
            tag = Image.open(p).convert('RGBA')
            tag = tag.resize((round(tag.width * 0.77), round(tag.height * 0.77)), Image.LANCZOS)
            put('tag-' + name, tag, 1008 - tag.width / 2, 100 - tag.height / 2)
    # Grid: PixelatedIcon at scale 2 (2.6 and an outline when selected) centred at the cell + (64, 64), cells from
    # (450, 120) every 107 x 127; Lock (offset 230, 110, no stage matrix) with its "color" layer tinted per cell.
    icons = os.path.join(ASSETS, 'preload', 'images', 'freeplay', 'icons')
    for name in ('bf', 'pico'):
        sp = Sparrow(os.path.join(icons, name + 'pixel.png'), os.path.join(icons, name + 'pixel.xml'))
        if not sp.frames:
            continue
        base = sp.frames[0][1]
        for suffix, factor in (('', 2.0), ('-sel', 2.6)):
            icon = base.resize((round(base.width * factor * k), round(base.height * factor * k)), Image.NEAREST)
            if suffix:
                # selectedBizz: a white outline around the selected icon
                a = icon.getchannel('A').point(lambda v: 255 if v > 0 else 0)
                halo = a.filter(ImageFilter.MaxFilter(3))
                outlined = Image.new('RGBA', (icon.width + 2, icon.height + 2), (0, 0, 0, 0))
                white = Image.new('RGBA', outlined.size, (255, 255, 255, 255))
                mask = Image.new('L', outlined.size, 0)
                mask.paste(halo, (1, 1))
                outlined.paste(white, (0, 0), mask)
                outlined.alpha_composite(icon, (1, 1))
                icon = outlined
            atl.add_anim(f'icon-{name}{suffix}', [atl.add_frame(icon, -icon.width // 2, -icon.height // 2)], 1)
    lock_dir = os.path.join(img, 'lock')
    full = AnimateFrames(AnimateAtlas(lock_dir)).prefix('')
    plain = AnimateFrames(AnimateAtlas(lock_dir, hidden_layers=('color',))).prefix('')
    if full and plain:
        _, fim, fl, ft = full[0]
        _, pim, pl, pt = plain[0]
        base = Image.new('RGBA', fim.size, (0, 0, 0, 0))
        base.alpha_composite(pim, (round(pl - fl), round(pt - ft)))
        fpx, bpx = fim.load(), base.load()
        colours = [0x31F2A5, 0x20ECCD, 0x24D9E8, 0x20ECCD, 0x20C8D4, 0x209BDD, 0x209BDD, 0x2362C9, 0x243FB9]
        for i, c in enumerate(colours):
            tinted = base.copy()
            tpx = tinted.load()
            for y in range(fim.height):
                for x in range(fim.width):
                    fr_, fg_, fb_, fa_ = fpx[x, y]
                    br_, bg_, bb_, ba_ = bpx[x, y]
                    if fa_ and (ba_ == 0 or abs(fr_ - br_) + abs(fg_ - bg_) + abs(fb_ - bb_) > 24):
                        tpx[x, y] = ((c >> 16) & 255, (c >> 8) & 255, c & 255, fa_)
            atl.add_anim(f'lock{i}', [atl.add_frame(downscale(tinted, k), round((fl - 230) * k), round((ft - 110) * k))], 1)
    # CharSelectCursors.main: charSelector tinted 0xFFFF00.
    cursor = Image.open(os.path.join(img, 'charSelector.png')).convert('RGBA')
    r, g, b, a = cursor.split()
    cursor = Image.merge('RGBA', (r, g, b.point(lambda v: 0), a))
    atl.add_anim('cursor', [atl.add_frame(downscale(cursor, k), 0, 0)], 1)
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
    lines = []
    order = ['tutorial', 'week1', 'week2', 'week3', 'week4', 'week5', 'week6', 'week7', 'weekend1', 'sserafim']
    for wid in order:
        path = os.path.join(levels, wid + '.json')
        if not os.path.exists(path):
            continue
        lv = json.load(open(path, encoding='utf-8'))
        atl = AtlasBuilder('week-' + wid, fmt=ART_FORMAT)
        title = os.path.join(img, lv['titleAsset'] + '.png')
        if os.path.exists(title):
            _image_anim(atl, 'title', title, SCREEN_SCALE)
            _image_anim(ui, 'wt-' + wid, title, SCREEN_SCALE * 0.8)  # the week list on the bottom screen
        props = []
        for k, prop in enumerate(lv.get('props', [])):
            png = os.path.join(img, prop['assetPath'] + '.png')
            xml = os.path.join(img, prop['assetPath'] + '.xml')
            if not (os.path.exists(png) and os.path.exists(xml)):
                continue
            sp = Sparrow(png, xml)
            sc = SCREEN_SCALE * float(prop.get('scale', 1.0))
            for an in prop.get('animations', []):
                # The level's starting animation is stored first as "p<k>-start" (Spaghetti's looping spin: it
                # neither idles nor dances, danceEvery 0).
                if an['name'] == prop.get('startingAnimation') and an['name'] not in ('idle', 'danceLeft'):
                    _sparrow_anim(atl, sp, f'p{k}-start', an['prefix'], sc, int(an.get('frameRate', 24)), an.get('frameIndices'),
                                  loop=bool(an.get('looped', False)))
                _sparrow_anim(atl, sp, f'p{k}-{an["name"]}', an['prefix'], sc, int(an.get('frameRate', 24)), an.get('frameIndices'))
            off = prop.get('offsets', [0, 0])
            props.append(f'{k}:{round(off[0] * SCREEN_SCALE)}:{round(off[1] * SCREEN_SCALE)}')
        atl.write(gfx)
        bg = lv.get('background', '#F9CF51')
        bg = bg if bg.startswith('#') else '#F9CF51'
        lines.append('|'.join([wid, lv.get('name', wid), bg, ','.join(lv.get('songs', [])), ';'.join(props)]))
    ui.write(gfx)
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
    for icon in sorted(ICON_IDS):  # "i:<id>": icons set by SetHealthIcon events
        png = os.path.join(folder, f'icon-{icon}.png')
        if not os.path.exists(png):
            continue
        img = Image.open(png).convert('RGBA')
        size = img.height
        ids = []
        for k in range(min(max(1, img.width // size), 2)):
            piece = downscale(img.crop((k * size, 0, (k + 1) * size, size)), 50 / size)
            ids.append(atl.add_frame(piece, -piece.width // 2, -piece.height // 2))
        atl.add_anim('i:' + icon, ids, 1)
    atl.write(gfx)

SOUNDS = {
    # pico-playable.hxc in 2hot: cocking the gun, the four shots, the can hitting him
    'Gun_Prep': 'weekend1/sounds/Gun_Prep.ogg', 'shot1': 'weekend1/sounds/shot1.ogg', 'shot2': 'weekend1/sounds/shot2.ogg',
    'shot3': 'weekend1/sounds/shot3.ogg', 'shot4': 'weekend1/sounds/shot4.ogg', 'Pico_Bonk': 'weekend1/sounds/Pico_Bonk.ogg',
    'doorKick1': 'sserafim/sounds/doorKick1.ogg', 'doorKick2': 'sserafim/sounds/doorKick2.ogg',
    'sserafimEnd1': 'sserafim/sounds/cutscene/end1.ogg', 'sserafimEnd2': 'sserafim/sounds/cutscene/end2.ogg',
    'scrollMenu': 'preload/sounds/scrollMenu.ogg', 'confirmMenu': 'preload/sounds/confirmMenu.ogg',
    'fav': 'preload/sounds/fav.ogg', 'unfav': 'preload/sounds/unfav.ogg',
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
    'Lightning1': 'weekend1/sounds/Lightning1.ogg', 'Lightning2': 'weekend1/sounds/Lightning2.ogg',
    'Lightning3': 'weekend1/sounds/Lightning3.ogg',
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
    # Spaghetti's intro is part of its stage script: it plays in Freeplay too ("always").
    if 'spaghetti' in songs and bake_sserafim_intro(dst):
        lines.append('spaghetti|spaghettiIntro|start|always')
    with open(os.path.join(out, 'cutscenes.txt'), 'w') as f:
        f.write('\n'.join(lines) + ('\n' if lines else ''))


def bake_sserafim_intro(dst):
    """Spaghetti's intro (sserafim.hxc introCutscene) composed as a video: the stage in its cutscene look, the
    cutsceneMain animation, the camera moves and fades, until the screen goes black before the song (650 / 24 s)."""
    video = 'spaghettiIntro'
    lib = os.path.join(ASSETS, 'sserafim', 'images')
    main_dir = os.path.join(lib, 'cutscene', 'cutsceneMain')
    sound = os.path.join(ASSETS, 'sserafim', 'sounds', 'cutscene', 'startCutscene.ogg')
    target = os.path.join(dst, video + '.mpg')
    if not os.path.isdir(main_dir) or not os.path.exists(sound):
        return None
    if up_to_date(target, os.path.join(main_dir, 'Animation.json')) and up_to_date(os.path.join(dst, video + '.ogg'), sound):
        return video
    os.makedirs(dst, exist_ok=True)
    W, H = VIDEO_SIZE
    k = W / 1280.0  # game pixels -> video pixels
    pre = 0.3  # sources kept at this scale (the camera never zooms past 0.7 * k = 0.28)
    stage = json.load(open(os.path.join(ASSETS, 'preload', 'data', 'stages', 'sserafim.json'), encoding='utf-8'))
    shown = {'bg', 'backTablesCutscene', 'burgerCutscene'}  # setCutsceneVisibility(true)
    layers = []
    for prop in sorted(stage['props'], key=lambda p: p.get('zIndex', 0)):
        if prop.get('name') not in shown:
            continue
        img = Image.open(os.path.join(lib, prop['assetPath'] + '.png')).convert('RGBA')
        sc = prop.get('scale', [1, 1])
        img = img.resize((max(1, round(img.width * sc[0] * pre)), max(1, round(img.height * sc[1] * pre))), Image.LANCZOS)
        layers.append((prop.get('zIndex', 0), img, prop['position'], prop['scroll']))
    floor = Image.open(os.path.join(lib, 'cutscene', 'floor-cutscene.png')).convert('RGBA')
    floor = floor.resize((round(floor.width * pre), round(floor.height * pre)), Image.LANCZOS)
    layers.append((11, floor, [760 - floor.width / pre / 2, 1375 - floor.height / pre], [0.99, 0.99]))
    layers.sort(key=lambda l: l[0])
    main = AnimateAtlas(main_dir)
    b = main.bounds()

    def circ_out(t):
        return math.sqrt(1 - (min(t, 1) - 1) ** 2)

    import tempfile
    with tempfile.TemporaryDirectory() as tmp:
        frames = 650
        for f in range(frames):
            t = f / 24
            e = circ_out(t / 3)  # zoom 0.5 -> 0.7 and (660, -200) -> (660, 300) over 3 s, circOut
            zoom = 0.5 + 0.2 * e
            cx, cy = 660, -200 + 500 * e
            canvas = Image.new('RGBA', (W, H), (255, 255, 255, 255))  # the white "solid" behind everything

            def place(img, x, y, sf, scale):
                # Flixel: screen = (world - (camera centre - half screen) * scroll - half screen) * zoom + half screen.
                sx = ((x - (cx - 640) * sf[0]) - 640) * zoom + 640
                sy = ((y - (cy - 360) * sf[1]) - 360) * zoom + 360
                factor = zoom * k / scale
                im = img.resize((max(1, round(img.width * factor)), max(1, round(img.height * factor))), Image.BILINEAR)
                canvas.alpha_composite(im, (round(sx * k), round(sy * k))) if -im.width < sx * k < W and -im.height < sy * k < H else None
            drawn_main = False
            for z, img, pos, sf in layers:
                if z > 25 and not drawn_main:
                    drawn_main = True
                if z <= 25:
                    place(img, pos[0], pos[1], sf, pre)
            if f < main._length(main.main):
                got = main.render(('main', f), zoom * k)
                if got:
                    img, left, top = got
                    # flixel-animate: the timeline's bounds corner at the sprite position (-395, 10), scroll 0.94.
                    x = -395 + left / (zoom * k) - b[0]
                    y = 10 + top / (zoom * k) - b[1]
                    sx = ((x - (cx - 640) * 0.94) - 640) * zoom + 640
                    sy = ((y - (cy - 360) * 0.94) - 360) * zoom + 360
                    canvas.alpha_composite(img, (round(sx * k), round(sy * k)))
            for z, img, pos, sf in layers:
                if z > 25:
                    place(img, pos[0], pos[1], sf, pre)
            # The shaders' brightness while the truck comes (499 / 24: +55 over 49 frames, 548: +66 over 15) and Girlfriend's
            # taps (245, 406: darker for a moment); the camera fades in from black over 3 s.
            light = 0.0
            if f >= 548:
                light = 55 + 11 * (2 ** (10 * (min((f - 548) / 15, 1) - 1)))
            elif f >= 499:
                light = 55 * math.sin(min((f - 499) / 49, 1) * math.pi / 2)
            if light > 0:
                canvas.alpha_composite(Image.new('RGBA', (W, H), (255, 255, 255, round(light / 255 * 255 * 0.8))))
            for tap in (245, 406):
                if tap <= f < tap + 6:
                    canvas.alpha_composite(Image.new('RGBA', (W, H), (0, 0, 0, round(0.2 * 255))))
                elif tap + 6 <= f < tap + 6 + 19:
                    canvas.alpha_composite(Image.new('RGBA', (W, H), (0, 0, 0, round(0.2 * 255 * (1 - (f - tap - 6) / 19)))))
            if t < 3:
                canvas.alpha_composite(Image.new('RGBA', (W, H), (0, 0, 0, round(255 * (1 - t / 3)))))
            if f >= 563:  # the crash: black cover, the camera flashes white and fades to it over 30 frames
                canvas = Image.new('RGBA', (W, H), (0, 0, 0, 255))
                white = 1 - (f - 563) / 30
                if white > 0:
                    canvas.alpha_composite(Image.new('RGBA', (W, H), (255, 255, 255, round(255 * white))))
            canvas.convert('RGB').save(os.path.join(tmp, f'{f:04d}.png'))
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-framerate', '24', '-i', os.path.join(tmp, '%04d.png'),
                        '-c:v', 'mpeg1video', '-b:v', '900k', '-maxrate', '1400k', '-bufsize', '1000k', '-g', '24', '-f', 'mpeg',
                        target], check=True)
    # The sound starts 20 frames in.
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', sound, '-af', 'adelay=833|833,apad', '-t', f'{650 / 24:.3f}',
                    '-c:a', 'libvorbis', '-q:a', '2', '-ar', '32000', '-ac', '2', os.path.join(dst, video + '.ogg')], check=True)
    size = sum(os.path.getsize(os.path.join(dst, video + e)) for e in ('.mpg', '.ogg'))
    print(f'[convert] cutscene {video} (composed): {size // 1024} KB')
    return video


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
# ResultState's own pictures, composed into the video too (their timers, positions and zIndex: character 500, top
# bar 1010, sound system 1100, RESULTS title and labels 1200), each played once and held. The numbers
# (tallies, score, clear %), the song name and the difficulty change every time: the engine draws them on top.
RESULT_UI = [
    {'assetPath': 'shared:resultScreen/soundSystem', 'renderType': 'sparrow', 'prefix': 'sound system', 'offsets': [-15, -180],
     'delay': 8 / 24, 'loopFrame': 9999, 'zIndex': 1100},
    {'assetPath': 'shared:resultScreen/results', 'renderType': 'sparrow', 'prefix': 'results instance 1', 'offsets': [-200, -10],
     'delay': 6 / 24, 'loopFrame': 9999, 'zIndex': 1200},
    {'assetPath': 'shared:resultScreen/ratingsPopin', 'renderType': 'sparrow', 'prefix': 'Categories', 'offsets': [-135, 135],
     'delay': 21 / 24, 'loopFrame': 9999, 'zIndex': 1200},
    {'assetPath': 'shared:resultScreen/scorePopin', 'renderType': 'sparrow', 'prefix': 'tally score', 'offsets': [-180, 515],
     'delay': 36 / 24, 'loopFrame': 9999, 'zIndex': 1200},
    {'assetPath': 'shared:resultScreen/topBarBlack', 'renderType': 'image', 'offsets': [0, 0], 'delay': 0, 'zIndex': 1010},
]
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
        if part.get('renderType') == 'image':
            png = asset_path(ref, '.png')
            img = Image.open(png).convert('RGBA')
            self.frames = [('sparrow', ('', img, 0, 0))]
            self.shift = (scale * self.offsets[0], scale * self.offsets[1])
        elif part.get('renderType') == 'sparrow':
            png, xml = asset_path(ref, '.png'), asset_path(ref, '.xml')
            sp = Sparrow(png, xml)
            frames = sp.prefix(part['prefix']) if part.get('prefix') else sp.frames
            self.frames = [('sparrow', f) for f in frames]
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


RESULT_TALLY_COLORS = {'w': (255, 255, 255), 'sick': (0x89, 0xE5, 0x9E), 'good': (0x89, 0xC9, 0xE5), 'bad': (0xE6, 0xCF, 0x8A),
                       'shit': (0xE6, 0x8C, 0x8A), 'missed': (0xC6, 0x8A, 0xE6)}


def bake_results_ui(gfx):
    """The results screen's numbers (ResultState): tally digits in each tally's colour (TallyCounter's flavour,
    multiplied in here), the score's digital digits, the clear percentage's digits and sign, the difficulty
    pictures; at the top screen's scale, each frame's corner at 0, 0."""
    base = os.path.join(ASSETS, 'shared', 'images', 'resultScreen')
    atl = AtlasBuilder('resultsui', fmt='rgba4')

    def put(name, img, left=0, top=0):
        atl.add_anim(name, [atl.add_frame(img, round(left), round(top))], 1)

    tally = Sparrow(os.path.join(base, 'tallieNumber.png'), os.path.join(base, 'tallieNumber.xml'))
    for d in range(10):
        fr = tally.prefix(f'{d} small')
        if not fr:
            continue
        _, img, fx, fy = fr[0]
        for key, (r, g, b) in RESULT_TALLY_COLORS.items():
            rgb = Image.merge('RGB', [ch.point(lambda v, c=c: v * c // 255) for ch, c in zip(img.convert('RGB').split(), (r, g, b))])
            rgb.putalpha(img.getchannel('A'))
            put(f't{key}{d}', downscale(rgb, SCREEN_SCALE), fx * SCREEN_SCALE, fy * SCREEN_SCALE)
    score = Sparrow(os.path.join(base, 'score-digital-numbers.png'), os.path.join(base, 'score-digital-numbers.xml'))
    for d, word in enumerate(['ZERO', 'ONE', 'TWO', 'THREE', 'FOUR', 'FIVE', 'SIX', 'SEVEN', 'EIGHT', 'NINE', 'DISABLED']):
        fr = score.prefix(word + (' DIGITAL' if d < 10 else ''))
        if fr:
            _, img, fx, fy = fr[-1]  # the digit once its flicker has settled
            put(f's{d}', downscale(img, SCREEN_SCALE), fx * SCREEN_SCALE, fy * SCREEN_SCALE)
    clear = os.path.join(base, 'clearPercent')
    # ClearPercentCounter: its digits are made while it counts up from 36 below the target, so with one or two
    # digits, and every digit then gets the "Right" drawing (only a counter born with three digits starts Left).
    # c<d>: the big counter's digits; k<d>: the small one's (the top bar); cpct / cpcts: "CLEAR %" big and small.
    for prefix, sheet in (('c', 'clearPercentNumberRight'), ('k', 'clearPercentNumberSmall')):
        cp = Sparrow(os.path.join(clear, sheet + '.png'), os.path.join(clear, sheet + '.xml'))
        for d in range(10):
            fr = cp.prefix(f'number {d} 0')
            if fr:
                _, img, fx, fy = fr[0]
                put(f'{prefix}{d}', downscale(img, SCREEN_SCALE), fx * SCREEN_SCALE, fy * SCREEN_SCALE)
    for name, file in (('cpct', 'clearPercentText.png'), ('cpcts', 'clearPercentTextSmall.png')):
        pct = os.path.join(clear, file)
        if os.path.exists(pct):
            put(name, downscale(Image.open(pct).convert('RGBA'), SCREEN_SCALE))
    for d in ('easy', 'normal', 'hard', 'erect', 'nightmare'):
        path = os.path.join(base, f'diff_{d}.png')
        if os.path.exists(path):
            put('d' + d, downscale(Image.open(path).convert('RGBA'), SCREEN_SCALE))
    atl.write(gfx)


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
            parts = [p for p in data.get(rank, []) if p.get('filter', 'naughty') != 'safe'] + RESULT_UI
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


EVENT_TYPES = {'FocusCamera': 0, 'PlayAnimation': 1, 'ZoomCamera': 2, 'SetCameraBop': 3, 'SetHealthIcon': 4,
               # sserafim.hxc (Spaghetti)
               'sserafimShow': 5, 'sserafimSing': 6, 'sserafimDark': 7, 'sserafimLights': 8, 'sserafimCover': 9,
               'sserafimFlash': 10, 'sserafimPulseLights': 11, 'sserafimKick': 12, 'sserafimEnd': 13, 'sserafimBeautiful': 14}
# Note kinds the engine knows (source/chart.h); any other kind is 1.
NOTE_KINDS = {'sakura-joint': 2, 'sakura-bf1': 3, 'sakura-bf2': 4}
# Blazin: 10 + the index here (source/play.c BLAZIN_* tables follow this order).
BLAZIN_KINDS = ['punchlow', 'punchlowblocked', 'punchlowdodged', 'punchlowspin', 'punchhigh', 'punchhighblocked',
                'punchhighdodged', 'punchhighspin', 'blockhigh', 'blocklow', 'blockspin', 'dodgehigh', 'dodgelow',
                'dodgespin', 'hithigh', 'hitlow', 'hitspin', 'picouppercutprep', 'picouppercut', 'darnelluppercutprep',
                'darnelluppercut', 'idle', 'fakeout', 'taunt', 'tauntforce', 'reversefakeout']
NOTE_KINDS.update({'weekend-1-' + k: 10 + i for i, k in enumerate(BLAZIN_KINDS)})
# 2hot's can: Darnell lights, kicks and knees it (opponent notes), Pico cocks and fires (player notes).
NOTE_KINDS.update({'weekend-1-lightcan': 40, 'weekend-1-kickcan': 41, 'weekend-1-kneecan': 42, 'weekend-1-cockgun': 43,
                   'weekend-1-firegun': 44})
ICON_IDS = set()  # health icons named by SetHealthIcon events
STYLES = {'funkin'}  # note styles used by the converted songs
PLAYERS = set()  # characters that play as the player: Stage.hx flips them the other way (flipX = !data.flipX)
TARGETS = {'bf': 0, 'boyfriend': 0, 'player': 0, 'dad': 1, 'opponent': 1, 'gf': 2, 'girlfriend': 2}


def pack_event(e):
    """Chart event: time, type, target, two numbers and a name (see source/chart.c)."""
    kind = EVENT_TYPES[e['e']]
    v = e.get('v', 0)
    target, a, b, name = 0, 0.0, 0.0, ''
    if kind == 0:  # FocusCamera: target 0 player, 1 opponent, 2 girlfriend, 255 a fixed point; a, b: x, y (an offset
        # from the character); name: "<ease><dir>|<duration in steps>", "INSTANT" or "CLASSIC" (a plain follow)
        target = int(v.get('char', 0) if isinstance(v, dict) else v)
        if isinstance(v, dict):
            a, b = float(v.get('x', 0) or 0), float(v.get('y', 0) or 0)
            ease = str(v.get('ease', 'CLASSIC'))
            name = ease if ease in ('CLASSIC', 'INSTANT') else f"{ease}{v.get('easeDir', 'In')}|{float(v.get('duration', 4)):g}"
    elif kind == 1:  # PlayAnimation
        target = TARGETS.get(str(v.get('target', 'bf')).lower(), 0)
        name = v.get('anim', '')
    elif kind == 2:  # ZoomCamera: zoom, duration in steps; target 1 = relative to the stage's zoom
        a, b = float(v.get('zoom', 1.0)), float(v.get('duration', 4.0))
        target = 1 if v.get('mode', 'direct') == 'stage' else 0
        name = 'INSTANT' if str(v.get('ease', '')).upper() == 'INSTANT' else 'tween'
    elif kind == 3:  # SetCameraBop
        a, b = float(v.get('intensity', 1.0)), float(v.get('rate', 4))
    elif kind == 4:  # SetHealthIcon: target 0 player, 1 opponent; name: icon id
        target, name = int(v.get('char', 0)), str(v.get('id', 'face'))
        ICON_IDS.add(name)
    elif kind in (5, 6):  # sserafimShow / sserafimSing: target = bit mask (Yunjin, Kazuha, Chaewon, Eunchae, Sakura, GF)
        flags = v.get('visible' if kind == 5 else 'singing', [])
        target = sum(1 << i for i, f in enumerate(flags) if f) | (0x80 if len(flags) < 6 else 0)
    elif kind in (7, 8):  # sserafimDark / sserafimLights: amount, duration in seconds
        a, b = float(v.get('amount', 0)), float(v.get('duration', 0))
    elif kind in (9, 12, 14):  # sserafimCover visible / sserafimKick final / sserafimBeautiful
        target = 1 if v.get({9: 'visible', 12: 'final', 14: 'beautiful'}[kind]) else 0
    elif kind == 10:  # sserafimFlash: duration in seconds
        a = float(v.get('duration', 1))
    elif kind == 11:  # sserafimPulseLights: up to 4 colours (RGB) with their intensity (top byte), one duration
        cols = v.get('colors', []) if v.get('enabled') else []
        ints = v.get('intensities', [1.0])
        durs = v.get('durations', [0.5])
        target = len(cols[:4])
        a = float(durs[0]) if durs else 0.5
        packed = b''.join(struct.pack('<I', (int(str(c), 16) & 0xFFFFFF) | (round(float(ints[i % len(ints)]) * 255) << 24))
                          for i, c in enumerate(cols[:4]))
        return struct.pack('<fBBxxff16s', float(e['t']), kind, target, a, b, packed)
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
        # TankmanSpriteGroup.hxc: each picospeaker note may send a tankman running (the engine picks 1 in 16);
        # songs/<id>/tankmen.txt: "<time ms> <direction 0-3>" per note.
        if stage.startswith('tankmanBattlefield'):
            with open(os.path.join(dst, 'tankmen.txt'), 'w') as f:
                for n in sorted(chart['notes']['picospeaker'], key=lambda n: n['t']):
                    f.write(f"{n['t']:.1f} {int(n['d']) % 4}\n")
    for d in diffs:
        notes = sorted(chart['notes'][d], key=lambda n: (n['t'], n['d']))
        events = sorted([e for e in chart.get('events', []) if e.get('e') in EVENT_TYPES] + shots, key=lambda e: e['t'])
        speed = chart['scrollSpeed'].get(d, chart['scrollSpeed'].get('default', 1.0)) if isinstance(chart['scrollSpeed'], dict) else chart['scrollSpeed']
        blob = bytearray(b'FCH2')
        blob += struct.pack('<fHII', float(speed), len(tc), len(notes), len(events))
        for t in tc:
            blob += struct.pack('<ff', float(t.get('t', 0)), float(t['bpm']))
        for n in notes:
            blob += struct.pack('<ffBBxx', float(n['t']), float(n.get('l', 0) or 0), int(n['d']) % 8, NOTE_KINDS.get(n.get('k') or '', 1 if n.get('k') else 0))
        for e in events:
            blob += pack_event(e)
        with open(os.path.join(dst, f'{d}.chart'), 'wb') as f:
            f.write(blob)
    audio = os.path.join(ASSETS, 'songs', song_id)
    inst = os.path.join(audio, f'Inst{suffix}.ogg')
    if not os.path.exists(inst):
        inst = os.path.join(audio, 'Inst.ogg')
    def vocals(names):
        # Like the game's voice lookup: when Voices-<character> does not exist, the character id loses its last
        # "-part" until a file is found (bf-car -> bf, pico-playable -> pico, senpai-angry -> senpai).
        found = []
        for c in names:
            while c:
                path = os.path.join(audio, f'Voices-{c}{suffix}.ogg')
                if os.path.exists(path):
                    found.append(path)
                    break
                c = c.rsplit('-', 1)[0] if '-' in c else ''
        return found
    opp = vocals(ch.get('opponentVocals', [ch['opponent']]))
    ply = vocals(ch.get('playerVocals', [ch['player']]))
    if not opp and not os.path.exists(os.path.join(audio, f'Voices{suffix}.ogg')):
        print(f'[convert] song {entry}: no opponent vocals found')
    if not ply and os.path.exists(os.path.join(audio, f'Voices{suffix}.ogg')):
        ply = [os.path.join(audio, f'Voices{suffix}.ogg')]
    enc = ['-c:a', 'libvorbis', '-q:a', '2', '-ar', '32000', '-ac', '2']
    music = [inst] + opp
    mix = ['-filter_complex', f'amix=inputs={len(music)}:normalize=0'] if len(music) > 1 else []
    if not up_to_date(os.path.join(dst, 'music.ogg'), *music, recipe=True):
        subprocess.run(['ffmpeg', '-v', 'error', '-y'] + sum((['-i', p] for p in music), []) + mix + enc
                       + [os.path.join(dst, 'music.ogg')], check=True)
        remember(os.path.join(dst, 'music.ogg'), *music)
    if ply and not up_to_date(os.path.join(dst, 'voices.ogg'), ply[0], recipe=True):
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', ply[0]] + enc + [os.path.join(dst, 'voices.ogg')], check=True)
        remember(os.path.join(dst, 'voices.ogg'), ply[0])
    # FreeplayState.playCurSongPreview: the instrumental from previewStart to previewEnd (fractions of the song,
    # 0 to 0.2 by default; a start past 1 or after the end falls back to the defaults), mono and light.
    preview = os.path.join(dst, 'preview.ogg')
    start, end = float(play.get('previewStart', 0) or 0), float(play.get('previewEnd', 0.2) or 0.2)
    if start >= end or start > 1:
        start = 0.0
    if end <= start or end > 1:
        end = 0.2
    if not up_to_date(preview, inst, recipe=True):
        length = float(subprocess.run(['ffprobe', '-v', 'error', '-show_entries', 'format=duration', '-of', 'csv=p=0', inst],
                                      check=True, capture_output=True, text=True).stdout.strip() or 0)
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-ss', f'{start * length:.2f}', '-t', f'{(end - start) * length:.2f}', '-i', inst,
                        '-c:a', 'libvorbis', '-q:a', '0', '-ar', '32000', '-ac', '1', preview], check=True)
        remember(preview, inst)
    if ch.get('girlfriend') in set(ABOT_CHARS) | {'nene-pixel'} or ch['opponent'] in ABOT_CHARS:
        abot_track(inst, dst)
    chars.update([ch['player'], ch['opponent'], ch.get('girlfriend', 'gf')])
    for role, cid in (('bf', ch['player']), ('dad', ch['opponent']), ('gf', ch.get('girlfriend', 'gf'))):
        if stage_shade(stage, role):
            SHADED[(cid, stage)] = stage_shade(stage, role)
    chars.update(c[0] for c in STAGE_SCRIPTS.get(stage, {}).get('extra', []))
    PLAYERS.add(ch['player'])
    stages.add(stage)
    size = sum(os.path.getsize(os.path.join(dst, f)) for f in os.listdir(dst))
    print(f'[convert] song {entry}: {", ".join(diffs)}, {size // 1024} KB')
    STYLES.add(play.get('noteStyle', 'funkin'))
    # Freeplay's capsule and the results screen: the artist, the BPM and each difficulty's rating (playData.ratings).
    ratings = play.get('ratings') or {}
    bpm = (meta.get('timeChanges') or [{}])[0].get('bpm', 100)
    return '|'.join([entry, meta.get('songName', song_id), ','.join(diffs), ch['player'], ch['opponent'],
                     ch.get('girlfriend', 'gf'), stage, variation or 'default', song_id, play.get('noteStyle', 'funkin'),
                     meta.get('artist', ''), f'{float(bpm):g}', ','.join(f'{d}:{int(ratings.get(d, 0))}' for d in diffs)])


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
    OUT_ROOT[0] = out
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
    bake_fonts(gfx)
    bake_mainmenu(gfx)
    bake_charselect(gfx)
    bake_freeplay(gfx, out)
    bake_sounds(out)
    bake_results_ui(gfx)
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
        if dark_twin(c):
            chars.add(dark_twin(c)[0])
    for c in sorted(chars):
        bake_character(c, 1.0, gfx)
    for c in sorted(chars):
        write_twin(c, gfx)
    for (c, st), shade in sorted(SHADED.items()):
        bake_character(c, 1.0, gfx, stage=st, shade=shade)
    if any(l.split('|')[0] == 'pico-pico' for l in lines):
        bake_doppelganger(gfx, out)
    if any(l.split('|')[0] == '2hot' for l in lines):
        bake_spraycan(gfx)
        bake_casing(gfx)
    if any(l.split('|')[6].startswith('tankmanBattlefield') for l in lines):
        bake_tankmen(gfx)
    bake_icons(gfx, chars)
    for style in sorted(STYLES):
        bake_hud(gfx, style)
    with open(os.path.join(out, 'songs.txt'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')
    total = sum(os.path.getsize(os.path.join(dp, n)) for dp, _, fs in os.walk(out) for n in fs)
    print(f'[convert] done: {out} ({total / 1048576:.1f} MB)')


if __name__ == '__main__':
    main()
