#!/usr/bin/env python3
"""A mouse that scrolls both ways at once, made by uinput (/dev/uinput, which
the user must be able to write), for MouseLookConsole (bugs.md WIN.46): it
waits <delay> s, then sends a touchpad's two-finger scroll -- REL_WHEEL and
REL_HWHEEL together in each frame, 30 frames 20 ms apart -- with no motion,
then waits 2 s and moves right 300 counts in 30 steps, so the run shows what
the scroll did to the view (it should do nothing: no turn) against what a
move does (a turn); then the device goes. The game's window must have the
focus and hold the pointer, as mouselook.py's.

  scroll2d.py [<delay>]      # 10 s by default"""
import fcntl, os, struct, sys, time

EV_SYN, EV_KEY, EV_REL = 0, 1, 2
SYN_REPORT = 0
BTN_LEFT = 0x110
REL_X, REL_Y, REL_HWHEEL, REL_WHEEL = 0, 1, 6, 8
BUS_USB = 3


def _IOC(d, t, nr, size):
    return (d << 30) | (size << 16) | (ord(t) << 8) | nr


UI_SET_EVBIT = _IOC(1, 'U', 100, 4)
UI_SET_KEYBIT = _IOC(1, 'U', 101, 4)
UI_SET_RELBIT = _IOC(1, 'U', 102, 4)
SETUP = struct.Struct('HHHH80sI')
UI_DEV_SETUP = _IOC(1, 'U', 3, SETUP.size)
UI_DEV_CREATE = _IOC(0, 'U', 1, 0)
UI_DEV_DESTROY = _IOC(0, 'U', 2, 0)
EVENT = struct.Struct('llHHi')


def emit(fd, t, code, value):
    os.write(fd, EVENT.pack(0, 0, t, code, value))


def main():
    delay = float(sys.argv[1]) if len(sys.argv) > 1 else 10.0
    fd = os.open('/dev/uinput', os.O_WRONLY | os.O_NONBLOCK)
    fcntl.ioctl(fd, UI_SET_EVBIT, EV_KEY)
    fcntl.ioctl(fd, UI_SET_KEYBIT, BTN_LEFT)
    fcntl.ioctl(fd, UI_SET_EVBIT, EV_REL)
    for rel in (REL_X, REL_Y, REL_HWHEEL, REL_WHEEL):
        fcntl.ioctl(fd, UI_SET_RELBIT, rel)
    fcntl.ioctl(fd, UI_DEV_SETUP, SETUP.pack(BUS_USB, 0x1209, 0xd0d6, 1, b'dxcap two-way scroll', 0))
    fcntl.ioctl(fd, UI_DEV_CREATE)
    try:
        time.sleep(delay)
        print('scroll2d: wheel and horizontal wheel together, 30 frames', flush=True)
        for _ in range(30):
            emit(fd, EV_REL, REL_WHEEL, 1)
            emit(fd, EV_REL, REL_HWHEEL, 1)
            emit(fd, EV_SYN, SYN_REPORT, 0)
            time.sleep(0.02)
        time.sleep(2)
        print('scroll2d: a move right, 300 counts', flush=True)
        for _ in range(30):
            emit(fd, EV_REL, REL_X, 10)
            emit(fd, EV_SYN, SYN_REPORT, 0)
            time.sleep(0.02)
    finally:
        time.sleep(0.5)
        fcntl.ioctl(fd, UI_DEV_DESTROY)
        os.close(fd)


if __name__ == '__main__':
    main()
