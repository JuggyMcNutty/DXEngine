#!/usr/bin/env python3
"""Reads a WavKindsConsole run: each test sound's tone in the recording (bugs.md AUD.29).

    wavkinds.py <run dir>

The run's audio.wav (DXCAP_RECORD=1 on the desktop; on the Xbox 360 the port's
consolecap.sh with DXCAP_SOUND=1) is laid against its log by the console's three
beeps, as sound.py lays SoundConsole's. For each sound, from 0.2 s to 0.9 s after it
starts: its tone's level, by a Hann-windowed DFT at its frequency, and the level of all
the recording holds there. A sound decoded right is its tone, the two within a dB or
so; one read as noise or garbled holds its tone far under the rest, if at all."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sound  # noqa: E402

# Each sound's tone: Cap8Bit's second one (its first 0.06 s are 250 Hz)
TONES = {'Cap8Bit': 1000.0, 'Cap24Bit': 440.0, 'CapALaw': 660.0, 'CapMuLaw': 880.0, 'CapFloat': 550.0}


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    run = sys.argv[1]
    rec = sound.Recording(os.path.join(run, 'audio.wav'))
    evts = sound.events(sound.read_log(run), 'DXWAVKINDS')
    beeps = [t for t, what in evts if what == 'beep']
    if len(beeps) != 3:
        sys.exit('%s: %d beeps logged, not 3' % (run, len(beeps)))
    offset, score = sound.align(rec, sound.onsets(rec), beeps, -30.0, rec.frames / rec.rate)
    if offset is None:
        sys.exit('%s: the beeps not found in the recording' % run)
    print('the console\'s time 0 at %.3f s of the recording (the beeps\' weakest onset %.1f dB)' % (offset, score))
    for t, what in evts:
        hz = TONES.get(what)
        if hz is None:
            continue
        start, end = offset + t + 0.2, offset + t + 0.9
        tone = sound.tone_db(rec, start, end, hz)
        level, _ = rec.level(start, end)
        if tone is None or level is None:
            print('%-9s %5.0f Hz: past the recording' % (what, hz))
            continue
        print('%-9s %5.0f Hz: tone %6.1f dB, all %6.1f dB, apart %5.1f dB' % (what, hz, tone, level, tone - level))


if __name__ == '__main__':
    main()
