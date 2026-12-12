#!/usr/bin/env python3
"""
Lists what the forks of this repository have that the port does not: for every fork, the commits ahead of our
nx-develop with the files they touch, and whether docs/SWITCH_FORKS.md already has a decision for each commit
(adopted / discarded / to evaluate, with the reason). Reads GitHub through `gh`; changes nothing.

  python3 tools/nx-tools/review_forks.py               # every fork, commits without a decision marked NEW
  python3 tools/nx-tools/review_forks.py --patch SHA   # one fork commit as a diff (to read it before deciding)

To bring a commit in: `git fetch https://github.com/<owner>/<repo> <branch>` then `git cherry-pick <sha>`, and note the
decision in docs/SWITCH_FORKS.md. Official V-Slice versions are a separate process: tools/nx-tools/update_upstream.py.
"""
import argparse
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
REPO = 'leleletus/Funkin'
BRANCH = 'nx-develop'
DECISIONS = os.path.join(ROOT, 'docs', 'SWITCH_FORKS.md')


def gh(path):
    out = subprocess.run(['gh', 'api', '--paginate', path], capture_output=True, text=True)
    if out.returncode != 0:
        sys.exit(f'[review_forks] gh api {path}: {out.stderr.strip()}')
    text = out.stdout.strip()
    # --paginate concatenates JSON arrays: ][ between pages
    return json.loads('[' + text[1:-1].replace('][', ',') + ']') if text.startswith('[') and '][' in text else json.loads(text)


def decided():
    if not os.path.isfile(DECISIONS):
        return set()
    return set(re.findall(r'`([0-9a-f]{7,40})`', open(DECISIONS, encoding='utf-8').read()))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--patch', help='print the diff of one fork commit (owner/repo@sha or just sha, searched in the forks)')
    args = ap.parse_args()
    forks = gh(f'repos/{REPO}/forks?per_page=100')
    known = decided()
    if args.patch:
        for f in forks:
            r = subprocess.run(['gh', 'api', f'repos/{f["full_name"]}/commits/{args.patch}',
                                '-H', 'Accept: application/vnd.github.diff'], capture_output=True, text=True)
            if r.returncode == 0:
                print(f'# {f["full_name"]} {args.patch}\n{r.stdout}')
                return 0
        sys.exit(f'[review_forks] {args.patch} not found in the forks')
    pending = 0
    for f in sorted(forks, key=lambda x: x['pushed_at'], reverse=True):
        owner, name, branch = f['owner']['login'], f['name'], f['default_branch']
        cmp = gh(f'repos/{REPO}/compare/{BRANCH}...{owner}:{name}:{branch}')
        print(f'\n== {f["full_name"]} ({branch}): {cmp["ahead_by"]} ahead, {cmp["behind_by"]} behind; pushed {f["pushed_at"][:10]}')
        for c in cmp.get('commits', []):
            sha = c['sha'][:8]
            mark = 'decided' if any(c['sha'].startswith(k) or k.startswith(sha) for k in known) else 'NEW'
            pending += mark == 'NEW'
            print(f'  [{mark}] {sha} {c["commit"]["author"]["date"][:10]} {c["commit"]["message"].splitlines()[0]}')
            for file in gh(f'repos/{f["full_name"]}/commits/{c["sha"]}').get('files', []):
                print(f'           {file["status"][:3]} {file["filename"]} +{file["additions"]} -{file["deletions"]}')
    print(f'\n[review_forks] {pending} commit(s) without a decision in docs/SWITCH_FORKS.md')
    return 0


if __name__ == '__main__':
    sys.exit(main())
