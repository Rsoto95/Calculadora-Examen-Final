#!/usr/bin/env python3
"""build\\state.json (scripts/setup.py's record of a build: the steps done, the dump's folders, the game's version), read
and written so that a damaged file never stops the game.

(2026-12-15, a friend's Play SSBU.bat: "json.decoder.JSONDecodeError: Expecting value: line 1 column 1" in run.py) the file
was EMPTY: it used to be written in place, so a full disk, a PC turned off or a second launcher reading at that moment left
(or saw) nothing. Now: written to a temporary file and renamed over the old one, the last good one kept as state.json.bak;
read() tries again, then the .bak, then makes the record again from what is in the build folder (a finished build: the game
program is there), so nothing is compiled again.
Only the standard library is used.
"""
import json
import os
import shutil
import time

NAME = 'state.json'
# the steps of setup.py whose results are the big, slow ones: a build that has its game program has them done. deps, stage,
# link and check are left to run again (seconds to a few minutes): they put back what the record held (tools, the mode)
KEPT_STEPS = ('convert', 'modules', 'tables', 'lift', 'sdk', 'compile', 'nro')


def _load(path):
    try:
        with open(path, encoding='utf-8') as f:
            d = json.load(f)
        return d if isinstance(d, dict) else None
    except (OSError, ValueError):
        return None


def rebuilt(build):
    """the record made again from the build folder, or None (no game program there: not a finished build)"""
    work = os.path.join(build, 'work')
    if not any(os.path.isfile(os.path.join(work, n)) for n in ('ssbu_native.exe', 'ssbu_native')):
        return None
    versions = []
    try:
        for n in os.listdir(os.path.join(build, 'binaries')):
            if os.path.isfile(os.path.join(build, 'binaries', n, 'main.elf')):
                versions.append(n)
    except OSError:
        pass
    if not versions:
        return None
    versions.sort(key=lambda v: [int(x) if x.isdigit() else 0 for x in v.split('.')])
    st = {'done': {s: {'secs': 0.0, 'at': time.strftime('%Y-%m-%d %H:%M'), 'recovered': True} for s in KEPT_STEPS},
          'game_version': versions[-1], 'recovered': time.strftime('%Y-%m-%d %H:%M')}
    dump = {}
    for name in ('exefs', 'romfs', 'sysdata'):
        p = os.path.join(build, 'dump', name)
        if os.path.isdir(p):
            dump[name] = p
    if 'romfs' in dump:
        st['dump'] = dump
        if 'exefs' not in dump:
            st['dump']['exefs'] = os.path.join(build, 'dump', 'exefs')
    return st


def read(build, log=None):
    """-> the record (a dict). {}: there is none (no file, or a damaged one in a folder without a finished build)"""
    path = os.path.join(build, NAME)
    if not os.path.exists(path):
        return {}
    for i in range(4):                               # (another launcher may be writing it this instant)
        d = _load(path)
        if d is not None:
            return d
        time.sleep(0.3)
    d = _load(path + '.bak')
    how = 'its last good copy (state.json.bak)'
    if d is None:
        d = rebuilt(build)
        how = 'what is in the build folder'
    if d is None:
        return {}
    if log:
        log('build\\state.json was damaged (empty or cut): made again from %s' % how)
    try:
        write(build, d, keep_bak=False)
    except OSError:
        pass
    return d


def write(build, state, keep_bak=True):
    os.makedirs(build, exist_ok=True)
    path = os.path.join(build, NAME)
    tmp = path + '.tmp%d' % os.getpid()
    with open(tmp, 'w', encoding='utf-8') as f:
        json.dump(state, f, indent=1)
        f.flush()
        try:
            os.fsync(f.fileno())
        except OSError:
            pass
    if keep_bak and _load(path) is not None:         # the last good one stays beside it
        try:
            shutil.copy2(path, path + '.bak')
        except OSError:
            pass
    try:
        os.replace(tmp, path)
    except OSError:                                  # (Windows: another program holds the file open) in place, as before
        with open(path, 'w', encoding='utf-8') as f:
            json.dump(state, f, indent=1)
        try:
            os.remove(tmp)
        except OSError:
            pass
