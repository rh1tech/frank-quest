#!/usr/bin/env python3
"""FRANK Quest: the petka engine plays itself, room after room (player.h).

  tools/petka/host/play.py GAME_DIR WORK_DIR [--asan] [--trace] [--jobs N] [PART:ROOM...]

GAME_DIR is what tools/petka/convert.sh made. Each room is a process of its
own, begun from a game saved at the start of its part, so a crash or a scene
that does not end is one room's, and the same each time. In WORK_DIR:
report.txt, log/PART_ROOM.log, out/*.ppm (the rooms, what happened in them,
issue_*: what looked wrong).
SPDX-License-Identifier: GPL-2.0-or-later
"""
import os, re, shutil, struct, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
SKIP = 'key 27\nwait 300\nkey 27\nwait 300\nkey 27\nwait 1500\n'
NOT_ROOMS = {'Inventory', 'Reserved', 'SpDialogs', 'ПАНЕЛЬ УПРАВЛЕНИЯ', 'КАРТА', 'SAVELOAD'}


def name_hash(s):
    v = 2166136261
    for c in s.encode():
        v = ((v ^ c) * 16777619) & 0xffffffff
    return v


def rooms(game):
    """(part, room, name) of the scripts in main.pk"""
    d = open(os.path.join(game, 'main.pk'), 'rb').read()
    n, = struct.unpack_from('<I', d, 4)
    files = {}
    for i in range(n):
        h, o, s = struct.unpack_from('<III', d, 8 + 12 * i)
        files[h] = d[o:o + s]
    ini = files[name_hash('PARTS.INI')].decode('cp1251')
    out = []
    for part in (1, 2, 3):
        m = re.search(r'\[Part %d\](.*?)(\n\[|\Z)' % part, ini, re.S)
        path = re.search(r'CurrentPath\s*=\s*(\S+)', m[1])[1]
        x = files[name_hash((path + 'script.dat').upper())]
        a, b = struct.unpack_from('<II', x)
        p = 8
        for k in range(a + b):
            i, l = struct.unpack_from('<HI', x, p); p += 6
            name = x[p:p + l].decode('cp1251'); p += l
            m, = struct.unpack_from('<I', x, p); p += 4
            for _ in range(m):
                c, = struct.unpack_from('<I', x, p + 5); p += 9 + 10 * c
            if k >= a and name not in NOT_ROOMS and not name.startswith('Seq'):
                out.append((part, i, name))
    return out


# rooms that are only a scene, seen when another one is left: nothing to click there
SCENES = {(3, 399): (3, 398)}


def main():
    args, asan, trace, jobs = [], False, False, max(1, (os.cpu_count() or 4) - 3)
    it = iter(sys.argv[1:])
    for a in it:
        if a == '--asan': asan = True
        elif a == '--trace': trace = True      # each message, into the logs
        elif a == '--jobs': jobs = int(next(it))
        else: args.append(a)
    if len(args) < 2: sys.exit(__doc__)
    game, work = os.path.abspath(args[0]), os.path.abspath(args[1])
    want = {tuple(map(int, a.split(':'))) for a in args[2:]}
    for d in ('log', 'out', 'save', 'bin'): os.makedirs(os.path.join(work, d), exist_ok=True)
    flags = ['-DPETKA_CHECK'] + (['-fsanitize=address,undefined', '-fno-sanitize=alignment,vptr'] if asan else []) + (['-DPETKA_TRACE'] if trace else [])
    bindir = os.path.join(work, 'bin', ('asan' if asan else 'plain') + ('_trace' if trace else ''))
    exe = subprocess.run([HERE + '/build.sh', bindir] + flags, check=True, capture_output=True, text=True).stdout.split('\n')[-2]

    def run(tag, script, save, limit):
        os.makedirs(save, exist_ok=True)
        s = os.path.join(work, 'log', tag + '.txt')
        open(s, 'w').write(script)
        t = time.time()
        with open(os.path.join(work, 'log', tag + '.log'), 'wb') as log:
            try: r = subprocess.run([exe, game, save, os.path.join(work, 'out'), s], stdout=log, stderr=log, timeout=limit).returncode
            except subprocess.TimeoutExpired: r = 'timeout'
        return r, time.time() - t, open(os.path.join(work, 'log', tag + '.log'), 'rb').read().decode('cp1251', 'replace')

    todo = [r for r in rooms(game) if (not want and r[:2] not in SCENES) or r[:2] in want]
    # the longest first (as the last run told), so none is left to run alone at the end
    last = {}
    if os.path.exists(os.path.join(work, 'report.txt')):
        for m in re.finditer(r'^(\d+):(\d+) .*? exit \S+ +(\d+) s', open(os.path.join(work, 'report.txt')).read(), re.M): last[int(m[1]), int(m[2])] = int(m[3])
    todo.sort(key=lambda r: -last.get(r[:2], 0))
    # a game saved where each part gives the player the control
    def base(p):
        save = os.path.join(work, 'save', 'base%d' % p)
        if not os.path.exists(save + '/petka1.s01'):
            r = run('base%d' % p, SKIP + 'part %d\n' % p + 'wait 1500\nclick 320 300\n' * 200 + 'wait 3000\nsave 1\n', save, 300)
            if not os.path.exists(save + '/petka1.s01'): sys.exit('part %d does not start: %s' % (p, r[0]))
        return save
    with ThreadPoolExecutor(3) as ex: bases = dict(zip((1, 2, 3), ex.map(base, (1, 2, 3))))

    def one(r):
        save = os.path.join(work, 'save', '%d_%d' % r[:2])
        os.makedirs(save, exist_ok=True)
        shutil.copy(bases[r[0]] + '/petka1.s01', save)
        return r, run('%d_%d' % r[:2], SKIP + 'play %d\n' % r[1], save, 900 if asan else 400)
    rep = open(os.path.join(work, 'report.txt'), 'w')
    def say(s): print(s, flush=True); rep.write(s + '\n')
    issues, sums, notrun, bad = [], [0, 0, 0, 0], [], 0
    with ThreadPoolExecutor(jobs) as ex:
        for (part, room, name), (code, secs, log) in ex.map(one, todo):
            lines = [l.split('|') for l in log.split('\n') if '|' in l]
            done = [l for l in lines if l[0] == 'DONE']
            away = [l for l in lines if l[0] == 'AWAY']
            issues += [l for l in lines if l[0] == 'ISSUE']
            notrun += [l for l in lines if l[0] in ('NOTRUN', 'NOITEM', 'DEAD', 'SETUP')]
            san = [l for l in log.split('\n') if ('runtime error' in l and 'hashmap.cpp' not in l) or 'ERROR: Addr' in l or 'ssertion' in l or 'HOST: bad' in l]
            say('%d:%d %-28s exit %s %3.0f s  %s' % (part, room, name, code, secs, ', '.join(done[0][4:]) if done else away[0][3] if away else 'NOT FINISHED'))
            for l in san: say('    ' + l)
            if code != 0 or san or not (done or away): bad += 1
            if done:
                m = re.search(r'clicks (\d+)\|reactions (\d+) of (\d+)\|phrases (\d+)', '|'.join(done[0]))
                for i in range(4): sums[i] += int(m[i + 1])
    for s, f in SCENES.items():
        log = os.path.join(work, 'log', '%d_%d.log' % f)
        if not want and not re.search(rb'EXIT\|%d\|%d\|.*part %d room %d' % (f + s), open(log, 'rb').read()):
            bad += 1
            say('%d:%d, a scene seen from %d:%d, was not come to' % (s + f))
    say('\n%d rooms, %d failed; %d clicks, %d of %d reactions, %d phrases' % (len(todo), bad, sums[0], sums[1], sums[2], sums[3]))
    say('\nIssues: %d' % len(issues))
    for l in issues: say('  ' + ' | '.join(l[1:]))
    say('\nNot come to: %d' % len(notrun))
    for l in notrun: say('  ' + ' | '.join(l))


if __name__ == '__main__': main()
