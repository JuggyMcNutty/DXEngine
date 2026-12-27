#!/usr/bin/env python3
"""devicechain.sh's helpers.

  devicechain.py settings <from.json> <to.json> <type> <true|false>
      a Settings.json of <from>'s with that render device named, a CPU driver
      asked for (CPUDriver) or not
  devicechain.py lit <shot.bmp>...
      exit 1 if a shot is nearly black (its mean under 1 % of white) or holds
      no picture
"""
import json
import struct
import sys


def settings(src, out, kind, cpu):
    with open(src) as f:
        d = json.load(f)
    d['RenderDevice']['Type'] = kind
    if cpu == 'true':
        d['RenderDevice']['CPUDriver'] = True
    else:
        d['RenderDevice'].pop('CPUDriver', None)
    with open(out, 'w') as f:
        json.dump(d, f, indent=2)


def lit(paths):
    if not paths:
        return False
    for path in paths:
        with open(path, 'rb') as f:
            data = f.read()
        if len(data) < 14 or data[:2] != b'BM':
            return False
        pixels = data[struct.unpack_from('<I', data, 10)[0]:]
        if not pixels or sum(pixels) / len(pixels) < 0.01 * 255:
            return False
    return True


def main(argv):
    if len(argv) == 6 and argv[1] == 'settings':
        settings(*argv[2:])
        return 0
    if len(argv) >= 2 and argv[1] == 'lit':
        return 0 if lit(argv[2:]) else 1
    sys.stderr.write(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv))
