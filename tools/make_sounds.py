#!/usr/bin/env python3
"""Synthesizes the game's sound effects and its music.

    python3 tools/make_sounds.py           # only the missing ones
    python3 tools/make_sounds.py --force   # all of them, overwriting
    python3 tools/make_sounds.py --only ui_click game_jump   # just these, overwriting

Needs NumPy (pip install numpy). Files go under assets/sounds/ (see the
readme's "Sounds" section), as 16-bit mono WAV:

    sfx/<name>.wav       one short effect per game event (see SOUNDS),
                         44.1 kHz
    music/<name>.wav     the tracks (see MUSIC: four calm ones), 32 kHz, each written to loop seamlessly:
                         its echo tail is folded back onto its start

Without --force (or --only, which names what to overwrite), files that
already exist are left alone, so real audio is never overwritten. The game plays every file it lists in src/audio/sounds.h
(tests/test_sounds.cpp checks the two agree), so a new sound goes there too. Everything is made from scratch here, with nothing
sampled: pulse, saw and triangle oscillators, noise, pitch sweeps, filters,
bit crushing and echoes. The style follows the sprites': cold, hard and
retro, so effects are short, dry and mechanical (clicks of relays, thumps of
heavy plating, servo whines, chip-style beeps) rather than anything lush. The noise is seeded per sound, so a
run always writes the same files.
"""

import argparse
import math
import os
import sys
import wave
import zlib

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

SR = 44100          # sample rate of the effects
MUSIC_SR = 32000    # and of the music (a little duller, and smaller)
LOUDNESS = -13.0    # effects are leveled to this loudness (dBFS, the RMS of
                    # their loudest 30 ms), each offset by LEVELS below,
PEAK = 0.89         # and never peak above this (about -1 dBFS)

_rate = SR          # the rate the helpers below build at (main() switches it)
_rng = np.random.default_rng(0)


# ---------------------------------------------------------------------------
# Building blocks. Signals are float64 arrays in [-1, 1] at _rate.

def n_of(dur):
    return max(1, int(round(dur * _rate)))


def ramp(a, b, dur, curve="exp"):
    """A per-sample value going from a to b: an exponential glide (for pitch
    and cutoff) or a straight line."""
    n = n_of(dur)
    if curve == "exp" and a > 0 and b > 0:
        return a * (b / a) ** np.linspace(0.0, 1.0, n)
    return np.linspace(a, b, n)


def _freq(freq, dur):
    if np.isscalar(freq):
        return np.full(n_of(dur), float(freq))
    return np.asarray(freq, dtype=float)


def phase(freq, dur):
    """Phase in cycles (0..1 wraps) for a constant or per-sample frequency."""
    f = _freq(freq, dur)
    return np.cumsum(f) / _rate


def sine(freq, dur):
    return np.sin(2 * np.pi * phase(freq, dur))


def square(freq, dur, duty=0.5):
    """Pulse wave; duty may be per-sample (pulse-width sweeps)."""
    p = phase(freq, dur) % 1.0
    return np.where(p < duty, 1.0, -1.0)


def saw(freq, dur):
    p = phase(freq, dur) % 1.0
    return 2.0 * p - 1.0


def tri(freq, dur):
    p = phase(freq, dur) % 1.0
    return 4.0 * np.abs(p - 0.5) - 1.0


def noise(dur):
    return _rng.uniform(-1.0, 1.0, n_of(dur))


def stepped_noise(dur, hz):
    """Noise held for 1/hz seconds per value: the gritty 'chip' noise of old
    sound hardware (low hz rumbles, high hz hisses)."""
    n = n_of(dur)
    hold = max(1, int(_rate / hz))
    vals = _rng.uniform(-1.0, 1.0, n // hold + 2)
    return np.repeat(vals, hold)[:n]


def env(dur, attack=0.002, decay=None, curve=4.0):
    """Short attack, then an exponential decay to silence over the rest
    (or over `decay` seconds, silence after)."""
    n = n_of(dur)
    t = np.arange(n) / _rate
    a = np.clip(t / max(attack, 1e-6), 0, 1)
    d = (dur - attack) if decay is None else decay
    k = np.clip((t - attack) / max(d, 1e-6), 0, 1)
    return a * np.exp(-curve * k) * (1 - k)


def adsr(dur, a, d, s, r):
    """Attack/decay/sustain/release, with the release at the end of dur."""
    n = n_of(dur)
    t = np.arange(n) / _rate
    out = np.full(n, s)
    out = np.where(t < a + d, 1.0 - (1.0 - s) * np.clip((t - a) / max(d, 1e-6), 0, 1), out)
    out = np.where(t < a, t / max(a, 1e-6), out)
    rel_start = dur - r
    out = np.where(t > rel_start, out * np.clip((dur - t) / max(r, 1e-6), 0, 1), out)
    return out


def lowpass(x, cutoff, res=0.0):
    """State-variable low-pass, cutoff (Hz) constant or per-sample; res 0..0.95
    adds a resonant peak (the 'zap' in sweeps)."""
    n = len(x)
    c = np.broadcast_to(np.asarray(cutoff, dtype=float), (n,)) if np.ndim(cutoff) == 0 else cutoff[:n]
    f = 2.0 * np.sin(np.pi * np.clip(c, 10, _rate / 6) / _rate)
    q = 1.0 - min(max(res, 0.0), 0.95)
    lo = band = 0.0
    out = np.empty(n)
    xs = x.tolist()
    fs = f.tolist()
    for i in range(n):
        fi = fs[i]
        lo += fi * band
        hi = xs[i] - lo - q * band
        band += fi * hi
        out[i] = lo
    return out


def highpass(x, cutoff):
    """One-pole high-pass: strips rumble, thins noise into hiss."""
    a = math.exp(-2 * math.pi * cutoff / _rate)
    out = np.empty(len(x))
    prev_x = prev_y = 0.0
    for i, v in enumerate(x.tolist()):
        prev_y = a * (prev_y + v - prev_x)
        prev_x = v
        out[i] = prev_y
    return out


def crush(x, bits=6, hold=1):
    """Bit crushing (fewer levels) and sample holding (a lower sample rate):
    the hard digital edge of the whole set."""
    if hold > 1:
        x = np.repeat(x[::hold], hold)[: len(x)]
    levels = 2 ** (bits - 1)
    return np.round(x * levels) / levels


def drive(x, amount=2.0):
    """Soft saturation, for weight."""
    return np.tanh(x * amount) / np.tanh(amount)


def echo(x, time, feedback=0.35, mix=0.3, repeats=6, damp=0.6):
    """A dry-ish slap or ping-pong-less delay, each repeat duller. Returns a
    longer signal so the repeats ring out."""
    d = n_of(time)
    out = np.concatenate([x, np.zeros(d * repeats)])
    tap = x
    for k in range(1, repeats + 1):
        tap = tap * feedback
        tap = 0.5 * tap + 0.5 * np.concatenate([[0.0], tap[:-1]]) if damp else tap
        out[k * d : k * d + len(tap)] += tap * (mix / feedback)
    return out


def silence(dur):
    return np.zeros(n_of(dur))


def seq(*parts):
    """Plays signals one after another."""
    return np.concatenate(parts)


def mix(*parts, at=None):
    """Sums signals, each starting at the matching time in `at` (seconds)."""
    at = at or [0.0] * len(parts)
    starts = [n_of(t) if t > 0 else 0 for t in at]
    n = max(s + len(p) for s, p in zip(starts, parts))
    out = np.zeros(n)
    for s, p in zip(starts, parts):
        out[s : s + len(p)] += p
    return out


def fit(x, n):
    return x[:n] if len(x) >= n else np.concatenate([x, np.zeros(n - len(x))])


def note(name):
    """'A4' / 'C#3' / 'Eb2' -> Hz."""
    names = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
    semis = names[name[0]]
    rest = name[1:]
    if rest[0] == "#":
        semis += 1
        rest = rest[1:]
    elif rest[0] == "b":
        semis -= 1
        rest = rest[1:]
    midi = 12 * (int(rest) + 1) + semis
    return 440.0 * 2 ** ((midi - 69) / 12)


def loudness(x):
    """RMS of the loudest 30 ms, in dBFS: how loud a short effect sounds,
    near enough, whether it is a click or a long rumble."""
    w = max(1, n_of(0.03))
    sq = np.concatenate([[0.0], np.cumsum(x * x)])
    if len(x) <= w:
        return 10 * np.log10(sq[-1] / w + 1e-12)
    return 10 * np.log10(np.max(sq[w:] - sq[:-w]) / w + 1e-12)


def finish(x, level=0.0):
    """Clears DC, fades the very ends (no clicks), trims trailing silence and
    levels it to LOUDNESS + level dB, short of PEAK."""
    x = x - np.mean(x)
    nz = np.nonzero(np.abs(x) > 1e-4)[0]
    if len(nz):
        x = x[: nz[-1] + 1]
    fade = min(len(x) // 2, n_of(0.004))
    if fade > 0:
        x[-fade:] *= np.linspace(1, 0, fade)
        x[: min(fade, n_of(0.0008))] *= np.linspace(0, 1, min(fade, n_of(0.0008)))
    m = np.max(np.abs(x))
    if m == 0:
        return x
    gain = min(10 ** ((LOUDNESS + level - loudness(x)) / 20), PEAK / m)
    return x * gain


# ---------------------------------------------------------------------------
# Recurring pieces.

def relay_click(pitch=1.0, dur=0.025):
    """The tick of a hard relay: a click of filtered noise over a tiny ping."""
    body = square(1800 * pitch, dur, 0.25) * env(dur, 0.0005, curve=9)
    snap = highpass(noise(dur), 2500) * env(dur, 0.0002, decay=0.006, curve=6)
    return 0.45 * body + 0.8 * snap


def thump(freq=90, dur=0.18, drop=0.45):
    """A heavy plate settling: a pitch-dropping sine with a noisy knock."""
    body = sine(ramp(freq, freq * drop, dur), dur) * env(dur, 0.001, curve=5)
    knock = lowpass(noise(dur), 900) * env(dur, 0.0005, decay=0.04, curve=5)
    return drive(1.1 * body + 1.4 * knock, 2.0)


def beep(freq, dur, duty=0.25, bits=6):
    return crush(square(freq, dur, duty) * adsr(dur, 0.002, 0.02, 0.7, 0.02), bits)


def zap(f0, f1, dur, duty=0.5, res=0.6, cutoff=6000, curve=5):
    """A chip-style laser: a pulse diving in pitch, through a resonant filter
    that dives with it."""
    tone = square(ramp(f0, f1, dur), dur, duty)
    cut = ramp(cutoff, cutoff * 0.15, dur)
    return lowpass(tone, cut, res) * env(dur, 0.001, curve=curve)


def burst(dur, cutoff=3000, hz=8000, curve=5, attack=0.001):
    """A short blast of chip noise, low-passed."""
    return lowpass(stepped_noise(dur, hz), cutoff) * env(dur, attack, curve=curve)


# ---------------------------------------------------------------------------
# The effects. Each is (description, function); the name is the file name.

# -- UI ---------------------------------------------------------------------

def ui_click():
    return relay_click()


def ui_toggle_on():
    return seq(relay_click(0.9), silence(0.03), beep(1320, 0.05))


def ui_toggle_off():
    return seq(relay_click(0.9), silence(0.03), beep(660, 0.05))


def ui_tab_switch():
    swish = lowpass(highpass(noise(0.07), 1200), ramp(1500, 5500, 0.07)) * env(0.07, 0.02, curve=4)
    return mix(0.6 * swish, relay_click(1.2), at=[0, 0.045])


def ui_panel_open():
    """A servo sliding a shutter open: a rising whine, then a latch."""
    d = 0.16
    whine = lowpass(saw(ramp(180, 420, d), d), 1600) * adsr(d, 0.01, 0.05, 0.7, 0.04)
    return mix(0.5 * whine, relay_click(1.1), at=[0, d - 0.01])


def ui_panel_close():
    d = 0.14
    whine = lowpass(saw(ramp(420, 170, d), d), 1500) * adsr(d, 0.01, 0.05, 0.7, 0.04)
    return mix(0.5 * whine, relay_click(0.8), at=[0, d - 0.01])


def ui_confirm():
    return crush(seq(beep(880, 0.06), beep(1320, 0.11)), 5)


def ui_error():
    """Denied: a low, buzzing double blip."""
    blip = lambda: lowpass(square(110, 0.09, 0.3) + 0.5 * saw(113, 0.09), 1800) * adsr(0.09, 0.002, 0.02, 0.8, 0.02)
    return crush(drive(seq(blip(), silence(0.04), blip()), 2.5), 5)


def ui_type():
    """One keystroke in a text field (renaming a ship)."""
    return 0.5 * relay_click(2.1, 0.015)


# -- Building -----------------------------------------------------------------

def build_place():
    """A plate bolted onto the hull: a thump, then the clank of a bolt."""
    clank = lowpass(square(ramp(620, 540, 0.06), 0.06, 0.35) + 0.6 * square(931, 0.06, 0.2), 4000) * env(0.06, 0.0005, curve=6)
    return mix(thump(95, 0.2), 0.45 * clank, at=[0, 0.035])


def build_place_belt():
    """Belts go down by the dozen, so lighter: a tap and a short ratchet."""
    tap = thump(160, 0.08, 0.6)
    ratchet = seq(*[relay_click(0.6 + 0.1 * i, 0.012) for i in range(3)])
    return mix(0.8 * tap, 0.35 * ratchet, at=[0, 0.02])


def build_remove():
    """Whisked back into the bridge: a quick, soft swish of noise sweeping
    up and away, with a faint tick at its start. Right-dragging removes a
    row of buildings, so it stays small."""
    d = 0.09
    swish = lowpass(highpass(noise(d), 900), ramp(1200, 7000, d), 0.3) * adsr(d, 0.025, 0.02, 0.6, 0.05)
    return mix(swish, 0.25 * relay_click(1.4, 0.01))


def build_rotate():
    """A detent clicking round."""
    return seq(relay_click(0.7, 0.02), silence(0.025), relay_click(1.05, 0.02))


def build_invalid():
    """Can't build there: a flat buzz, shorter than ui_error."""
    d = 0.12
    buzz = lowpass(square(98, d, 0.5) * (0.6 + 0.4 * square(30, d)), 1300) * adsr(d, 0.002, 0.02, 0.9, 0.03)
    return crush(drive(buzz, 3), 4)


def build_blueprint_place():
    """A whole blueprint stamped down: a quick ripple of clanks over a thump."""
    clanks = mix(*[0.5 * relay_click(0.5 + 0.12 * i, 0.03) for i in range(6)], at=[0.025 * i for i in range(6)])
    return mix(thump(80, 0.32, 0.4), clanks, beep(1760, 0.07, 0.125), at=[0, 0.02, 0.18])


# -- Game events --------------------------------------------------------------

def game_craft_queued():
    """A hand-craft added to the bridge's queue: a soft, short blip, quieter
    than a confirm (it's clicked often, five at a time with Shift)."""
    d = 0.045
    blip = tri(ramp(1400, 1900, d), d) * env(d, 0.002, curve=5)
    return mix(crush(blip, 6), 0.3 * relay_click(1.2, 0.01))


def game_delivery_complete():
    """A fanfare, kept cold: a rising arpeggio of a minor ninth chord through
    a slap echo."""
    notes = ["A4", "C5", "E5", "B5", "E6"]
    d = 0.09
    arp = seq(*[crush(square(note(n), d, 0.25) * adsr(d, 0.002, 0.02, 0.6, 0.03), 5) for n in notes])
    tail = crush(lowpass(square(note("A5"), 0.5, 0.125) + 0.5 * square(note("E6") * 1.003, 0.5, 0.25), 3000) * env(0.5, 0.004, curve=3), 5)
    return echo(seq(arp, 0.8 * tail), 0.11, feedback=0.4, mix=0.35, repeats=4)


def game_cargo_launch():
    """A pod fired from the bridge: a pneumatic thunk and a hiss dropping away."""
    d = 0.45
    hiss = lowpass(highpass(noise(d), 600), ramp(6000, 600, d)) * env(d, 0.005, curve=4)
    return mix(thump(130, 0.12, 0.5), 0.6 * hiss, at=[0, 0.02])


def game_cargo_land():
    """A pod docking: reverse hiss, then a clamp."""
    d = 0.3
    hiss = lowpass(highpass(noise(d), 600), ramp(700, 5000, d)) * adsr(d, 0.25, 0.01, 1.0, 0.03)
    return mix(0.45 * hiss, thump(110, 0.15), relay_click(0.8), at=[0, d - 0.01, d + 0.04])


def game_ship_built():
    """A new hull rolls off: deep clangs, then a power-up rising to a chord."""
    d = 0.7
    up = lowpass(saw(ramp(55, 220, d), d) + saw(ramp(55.4, 221, d), d), ramp(300, 3000, d), 0.5) * adsr(d, 0.05, 0.1, 0.8, 0.1)
    chord = sum(square(note(n), 0.6, 0.25) for n in ("A3", "E4", "B4")) / 3
    chord = crush(lowpass(chord, 2500) * env(0.6, 0.004, curve=3), 6)
    return mix(thump(70, 0.3, 0.4), thump(60, 0.35, 0.4), 0.5 * up, 0.6 * chord, at=[0, 0.18, 0.3, 0.95])


def game_ship_switch():
    """Switching the ship on screen: a short descending scan blip."""
    return seq(beep(1568, 0.025, 0.125), beep(1175, 0.025, 0.125), beep(784, 0.04, 0.125))


def game_thrusters_charged():
    """Every ion thruster full: a rising hum that settles on a steady tone."""
    d = 0.5
    hum = lowpass(saw(ramp(80, 160, d), d) * 0.6 + square(ramp(160, 320, d), d, 0.3) * 0.4, ramp(400, 2200, d), 0.4)
    hum *= adsr(d, 0.05, 0.1, 0.9, 0.08)
    return mix(0.7 * hum, beep(note("E6"), 0.12, 0.125), at=[0, d - 0.06])


def game_jump():
    """The jump: a charge whining up, a hard cut, a crack and a long falling
    swoosh."""
    c = 1.2
    charge = lowpass(saw(ramp(60, 1400, c), c) + square(ramp(60.5, 1410, c), c, 0.3), ramp(300, 6000, c), 0.6)
    charge *= np.linspace(0.2, 1.0, n_of(c)) ** 2
    d = 1.4
    swoosh = lowpass(noise(d), ramp(8000, 120, d)) * env(d, 0.002, curve=3)
    drop = sine(ramp(220, 30, d), d) * env(d, 0.002, curve=3)
    crack = highpass(noise(0.05), 2000) * env(0.05, 0.0003, curve=5)
    out = mix(0.5 * charge, 0.9 * swoosh, 1.0 * drop, 0.8 * crack, at=[0, c, c, c])
    return crush(drive(out, 1.8), 8)


def game_map_open():
    """The star map coming up: a bit-crushed scan sweep."""
    d = 0.35
    sweep = square(ramp(300, 2400, d), d, ramp(0.1, 0.5, d, "lin"))
    return crush(lowpass(sweep, 4000) * adsr(d, 0.005, 0.1, 0.5, 0.1), 4, 2)


SOUNDS = {
    # UI
    "ui_click": ui_click,
    "ui_toggle_on": ui_toggle_on,
    "ui_toggle_off": ui_toggle_off,
    "ui_tab_switch": ui_tab_switch,
    "ui_panel_open": ui_panel_open,
    "ui_panel_close": ui_panel_close,
    "ui_confirm": ui_confirm,
    "ui_error": ui_error,
    "ui_type": ui_type,
    # Building
    "build_place": build_place,
    "build_place_belt": build_place_belt,
    "build_remove": build_remove,
    "build_rotate": build_rotate,
    "build_invalid": build_invalid,
    "build_blueprint_place": build_blueprint_place,
    # Game events
    "game_craft_queued": game_craft_queued,
    "game_delivery_complete": game_delivery_complete,
    "game_cargo_launch": game_cargo_launch,
    "game_cargo_land": game_cargo_land,
    "game_ship_built": game_ship_built,
    "game_ship_switch": game_ship_switch,
    "game_thrusters_charged": game_thrusters_charged,
    "game_jump": game_jump,
    "game_map_open": game_map_open,
}

# Loudness offsets in dB: quieter for what's heard constantly (UI, belts),
# louder for the big moments.
LEVELS = {
    "ui_type": -10, "ui_click": -5, "ui_tab_switch": -4,
    "ui_toggle_on": -4, "ui_toggle_off": -4, "ui_panel_open": -4, "ui_panel_close": -4,
    "build_place_belt": -4, "build_rotate": -5, "build_remove": -9, "build_invalid": -3,
    "game_ship_switch": -4, "game_craft_queued": -11,
    "game_jump": 2, "game_delivery_complete": 1,
}


# ---------------------------------------------------------------------------
# The music: loops, each played a few times through as one song (the game
# shuffles them, see src/audio/sounds.h), all calm.
#
#   cold_orbit   calm: A minor, 96 bpm, 16 bars, calm and cold
#   ice_drift    calm: E minor, 84 bpm, 16 bars, chiming and sparse
#   deep_core    calm: D Dorian, 104 bpm, 16 bars, plucked and busy
#   far_beacon   calm: C minor, 88 bpm, 16 bars, lonely, a pinging beacon
#
# Each is built over its length plus a tail, and the echoes ringing past the
# end are folded back onto its start, so it loops without a seam.


def place(track, sig, t):
    """Adds `sig` into `track` starting at `t` seconds (cut off at its end)."""
    s = n_of(t)
    e = min(len(track), s + len(sig))
    track[s:e] += sig[: e - s]


def place_melody(track, pattern, t0, step, voice):
    """Plays `pattern` (note names, "-" holding the last note, "." resting,
    "|" between bars, one step each) into `track` from `t0`, `step` seconds
    a step, each note made by voice(freq, dur)."""
    steps = pattern.replace("|", " ").split()
    k = 0
    while k < len(steps):
        if steps[k] in ("-", "."):
            k += 1
            continue
        length = 1
        while k + length < len(steps) and steps[k + length] == "-":
            length += 1
        place(track, voice(note(steps[k]), length * step * 0.95), t0 + k * step)
        k += length


def fold_loop(out, total, peak=0.6):
    """`out` (longer than `total` seconds) with everything past the loop
    point added back onto its start, normalized to `peak` (under the
    effects)."""
    loop = n_of(total)
    looped = out[:loop].copy()
    looped[: len(out) - loop] += out[loop:]
    looped -= np.mean(looped)
    return looped * (peak / np.max(np.abs(looped)))


def pad_voice(freq, dur):
    """Two detuned saws, dark and slow, with a slow cutoff wobble."""
    v = saw(freq * 0.997, dur) + saw(freq * 1.003, dur) + 0.5 * square(freq / 2, dur, 0.5)
    cut = 900 + 500 * np.sin(np.linspace(0, np.pi, n_of(dur)))
    return lowpass(v, cut, 0.2) * adsr(dur, 0.6, 0.4, 0.7, 0.8)


def bass_note(freq, dur, bite=1400):
    v = square(freq, dur, 0.35) + 0.6 * saw(freq * 2, dur)
    cut = 180 + bite * env(dur, 0.002, curve=5)
    return drive(lowpass(v, cut, 0.6) * adsr(dur, 0.003, 0.08, 0.7, 0.03), 1.5)


def arp_note(freq, dur):
    return crush(square(freq, dur, 0.125) * env(dur, 0.001, curve=6), 5)


def lead_note(freq, dur):
    vib = 1 + 0.004 * np.sin(2 * np.pi * phase(5.5, dur)) * np.clip(np.linspace(-0.5, 1.5, n_of(dur)), 0, 1)
    v = square(freq * vib, dur, 0.25) + 0.5 * tri(freq * vib, dur)
    return crush(lowpass(v, 3200) * adsr(dur, 0.005, 0.1, 0.6, 0.06), 6)


def kick():
    d = 0.3
    f = fit(ramp(140, 42, 0.12), n_of(d))
    f[n_of(0.12):] = 42
    body = sine(f, d) * env(d, 0.001, curve=5)
    click = lowpass(noise(d), 600) * env(d, 0.0005, decay=0.02, curve=4)
    return drive(body + 0.3 * click, 2.5)


def hat(open_=False):
    d = 0.12 if open_ else 0.035
    return crush(highpass(stepped_noise(d, 16000), 6000) * env(d, 0.0005, curve=5), 4)


def snare():
    d = 0.18
    tone = tri(ramp(220, 160, d), d) * env(d, 0.001, curve=7)
    hiss = lowpass(highpass(stepped_noise(d, 11000), 1500), 6000) * env(d, 0.001, curve=5)
    return crush(0.5 * tone + hiss, 5)


def tom(freq):
    d = 0.25
    return drive(sine(ramp(freq, freq * 0.55, d), d) * env(d, 0.001, curve=5), 1.8)


# -- Cold Orbit -----------------------------------------------------------------
#
# Two eight-bar halves over the same chords (i VI III VII / i VI iv V): the
# first is bass, pad and a ticking arpeggio; the second adds a sparse pulse
# lead and a little more drum. The last bar's E major turns back into the
# first bar's A minor.

COLD_BEAT = 60.0 / 96
COLD_BAR = 4 * COLD_BEAT
COLD_CHORDS = [  # one per bar: (bass root, pad voicing)
    ("A1", ["A3", "C4", "E4", "B4"]),
    ("F1", ["F3", "A3", "C4", "E4"]),
    ("C2", ["G3", "C4", "E4", "B4"]),
    ("G1", ["G3", "B3", "D4", "A4"]),
    ("A1", ["A3", "C4", "E4", "B4"]),
    ("F1", ["F3", "A3", "C4", "E4"]),
    ("D2", ["F3", "A3", "D4", "E4"]),
    ("E1", ["G#3", "B3", "E4", "F#4"]),
]
# Lead for bars 9-16, in eighth notes.
COLD_LEAD = (
    "E5 - - - . . B4 C5 | D5 - C5 - B4 - . . | C5 - - - . . A4 C5 | E5 - - - - - . . | "
    "E5 - - - . . B4 C5 | D5 - E5 - A5 - . . | F5 - - - E5 - D5 - | B4 - - - G#4 - . ."
)


def music_cold_orbit():
    beat, bar = COLD_BEAT, COLD_BAR
    total = 2 * len(COLD_CHORDS) * bar
    n = n_of(total + 4.0)
    bass, pad, arp, lead, drums = (np.zeros(n) for _ in range(5))
    eighth = beat / 2
    sixteenth = beat / 4

    for i, (root, voicing) in enumerate(COLD_CHORDS * 2):
        t0 = i * bar
        second_half = i >= len(COLD_CHORDS)
        # Pad: the whole bar, re-struck each chord, overlapping the next.
        for nm in voicing:
            place(pad, pad_voice(note(nm), bar + 0.5), t0)
        # Bass: driving eighths, root and its octave, a fifth near the end.
        r = note(root)
        for k, f in enumerate([r, r, r * 2, r, r, r * 2, r * 1.5, r * 2]):
            place(bass, bass_note(f, eighth * 0.85), t0 + k * eighth)
        # Arpeggio: sixteenths up and down the voicing, an octave up, from bar 3.
        if i >= 2:
            tones = [note(nm) * 2 for nm in voicing]
            order = tones + tones[-2:0:-1]
            for k in range(16):
                place(arp, arp_note(order[k % len(order)], sixteenth * 0.9), t0 + k * sixteenth)
        # Drums: kick on 1 and 3 throughout; hats from bar 5; snare in the
        # second half, with an open hat lifting every second bar.
        place(drums, kick(), t0)
        place(drums, 0.8 * kick(), t0 + 2 * beat)
        if i >= 4:
            for k in range(8):
                place(drums, (0.5 if k % 2 else 0.8) * hat(), t0 + k * eighth)
        if second_half:
            place(drums, 0.7 * snare(), t0 + beat)
            place(drums, 0.7 * snare(), t0 + 3 * beat)
            if i % 2 == 1:
                place(drums, 0.5 * hat(True), t0 + 3.5 * beat)
                place(drums, 0.5 * kick(), t0 + 3.5 * beat)
    place_melody(lead, COLD_LEAD, len(COLD_CHORDS) * bar, eighth, lead_note)

    arp = echo(arp, 3 * sixteenth, feedback=0.4, mix=0.35, repeats=5)[:n]
    lead = echo(lead, 3 * eighth, feedback=0.35, mix=0.35, repeats=5)[:n]
    pad = echo(pad, 2 * beat, feedback=0.3, mix=0.25, repeats=3)[:n]
    out = 0.38 * bass + 0.16 * pad + 0.10 * arp + 0.17 * lead + 0.42 * drums
    return fold_loop(np.tanh(out * 1.4) / np.tanh(1.4), total)


# -- More voices, for the tracks below ------------------------------------------

def bell_note(freq, dur):
    """A cold metallic chime: a sine with two inharmonic partials, ringing
    down (at least 0.6 s, whatever the note's length)."""
    d = max(dur, 0.6)
    v = (sine(freq, d) + 0.35 * sine(freq * 2.76, d) * env(d, 0.001, curve=9)
         + 0.18 * sine(freq * 5.4, d) * env(d, 0.001, curve=14))
    return crush(v * env(d, 0.002, curve=5), 7)


def pluck_note(freq, dur):
    """A plucked saw: the filter snaps open and closes again."""
    v = saw(freq, dur) + 0.5 * square(freq * 1.005, dur, 0.3)
    return crush(lowpass(v, 300 + 3500 * env(dur, 0.001, curve=6), 0.4) * env(dur, 0.001, curve=4), 6)


def soft_lead(freq, dur):
    """A hollow triangle-and-pulse voice with a slow vibrato, for the calm
    tracks."""
    vib = 1 + 0.005 * np.sin(2 * np.pi * phase(4.5, dur)) * np.clip(np.linspace(-1, 1.5, n_of(dur)), 0, 1)
    v = tri(freq * vib, dur) + 0.3 * square(freq * vib, dur, 0.5)
    return crush(lowpass(v, 2400) * adsr(dur, 0.03, 0.15, 0.7, 0.12), 6)


def drone_bass(freq, dur):
    """A held bass: round, with a little pulse edge."""
    v = tri(freq, dur) + 0.4 * square(freq, dur, 0.5)
    return lowpass(v, 420, 0.3) * adsr(dur, 0.05, 0.2, 0.8, 0.2)


def beacon_ping(freq):
    """A navigation beacon: a thin pulse blip."""
    d = 0.16
    return crush(square(freq, d, 0.125) * env(d, 0.001, curve=7), 5)


def stab(freqs, dur):
    """A chord hit: bright saws, gone quickly."""
    v = sum(saw(f * 0.998, dur) + saw(f * 1.002, dur) for f in freqs) / len(freqs)
    return crush(lowpass(v, 2600, 0.3) * env(dur, 0.002, curve=5), 6)


def power_lead(freq, dur):
    """A brassy lead: a pulse doubled an octave down, swelling into its
    vibrato and driven."""
    vib = 1 + 0.006 * np.sin(2 * np.pi * phase(6.0, dur)) * np.clip(np.linspace(-0.3, 1.5, n_of(dur)), 0, 1)
    v = square(freq * vib, dur, 0.4) + 0.6 * square(freq * vib / 2 * 1.003, dur, 0.25)
    return crush(drive(lowpass(v, 2800, 0.2), 1.6) * adsr(dur, 0.02, 0.1, 0.75, 0.05), 5)


def song(bpm, chords, bar_fn, lead, lead_voice, tail=4.0):
    """The shared frame of the tracks below: `chords` (one per bar) played
    twice, `bar_fn(layers, i, t0, root, voicing, second_half)` adding each
    bar's parts into the layers (bass, pad, arp, lead, drums), `lead` (eighth
    notes) over the second half. Returns the layers, the beat's length, the
    samples to build over and the loop's length (see finish_song)."""
    beat = 60.0 / bpm
    bar = 4 * beat
    total = 2 * len(chords) * bar
    n = n_of(total + tail)
    layers = {k: np.zeros(n) for k in ("bass", "pad", "arp", "lead", "drums")}
    for i, (root, voicing) in enumerate(chords * 2):
        bar_fn(layers, i, i * bar, note(root), voicing, i >= len(chords))
    if lead:
        place_melody(layers["lead"], lead, len(chords) * bar, beat / 2, lead_voice)
    return layers, beat, n, total


def finish_song(layers, beat, n, total, echoes, mix_levels, heat, peak=0.6):
    """Each layer's echo (by `echoes`: layer -> (time in beats, feedback,
    mix, repeats)), the mix by `mix_levels`, a tanh saturation of `heat`, and
    the loop folded."""
    for k, (time, fb, wet, reps) in echoes.items():
        layers[k] = echo(layers[k], time * beat, feedback=fb, mix=wet, repeats=reps)[:n]
    out = sum(mix_levels[k] * layers[k] for k in mix_levels)
    return fold_loop(np.tanh(out * heat) / np.tanh(heat), total, peak)


# -- Ice Drift (calm) -------------------------------------------------------------
#
# The quietest: E minor at 84 bpm, a chiming bell arpeggio over a held bass
# and the pad, no drums at first, then a soft kick and off-beat hats under a
# slow triangle lead. The last bar's B7 turns back to E minor.

ICE_CHORDS = [
    ("E2", ["E3", "G3", "B3", "F#4"]),
    ("C2", ["C3", "E3", "G3", "B3"]),
    ("G1", ["G3", "B3", "D4", "F#4"]),
    ("D2", ["D3", "F#3", "A3", "E4"]),
    ("A1", ["A3", "C4", "E4", "G4"]),
    ("E2", ["G3", "B3", "E4", "F#4"]),
    ("C2", ["C3", "G3", "B3", "E4"]),
    ("B1", ["B2", "D#3", "F#3", "A3"]),
]
ICE_LEAD = (
    "B4 - - - - - E5 - | G5 - - - F#5 - E5 - | D5 - - - - - B4 - | A4 - - - - - . . | "
    "C5 - - - B4 - A4 - | B4 - - - G4 - E4 - | G4 - - - A4 - B4 - | D#5 - - - - - . ."
)
ICE_ARP = [0, 2, 1, 3, 2, 1, 3, 0]


def music_ice_drift():
    def bar_fn(L, i, t0, r, voicing, second_half):
        beat = 60.0 / 84
        bar, eighth = 4 * beat, beat / 2
        for nm in voicing:
            place(L["pad"], pad_voice(note(nm), bar + 0.6), t0)
        place(L["bass"], drone_bass(r, 2 * beat), t0)
        place(L["bass"], drone_bass(r, 2 * beat), t0 + 2 * beat)
        tones = [note(nm) * 2 for nm in voicing]
        for k, idx in enumerate(ICE_ARP):
            place(L["arp"], (0.8 if k % 2 else 1.0) * bell_note(tones[idx], eighth), t0 + k * eighth)
        if i >= 4:
            place(L["drums"], 0.6 * kick(), t0)
        if second_half:
            place(L["drums"], 0.45 * kick(), t0 + 2.5 * beat)
            for k in range(4):
                place(L["drums"], 0.45 * hat(), t0 + (k + 0.5) * beat)
            if i % 4 == 3:
                place(L["drums"], 0.35 * hat(True), t0 + 3.5 * beat)

    layers, beat, n, total = song(84, ICE_CHORDS, bar_fn, ICE_LEAD, soft_lead)
    return finish_song(layers, beat, n, total,
                       {"arp": (1.5, 0.45, 0.4, 5), "lead": (1.5, 0.35, 0.35, 5), "pad": (2, 0.3, 0.3, 3)},
                       {"bass": 0.34, "pad": 0.18, "arp": 0.14, "lead": 0.2, "drums": 0.4}, 1.3)


# -- Deep Core (calm) -------------------------------------------------------------
#
# The busiest of the calm ones, for long stretches of building: D Dorian at
# 104 bpm, a syncopated bass, a plucked sixteenth ostinato and a steady
# beat, the lead in the second half. The last bar's A7 leads back to D minor.

CORE_CHORDS = [
    ("D2", ["D3", "F3", "A3", "C4"]),
    ("G1", ["D3", "G3", "B3", "E4"]),
    ("D2", ["F3", "A3", "C4", "E4"]),
    ("A1", ["E3", "A3", "C4", "E4"]),
    ("Bb1", ["F3", "Bb3", "D4", "A4"]),
    ("C2", ["E3", "G3", "C4", "D4"]),
    ("D2", ["D3", "F3", "A3", "E4"]),
    ("A1", ["C#3", "E3", "G3", "A3"]),
]
CORE_LEAD = (
    "A4 - - - C5 - D5 - | E5 - - - D5 - B4 - | A4 - - - F4 - A4 - | E4 - - - - - . . | "
    "F4 - A4 - D5 - - - | E5 - - - C5 - G4 - | A4 - - - F5 - E5 - | C#5 - - - - - . ."
)
CORE_ARP = [0, 2, 1, 3, 2, 0, 3, 1]
# The bass, in eighths: (step, octave up?)
CORE_BASS = [(0, False), (3, True), (4, False), (6, False), (7, True)]


def music_deep_core():
    def bar_fn(L, i, t0, r, voicing, second_half):
        beat = 60.0 / 104
        bar, eighth, sixteenth = 4 * beat, beat / 2, beat / 4
        for nm in voicing:
            place(L["pad"], pad_voice(note(nm), bar + 0.4), t0)
        for step, up in CORE_BASS:
            place(L["bass"], bass_note(r * 2 if up else r, eighth * 0.85, 1100), t0 + step * eighth)
        if i >= 1:
            tones = [note(nm) * 2 for nm in voicing]
            for k in range(16):
                place(L["arp"], (1.0 if k % 4 == 0 else 0.7) * pluck_note(tones[CORE_ARP[k % 8]], sixteenth * 0.9),
                      t0 + k * sixteenth)
        if i >= 2:
            for t in (0, 1.5, 2):
                place(L["drums"], 0.8 * kick(), t0 + t * beat)
            for k in range(8):
                place(L["drums"], (0.5 if k % 2 else 0.7) * hat(), t0 + k * eighth)
        if i >= 4:
            place(L["drums"], 0.6 * snare(), t0 + beat)
            place(L["drums"], 0.6 * snare(), t0 + 3 * beat)
        if second_half and i % 2 == 1:
            place(L["drums"], 0.4 * hat(True), t0 + 3.5 * beat)

    layers, beat, n, total = song(104, CORE_CHORDS, bar_fn, CORE_LEAD, lead_note)
    return finish_song(layers, beat, n, total,
                       {"arp": (0.75, 0.35, 0.3, 4), "lead": (1.5, 0.35, 0.35, 5), "pad": (2, 0.3, 0.25, 3)},
                       {"bass": 0.36, "pad": 0.14, "arp": 0.1, "lead": 0.17, "drums": 0.4}, 1.4)


# -- Far Beacon (calm) ------------------------------------------------------------
#
# Lonely and wide: C minor at 88 bpm, a beacon pinging every bar into a long
# echo, a pulsing bass and the pad; hats creep in, then a half-time beat and
# a low triangle lead. The last bar's G7 turns back to C minor.

BEACON_CHORDS = [
    ("C2", ["C3", "Eb3", "G3", "D4"]),
    ("Ab1", ["Eb3", "Ab3", "C4", "G4"]),
    ("Eb2", ["Eb3", "G3", "Bb3", "D4"]),
    ("Bb1", ["D3", "F3", "Bb3", "C4"]),
    ("F1", ["F3", "Ab3", "C4", "Eb4"]),
    ("C2", ["Eb3", "G3", "C4", "D4"]),
    ("Ab1", ["Eb3", "Ab3", "C4", "Bb3"]),
    ("G1", ["D3", "G3", "B3", "F4"]),
]
BEACON_LEAD = (
    "G4 - - - Eb5 - - - | D5 - - - C5 - Bb4 - | G4 - - - - - - - | F4 - - - G4 - Ab4 - | "
    "Ab4 - - - G4 - F4 - | Eb4 - - - G4 - C5 - | C5 - - - Bb4 - Ab4 - | B4 - - - - - D5 - "
)


def music_far_beacon():
    def bar_fn(L, i, t0, r, voicing, second_half):
        beat = 60.0 / 88
        bar, sixteenth = 4 * beat, beat / 4
        for nm in voicing:
            place(L["pad"], pad_voice(note(nm), bar + 0.6), t0)
        for b in range(4):
            place(L["bass"], bass_note(r * 2 if b == 3 else r, beat * 0.7, 600), t0 + b * beat)
        place(L["arp"], beacon_ping(note(voicing[-1]) * 4), t0)
        if i >= 4:
            place(L["arp"], 0.6 * beacon_ping(note(voicing[1]) * 4), t0 + 2.5 * beat)
            for k in range(16):
                place(L["drums"], (0.45 if k % 4 == 2 else 0.2) * hat(), t0 + k * sixteenth)
        if second_half:
            place(L["drums"], 0.8 * kick(), t0)
            place(L["drums"], 0.5 * kick(), t0 + 1.5 * beat)
            place(L["drums"], 0.65 * snare(), t0 + 2 * beat)

    layers, beat, n, total = song(88, BEACON_CHORDS, bar_fn, BEACON_LEAD, soft_lead, tail=6.0)
    return finish_song(layers, beat, n, total,
                       {"arp": (1.5, 0.55, 0.5, 8), "lead": (1.5, 0.35, 0.35, 5), "pad": (2, 0.35, 0.3, 3)},
                       {"bass": 0.34, "pad": 0.2, "arp": 0.16, "lead": 0.2, "drums": 0.4}, 1.3)


MUSIC = {
    "cold_orbit": music_cold_orbit,
    "ice_drift": music_ice_drift,
    "deep_core": music_deep_core,
    "far_beacon": music_far_beacon,
}


# ---------------------------------------------------------------------------

def write_wav(path, x, rate):
    data = (np.clip(x, -1, 1) * 32767).astype("<i2").tobytes()
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(data)


def main():
    global _rate, _rng
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--force", action="store_true", help="overwrite sounds that already exist")
    parser.add_argument("--out", default=os.path.join(ROOT, "assets", "sounds"), help="sounds folder")
    parser.add_argument("--only", nargs="+", metavar="NAME", help="make just these sounds (and/or music), overwriting them")
    args = parser.parse_args()

    unknown = set(args.only or []) - set(SOUNDS) - set(MUSIC)
    if unknown:
        print("unknown sound(s): " + ", ".join(sorted(unknown)), file=sys.stderr)
        return 1

    written = skipped = 0

    def write(rel, name, make, rate, level):
        nonlocal written, skipped
        global _rate, _rng
        if args.only and name not in args.only:
            return
        path = os.path.join(args.out, rel)
        if os.path.exists(path) and not (args.force or args.only):
            skipped += 1
            return
        _rate = rate
        _rng = np.random.default_rng(zlib.crc32(name.encode()))
        x = make()
        if level is not None:
            x = finish(x, level)
        write_wav(path, x, rate)
        written += 1

    for name, make in SOUNDS.items():
        write(f"sfx/{name}.wav", name, make, SR, LEVELS.get(name, 0))
    for name, make in MUSIC.items():
        write(f"music/{name}.wav", name, make, MUSIC_SR, None)

    print(f"{written} written, {skipped} already there (kept; --force to overwrite)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
