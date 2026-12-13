#!/usr/bin/env python3
"""A keyboard made by uinput (/dev/uinput, which the user must be able to
write), for KeyNamesConsole (bugs.md WIN.57): it waits <delay> s (8 by
default), then taps the keys the original passes by their Windows codes --
Henkan, Muhenkan, Hangul, Hanja, Katakana/Hiragana, the keypad's comma and
equals -- a second apart, each held 0.2 s, then the device goes. The game's
window must have the focus, as sidekeys.py's; the volume and media keys are
left out, the desktop's own.

  intlkeys.py [<delay>] [<code>,...]

<code>,... taps those of the keys alone, by their evdev codes (93,121,117:
the three whose original codes no run had read; Henkan takes an input
method's focus from the window first)."""
import fcntl, os, struct, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sidekeys  # noqa: E402

KEYS = [(92, 'Henkan'), (94, 'Muhenkan'), (122, 'Hangul'), (123, 'Hanja'), (93, 'Katakana/Hiragana'),
        (121, 'the keypad\'s comma'), (117, 'the keypad\'s equals')]

def main():
    delay = float(sys.argv[1]) if len(sys.argv) > 1 else 8.0
    keys = KEYS
    if len(sys.argv) > 2:
        only = {int(c) for c in sys.argv[2].split(',')}
        keys = [k for k in KEYS if k[0] in only]
    fd = os.open('/dev/uinput', os.O_WRONLY | os.O_NONBLOCK)
    fcntl.ioctl(fd, sidekeys.UI_SET_EVBIT, sidekeys.EV_KEY)
    for code, _ in keys:
        fcntl.ioctl(fd, sidekeys.UI_SET_KEYBIT, code)
    fcntl.ioctl(fd, sidekeys.UI_DEV_SETUP, sidekeys.SETUP.pack(sidekeys.BUS_USB, 0x1209, 0xd0d5, 1, b'dxcap international keys', 0))
    fcntl.ioctl(fd, sidekeys.UI_DEV_CREATE)
    try:
        time.sleep(delay)
        for code, name in keys:
            if not sidekeys.guard(fd, ()):
                return
            print('intlkeys: tap %s (%d)' % (name, code), flush=True)
            sidekeys.key(fd, code, True)
            time.sleep(0.2)
            sidekeys.key(fd, code, False)
            time.sleep(0.8)
    finally:
        time.sleep(0.5)
        fcntl.ioctl(fd, sidekeys.UI_DEV_DESTROY)
        os.close(fd)

if __name__ == '__main__':
    main()
