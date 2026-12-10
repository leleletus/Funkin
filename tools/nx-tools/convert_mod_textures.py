#!/usr/bin/env python3
"""
Converts the PNG textures of a mod to ASTC so they take 4x less memory on the Nintendo Switch (INC-69).

The Switch port loads `<name>.astc` instead of `<name>.png` when both exist (OpenFL's Assets.getBitmapData, the same
path the official mobile builds use), and the GPU samples ASTC in hardware since nx.NXGpuChipset. The PNG stays next to
it, so the same mod folder still works on PC.

  python3 tools/nx-tools/convert_mod_textures.py <mod folder>                  # 4x4 blocks (best quality, 8 bits/pixel)
  python3 tools/nx-tools/convert_mod_textures.py <mod folder> --block 6x6      # 3.56 bits/pixel, for very heavy mods
  python3 tools/nx-tools/convert_mod_textures.py <mod folder> --dry-run        # memory report only
  python3 tools/nx-tools/convert_mod_textures.py <mod folder> --remove         # delete the .astc files this tool wrote

Only textures that the game draws on the GPU are converted (sprites, sheets, stage pieces). Folders listed in
SKIPPED_PARTS keep their PNG: menus and UI that some scripts read pixel by pixel (an ASTC texture has no CPU copy).
A small `.nx-astc.json` in the mod folder records the settings and the files written, so --remove and later runs only
touch this tool's output.

Encoder: astcenc (Arm, Apache 2.0). Found in this order: --astcenc, $NX_ASTCENC, astcenc* in PATH, the
astc-compressor haxelib (FunkinCrew's mobile builds use it; `haxelib git astc-compressor ...`, see hmm.json).
"""
import argparse
import json
import os
import shutil
import struct
import subprocess
import sys
import zlib
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
MANIFEST = '.nx-astc.json'
TOOL_VERSION = 1

# Path parts whose PNGs stay as they are (case-insensitive, matched against the path inside the mod).
SKIPPED_PARTS = ('/menus/', '/menu/', '/freeplay/', '/charselect/', '/results', '/stickers/', '/fonts/', '/icons/',
                 '/ui/', '/storymenu/', '/mainmenu/', '/title/', '/credits/', '/options/')
# Textures smaller than this keep their PNG: the saving is negligible.
MIN_PIXELS = 256 * 256


def find_astcenc(explicit):
    candidates = []
    if explicit:
        candidates.append(explicit)
    if os.environ.get('NX_ASTCENC'):
        candidates.append(os.environ['NX_ASTCENC'])
    for name in ('astcenc', 'astcenc-avx2', 'astcenc-sse4.1', 'astcenc-sse2', 'astcenc-neon'):
        found = shutil.which(name)
        if found:
            candidates.append(found)
    plugin = {'linux': 'plugins/Linux/x64/astcenc-sse2', 'darwin': 'plugins/MacOS/astcenc',
              'win32': 'plugins/Windows/x64/astcenc-sse2.exe'}.get(sys.platform)
    if plugin:
        haxelib_dirs = [os.path.join(ROOT, '.haxelib', 'astc-compressor')]
        try:
            out = subprocess.run(['haxelib', 'libpath', 'astc-compressor'], capture_output=True, text=True, timeout=20)
            if out.returncode == 0 and out.stdout.strip():
                haxelib_dirs.insert(0, out.stdout.strip())
        except (OSError, subprocess.SubprocessError):
            pass
        for base in haxelib_dirs:
            if not os.path.isdir(base):
                continue
            # .haxelib/<lib>/<version>/ or a libpath that already is the version folder
            roots = [base] + [os.path.join(base, d) for d in sorted(os.listdir(base))]
            for r in roots:
                candidates.append(os.path.join(r, plugin))
    for c in candidates:
        if c and os.path.isfile(c):
            if not os.access(c, os.X_OK):
                os.chmod(c, os.stat(c).st_mode | 0o111)
            return c
    sys.exit('[convert_mod_textures] astcenc not found: pass --astcenc or set NX_ASTCENC '
             '(https://github.com/ARM-software/astc-encoder/releases)')


def png_size(path):
    """Width and height from the IHDR chunk (no image library needed)."""
    with open(path, 'rb') as f:
        head = f.read(33)
    if len(head) < 33 or head[:8] != b'\x89PNG\r\n\x1a\n' or head[12:16] != b'IHDR':
        return None
    return struct.unpack('>II', head[16:24])


def block_bytes(w, h, block):
    bx, by = block
    return ((w + bx - 1) // bx) * ((h + by - 1) // by) * 16 + 16


def wanted(rel):
    low = '/' + rel.replace(os.sep, '/').lower()
    return not any(part in low for part in SKIPPED_PARTS)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('mod', help='mod folder (the one with _polymod_meta.json)')
    ap.add_argument('--block', default='4x4', help='ASTC block size: 4x4 (default), 5x5, 6x6 or 8x8')
    ap.add_argument('--quality', default='medium', choices=['fastest', 'fast', 'medium', 'thorough'])
    ap.add_argument('--astcenc', help='path to the astcenc executable')
    ap.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) // 2))
    ap.add_argument('--dry-run', action='store_true', help='only print the memory report')
    ap.add_argument('--remove', action='store_true', help='delete the .astc files written by this tool')
    args = ap.parse_args()

    mod = os.path.abspath(args.mod)
    if not os.path.isfile(os.path.join(mod, '_polymod_meta.json')):
        sys.exit(f'[convert_mod_textures] {mod} has no _polymod_meta.json: not a mod folder')
    manifest_path = os.path.join(mod, MANIFEST)
    previous = {}
    if os.path.isfile(manifest_path):
        with open(manifest_path, encoding='utf-8') as f:
            previous = json.load(f)

    if args.remove:
        removed = 0
        for rel in previous.get('files', {}):
            p = os.path.join(mod, rel)
            if os.path.isfile(p):
                os.remove(p)
                removed += 1
        if os.path.isfile(manifest_path):
            os.remove(manifest_path)
        print(f'[convert_mod_textures] removed {removed} .astc files')
        return

    try:
        block = tuple(int(v) for v in args.block.lower().split('x'))
        assert len(block) == 2 and block in ((4, 4), (5, 5), (6, 6), (8, 8))
    except (ValueError, AssertionError):
        sys.exit('[convert_mod_textures] --block must be 4x4, 5x5, 6x6 or 8x8')

    jobs = []
    rgba_total = astc_total = kept_total = 0
    for dirpath, _, files in os.walk(mod):
        for name in sorted(files):
            if not name.lower().endswith('.png'):
                continue
            png = os.path.join(dirpath, name)
            rel = os.path.relpath(png, mod)
            size = png_size(png)
            if size is None:
                continue
            w, h = size
            rgba = w * h * 4
            if w * h < MIN_PIXELS or not wanted(rel):
                kept_total += rgba
                continue
            rgba_total += rgba
            astc_total += block_bytes(w, h, block)
            jobs.append((png, rel, w, h))

    mib = 1024 * 1024
    print(f'[convert_mod_textures] {len(jobs)} textures to convert: {rgba_total / mib:.0f} MiB as PNG in memory -> '
          f'{astc_total / mib:.0f} MiB as ASTC {args.block}; {kept_total / mib:.0f} MiB stay PNG (UI, small)')
    if args.dry_run or not jobs:
        return

    encoder = find_astcenc(args.astcenc)
    settings = {'block': args.block, 'quality': args.quality, 'premultiplied': True}
    same_settings = {k: previous.get(k) for k in settings} == settings
    written = dict(previous.get('files', {})) if same_settings else {}

    def convert(job):
        png, rel, _, _ = job
        out = png[:-4] + '.astc'
        out_rel = rel[:-4] + '.astc'
        src_crc = zlib.crc32(open(png, 'rb').read())
        if same_settings and os.path.isfile(out) and written.get(out_rel) == src_crc:
            return out_rel, src_crc, 'up to date'
        # Premultiplied alpha: OpenFL draws ASTC textures as premultiplied, like the PNGs it decodes.
        cmd = [encoder, '-cl', png, out, args.block, f'-{args.quality}', '-pp-premultiply', '-silent', '-j', '2']
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode != 0 or not os.path.isfile(out):
            return out_rel, None, (res.stderr or res.stdout).strip()[:200]
        return out_rel, src_crc, 'converted'

    done = failed = 0
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for out_rel, crc, status in pool.map(convert, jobs):
            if crc is None:
                failed += 1
                print(f'  FAILED {out_rel}: {status}')
                written.pop(out_rel, None)
            else:
                done += 1
                written[out_rel] = crc
    with open(manifest_path, 'w', encoding='utf-8') as f:
        json.dump(dict(settings, tool=TOOL_VERSION, files=dict(sorted(written.items()))), f, indent=1)
    print(f'[convert_mod_textures] {done} textures ready ({failed} failed); copy the mod folder to '
          f'sdmc:/switch/Friday-Night-Funkin/mods/ (the .astc files go next to their PNGs)')
    if failed:
        sys.exit(1)


if __name__ == '__main__':
    main()
