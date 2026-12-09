"""
Renders frames of an Adobe Animate texture atlas (Animation.json + spritemap1.json/.png, the "BTA" export the
game's characters use) into plain images, so the 3DS only has to draw one textured quad per frame.

Supported: nested symbol instances (SI) and atlas sprites (ASI) with 2D matrices (MX, or the older 4x4 M3D), graphic loop modes (loop, play
once, single frame), mask layers (LT "Clp", and the layers they clip, "Clpb") and frame labels on the main timeline. Colour effects and filters are not used by the base
game's characters and are ignored.
"""
import json
import math
import os

from PIL import Image, ImageChops, ImageFilter


def _matrix(mx):
    """Animate matrix [a, b, c, d, tx, ty] (or a 4x4 M3D list) as a 2x3 affine tuple."""
    if isinstance(mx, dict):
        mx = mx.get('M3D', mx)
        if isinstance(mx, dict):  # {"m00": .., "m01": .., ...}
            mx = [mx[f'm{r}{c}'] for r in range(4) for c in range(4)]
    if isinstance(mx, list) and len(mx) == 16:
        return (mx[0], mx[1], mx[4], mx[5], mx[12], mx[13])
    return tuple(mx)


def _mul(p, c):
    """Parent * child, both (a, b, c, d, tx, ty) with x' = a*x + c*y + tx, y' = b*x + d*y + ty."""
    a1, b1, c1, d1, x1, y1 = p
    a2, b2, c2, d2, x2, y2 = c
    return (a1 * a2 + c1 * b2, b1 * a2 + d1 * b2,
            a1 * c2 + c1 * d2, b1 * c2 + d1 * d2,
            a1 * x2 + c1 * y2 + x1, b1 * x2 + d1 * y2 + y1)


IDENTITY = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)


def _effect(si, matrix):
    """Colour effect and filters of a symbol instance that the frames show: the alpha multiplier (C: AM, or M 'CA'),
    and a blur filter (F: BLF), which also widens a movie clip's bounds by its size."""
    out = {}
    c = si.get('C')
    if isinstance(c, dict):
        am = c.get('AM', c.get('alphaMultiplier'))
        if am is not None and float(am) < 1.0:
            out['alpha'] = max(0.0, float(am))
    for f in si.get('F') or []:
        if isinstance(f, dict) and f.get('N') in ('BLF', 'blurFilter'):
            scale = abs(matrix[0]) or 1.0
            bx, by = float(f.get('BLX', 0)), float(f.get('BLY', 0))
            out['blur'] = (bx * scale, by * scale)
            if si.get('ST') in ('MC', 'movieclip'):
                out['expand'] = (math.ceil(bx) * scale, math.ceil(by) * scale)
    return out


# Animate's long key names (an older, unoptimised export: the A-Bot's atlases) -> the short ones used here.
LONG_KEYS = {'ANIMATION': 'AN', 'TIMELINE': 'TL', 'LAYERS': 'L', 'Frames': 'FR', 'index': 'I', 'duration': 'DU',
             'elements': 'E', 'SYMBOL_Instance': 'SI', 'ATLAS_SPRITE_instance': 'ASI', 'SYMBOL_name': 'SN',
             'Layer_name': 'LN', 'Layer_type': 'LT', 'Clipped_by': 'Clpb', 'Matrix3D': 'M3D', 'firstFrame': 'FF',
             'loop': 'LP', 'symbolType': 'ST', 'SYMBOL_DICTIONARY': 'SD', 'Symbols': 'S', 'name': 'N'}
LONG_VALUES = {'LP': {'loop': 'LP', 'playonce': 'PO', 'singleframe': 'SF'}, 'ST': {'graphic': 'G', 'movieclip': 'MC'},
               'LT': {'Clipper': 'Clp'}}


def _short(o):
    if isinstance(o, dict):
        out = {}
        for k, v in o.items():
            key = LONG_KEYS.get(k, k)
            v = _short(v)
            if key in LONG_VALUES and isinstance(v, str):
                v = LONG_VALUES[key].get(v, v)
            out[key] = v
        return out
    if isinstance(o, list):
        return [_short(v) for v in o]
    return o


class AnimateAtlas:
    def __init__(self, folder, hidden_layers=()):
        # Layer name prefixes a character's script hides (monster.hxc: "HAT"); left out of drawing and bounds.
        self.hidden_layers = tuple(hidden_layers)
        with open(os.path.join(folder, 'Animation.json'), encoding='utf-8-sig') as f:
            self.anim = json.load(f)
        if 'ANIMATION' in self.anim:
            self.anim = _short(self.anim)
        self.sprites = {}
        sheets = sorted(n for n in os.listdir(folder) if n.startswith('spritemap') and n.endswith('.json'))
        for name in sheets:
            with open(os.path.join(folder, name), encoding='utf-8-sig') as f:
                sm = json.load(f)
            image = Image.open(os.path.join(folder, name[:-5] + '.png')).convert('RGBA')
            for entry in sm['ATLAS']['SPRITES']:
                s = entry['SPRITE']
                crop = image.crop((s['x'], s['y'], s['x'] + s['w'], s['y'] + s['h']))
                if s.get('rotated'):
                    crop = crop.rotate(90, expand=True)
                self.sprites[s['name']] = crop
        self.symbols = {s['SN']: s['TL'] for s in self.anim.get('SD', {}).get('S', [])}
        self.main = self.anim['AN']['TL']
        self.labels = {}
        for layer in self.main['L']:
            for fr in layer['FR']:
                if fr.get('N'):
                    self.labels.setdefault(fr['N'], (fr['I'], fr['DU']))

    @staticmethod
    def _length(timeline):
        return max((fr['I'] + fr['DU'] for layer in timeline['L'] for fr in layer['FR']), default=1)

    def label_frames(self, prefix):
        """Main-timeline frame indices of an animation: a frame label, else a symbol played on its own."""
        if prefix in self.labels:
            start, length = self.labels[prefix]
            return [('main', start + i) for i in range(length)]
        if prefix in self.symbols:
            return [(prefix, i) for i in range(self._length(self.symbols[prefix]))]
        return []

    def _draw(self, timeline, frame, matrix, out, mark=None, inside=False):
        """Collects (sprite, matrix, inside) of a frame in drawing order; inside: drawn by a symbol named in `mark`
        (or by what it contains). A masked layer is one item (('mask', mask parts, content parts), None, inside)."""
        layers = timeline['L']
        clippers = {l.get('LN'): l for l in layers if l.get('LT') == 'Clp'}
        for layer in reversed(layers):  # the first layer is drawn on top
            if layer.get('LT') == 'Clp':
                continue  # a mask is not drawn, it clips the layers linked to it
            if self.hidden_layers and str(layer.get('LN', '')).startswith(self.hidden_layers):
                continue
            sub = []
            self._layer(layer, frame, matrix, sub, mark, inside)
            clip = clippers.get(layer.get('Clpb'))
            if clip is None:
                out.extend(sub)
                continue
            shape = []
            self._layer(clip, frame, matrix, shape, mark, inside)
            if sub and shape:
                out.append((('mask', shape, sub), None, any(p[2] for p in sub)))

    def _layer(self, layer, frame, matrix, out, mark, inside):
        for fr in layer['FR']:
            if fr['I'] <= frame < fr['I'] + fr['DU']:
                local = frame - fr['I']
                for el in fr['E']:
                    if 'ASI' in el:
                        asi = el['ASI']
                        out.append((asi['N'], _mul(matrix, _matrix(asi.get('MX', asi.get('M3D', IDENTITY)))), inside))
                    elif 'SI' in el:
                        si = el['SI']
                        sym = self.symbols.get(si['SN'])
                        if sym is None:
                            continue
                        probe = getattr(self, '_probe', None)
                        if probe and probe[0] in si['SN']:
                            probe[1].append(_mul(matrix, _matrix(si.get('MX', si.get('M3D', IDENTITY)))))
                        n = self._length(sym)
                        first = si.get('FF', 0)
                        loop = si.get('LP', 'LP')
                        if si.get('ST') in ('MC', 'movieclip'):
                            sub = first % n
                        elif loop == 'SF':
                            sub = first
                        elif loop == 'PO':
                            sub = min(first + local, n - 1)
                        else:
                            sub = (first + local) % n
                        inner = []
                        self._draw(sym, sub, _mul(matrix, _matrix(si.get('MX', si.get('M3D', IDENTITY)))), inner, mark,
                                   inside or bool(mark and si['SN'] in mark))
                        effect = _effect(si, matrix)
                        if effect and inner:
                            out.append((('fx', effect, inner), None, any(p[2] for p in inner)))
                        else:
                            out.extend(inner)
                break

    def _boxes(self, parts):
        """Bounding boxes of drawn parts (a masked group counts with its content)."""
        for name, m, _ in parts:
            if isinstance(name, tuple) and name[0] == 'fx':
                # A movie clip's blur widens its bounds by the blur's size (flixel-animate's expandFilterBounds).
                ex, ey = name[1].get('expand', (0, 0))
                for b in self._boxes(name[2]):
                    yield (b[0] - ex, b[1] - ey, b[2] + ex, b[3] + ey)
                continue
            if isinstance(name, tuple):
                # A masked layer only covers what its mask lets through (flixel-animate's bounds do the same).
                inner, shape = list(self._boxes(name[2])), list(self._boxes(name[1]))
                if inner and shape:
                    c = (min(b[0] for b in inner), min(b[1] for b in inner), max(b[2] for b in inner), max(b[3] for b in inner))
                    k = (min(b[0] for b in shape), min(b[1] for b in shape), max(b[2] for b in shape), max(b[3] for b in shape))
                    box = (max(c[0], k[0]), max(c[1], k[1]), min(c[2], k[2]), min(c[3], k[3]))
                    if box[0] < box[2] and box[1] < box[3]:
                        yield box
                continue
            a, b, c, d, tx, ty = m
            w, h = self.sprites[name].size
            xs = [tx, a * w + tx, c * h + tx, a * w + c * h + tx]
            ys = [ty, b * w + ty, d * h + ty, b * w + d * h + ty]
            yield (min(xs), min(ys), max(xs), max(ys))

    def _raster(self, parts, size, left, top):
        canvas = Image.new('RGBA', size, (0, 0, 0, 0))
        for name, m, _ in parts:
            if isinstance(name, tuple) and name[0] == 'fx':
                layer = self._raster(name[2], size, left, top)
                fx = name[1]
                if fx.get('blur'):
                    bx, by = fx['blur']
                    layer = layer.filter(ImageFilter.BoxBlur(max(1, round((bx + by) / 4))))
                if fx.get('alpha', 1.0) < 1.0:
                    layer.putalpha(layer.getchannel('A').point(lambda v, a=fx['alpha']: round(v * a)))
                canvas.alpha_composite(layer)
                continue
            if isinstance(name, tuple):
                content = self._raster(name[2], size, left, top)
                shape = self._raster(name[1], size, left, top)
                content.putalpha(ImageChops.multiply(content.getchannel('A'), shape.getchannel('A')))
                canvas.alpha_composite(content)
                continue
            a, b, c, d, tx, ty = m
            det = a * d - b * c
            if abs(det) < 1e-9:
                continue
            # PIL wants the inverse mapping: canvas (x, y) -> sprite (u, v).
            ia, ib, ic, id_ = d / det, -b / det, -c / det, a / det
            ox, oy = tx - left, ty - top
            inv = (ia, ic, -(ia * ox + ic * oy), ib, id_, -(ib * ox + id_ * oy))
            canvas.alpha_composite(self.sprites[name].transform(size, Image.AFFINE, inv, resample=Image.BICUBIC))
        return canvas

    def render(self, ref, scale, mark=None, part=None):
        """One frame as (RGBA image, left, top) in animation space scaled by `scale`; None if empty. With `mark` (a
        set of symbol names) and `part`, only a slice of the drawing: 'back' (what is drawn before the marked
        symbols), 'mark' (them) or 'front' (what comes after). Girlfriend's speakers are baked apart this way."""
        timeline = self.main if ref[0] == 'main' else self.symbols[ref[0]]
        parts = []
        self._draw(timeline, ref[1], (scale, 0.0, 0.0, scale, 0.0, 0.0), parts, mark)
        if part:
            flags = [p[2] for p in parts]
            first = flags.index(True) if True in flags else len(parts)
            last = len(flags) - flags[::-1].index(True) if True in flags else len(parts)
            parts = {'back': parts[:first], 'mark': parts[first:last], 'front': parts[last:]}[part]
        if not parts:
            return None
        boxes = list(self._boxes(parts))
        if not boxes:
            return None
        left = int(min(b[0] for b in boxes)) - 1
        top = int(min(b[1] for b in boxes)) - 1
        right = int(max(b[2] for b in boxes)) + 2
        bottom = int(max(b[3] for b in boxes)) + 2
        canvas = self._raster(parts, (right - left, bottom - top), left, top)
        box = canvas.getbbox()
        if not box:
            return None
        return canvas.crop(box), left + box[0], top + box[1]

    def instances(self, ref, scale, keyword):
        """Matrices (scaled by `scale`) of the instances of symbols whose name contains `keyword` in a frame: where the
        game pins extra sprites (getFramesWithKeyword: Spaghetti's lip sync mouths)."""
        timeline = self.main if ref[0] == 'main' else self.symbols[ref[0]]
        self._probe = (keyword, [])
        try:
            self._draw(timeline, ref[1], (scale, 0.0, 0.0, scale, 0.0, 0.0), [])
            return self._probe[1]
        finally:
            self._probe = None

    def bounds(self):
        """Box around every frame of the main timeline, unscaled (flixel-animate's Timeline.getWholeBounds): the game
        draws an atlas so that this box's top-left corner sits at the sprite's position."""
        box = None
        for f in range(self._length(self.main)):
            parts = []
            self._draw(self.main, f, IDENTITY, parts)
            for cur in self._boxes(parts):
                box = cur if box is None else (min(box[0], cur[0]), min(box[1], cur[1]), max(box[2], cur[2]), max(box[3], cur[3]))
        return box or (0, 0, 0, 0)
