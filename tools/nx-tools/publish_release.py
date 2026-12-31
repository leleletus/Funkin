#!/usr/bin/env python3
"""
Publishes a public release of the Switch port on GitHub, from the build to the uploaded .nro.

  python3 tools/nx-tools/publish_release.py v1.0.1
  python3 tools/nx-tools/publish_release.py v1.0.0 --replace-asset   # same release, new .nro

Versions are the port's own (vMAJOR.MINOR.PATCH, like other Switch ports): PATCH for fixes, MINOR for new features
(touch, ASTC, performance work, a new V-Slice version), MAJOR for big changes (a new lime/SDL base). The V-Slice
version goes in the release title and in the homebrew menu: "1.0.0 (0.8.7)". The old v0.8.x-nx-release-N tags stay
as they are; --replace-asset still accepts them.

The notes are tools/nx-tools/store/release-notes/<tag>.md: a short "What's new" list written for players. The
Homebrew App Store bot copies the release text into the store's changelog, so it must stay short; install steps,
licences and credits live in the README.

Steps, each one stops the script if it fails:
  1. Checks: tag name, notes, nx-develop with no uncommitted changes, Citron closed, gh logged in.
  2. Public build without assets (-DNX_SD_ASSETS, no -DNX_DEV_TOOLS) and package_sd_build.py.
  3. No test code in the binary: "autotest.cfg" and "heap_cap_mb" must not appear in Funkin.elf.
  4. PUBLIC_SMOKE in Citron with that .nro.
  5. tools/nx-tools/store/pkgbuild.json gets the new version, URL and changelog, and is committed.
  6. Push of nx-develop, annotated tag with the notes, GitHub release (marked latest) with Funkin.nro.
  7. The .nro is downloaded back from GitHub and its SHA-256 compared with the local one. With --switch2 the release is a
     draft until the Switch 2 build, package.json and icon.png are uploaded and checked too; only then it is public.
  8. With --sync-branches, the feature branches are fast-forwarded to nx-develop when possible.

After that the store bot notices the new tag and opens its own update pull request on fortheusers/switch-hbas-repo
(the description, icon, banner and screenshots only change with a manual pull request, see the tracker).
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

from package_sd_build import game_version

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
BIN = os.path.join(ROOT, 'export', 'release', 'switch', 'bin')
STORE = os.path.join(HERE, 'store')
NOTES_DIR = os.path.join(STORE, 'release-notes')

REMOTE = 'personal'
REPO = 'leleletus/Funkin'
BRANCH = 'nx-develop'
FEATURE_BRANCHES = ['feature/switch-performance', 'feature/switch-lime83-sdl3']
TAG_RE = re.compile(r'^v(\d+\.\d+\.\d+)$')
LEGACY_TAG_RE = re.compile(r'^v(\d+\.\d+\.\d+)-nx-release-(\d+)$')
NOTES_LIMIT = 1500  # characters; longer notes make an unreadable store changelog
TEST_STRINGS = [b'autotest.cfg', b'heap_cap_mb']


def step(msg):
    print(f'\n[publish] {msg}', flush=True)


def fail(msg):
    sys.exit(f'[publish] ERROR: {msg}')


def run(cmd, dry=False, capture=False, check=True, cwd=ROOT, env_extra=None):
    print('  $ ' + ' '.join(cmd), flush=True)
    if dry:
        return ''
    env = dict(os.environ, **env_extra) if env_extra else None
    res = subprocess.run(cmd, cwd=cwd, text=True, capture_output=capture, env=env)
    if check and res.returncode != 0:
        fail(f'command failed ({res.returncode}): {" ".join(cmd)}' + (f'\n{res.stderr}' if capture else ''))
    return res.stdout if capture else res.returncode


def git(*args, capture=True):
    return run(['git', *args], capture=capture).strip()


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def notes_changelog(notes):
    """The notes as the store shows them: plain lines, without Markdown headings, links, emphasis or the Switch 2 section."""
    lines = []
    skipping = False
    for line in notes.splitlines():
        if line.startswith('#'):
            # The Switch 2 section of the release notes is not for this (Switch 1) store package.
            skipping = 'switch 2' in line.lower()
            continue
        if skipping:
            continue
        line = re.sub(r'\[([^\]]+)\]\([^)]+\)', r'\1', line).replace('**', '').replace('`', '')
        lines.append(line.rstrip())
    return '\n'.join(lines).strip()


def checks(args, tag, notes_path):
    step('Checks')
    if not (TAG_RE.match(tag) or (args.replace_asset and LEGACY_TAG_RE.match(tag))):
        fail(f'tag "{tag}" is not vMAJOR.MINOR.PATCH')
    if not os.path.isfile(notes_path):
        fail(f'missing notes: {os.path.relpath(notes_path, ROOT)} (a short "What\'s new" list in English)')
    notes = open(notes_path, encoding='utf-8').read()
    if len(notes) > NOTES_LIMIT:
        fail(f'notes are {len(notes)} characters; keep them under {NOTES_LIMIT}, the store shows them as the changelog')
    guide = open(os.path.join(ROOT, 'docs', 'GAME_FILES.md'), encoding='utf-8').read()
    assets_commit = git('rev-parse', 'HEAD:assets')
    if guide.count(f'archive/{assets_commit}.zip') != 2:
        fail(f'docs/GAME_FILES.md (the QR code of the installer) does not link the official files of this version, {assets_commit}')
    if git('rev-parse', '--abbrev-ref', 'HEAD') != BRANCH:
        fail(f'not on {BRANCH}')
    if git('status', '--porcelain', '--untracked-files=no'):
        fail('there are uncommitted changes; commit them first')
    if subprocess.run(['pgrep', '-x', 'citron'], capture_output=True).returncode == 0 or \
            subprocess.run(['pgrep', '-f', 'citron.*AppImage'], capture_output=True).returncode == 0:
        fail('Citron is running; close it first (the build must not change the .nro while it runs)')
    run(['gh', 'auth', 'status'], capture=True)
    tag_exists = subprocess.run(['git', 'rev-parse', '-q', '--verify', f'refs/tags/{tag}'], cwd=ROOT,
                                capture_output=True).returncode == 0
    if tag_exists and not args.replace_asset:
        fail(f'tag {tag} already exists; use --replace-asset to upload a new .nro to that release')
    if args.replace_asset and not tag_exists:
        fail(f'--replace-asset needs the existing tag {tag}')
    return notes, tag_exists


def build(args, version):
    if args.skip_build:
        step('Build skipped (--skip-build): using the .nro already in export/')
    else:
        step('Public build without assets')
        run(['haxelib', 'run', 'lime', 'build', 'switch', '-release', '-DHXCPP_COMPILE_THREADS=4', '-DNX_SD_ASSETS'],
            dry=args.dry_run)
        run([sys.executable, os.path.join(HERE, 'package_sd_build.py'), '--version', f'{version} ({game_version()})',
             '--update-repo', REPO], dry=args.dry_run)
    nro = os.path.join(BIN, 'Funkin-sd.nro')
    elf = os.path.join(BIN, 'Funkin.elf')
    if args.dry_run:
        return nro
    for path in (nro, elf):
        if not os.path.isfile(path):
            fail(f'missing {os.path.relpath(path, ROOT)}')
    step('No test code in the binary')
    data = open(elf, 'rb').read()
    for s in TEST_STRINGS:
        if s in data:
            fail(f'"{s.decode()}" is in Funkin.elf: this is a test build (-DNX_DEV_TOOLS); rebuild without it')
        print(f'  "{s.decode()}": 0')
    return nro


def smoke(args, nro):
    if args.skip_smoke:
        step('PUBLIC_SMOKE skipped (--skip-smoke)')
        return
    step('PUBLIC_SMOKE in Citron (about 90 s; do not close the Citron window)')
    if not args.dry_run:
        shutil.copy2(nro, os.path.join(BIN, 'Funkin.nro'))  # the runner launches export/release/switch/bin/Funkin.nro
    run([os.path.join(HERE, 'run_citron_autotest.sh'), 'PUBLIC_SMOKE', '90'], dry=args.dry_run)


def update_store_package(args, tag, version, notes):
    step('Store package (tools/nx-tools/store/pkgbuild.json)')
    path = os.path.join(STORE, 'pkgbuild.json')
    pkg = json.load(open(path, encoding='utf-8'))
    pkg['info']['version'] = version
    # Newest first, keeping the earlier versions (the store shows the whole text as the changelog). Only the Switch 1
    # notes: the Switch 2 build is not part of this package.
    entry = f'{version}\n{notes_changelog(notes)}'
    previous = pkg.get('changelog', '')
    if previous.startswith(f'{version}\n'):  # republishing the same version: replace its entry
        nxt = re.search(r'\n\n(?=\d+\.\d+\.\d+\S*\n)', previous)
        previous = previous[nxt.end():] if nxt else ''
    pkg['changelog'] = entry + ('\n\n' + previous if previous else '')
    for asset in pkg['assets']:
        if asset.get('type') == 'update' and asset['url'].endswith('.nro'):
            asset['url'] = f'https://github.com/{REPO}/releases/download/{tag}/Funkin.nro'
    text = json.dumps(pkg, indent=4, ensure_ascii=False) + '\n'
    if text == open(path, encoding='utf-8').read():
        print('  already up to date')
        return
    if args.dry_run:
        print(f'  would set version {version} and commit')
        return
    open(path, 'w', encoding='utf-8').write(text)
    git('add', path)
    git('commit', '-m', f'docs(switch): store package for {tag}')


def publish(args, tag, version, notes_path, nro, tag_exists):
    step('GitHub')
    run(['git', 'push', REMOTE, BRANCH], dry=args.dry_run)
    if not tag_exists:
        run(['git', 'tag', '-a', tag, '-F', notes_path], dry=args.dry_run)
    run(['git', 'push', REMOTE, tag], dry=args.dry_run)

    # The release asset is always called Funkin.nro (the store package points at that name).
    stage = os.path.join(ROOT, 'export', 'release', 'switch', 'release', tag)
    asset = os.path.join(stage, 'Funkin.nro')
    checksum = os.path.join(stage, 'Funkin.nro.sha256')
    if not args.dry_run:
        os.makedirs(stage, exist_ok=True)
        shutil.copy2(nro, asset)
        print(f'  Funkin.nro: {os.path.getsize(asset) / 1048576:.1f} MB, sha256 {sha256(asset)}')
        # The game's self-update checks the download against this when GitHub's API gives no digest for the asset.
        with open(checksum, 'w', encoding='utf-8') as f:
            f.write(f'{sha256(asset)}  Funkin.nro\n')

    legacy = LEGACY_TAG_RE.match(tag)
    if legacy:
        title = f"Friday Night Funkin' V-Slice {legacy.group(1)} for Nintendo Switch — release {legacy.group(2)}"
    else:
        title = f"Friday Night Funkin' V-Slice for Nintendo Switch {version} (V-Slice {game_version()})"
    exists = subprocess.run(['gh', 'release', 'view', tag, '--repo', REPO], cwd=ROOT,
                            capture_output=True).returncode == 0
    if exists:
        run(['gh', 'release', 'upload', tag, asset, checksum, '--repo', REPO, '--clobber'], dry=args.dry_run)
        run(['gh', 'release', 'edit', tag, '--repo', REPO, '--notes-file', notes_path], dry=args.dry_run)
    else:
        # With the Switch 2 build it stays a draft until every file is there: hpak took v1.3.3 out of its list because it
        # read the latest release in the minutes when it still had no package.json.
        run(['gh', 'release', 'create', tag, asset, checksum, '--repo', REPO, '--title', title, '--notes-file', notes_path,
             '--draft' if args.switch2 else '--latest'], dry=args.dry_run)
    return asset


def publish_switch2(args, tag, version, notes):
    """--switch2: the Switch 2 build of the same commit, uploaded to the same release as Funkin-Switch2.nro (its updater
    downloads only that asset; docs/SWITCH2.md). Needs the ounce-devkit overlay (tools/nx-tools/switch2/make_overlay.sh)."""
    if not args.switch2:
        return
    step('Switch 2 build (Funkin-Switch2.nro)')
    run(['bash', os.path.join(HERE, 'switch2', 'build_switch2.sh')], dry=args.dry_run, cwd=ROOT,
        env_extra={'PORT_VERSION': version})
    s2 = os.path.join(os.environ.get('SWITCH2_DIR', os.path.expanduser('~/switch-builds/switch2')), 'Funkin-s2', 'export',
                      'release', 'switch', 'bin', 'Funkin-sd.nro')
    stage = os.path.join(ROOT, 'export', 'release', 'switch', 'release', tag)
    asset = os.path.join(stage, 'Funkin-Switch2.nro')
    checksum = os.path.join(stage, 'Funkin-Switch2.nro.sha256')
    if not args.dry_run:
        if not os.path.isfile(s2):
            fail(f'missing {s2}')
        os.makedirs(stage, exist_ok=True)
        shutil.copy2(s2, asset)
        with open(checksum, 'w', encoding='utf-8') as f:
            f.write(f'{sha256(asset)}  Funkin-Switch2.nro\n')
        print(f'  Funkin-Switch2.nro: {os.path.getsize(asset) / 1048576:.1f} MB, sha256 {sha256(asset)}')
    # hpak (Switch 2 package manager) reads package.json and icon.png from the latest release once a day.
    package = os.path.join(stage, 'package.json')
    icon = os.path.join(stage, 'icon.png')
    if not args.dry_run:
        with open(os.path.join(STORE, 'switch2', 'package.json'), encoding='utf-8') as f:
            pkg = json.load(f)
        pkg.update(version=version, changelog=notes_changelog(notes), date=time.strftime('%d/%m/%Y %H:%M', time.gmtime()))
        with open(package, 'w', encoding='utf-8') as f:
            f.write(json.dumps(pkg, indent=2, ensure_ascii=False) + '\n')
        shutil.copy2(os.path.join(HERE, 'branding', 'icon.png'), icon)
    run(['gh', 'release', 'upload', tag, asset, checksum, package, icon, '--repo', REPO, '--clobber'], dry=args.dry_run)
    if not args.dry_run:
        with tempfile.TemporaryDirectory() as tmp:
            run(['gh', 'release', 'download', tag, '--repo', REPO, '-p', 'Funkin-Switch2.nro', '-D', tmp])
            if sha256(os.path.join(tmp, 'Funkin-Switch2.nro')) != sha256(asset):
                fail('the uploaded Funkin-Switch2.nro differs from the local one')
        print('  same SHA-256 on GitHub')
    run(['gh', 'release', 'edit', tag, '--repo', REPO, '--draft=false', '--latest'], dry=args.dry_run)


def verify(args, tag, asset):
    if args.dry_run:
        return
    step('Downloading the .nro back from GitHub')
    with tempfile.TemporaryDirectory() as tmp:
        run(['gh', 'release', 'download', tag, '--repo', REPO, '-p', 'Funkin.nro', '-D', tmp])
        remote = sha256(os.path.join(tmp, 'Funkin.nro'))
    local = sha256(asset)
    if remote != local:
        fail(f'the uploaded .nro differs (GitHub {remote}, local {local})')
    print(f'  same SHA-256 on GitHub: {remote}')


def sync_branches(args):
    if not args.sync_branches:
        return
    step('Feature branches (fast-forward only)')
    for b in FEATURE_BRANCHES:
        code = run(['git', 'push', REMOTE, f'{BRANCH}:{b}'], dry=args.dry_run, check=False)
        if code:
            print(f'  {b} has its own commits; left as it is')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('tag', help='vMAJOR.MINOR.PATCH, for example v1.0.0')
    ap.add_argument('--notes', help='notes file (default: tools/nx-tools/store/release-notes/<tag>.md)')
    ap.add_argument('--replace-asset', action='store_true', help='upload a new .nro to an existing release')
    ap.add_argument('--skip-build', action='store_true', help='use the .nro already built')
    ap.add_argument('--skip-smoke', action='store_true', help='do not run PUBLIC_SMOKE in Citron')
    ap.add_argument('--sync-branches', action='store_true', help='fast-forward the feature branches')
    ap.add_argument('--switch2', action='store_true', help='also build and upload the Switch 2 build (Funkin-Switch2.nro)')
    ap.add_argument('--dry-run', action='store_true', help='print the commands without running them')
    args = ap.parse_args()

    tag = args.tag
    notes_path = os.path.abspath(args.notes or os.path.join(NOTES_DIR, f'{tag}.md'))
    notes, tag_exists = checks(args, tag, notes_path)
    if not tag_exists and not args.switch2:
        fail('use --switch2: every release needs the Switch 2 build and its package.json (hpak reads the latest one)')
    version = tag[1:]
    nro = build(args, version)
    smoke(args, nro)
    if not tag_exists:
        update_store_package(args, tag, version, notes)
    asset = publish(args, tag, version, notes_path, nro, tag_exists)
    verify(args, tag, asset)
    publish_switch2(args, tag, version, notes)
    sync_branches(args)
    step(f'Done: https://github.com/{REPO}/releases/tag/{tag}')
    print('  The Homebrew App Store bot will open its update pull request on its next pass.')


if __name__ == '__main__':
    main()
