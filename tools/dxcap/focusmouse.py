#!/usr/bin/env python3
"""A mouse moved while another window has the focus, for MouseLookConsole (bugs.md WIN.62):
it waits <delay> s and for the game's window to have the focus, gives the focus to a plain X
window of focusheld.py's, puts the pointer over that window (`out`) or over the middle of
the desktop, the game's window there (`over`), and moves a uinput mouse 8 counts there and
back every 0.05 s for <secs> s, the focus left away. The console's totals stay 0 where the
game takes no move without the focus, as the original's window. `FOCUSMOVE_NOCHECK=1` skips
the wait for the focus: the game's window on Wayland, which xdotool cannot see
(`DXCAP_BACKEND=SDL3-Wayland`). /dev/uinput must be writable; xdotool gives the focus.

  focusmouse.py [<delay> [<secs> [out|over]]]   # 14 s, 4 s, out"""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import focusheld as fh

def main():
    if any(a in ('-h', '--help') for a in sys.argv[1:]):
        sys.exit(__doc__)
    delay = float(sys.argv[1]) if len(sys.argv) > 1 else 14.0
    secs = float(sys.argv[2]) if len(sys.argv) > 2 else 4.0
    where = sys.argv[3] if len(sys.argv) > 3 else 'out'
    fd = fh.device(True)
    t0 = time.time()
    def say(text):
        print('focusmouse %6.2f: %s' % (time.time() - t0, text), flush=True)
    other = None
    try:
        time.sleep(delay)
        nocheck = os.environ.get('FOCUSMOVE_NOCHECK') == '1'
        end = time.time() + 30
        while not nocheck and not fh.game_has_focus() and time.time() < end:
            time.sleep(0.25)
        if not nocheck and not fh.game_has_focus():
            say('the game has not the focus (%r): nothing moved' % fh.xdo('getactivewindow', 'getwindowname'))
            return
        other = fh.OtherWindow()
        time.sleep(1.0)
        fh.xdo('windowactivate', str(other.w))
        time.sleep(0.5)
        say('the focus away: %r' % fh.xdo('getactivewindow', 'getwindowname'))
        if where == 'out':
            target = ('190', '140')
        else:
            geometry = fh.xdo('getdisplaygeometry').split()
            target = (str(int(geometry[0]) // 2), str(int(geometry[1]) // 2)) if len(geometry) == 2 else ('1280', '720')
        for attempt in range(20):
            fh.xdo('mousemove', *target)
            time.sleep(0.25)
            if fh.xdo('getmouselocation').startswith('x:%s y:%s' % target):
                break
        time.sleep(1.0)
        say('the pointer at %s; moving' % fh.xdo('getmouselocation'))
        steps = int(secs / 0.05)
        for i in range(steps):
            fh.emit(fd, fh.EV_REL, fh.REL_X, 8 if (i // 10) % 2 == 0 else -8)
            time.sleep(0.05)
        say('moved %d steps; the pointer at %s; the focus %r' % (steps, fh.xdo('getmouselocation'), fh.xdo('getactivewindow', 'getwindowname')))
        time.sleep(2.0)
    finally:
        if other:
            time.sleep(8.0)
            other.close()
        fh.fcntl.ioctl(fd, fh.UI_DEV_DESTROY)
        os.close(fd)

if __name__ == '__main__':
    main()
