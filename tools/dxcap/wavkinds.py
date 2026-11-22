#!/usr/bin/env python3
"""Reads a WavKindsConsole run: each test sound's tone in the recording (bugs.md AUD.29).

    wavkinds.py <run dir>

The run's audio.wav (DXCAP_RECORD=1 on the desktop; on the Xbox 360 the port's
consolecap.sh with DXCAP_SOUND=1) is read sound by sound where each one's own onset
falls: the first rise out of the quiet after the sound before. The log's times only
name the sounds, in order -- the Xbox 360's capture runs slower than its clock, its
sounds closer together than the log has them (the port's README, DXCAP_SOUND). The
console's three beeps, 50 ms each, mark where the sounds begin: laid against the log
as sound.py lays SoundConsole's, else, where the capture's clock keeps them too close
for that, the recording's first three onsets. Run on a quiet map, the menu's, the
music off.

For each sound, from 0.2 s to 0.9 s after its onset: its tone's level, by a
Hann-windowed DFT at its frequency, and the level of all the recording holds there. A
sound decoded right is its tone, the two within a dB or so; one read as noise or
garbled holds its tone far under the rest, if at all."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sound  # noqa: E402

# Each sound's tone: Cap8Bit's second one (its first 0.06 s are 250 Hz)
TONES = {'Cap8Bit': 1000.0, 'Cap24Bit': 440.0, 'CapALaw': 660.0, 'CapMuLaw': 880.0, 'CapFloat': 550.0}
# An onset: a rise of this many dB over the quietest of the 50 ms before it,
# to this level within the 50 ms after it -- the test sounds' -8 and -12 dB,
# where a blip in a capture's silence rises from -120
RISE = 15.0
LOUD = -20.0
# The beeps taken as found when the weakest of their onsets rises this much
BEEPS_FOUND = 6.0


def next_onset(rec, strength, start):
    """The recording time of the first onset at or after start, or None."""
    for f in range(max(0, rec.frame(start)), len(strength)):
        if strength[f] >= RISE and max(rec.db(e) for e in rec.env[f:f + 10]) >= LOUD:
            return f * rec.step
    return None


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    run = sys.argv[1]
    rec = sound.Recording(os.path.join(run, 'audio.wav'))
    evts = sound.events(sound.read_log(run), 'DXWAVKINDS')
    beeps = [t for t, what in evts if what == 'beep']
    strength = sound.onsets(rec)
    after = 0.0
    offset, score = (None, None)
    if len(beeps) == 3:
        offset, score = sound.align(rec, strength, beeps, -30.0, rec.frames / rec.rate)
    if offset is not None and score >= BEEPS_FOUND:
        print('the beeps from %.3f s of the recording, laid against the log (their weakest onset %.1f dB)' % (offset + beeps[0], score))
        after = offset + beeps[-1] + 0.3
    else:
        found = []
        while len(found) < 3:
            onset = next_onset(rec, strength, found[-1] + 0.2 if found else 0.0)
            if onset is None:
                sys.exit('%s: the beeps not found, %d onsets in the recording' % (run, len(found)))
            found.append(onset)
        print('the beeps at %s s of the recording, its first three onsets' % ', '.join('%.3f' % t for t in found))
        after = found[-1] + 0.2
    for t, what in evts:
        hz = TONES.get(what)
        if hz is None:
            continue
        onset = next_onset(rec, strength, after)
        if onset is None:
            print('%-9s %5.0f Hz: no onset after %.2f s of the recording' % (what, hz, after))
            continue
        start, end = onset + 0.2, onset + 0.9
        tone = sound.tone_db(rec, start, end, hz)
        level, _ = rec.level(start, end)
        if tone is None or level is None:
            print('%-9s %5.0f Hz at %.2f s: past the recording' % (what, hz, onset))
            break
        print('%-9s %5.0f Hz at %.2f s: tone %6.1f dB, all %6.1f dB, apart %5.1f dB' % (what, hz, onset, tone, level, tone - level))
        after = onset + 0.8


if __name__ == '__main__':
    main()
