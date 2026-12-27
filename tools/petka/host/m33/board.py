#!/usr/bin/env python3
"""FRANK Quest: the petka engine on an emulated board (board.c: a Cortex-M33 in
QEMU with an M2's game heap, stack, file system and a card's image).

  tools/petka/host/m33/board.py GAME_DIR WORK_DIR [--jobs N] [tours|PART:ROOM...]

WORK_DIR is one that play.py has used: the games it saved at each part's start
are taken from there. Every room is played as play.py does it, then "tours" go
through all the rooms and scenes of a part, and click at random, in one run:
what the heap does in a long game. Needs qemu-system-arm and arm-none-eabi-gcc.
SPDX-License-Identifier: GPL-2.0-or-later
"""
import os, re, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor, as_completed
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.abspath(HERE + '/../../../..')
sys.path.insert(0, HERE + '/..')
import play

def main():
    a = sys.argv[1:]; jobs = max(1, (os.cpu_count() or 4) - 3)
    if '--jobs' in a: i = a.index('--jobs'); jobs = int(a[i + 1]); del a[i:i + 2]
    if len(a) < 2: sys.exit(__doc__)
    game, base = os.path.abspath(a[0]), os.path.abspath(a[1]); work = base + '/m33'; want = a[2:]
    for d in ('log', 'out'): os.makedirs(work + '/' + d, exist_ok=True)
    print(subprocess.run([HERE + '/build.sh', work + '/bin'], check=True, capture_output=True, text=True).stdout.split('\n')[-2], flush=True)
    ff = ROOT + '/frank-sdk/drivers/storage/fatfs/'
    subprocess.run(['cc', '-w', '-O2', '-I' + ff, '-o', work + '/mkcard', HERE + '/mkcard.c'] + [ff + f for f in ('ff.c', 'ffunicode.c', 'ffsystem.c')], check=True)
    card = work + '/card.img'
    subprocess.run([work + '/mkcard', card, '2040', '/quest/petka1=' + game] + ['/quest/base%d=%s/save/base%d' % (p, base, p) for p in (1, 2, 3)], check=True)

    def run(tag, part, script, limit):
        s = '%s/log/%s.txt' % (work, tag); open(s, 'w').write(script); log = '%s/log/%s.log' % (work, tag); t = time.time()
        arg = ','.join('arg=' + x for x in ('petka', card, '/quest/petka1', '/quest/base%d' % part, work + '/out', s))
        with open(log, 'wb') as f:
            try: r = subprocess.run(['qemu-system-arm', '-M', 'mps2-an505', '-nographic', '-monitor', 'none', '-serial', 'none', '-icount', 'shift=0,sleep=off',
                    '-semihosting-config', 'enable=on,target=native,' + arg, '-kernel', work + '/bin/petka_m33.elf'], stdin=subprocess.DEVNULL, stdout=f, stderr=f, timeout=limit).returncode
            except subprocess.TimeoutExpired: r = 'timeout'
        return tag, r, time.time() - t, open(log, 'rb').read().decode('cp1251', 'replace')

    todo = []
    if not want or any(':' in w for w in want):
        for part, room, name in play.rooms(game):
            if (not want and (part, room) not in play.SCENES) or '%d:%d' % (part, room) in want:
                todo.append(('%d_%d' % (part, room), part, play.SKIP + 'play %d\nboard %d_%d\nquit\n' % (room, part, room), 900))
    if not want or 'tours' in want:
        for p in (1, 2, 3):
            head = play.SKIP + 'load 1\nwait 500\n'
            todo.append(('tour_%d' % p, p, head + 'rooms t%d_\nboard rooms\nseqs s%d_\nboard scenes\nload 1\nwait 500\nrooms t%d_\nboard again\nload 1\nwait 500\nmonkey 3000 %d\nboard monkey\nquit\n' % (p, p, p, p), 900))
            for seed in (11, 12): todo.append(('monkey_%d_%d' % (p, seed), p, head + 'monkey 6000 %d\nboard monkey\nquit\n' % seed, 900))
    bad, all_ = 0, []
    with ThreadPoolExecutor(jobs) as ex:
        for f in as_completed([ex.submit(run, *t) for t in todo]):
            tag, r, secs, log = f.result()
            b = [l for l in log.split('\n') if l.startswith('BOARD|')]
            h = re.findall(r'game (\d+)/(\d+) KB \(peak (\d+)\)', log); st = re.findall(r"stack (\d+), the player's (\d+)", log)
            err = [l for l in log.split('\n') if 'FAULT' in l or 'out of memory' in l or 'no memory' in l or 'error()' in l or 'was not' in l or 'No free' in l or 'ssertion' in l or l.startswith('ISSUE|') and 'no-speech' not in l or 'let go' in l or 'HOST: bad' in l]
            ok = r == 0 and b and 'finished: ' in log and not err
            peak, stack = max([int(x[2]) for x in h] or [0]), max([int(x[0]) for x in st] or [0])
            bad += not ok
            all_.append((tag, peak, stack, log))
            print('%-12s %s %4.0f s  heap peak %d of %s KB, stack %d' % (tag, 'ok  ' if ok else 'BAD (%s)' % r, secs, peak, h[0][1] if h else '?', stack), flush=True)
            for l in err[:4]: print('      ' + l[:230], flush=True)
    print('\n%d runs, %d bad' % (len(all_), bad))
    print('most heap: ' + ', '.join('%s %d KB' % x[:2] for x in sorted(all_, key=lambda x: -x[1])[:6]))
    print('most stack: ' + ', '.join('%s %d' % (x[0], x[2]) for x in sorted(all_, key=lambda x: -x[2])[:4]))
    t = [0] * 6
    for x in all_:
        m = re.findall(r'<20 ms (\d+), <50 (\d+), <100 (\d+), <250 (\d+), <1000 (\d+), more (\d+)', x[3])
        if m: t = [i + int(j) for i, j in zip(t, m[-1])]
    print('frames (estimate) <20 ms %d, <50 %d, <100 %d, <250 %d, <1000 %d, more %d' % tuple(t))

if __name__ == '__main__': main()
