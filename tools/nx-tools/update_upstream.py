#!/usr/bin/env python3
"""
Brings a new official V-Slice version (or commit) into the Switch port, step by step, and stops with clear
instructions wherever a person has to decide something. The full procedure and its reasons are in
docs/SWITCH_TECHNICAL_STATUS.md (section 7).

  python3 tools/nx-tools/update_upstream.py status                 # official versions newer than the port's base
  python3 tools/nx-tools/update_upstream.py merge v0.8.8           # new branch + merge (stops on conflicts)
  python3 tools/nx-tools/update_upstream.py build                  # libraries, Switch test build, isolation check
  python3 tools/nx-tools/update_upstream.py test                   # Citron: REGRESSION_SUITE and FULL_GAME_QUICK

After `test`: FULL_GAME on the console (autotest.cfg, see the session guide), update the docs, then
tools/nx-tools/publish_release.py. Nothing here pushes or publishes.

Each step prints what it runs. A step that fails leaves everything as it is so it can be fixed and run again.
"""
import argparse
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
UPSTREAM = os.environ.get('NX_UPSTREAM_REMOTE', 'upstream')
UPSTREAM_URL = 'https://github.com/FunkinCrew/Funkin.git'
LIBS = ('lime', 'openfl', 'flixel', 'flixel-addons', 'hxcpp', 'polymod', 'flixel-animate')


def run(cmd, check=True, capture=False, cwd=ROOT):
    print('  $ ' + ' '.join(cmd), flush=True)
    res = subprocess.run(cmd, cwd=cwd, text=True, capture_output=capture)
    if check and res.returncode != 0:
        if capture:
            sys.stderr.write(res.stdout + res.stderr)
        sys.exit(f'[update_upstream] failed: {" ".join(cmd)}')
    return res


def git(*args, check=True):
    return run(['git', *args], check=check, capture=True).stdout.strip()


def official_tags():
    tags = set()
    for branch in ('main', 'develop'):
        out = subprocess.run(['git', 'tag', '--merged', f'{UPSTREAM}/{branch}'], cwd=ROOT, text=True, capture_output=True)
        tags.update(out.stdout.split())
    return {t for t in tags if re.match(r'^v\d+\.\d+\.\d+$', t)}


def version_key(tag):
    return tuple(int(x) for x in tag[1:].split('.'))


def port_base():
    merged = set(git('tag', '--merged', 'HEAD').split())
    tags = sorted(official_tags() & merged, key=version_key)
    return tags[-1] if tags else None


def hmm_pins(ref):
    try:
        data = json.loads(git('show', f'{ref}:hmm.json'))
    except Exception:
        return {}
    return {d['name']: d.get('ref') or d.get('version') or d.get('url') for d in data.get('dependencies', [])}


def fetch():
    remotes = git('remote').split()
    if UPSTREAM not in remotes:
        run(['git', 'remote', 'add', UPSTREAM, UPSTREAM_URL])
    run(['git', 'fetch', UPSTREAM, '--tags', '--quiet', '--no-recurse-submodules'])


def cmd_status(_args):
    fetch()
    base = port_base()
    newer = sorted((t for t in official_tags() if base is None or version_key(t) > version_key(base)), key=version_key)
    print(f'[update_upstream] port base: {base}; official versions after it: {", ".join(newer) or "none"}')
    develop = git('rev-parse', '--short', f'{UPSTREAM}/develop', check=False)
    print(f'[update_upstream] {UPSTREAM}/develop is at {develop}')
    target = newer[-1] if newer else f'{UPSTREAM}/develop'
    old, new = hmm_pins('HEAD'), hmm_pins(target)
    changed = [n for n in LIBS if n in new and old.get(n) != new.get(n)]
    print(f'[update_upstream] libraries pinned differently in {target}: {", ".join(changed) or "none"}')
    if changed:
        print('  The port uses its own forks of these (hmm.json). Read what the new pins add (APIs the game starts to use)')
        print('  before merging: docs/SWITCH_TECHNICAL_STATUS.md, sections 2 and 4.')
    print('[update_upstream] Note in docs/SWITCH_UPSTREAM_CHANGES.md what each new version changes for Switch.')


def cmd_merge(args):
    if git('status', '--porcelain', '--untracked-files=no'):
        sys.exit('[update_upstream] commit or stash your changes first (git status)')
    fetch()
    target = args.ref
    git('rev-parse', '--verify', f'{target}^{{commit}}')
    name = re.sub(r'[^A-Za-z0-9._-]+', '-', target.split('/')[-1])
    branch = f'feature/switch-upstream-{name}'
    run(['git', 'switch', '-c', branch])
    res = run(['git', 'merge', '--no-ff', '--no-edit', '-m', f'Merge {target} into the Switch port', target], check=False)
    if res.returncode != 0:
        conflicts = git('diff', '--name-only', '--diff-filter=U', check=False).splitlines()
        print(f'[update_upstream] {len(conflicts)} files in conflict:')
        for c in conflicts:
            print(f'  {c}')
        print('Resolve them keeping every Switch block (#if switch ... #end, source/nx/, project.hxp switch parts),')
        print('note each file and how it was solved in the merge message, then `git commit` and run `build`.')
        sys.exit(2)
    run(['git', 'submodule', 'update', '--init', 'assets'])
    print(f'[update_upstream] merged {target} on {branch}. Next: update_upstream.py build')


def cmd_build(_args):
    run(['hmm', 'install'], check=False)
    run([sys.executable, os.path.join(HERE, 'sync_haxelibs.py')])
    build = ['haxelib', 'run', 'lime', 'build', 'switch', '-release', '-DHXCPP_COMPILE_THREADS=4', '-DNX_SD_ASSETS',
             '-DNX_DEV_TOOLS']
    if run(build, check=False).returncode != 0:
        print('[update_upstream] the Switch build failed. API errors from the old forks: fix them inside #if switch and')
        print('note them in SWITCH_TECHNICAL_STATUS.md section 4. "NXLibraryPatches: ..." errors name the library patch')
        print('to update. A build that stops without cc1plus running: run it again with -DHXCPP_COMPILE_THREADS=1.')
        sys.exit(1)
    run([sys.executable, os.path.join(HERE, 'package_sd_build.py')])
    iso = run([sys.executable, os.path.join(HERE, 'check_switch_isolation.py')], check=False, capture=True)
    print(iso.stdout)
    if ' 0 also change other platforms' not in iso.stdout:
        print('[update_upstream] some game files change other platforms: wrap them with check_switch_isolation.py --guard')
        sys.exit(1)
    print('[update_upstream] build ready: export/release/switch/bin/Funkin-sd.nro. Next: update_upstream.py test')


def cmd_test(args):
    runner = os.path.join(HERE, 'run_citron_autotest.sh')
    failed = []
    for scenario, timeout in (('REGRESSION_SUITE', 1200), ('FULL_GAME_QUICK', 5400)):
        if run([runner, scenario, str(timeout)], check=False).returncode != 0:
            failed.append(scenario)
    if failed:
        sys.exit(f'[update_upstream] failed in Citron: {", ".join(failed)} (logs: the runner output and deep_engine_trace.log)')
    print('[update_upstream] Citron passed. Last check, on the console: deploy_switch.sh with Funkin-sd.nro, write')
    print('FULL_GAME in /switch/Friday-Night-Funkin/autotest.cfg, start the game and read logs/deep_engine_trace.log')
    print('([FULLGAME], [FAIL], GL_OUT_OF_MEMORY, UNCAUGHT). Then the tracker, the docs and publish_release.py.')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='command', required=True)
    sub.add_parser('status')
    m = sub.add_parser('merge')
    m.add_argument('ref', help='official tag (v0.8.8) or commit/branch (upstream/develop)')
    sub.add_parser('build')
    sub.add_parser('test')
    args = ap.parse_args()
    {'status': cmd_status, 'merge': cmd_merge, 'build': cmd_build, 'test': cmd_test}[args.command](args)


if __name__ == '__main__':
    main()
