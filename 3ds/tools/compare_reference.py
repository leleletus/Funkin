#!/usr/bin/env python3
"""
Compares the 3DS version with the original game at the same moment of a song.

  1. Reference pictures of the original (Switch development build in Citron, 1280x720):
       tools/nx-tools/run_citron_autotest.sh "REFCAPTURE=spaghetti:default:hard:28,bopeebo:pico:hard:20" 1800
     -> ~/.local/share/citron/sdmc/switch/Friday-Night-Funkin/logs/screens/ref-<song>-<variation>-<s>.png
  2. The 3DS version at the same song seconds (Azahar):
       SHOTS=28 SHOT_DIR=<dir> 3ds/tools/run_azahar_test.sh spaghetti hard 60   -> <dir>/ref-spaghetti-28.bmp
  3. python3 3ds/tools/compare_reference.py <reference.png> <3ds.bmp> <out.png>

The engine maps the game's 1280 px width to the top screen's 400 (x 0.3125) around the same camera centre, so the
reference is scaled to 400x225 and centred vertically on the 240 px screen (7.5 px above and below). The output shows
the reference, the 3DS frame and a 50 % overlay, each enlarged 2x: anything out of place shows up doubled.
"""
import sys

from PIL import Image

SCALE = 400 / 1280


def reference_on_3ds(ref):
    w, h = round(ref.width * SCALE), round(ref.height * SCALE)
    small = ref.convert('RGB').resize((w, h), Image.LANCZOS)
    canvas = Image.new('RGB', (400, 240), (0, 0, 0))
    canvas.paste(small, ((400 - w) // 2, round((240 - h) / 2)))
    return canvas


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        sys.exit(1)
    ref = reference_on_3ds(Image.open(sys.argv[1]))
    shot = Image.open(sys.argv[2]).convert('RGB').crop((0, 0, 400, 240))  # top screen of the 3DS capture
    mix = Image.blend(ref, shot, 0.5)
    out = Image.new('RGB', (1200, 240), (0, 0, 0))
    for i, im in enumerate((ref, shot, mix)):
        out.paste(im, (i * 400, 0))
    out = out.resize((2400, 480), Image.NEAREST)
    out.save(sys.argv[3])
    print(f'[compare] {sys.argv[3]}: reference | 3DS | overlay')


if __name__ == '__main__':
    main()
