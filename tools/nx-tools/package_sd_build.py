#!/usr/bin/env python3
"""
Repacks a Switch build made with -DNX_SD_ASSETS into the asset-less .nro: its RomFS only keeps what is not
FunkinCrew content (lime's asset manifests, the installer manifest, the code licence and changelog), and the NACP
names the port, not The Funkin' Crew.

  haxelib run lime build switch -release -DNX_SD_ASSETS            # public build (add -DNX_DEV_TOOLS for tests)
  python3 tools/nx-tools/package_sd_build.py                        # -> export/release/switch/bin/Funkin-sd.nro
  python3 tools/nx-tools/package_sd_build.py --debug                # from a -debug build -> export/debug/switch/bin/Funkin-sd.nro

Steps: writes romfs/nx/assets-manifest.tsv with gen_asset_manifest.py (official files of this version, at the commit
of the official tag), copies the allowed files into a staging RomFS, creates the NACP with nacptool and runs elf2nro.
The build fails if anything outside the allow list would end up in the RomFS.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
BIN = os.path.join(ROOT, 'export', 'release', 'switch', 'bin')
DEVKITPRO = os.environ.get('DEVKITPRO', '/opt/devkitpro')

TITLE = "Friday Night Funkin' (unofficial port)"
AUTHOR = 'leleletus'

TEST_UPDATE_REPO = 'leleletus/Funkin'

# Everything the asset-less RomFS may contain (paths relative to the RomFS root).
ALLOWED = re.compile(r'^(manifest/[A-Za-z0-9_-]+\.json|nx/assets-manifest\.tsv|nx/release\.txt|LICENSE\.md|CHANGELOG\.md|assets/fonts/Noto(Sans|Serif|Mono)-Regular\.ttf)$')

# OpenFL's default fonts (SIL Open Font License, not FunkinCrew files): lime reads them from the asset root, which is the
# SD card in this build, so the installer copies them there before the fonts are registered. Its own screen needs them.
OPENFL_FONTS = ['NotoSans-Regular.ttf', 'NotoSerif-Regular.ttf', 'NotoMono-Regular.ttf']


def game_version():
    with open(os.path.join(ROOT, 'project.hxp'), encoding='utf-8') as f:
        return re.search(r'static final VERSION:String = "([^"]+)"', f.read()).group(1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default=None, help='output .nro (default: Funkin-sd.nro next to the build)')
    ap.add_argument('--title', default=TITLE, help='title shown in the homebrew menu (the Switch 2 build adds "Switch 2")')
    ap.add_argument('--version', help='version shown in the homebrew menu (default: the game version)')
    ap.add_argument('--debug', action='store_true', help='package a -debug build (export/debug/switch), for Citron diagnostics')
    ap.add_argument('--update-repo', help='owner/name of the GitHub repository whose releases this build updates from '
                    '(with --version, written to nx/release.txt for nx.installer.NXUpdater; publish_release.py passes it). '
                    'Test builds (-DNX_DEV_TOOLS) without --version get the last tag and ' + TEST_UPDATE_REPO)
    args = ap.parse_args()
    bin_dir = os.path.join(ROOT, 'export', 'debug', 'switch', 'bin') if args.debug else BIN
    if args.out is None:
        args.out = os.path.join(bin_dir, 'Funkin-sd.nro')

    elf = os.path.join(bin_dir, 'Funkin.elf')
    built_romfs = os.path.join(bin_dir, 'SWITCH_ASSETS', 'romfs')
    if not os.path.exists(elf) or not os.path.isdir(os.path.join(built_romfs, 'manifest')):
        sys.exit('[package_sd_build] build for Switch with -DNX_SD_ASSETS first')

    if not args.version:
        with open(elf, 'rb') as f:
            test_build = b'nx_devtools.cfg' in f.read()  # only -DNX_DEV_TOOLS code names it
        if test_build:
            # A test build tells its player about newer releases too (NXUpdater), as the version of the last tag.
            tag = subprocess.run(['git', 'describe', '--tags', '--abbrev=0', '--match', 'v[0-9]*', '--exclude', '*-nx-*'],
                                 cwd=ROOT, check=True, capture_output=True, text=True).stdout.strip()
            args.version = f'{tag[1:]} ({game_version()})'
            args.update_repo = args.update_repo or TEST_UPDATE_REPO

    staging = os.path.join(ROOT, 'export', 'release', 'switch', 'sd-romfs')
    shutil.rmtree(staging, ignore_errors=True)
    os.makedirs(os.path.join(staging, 'manifest'))
    os.makedirs(os.path.join(staging, 'nx'))

    manifests = os.path.join(built_romfs, 'manifest')
    for name in sorted(os.listdir(manifests)):
        with open(os.path.join(manifests, name), encoding='utf-8') as f:
            text = f.read()
        if '"version":2' in text.replace(' ', '') and 'assets%2Fpreload%2F' not in text and name == 'default.json':
            sys.exit('[package_sd_build] the manifests use RomFS paths: this build was not made with -DNX_SD_ASSETS')
        shutil.copy2(os.path.join(manifests, name), os.path.join(staging, 'manifest', name))
    os.makedirs(os.path.join(staging, 'assets', 'fonts'))
    for name in OPENFL_FONTS:
        source = os.path.join(built_romfs, 'assets', 'fonts', name)
        if not os.path.exists(source):
            sys.exit(f'[package_sd_build] missing OpenFL font {name} in the build')
        shutil.copy2(source, os.path.join(staging, 'assets', 'fonts', name))
    for name in ('LICENSE.md', 'CHANGELOG.md'):
        if os.path.exists(os.path.join(ROOT, name)):
            shutil.copy2(os.path.join(ROOT, name), os.path.join(staging, name))

    subprocess.run([sys.executable, os.path.join(HERE, 'gen_asset_manifest.py'), '--manifests', manifests, '--out',
                    os.path.join(staging, 'nx', 'assets-manifest.tsv')], check=True)
    if args.version and args.update_repo:
        # The self-update check (NXUpdater) compares this version with the repository's latest release. Builds
        # without it never update themselves.
        port_version = args.version.split(' ')[0]
        with open(os.path.join(staging, 'nx', 'release.txt'), 'w', encoding='utf-8') as f:
            f.write(f'version {port_version}\nrepo {args.update_repo}\n')

    for dirpath, _, files in os.walk(staging):
        for name in files:
            rel = os.path.relpath(os.path.join(dirpath, name), staging).replace(os.sep, '/')
            if not ALLOWED.match(rel):
                sys.exit(f'[package_sd_build] not allowed in the asset-less RomFS: {rel}')

    nacp = os.path.join(ROOT, 'export', 'release', 'switch', 'Funkin-sd.nacp')
    subprocess.run([os.path.join(DEVKITPRO, 'tools', 'bin', 'nacptool'), '--create', args.title, AUTHOR, args.version or game_version(), nacp], check=True,
                   stdout=subprocess.DEVNULL)
    icon = os.path.join(HERE, 'branding', 'icon.jpg')
    subprocess.run([os.path.join(DEVKITPRO, 'tools', 'bin', 'elf2nro'), elf, args.out, f'--nacp={nacp}', f'--icon={icon}', f'--romfsdir={staging}'],
                   check=True, stdout=subprocess.DEVNULL)

    romfs_bytes = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(staging) for f in fs)
    print(f'[package_sd_build] {args.out}: {os.path.getsize(args.out) / 1e6:.1f} MB (RomFS {romfs_bytes / 1e3:.0f} KB, '
          f'{sum(len(fs) for _, _, fs in os.walk(staging))} files)')


if __name__ == '__main__':
    main()
