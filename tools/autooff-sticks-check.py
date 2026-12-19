#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check-autooff-sticks: a stick pushed is somebody there, for Auto Off
(src/zyperdraw.c, idle_due), on the screens that read the sticks as they
are: the stick calibration's measure and its Try It (src/stickcal_screen.c),
where no push of a stick is a button. Counting buttons alone, a player who
used only the sticks there was nobody, and the handheld powered off under
them at Auto Off's time.

The real launcher (build-native/zyperos, make native) in desk mode's dummy
window as the R36S, on the README's demonstration card with Auto Off at
AUTO_S seconds, twice from a fresh card:
  - Try It: MENU, R1 to the System tab, down to Sticks, A; both sticks
    spun round for the measure, X (no use there) pressed after each round so
    the measure is not what reaches Auto Off's time, and Try It opens.
    There, only the sticks for PLAY_TIMES times Auto Off's time: runs both ways, jumps, a walk with a
    push past the dead middle but short of the d-pad's line, the right
    stick's too. The launcher is still up on Try It, and asked for no
    power-off. Then both let go, the left one resting a little off its
    middle inside its dead middle, as a worn stick rests, and nothing
    pressed: Auto Off powers it off, at its time and not before.
  - The measure: the same with no X, each way held at least WAY_S, so the
    measure itself, sticks alone, lasts longer than Auto Off's time however
    fast the launcher answers; it ends with Try It up and no power-off
    asked.
A power-off is the launcher's own line ("power: a power-off asked of
launch.sh") and its flag in ZYPEROS_FLAG_DIR; a POWER press says "power:
POWER pressed" before it, and none may.

    python3 tools/autooff-sticks-check.py          (make check-autooff-sticks, after make native)
    python3 tools/autooff-sticks-check.py --binary PATH    another launcher's walk
"""
import argparse
import importlib.machinery
import importlib.util
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
fails = []

AUTO_S = 5
PLAY_TIMES = 2
# The measure's 48 ways (two sticks, three times round, eight ways) held this
# long each: longer than Auto Off's time in all
WAY_S = AUTO_S / 40
FULL = 1800
# The R36S's dead middle (src/device/r36s_input.h, R36S_STICK_DEAD): a push
# past it a third of the way to the end, under the d-pad's half; and a rest
# inside it, as a worn stick's
DEAD = 384
PART = DEAD + (FULL - DEAD) // 3
DRIFT = DEAD * 3 // 4
OFF_LINE = 'power: a power-off asked of launch.sh'
POWER_LINE = 'power: POWER pressed'
REACH = {'l': [1800, 1700, 1500, 1650, 1300, 1600, 1420, 1750],
         'r': [1240, 1650, 1580, 1700, 1800, 1500, 1630, 1690]}
WAYS = [(1, 0), (1, -1), (0, -1), (-1, -1), (-1, 0), (-1, 1), (0, 1), (1, 1)]


def check(ok, what):
    print(f'  {"ok  " if ok else "FAIL"} {what}')
    if not ok:
        fails.append(what)


def module(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    spec = importlib.util.spec_from_loader(name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


dw = module('deskwalk', ROOT / 'tools/deskwalk.py')


class Start:
    """One launcher on `card` as the R36S, desk mode"""

    def __init__(self, binary, desk, tmp, card, name):
        self.sock = Path(tempfile.gettempdir()) / f'zyperos-aosticks-{os.getpid()}-{name}.sock'
        if self.sock.exists():
            self.sock.unlink()
        self.flags = tmp / f'{name}-flags'
        self.flags.mkdir(exist_ok=True)
        env = desk.card_env(card, None)
        env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', ZYPEROS_DESK_FORCE='1',
                   ZYPEROS_DESK_SOCK=str(self.sock), ZYPEROS_FLAG_DIR=str(self.flags),
                   ZYPEROS_CTL_DIR=str(tmp / f'{name}-ctl'),
                   ZYPEROS_DIATOM_SOCKET=str(tmp / f'{name}-d.sock'),
                   ZYPEROS_DIATOM_PIDFILE=str(tmp / f'{name}-diatom.pid'))
        env.pop('ZYPEROS_HEADLESS', None)
        self.log = tmp / f'{name}.log'
        self.out = open(self.log, 'w')
        self.proc = subprocess.Popen([str(binary), '--device', 'r36s'], env=env,
                                     stdout=self.out, stderr=subprocess.STDOUT)
        self.walk = dw.Walk(self.sock, self.proc, self.log)

    def on(self):
        """Still up, and no power-off asked"""
        return self.proc.poll() is None and not (self.flags / 'zyperos_poweroff').exists() and \
            OFF_LINE not in self.walk.text()

    def stick(self, s, x, y):
        """Stick `s` (l or r) put at x, y, then the launcher's loop round
        twice: a pass has read it (tools/deskwalk.py's rows())"""
        try:
            dw.ask(self.sock, f'stick {s} {int(x)} {int(y)}')
        except (OSError, ValueError):
            return
        self.walk.state()
        self.walk.state()

    def hold(self, s, x, y, secs):
        """Stick `s` at x, y for `secs` seconds of the launcher's: the push
        is what is tested here, so this is a time and not an event"""
        self.stick(s, x, y)
        end = time.monotonic() + secs
        while time.monotonic() < end and self.on():
            time.sleep(0.05)

    def stop(self):
        if self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait()
        self.out.close()
        if self.sock.exists():
            self.sock.unlink()


def drew(w, line):
    return dw.until(lambda: line in w.drawn() or w.proc.poll() is not None) and line in w.drawn()


def measure(s, name, way_s, press=None):
    """MENU > System > Sticks, and both sticks measured, each way held
    `way_s` seconds and `press` (None for none) pressed after each round:
    Try It up; the seconds the measure took, from A"""
    w = s.walk
    ok = w.up() and w.step('menu', None) and dw.until(lambda: w.state().get('screen', '') != '')
    for _ in range(8):
        if w.at('System'):
            break
        w.step('r1', None)
    ok = ok and w.at('System') and w.to('down', 'Sticks', 'System', most=24)
    check(ok, f'{name}: MENU > System > Sticks')
    if not ok:
        return None
    w.press('a')
    t0 = time.monotonic()
    for side, line in (('l', 'Spin the left stick all the way round.'),
                       ('r', 'Spin the right stick all the way round.')):
        if not drew(w, line):
            check(False, f'{name}: "{line}" (still up: {s.on()})')
            return None
        for _ in range(3):
            for (dx, dy), r in zip(WAYS, REACH[side]):
                k = r / (2 ** 0.5) if dx and dy else r
                s.hold(side, dx * k, dy * k, way_s)
            if press:
                w.press(press)
        s.stick(side, 0, 0)
    up = dw.until(lambda: w.at('Try It') or not s.on()) and w.at('Try It')
    took = time.monotonic() - t0
    alone = 'with X pressed after each round' if press else 'the sticks alone'
    check(up and s.on(), f'{name}: both sticks measured, {alone}, in {took:.1f} s, and Try It up '
          f'(Auto Off at {AUTO_S} s; still up: {s.on()})')
    return took if up else None


def play(s, name):
    """Try It with the sticks alone for PLAY_TIMES times Auto Off's time"""
    w = s.walk
    t0 = time.monotonic()
    pushes = (('l', FULL, 0, 0.8), ('l', -FULL, 0, 0.8), ('l', 0, -FULL, 0.6),
              ('l', PART, 0, 1.0), ('l', -PART, 0, 1.0), ('r', 0, FULL, 0.6), ('r', -FULL, 0, 0.6))
    while time.monotonic() - t0 < PLAY_TIMES * AUTO_S and s.on():
        for side, x, y, secs in pushes:
            s.hold(side, x, y, secs)
            s.stick(side, 0, 0)
            if not s.on():
                break
    played = time.monotonic() - t0
    check(s.on() and w.at('Try It'),
          f'{name}: {played:.1f} s of play with the sticks alone ({PLAY_TIMES} x Auto Off\'s {AUTO_S} s), '
          f'still on, on Try It ({"up" if s.on() else "POWERED OFF"})')
    return s.on()


def left_alone(s, name):
    """Both sticks let go, the left resting inside its dead middle, nothing
    pressed: Auto Off at its time"""
    s.stick('r', 0, 0)
    s.stick('l', FULL, 0)
    # Taken before the let-go is sent, so the launcher reads it after: Auto
    # Off's time counts from a moment after this one
    t0 = time.monotonic()
    s.stick('l', DRIFT, -DRIFT)
    off = dw.until(lambda: not s.on())
    after = time.monotonic() - t0
    text = s.walk.text()
    check(off and OFF_LINE in text and POWER_LINE not in text,
          f'{name}: let go, a stick resting inside its dead middle: Auto Off powered it off ({after:.1f} s)')
    check(off and after >= AUTO_S, f'{name}: ...at its time, not before ({after:.1f} s, Auto Off {AUTO_S} s)')


def walk(binary, desk, tmp, base, name, slow):
    card = tmp / name
    shutil.copytree(base, card, symlinks=True)
    s = Start(binary, desk, tmp, card, name)
    try:
        if slow:
            measure(s, 'the measure', WAY_S)
        elif measure(s, 'Try It', 0, 'x') is not None and play(s, 'Try It'):
            left_alone(s, 'Try It')
    except OSError as e:
        check(False, f'{name}: the launcher answered its socket ({e})')
    finally:
        s.stop()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--binary', default=str(ROOT / 'build-native/zyperos'))
    args = ap.parse_args()
    binary = Path(args.binary)
    if not binary.is_file():
        print(f'check-autooff-sticks: {binary} missing (make native)')
        return 1
    desk = module('desk', ROOT / 'tools/desk')
    rs = module('readme_shots', ROOT / 'tools/readme-shots.py')
    tmp = Path(tempfile.mkdtemp(prefix='zyperos-aosticks-'))
    try:
        base = tmp / 'base'
        rs.demo_card(base, None, {'artwork': {}})
        desk.card_sounds(base)
        for kv in ('tour.done=1', f'autooff={AUTO_S}'):
            subprocess.run([str(binary), '--set', kv], env=desk.card_env(base, None), check=True,
                           stdout=subprocess.DEVNULL)
        print(f'as the r36s, Auto Off at {AUTO_S} s, Try It played with the sticks alone:')
        walk(binary, desk, tmp, base, 'try', False)
        print(f'as the r36s, Auto Off at {AUTO_S} s, the measure with the sticks alone:')
        walk(binary, desk, tmp, base, 'measure', True)
    finally:
        if not fails:
            shutil.rmtree(tmp, ignore_errors=True)
    if fails:
        print(f'check-autooff-sticks: {len(fails)} failed (logs in {tmp})')
        return 1
    print('ok: a stick pushed holds Auto Off on the screens that read the sticks as they are, Try It and the '
          'measure, and a stick let go, or resting inside its dead middle, lets it power the handheld off')
    return 0


if __name__ == '__main__':
    sys.exit(main())
