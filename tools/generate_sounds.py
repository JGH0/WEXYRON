#!/usr/bin/env python3
"""
Generate the WEXYRON sound effects and music.

The game itself only ever *loads* files (assets/audio/...), so this script is
the place where the audio content lives. Every sound is synthesized from noise
and sine waves - no samples are downloaded - which keeps the repository free of
third-party audio and makes the sounds tweakable.

Usage:
    python3 tools/generate_sounds.py            # write assets/audio/**
    python3 tools/generate_sounds.py --check    # only verify the files exist

Output (16-bit PCM WAV, 44.1 kHz):
    assets/audio/effects/<name>.wav   - sound effects (1 channel, mono)
    assets/audio/music/menu.wav       - main-menu music (stereo, loops)
    assets/audio/music/game.wav       - in-game ambience (stereo, loops)
"""

import math
import os
import struct
import sys
import wave

import numpy as np

RATE = 44100
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EFFECTS_DIR = os.path.join(ROOT, "assets", "audio", "effects")
MUSIC_DIR = os.path.join(ROOT, "assets", "audio", "music")

rng = np.random.default_rng(20251031)


def reseed(seed):
    global rng
    rng = np.random.default_rng(seed)


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

def t(seconds):
    return np.arange(int(RATE * seconds), dtype=np.float64) / RATE


def noise(seconds):
    n = int(RATE * seconds)
    return rng.uniform(-1.0, 1.0, n)


def sine(freq, seconds, phase=0.0):
    x = t(seconds)
    # freq may be an array (sweep) or a number
    if np.isscalar(freq):
        return np.sin(2.0 * np.pi * freq * x + phase)
    f = np.asarray(freq, dtype=np.float64)
    return np.sin(2.0 * np.pi * np.cumsum(f) / RATE + phase)


def sweep(f0, f1, seconds, curve=1.0):
    """Frequency sweep from f0 to f1 (exponential by default)."""
    n = int(RATE * seconds)
    if f0 <= 0 or f1 <= 0 or curve <= 0:
        return np.linspace(f0, f1, n)
    return f0 * (f1 / f0) ** (np.linspace(0.0, 1.0, n) ** curve)


def exp_env(seconds, attack=0.002, decay=0.3, power=2.0):
    """Fast attack, exponential-ish decay. `decay` in seconds."""
    n = int(RATE * seconds)
    x = np.arange(n) / RATE
    env = np.exp(-np.maximum(x - attack, 0.0) / max(decay, 1e-4))
    if attack > 0:
        a = int(RATE * attack) + 1
        env[:a] *= np.linspace(0.0, 1.0, a)
    return env ** power if power != 1.0 else env


def adsr(seconds, a=0.01, d=0.1, s=0.7, r=0.2):
    n = int(RATE * seconds)
    env = np.zeros(n)
    ai, di, ri = int(RATE * a), int(RATE * d), int(RATE * r)
    ai = min(ai, n)
    di = min(di, max(n - ai, 0))
    ri = min(ri, max(n - ai - di, 0))
    if ai:
        env[:ai] = np.linspace(0, 1, ai)
    if di:
        env[ai:ai + di] = np.linspace(1, s, di)
    sus = n - ai - di - ri
    if sus > 0:
        env[ai + di:ai + di + sus] = s
    if ri:
        env[n - ri:] = np.linspace(s if sus > 0 else 1.0, 0, ri)
    return env


def lowpass(x, cutoff):
    """One-pole low-pass (cutoff in Hz)."""
    from scipy.signal import lfilter
    a = math.exp(-2.0 * math.pi * cutoff / RATE)
    return lfilter([1.0 - a], [1.0, -a], x)


def highpass(x, cutoff):
    return x - lowpass(x, cutoff)


def bandpass(x, low, high):
    return lowpass(highpass(x, low), high)


def saturate(x, drive=2.0):
    return np.tanh(x * drive) / np.tanh(drive)


def place(buf, sound, at):
    """Mix `sound` into `buf` at time `at` seconds (buffer is float array)."""
    start = int(RATE * at)
    end = min(len(buf), start + len(sound))
    if start >= len(buf):
        return
    buf[start:end] += sound[:end - start]


def normalize(x, peak=0.9):
    m = np.max(np.abs(x)) if len(x) else 0.0
    if m < 1e-9:
        return x
    return x * (peak / m)


def fade_edges(x, seconds=0.005):
    n = min(int(RATE * seconds), len(x) // 2)
    if n <= 0:
        return x
    x[:n] *= np.linspace(0, 1, n)
    x[-n:] *= np.linspace(1, 0, n)
    return x


def write_mono(name, data, peak=0.8):
    data = normalize(fade_edges(np.asarray(data, dtype=np.float64)), peak)
    path = os.path.join(EFFECTS_DIR, name + ".wav")
    write_wav(path, data, channels=1)


def write_wav(path, data, channels=2):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    data = np.clip(data, -1.0, 1.0)
    ints = (data * 32767.0).astype(np.int16)
    with wave.open(path, "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(ints.tobytes())


# ---------------------------------------------------------------------------
# Sound effects
# ---------------------------------------------------------------------------

def synth_gunshot(body_freq=140.0, duration=0.32, punch=1.0, tail=0.12):
    n = int(RATE * duration)
    out = np.zeros(n)

    # 1) The crack: a very short, very bright noise burst.
    crack = highpass(noise(duration), 1800.0)
    crack *= exp_env(duration, 0.0, 0.012, 1.0)
    out += crack * 1.1

    # 2) The body: broadband noise through a moving low-pass, like a
    #    pressure wave. Big for shotguns, tight for pistols.
    body = bandpass(noise(duration), 60.0, 2600.0)
    body *= exp_env(duration, 0.001, 0.045, 1.2)
    out += saturate(body, 3.0) * 1.4 * punch

    # 3) The thump: a pitch-dropping sine for physical weight.
    thump = sine(sweep(body_freq * 3.0, body_freq * 0.6, duration, 2.0), duration)
    thump *= exp_env(duration, 0.0, 0.06, 1.5)
    out += thump * 1.0 * punch

    # 4) The room tail: filtered noise decaying slowly.
    room = lowpass(noise(duration), 900.0)
    room *= exp_env(duration, 0.02, tail, 1.0)
    out += room * 0.45

    # A little tape-like saturation over the whole hit.
    return saturate(out, 1.6)


def synth_click(freq=2400.0, duration=0.05, decay=0.008):
    x = highpass(noise(duration), 1500.0) * exp_env(duration, 0.0, decay, 1.0)
    x += sine(freq, duration) * exp_env(duration, 0.0, decay * 1.5, 2.0) * 0.4
    return x


def synth_reload():
    # Magazine out, magazine in, slide rack: three mechanical clicks with
    # different pitch/weight so the action reads clearly.
    dur = 0.85
    buf = np.zeros(int(RATE * dur))
    place(buf, synth_click(1900.0, 0.08, 0.010) * 1.0, 0.02)
    place(buf, synth_click(1200.0, 0.10, 0.018) * 0.7, 0.10)
    place(buf, synth_click(1500.0, 0.12, 0.020) * 1.1, 0.42)   # magazine slam
    place(buf, synth_click(2600.0, 0.10, 0.012) * 0.9, 0.60)   # slide back
    place(buf, synth_click(2100.0, 0.12, 0.016) * 1.0, 0.72)   # slide forward
    # Slight metallic ring on the last click.
    place(buf, sine(3600.0, 0.18) * exp_env(0.18, 0.001, 0.05, 2.0) * 0.08, 0.72)
    return buf


def synth_footstep(surface="concrete"):
    dur = 0.18
    if surface == "concrete":
        x = bandpass(noise(dur), 180.0, 1800.0) * exp_env(dur, 0.001, 0.028, 1.5)
        heel = sine(sweep(160.0, 70.0, dur, 2.0), dur) * exp_env(dur, 0.0, 0.03, 2.0) * 0.7
        return saturate(x + heel, 1.4)
    if surface == "metal":
        x = bandpass(noise(dur), 400.0, 5000.0) * exp_env(dur, 0.0, 0.02, 1.5)
        ring = (sine(1250.0, dur) + sine(1870.0, dur) * 0.6) * exp_env(dur, 0.0, 0.05, 2.0)
        return saturate(x + ring * 0.35, 1.5)
    # grass / soft
    x = lowpass(noise(dur), 1400.0) * exp_env(dur, 0.002, 0.05, 1.2)
    return x


def synth_explosion(duration=1.6):
    out = np.zeros(int(RATE * duration))

    # Sub-bass shock: very low, long decay.
    sub = sine(sweep(90.0, 25.0, duration, 3.0), duration)
    sub *= exp_env(duration, 0.005, 0.5, 1.4)
    out += sub * 1.5

    # Main blast: heavily saturated low-passed noise.
    blast = lowpass(noise(duration), 320.0) * exp_env(duration, 0.001, 0.28, 1.2)
    out += saturate(blast * 2.5, 3.0) * 1.2

    # Debris/roar: band-limited noise with a slower decay than the blast.
    roar = bandpass(noise(duration), 300.0, 4000.0) * exp_env(duration, 0.02, 0.45, 1.0)
    out += roar * 0.5

    # Cracks at the start for detail.
    crack = highpass(noise(duration), 2500.0) * exp_env(duration, 0.0, 0.04, 1.0)
    out += crack * 0.35
    return saturate(out, 1.3)


def synth_flashbang(duration=1.8):
    out = np.zeros(int(RATE * duration))
    # Sharp bang + a long, ear-ringing high sine that fades.
    place(out, synth_gunshot(body_freq=220.0, duration=0.5, punch=1.2, tail=0.25), 0.0)
    ring = (sine(4200.0, duration) + sine(6100.0, duration) * 0.5)
    ring *= exp_env(duration, 0.03, 0.55, 1.3)
    out += ring * 0.12
    return out


def synth_hit_flesh():
    dur = 0.16
    thud = sine(sweep(220.0, 90.0, dur, 2.0), dur) * exp_env(dur, 0.0, 0.035, 2.0)
    slap = bandpass(noise(dur), 250.0, 2500.0) * exp_env(dur, 0.0, 0.02, 1.5)
    return saturate(thud + slap * 0.8, 1.8)


def synth_hitmarker():
    # Very short, bright "tick" played through the UI bus when a shot lands.
    dur = 0.075
    x = highpass(noise(dur), 3000.0) * exp_env(dur, 0.0, 0.004, 2.0) * 0.7
    x += sine(3300.0, dur) * exp_env(dur, 0.0, 0.010, 2.0) * 0.45
    x += sine(2100.0, dur) * exp_env(dur, 0.0, 0.014, 2.0) * 0.20
    return x


def synth_kill_bling():
    # Two rising chimes for a confirmed kill.
    dur = 0.42
    out = np.zeros(int(RATE * dur))
    for i, freq in enumerate((1318.51, 1760.0, 2637.02)):
        note = (sine(freq, 0.28) + sine(freq * 2.0, 0.28) * 0.25)
        note *= adsr(0.28, 0.002, 0.05, 0.55, 0.16)
        place(out, note * (0.55 - i * 0.10), i * 0.055)
    return out


def synth_sniper_bolt():
    # Bolt-action cycle: unlock, pull back, push forward, lock down.
    dur = 0.72
    buf = np.zeros(int(RATE * dur))
    place(buf, synth_click(2400.0, 0.06, 0.008) * 0.8, 0.02)
    place(buf, synth_click(1500.0, 0.09, 0.015) * 0.9, 0.14)
    place(buf, bandpass(noise(0.10), 1200.0, 6000.0) * exp_env(0.10, 0.0, 0.025, 1.5) * 0.55, 0.24)
    place(buf, synth_click(1800.0, 0.09, 0.014) * 0.9, 0.42)
    place(buf, synth_click(1200.0, 0.10, 0.020) * 1.0, 0.54)
    place(buf, sine(3100.0, 0.20) * exp_env(0.20, 0.001, 0.04, 2.0) * 0.10, 0.54)
    return buf


def synth_sniper_fire_thunder():
    # The normal rifle crack plus a deeper pressure wave and a room echo.
    base = synth_gunshot(body_freq=48.0, duration=1.05, punch=2.15, tail=0.52)
    dur = 1.7
    out = np.zeros(int(RATE * dur))
    place(out, base, 0.0)
    sub = sine(sweep(72.0, 28.0, 0.8, 2.5), 0.8) * exp_env(0.8, 0.0, 0.28, 1.6)
    place(out, sub * 0.55, 0.0)
    place(out, lowpass(base, 900.0) * 0.30, 0.19)
    place(out, lowpass(base, 500.0) * 0.18, 0.39)
    return normalize(out)


def synth_flame_jet(duration=0.28):
    """Pressurized fuel jet: bright nozzle hiss over a low combustion roar."""
    out = np.zeros(int(RATE * duration))
    # High-pressure hiss from the nozzle, slightly fluttering.
    hiss = bandpass(noise(duration), 1100.0, 7000.0)
    flutter = 0.82 + 0.18 * np.sin(2.0 * np.pi * 31.0 * t(duration))
    out += hiss * flutter * exp_env(duration, 0.012, 0.11, 1.2) * 0.85
    # Low roaring flame body.
    roar = bandpass(noise(duration), 70.0, 420.0)
    out += saturate(roar * 2.0, 2.0) * exp_env(duration, 0.018, 0.13, 1.1) * 1.15
    # A few crackles as droplets ignite.
    crackle = highpass(noise(duration), 2500.0)
    crackle *= exp_env(duration, 0.0, 0.035, 1.5)
    out += crackle * 0.22
    return saturate(out, 1.4)


def synth_drone_hum():
    """Short seamless-ish multirotor hum: low motor throb + blade whine."""
    duration = 0.5
    x = t(duration)
    # All frequencies are multiples of 2 Hz so the loop point stays in phase.
    throb = 0.42 * np.sin(2.0 * np.pi * 92.0 * x)
    throb += 0.20 * np.sin(2.0 * np.pi * 184.0 * x + 0.6)
    throb += 0.20 * np.sin(2.0 * np.pi * 276.0 * x + 1.4)
    # Rotor blade whine with a slow wobble and a little air noise.
    wobble = 0.5 + 0.5 * np.sin(2.0 * np.pi * 12.0 * x)
    whine = 0.16 * np.sin(2.0 * np.pi * (560.0 + 8.0 * wobble) * x)
    whine += 0.08 * np.sin(2.0 * np.pi * 840.0 * x + 0.5)
    noise_air = 0.05 * bandpass(noise(duration), 900.0, 3500.0)
    env = 0.72 + 0.28 * np.sin(2.0 * np.pi * 8.0 * x)
    return (throb + whine + noise_air) * env


def synth_bomb_explosion_echo():
    # Deeper blast with several decaying reflections: every player on the map
    # hears the same round-ending detonation.
    base = synth_explosion(2.8)
    dur = 4.6
    out = np.zeros(int(RATE * dur))
    place(out, base, 0.0)
    place(out, lowpass(base, 1100.0) * 0.48, 0.32)
    place(out, lowpass(base, 700.0)  * 0.30, 0.71)
    place(out, lowpass(base, 420.0)  * 0.20, 1.20)
    place(out, lowpass(base, 260.0)  * 0.12, 1.85)
    return normalize(out)


def synth_help():
    """Odd little confirmation blip (used as a generic positive feedback)."""
    dur = 0.35
    buf = np.zeros(int(RATE * dur))
    for i, (f, at) in enumerate(((880.0, 0.0), (1320.0, 0.09))):
        buf_dur = 0.22
        s = sine(f, buf_dur) * exp_env(buf_dur, 0.002, 0.06, 1.5)
        s += sine(f * 2.0, buf_dur) * exp_env(buf_dur, 0.002, 0.03, 1.5) * 0.3
        place(buf, s, at)
    return buf


def synth_pickup():
    dur = 0.4
    notes = [1046.5, 1318.5, 1568.0]
    buf = np.zeros(int(RATE * dur))
    for i, f in enumerate(notes):
        s = sine(f, 0.25) * exp_env(0.25, 0.002, 0.07, 1.3)
        s += sine(f * 2.0, 0.25) * exp_env(0.25, 0.002, 0.03, 1.5) * 0.25
        place(buf, s, i * 0.07)
    return buf


def synth_jump():
    dur = 0.22
    # Cloth rustle + a small, rising body.
    rustle = bandpass(noise(dur), 600.0, 5000.0) * exp_env(dur, 0.005, 0.05, 1.2)
    body = sine(sweep(180.0, 320.0, dur), dur) * exp_env(dur, 0.005, 0.05, 1.5)
    return rustle * 0.8 + body * 0.35


def synth_land():
    dur = 0.3
    thud = sine(sweep(140.0, 50.0, dur, 2.0), dur) * exp_env(dur, 0.0, 0.07, 1.8)
    grit = bandpass(noise(dur), 200.0, 2200.0) * exp_env(dur, 0.002, 0.05, 1.5)
    return saturate(thud * 1.1 + grit * 0.7, 1.6)


def synth_damage():
    dur = 0.35
    # Distorted body hit + a short ringing pain tone.
    body = saturate(lowpass(noise(dur), 700.0) * exp_env(dur, 0.001, 0.09, 1.4) * 2.5, 4.0)
    tone = sine(sweep(300.0, 160.0, dur, 2.0), dur) * exp_env(dur, 0.002, 0.10, 1.2)
    return body * 0.9 + tone * 0.5


def synth_death():
    dur = 1.4
    out = np.zeros(int(RATE * dur))
    # A low, falling tone that "drops" as the player dies.
    fall = sine(sweep(320.0, 60.0, dur, 1.6), dur) * adsr(dur, 0.01, 0.2, 0.6, 0.6)
    out += saturate(fall, 2.0) * 0.6
    out += lowpass(noise(dur), 500.0) * exp_env(dur, 0.01, 0.5, 1.0) * 0.3
    return out


def synth_round_start():
    dur = 1.6
    out = np.zeros(int(RATE * dur))
    # A short fanfare: two rising notes over a soft pad.
    for i, f in enumerate((523.25, 783.99)):
        s = (sine(f, 0.5) + sine(f * 2.0, 0.5) * 0.3) * adsr(0.5, 0.01, 0.1, 0.6, 0.3)
        place(out, s * 0.5, i * 0.18)
    pad = (sine(130.81, dur) + sine(196.0, dur) * 0.7 + sine(261.63, dur) * 0.5)
    pad *= adsr(dur, 0.15, 0.3, 0.7, 0.8) * 0.35
    out += pad
    return out


def synth_round_end():
    dur = 1.8
    out = np.zeros(int(RATE * dur))
    for i, f in enumerate((783.99, 523.25)):
        s = (sine(f, 0.6) + sine(f * 1.5, 0.6) * 0.25) * adsr(0.6, 0.01, 0.1, 0.6, 0.35)
        place(out, s * 0.5, i * 0.22)
    pad = (sine(98.0, dur) + sine(146.83, dur) * 0.6) * adsr(dur, 0.1, 0.3, 0.7, 0.9) * 0.3
    out += pad
    return out


def synth_ui_hover():
    dur = 0.05
    x = sine(1600.0, dur) * exp_env(dur, 0.001, 0.010, 2.0)
    x += highpass(noise(dur), 3000.0) * exp_env(dur, 0.0, 0.006, 2.0) * 0.3
    return x


def synth_ui_select():
    dur = 0.16
    x = sine(1200.0, dur) * exp_env(dur, 0.001, 0.03, 1.6)
    x += sine(1800.0, dur) * exp_env(dur, 0.001, 0.02, 1.6) * 0.4
    return x


def synth_ui_back():
    dur = 0.16
    x = sine(900.0, dur) * exp_env(dur, 0.001, 0.03, 1.6)
    x += sine(600.0, dur) * exp_env(dur, 0.001, 0.02, 1.6) * 0.4
    return x


def synth_bomb_beep():
    dur = 0.12
    x = sine(1760.0, dur) * adsr(dur, 0.002, 0.01, 0.8, 0.03)
    x += sine(3520.0, dur) * adsr(dur, 0.002, 0.01, 0.5, 0.03) * 0.2
    return x


def synth_plant():
    dur = 0.12
    return synth_click(700.0, dur, 0.02) * 1.2 + sine(sweep(240.0, 120.0, dur), dur) * exp_env(dur, 0, 0.03, 2.0) * 0.6


def synth_defuse():
    dur = 0.18
    return synth_click(1800.0, dur, 0.02) * 0.9 + sine(sweep(900.0, 1400.0, dur), dur) * exp_env(dur, 0, 0.06, 2.0) * 0.35


# ---------------------------------------------------------------------------
# Undead mode: creature voices, cargo drops and ammo pickups
# ---------------------------------------------------------------------------

def _growl(f0, f1, duration, wobble_hz=5.0, rasp=0.55, attack=0.05,
           release=0.35, curve=1.0):
    """Throaty creature voice built from a pitch-swept saw-ish stack."""
    n = int(RATE * duration)
    x = t(duration)
    f = sweep(f0, f1, duration, curve)
    if np.isscalar(f):
        f = np.full(n, f)
    f = f * (1.0 + 0.045 * np.sin(2.0 * math.pi * wobble_hz * x))
    phase = 2.0 * math.pi * np.cumsum(f) / RATE
    voice = (np.sin(phase) + 0.42 * np.sin(phase * 2.0) +
             0.20 * np.sin(phase * 3.0) + 0.10 * np.sin(phase * 5.0))
    breath = bandpass(noise(duration), 140.0, 1900.0) * (0.55 + 0.45 * np.sin(phase * 0.5))
    out = voice * (1.0 - rasp * 0.45) + breath * rasp
    out *= adsr(duration, attack, duration * 0.25, 0.62, release)
    return saturate(out, 2.0)


def synth_undead_groan(variant=0):
    if variant == 0:
        return _growl(92.0, 64.0, 1.25, wobble_hz=4.1, rasp=0.50, curve=0.8)
    if variant == 1:
        return _growl(118.0, 78.0, 1.05, wobble_hz=5.4, rasp=0.62, curve=1.2)
    return _growl(74.0, 52.0, 1.55, wobble_hz=3.3, rasp=0.44, curve=0.9)


def synth_undead_attack():
    dur = 0.52
    snarl = _growl(230.0, 105.0, dur, wobble_hz=13.0, rasp=0.78, attack=0.01,
                   release=0.20, curve=1.6)
    swipe = bandpass(noise(dur), 700.0, 4200.0) * exp_env(dur, 0.015, 0.12, 1.4)
    return saturate(snarl * 0.9 + swipe * 0.35, 2.2)


def synth_undead_death():
    dur = 1.25
    fall = _growl(210.0, 42.0, dur, wobble_hz=8.5, rasp=0.70, attack=0.01,
                  release=0.55, curve=1.8)
    thud = sine(sweep(120.0, 40.0, dur, 2.0), dur) * exp_env(dur, 0.0, 0.18, 1.5)
    wet = bandpass(noise(dur), 250.0, 1800.0) * exp_env(dur, 0.01, 0.20, 1.2)
    return saturate(fall * 0.75 + thud * 0.65 + wet * 0.35, 2.1)


def synth_undead_boss_roar():
    dur = 2.35
    out = np.zeros(int(RATE * dur))
    low = _growl(62.0, 36.0, dur, wobble_hz=2.7, rasp=0.48, attack=0.12,
                 release=0.85, curve=0.9)
    mid = _growl(128.0, 58.0, dur, wobble_hz=6.8, rasp=0.70, attack=0.05,
                 release=0.65, curve=1.3)
    sub = sine(sweep(58.0, 28.0, dur, 1.8), dur) * adsr(dur, 0.08, 0.6, 0.6, 0.8)
    out += low * 0.75 + mid * 0.38 + sub * 0.55
    out += bandpass(noise(dur), 200.0, 2400.0) * exp_env(dur, 0.05, 0.75, 1.0) * 0.26
    return saturate(out, 2.4)


def synth_undead_special():
    dur = 0.85
    # Acid spit / spell hiss: bright sputtering noise over a short growl.
    sputter = 0.6 + 0.4 * np.sign(np.sin(2.0 * math.pi * 21.0 * t(dur)))
    hiss = bandpass(noise(dur), 800.0, 5200.0) * exp_env(dur, 0.01, 0.22, 1.2) * sputter
    voice = _growl(160.0, 250.0, dur, wobble_hz=10.0, rasp=0.30, attack=0.01,
                   release=0.30, curve=1.6)
    return saturate(hiss * 0.75 + voice * 0.55, 1.9)


def synth_undead_screamer():
    """Rising two-second charge shriek before a Screamer detonates."""
    dur = 0.72
    n = int(RATE * dur)
    x = np.linspace(0.0, 1.0, n)
    f = 240.0 + 760.0 * x ** 1.4
    f *= 1.0 + 0.06 * np.sin(2.0 * math.pi * 19.0 * t(dur))
    phase = 2.0 * math.pi * np.cumsum(f) / RATE
    tone = (np.sin(phase) + 0.45 * np.sin(phase * 2.0) +
            0.25 * np.sin(phase * 3.0) + 0.12 * np.sin(phase * 5.0))
    env = np.minimum(1.0, x * 14.0) * np.exp(-np.maximum(0.0, x - 0.78) * 11.0)
    hiss = bandpass(noise(dur), 1200.0, 6200.0) * (0.65 + 0.35 * np.sin(2.0 * math.pi * 21.0 * t(dur)))
    out = (tone * 0.75 + hiss * 0.35) * env
    return saturate(out, 2.2)


def synth_undead_howl():
    dur = 1.55
    n = int(RATE * dur)
    x = np.linspace(0.0, 1.0, n)
    # Rise then fall like a distant scream.
    f = 190.0 + 390.0 * np.sin(math.pi * x) ** 1.5
    f *= 1.0 + 0.035 * np.sin(2.0 * math.pi * 7.5 * t(dur))
    phase = 2.0 * math.pi * np.cumsum(f) / RATE
    tone = np.sin(phase) + 0.32 * np.sin(phase * 2.0) + 0.16 * np.sin(phase * 3.0)
    breath = bandpass(noise(dur), 500.0, 3600.0) * 0.35
    env = np.sin(math.pi * x) ** 0.7 * adsr(dur, 0.08, 0.25, 0.62, 0.45)
    return saturate((tone + breath) * env, 1.8)


# ---------------------------------------------------------------------------
# Per-kind undead voices and ability sounds
# ---------------------------------------------------------------------------

def _echo(x, delay, amount):
    n = int(RATE * delay)
    if n <= 0:
        return x
    out = np.zeros(len(x) + n)
    out[:len(x)] += x
    out[n:] += x * amount
    return out


def _tremolo(x, rate, depth=0.35, phase=0.0):
    tt = np.arange(len(x)) / RATE
    return x * (1.0 - depth + depth * np.abs(np.sin(math.pi * rate * tt + phase)))


def synth_undead_walker_voice():
    dur = 1.3
    out = _growl(94.0, 58.0, dur, wobble_hz=3.4, rasp=0.52, attack=0.06,
                 release=0.38, curve=0.85)
    out += bandpass(noise(dur), 120.0, 1400.0) * adsr(dur, 0.05, dur * 0.2, 0.5, dur * 0.4) * 0.22
    return saturate(out, 1.9)


def synth_undead_runner_screech():
    dur = 0.78
    base = _growl(205.0, 118.0, dur, wobble_hz=12.0, rasp=0.78, attack=0.01,
                  release=0.25, curve=1.5)
    base = _tremolo(base, 18.0, 0.32)
    hiss = bandpass(noise(dur), 1400.0, 5500.0) * exp_env(dur, 0.01, 0.18, 1.2)
    return saturate(base + hiss * 0.22, 2.2)


def synth_undead_brute_roar():
    dur = 1.75
    low = _growl(64.0, 40.0, dur, wobble_hz=2.1, rasp=0.70, attack=0.10,
                 release=0.60, curve=0.9)
    mid = _growl(128.0, 74.0, dur, wobble_hz=4.5, rasp=0.58, attack=0.06,
                 release=0.50, curve=1.1)
    sub = sine(sweep(52.0, 28.0, dur, 1.6), dur) * adsr(dur, 0.08, 0.5, 0.55, 0.6)
    grind = lowpass(noise(dur), 600.0) * exp_env(dur, 0.05, 0.5, 1.0)
    return saturate(low * 0.8 + mid * 0.45 + sub * 0.5 + grind * 0.25, 2.3)


def synth_undead_crawler_chitter():
    dur = 0.9
    base = _growl(270.0, 175.0, dur, wobble_hz=17.0, rasp=0.82, attack=0.01,
                  release=0.20, curve=1.4)
    tt = t(dur)
    gate = 0.45 + 0.55 * (np.sin(2.0 * math.pi * 24.0 * tt) > 0.1)
    clicks = highpass(noise(dur), 2400.0) * exp_env(dur, 0.0, 0.05, 1.4)
    skitter = bandpass(noise(dur), 600.0, 3200.0) * exp_env(dur, 0.05, 0.25, 1.1)
    return saturate(base * gate + clicks * 0.35 + skitter * 0.25, 2.0)


def synth_undead_spitter_hiss():
    dur = 1.05
    base = _growl(150.0, 225.0, dur, wobble_hz=9.0, rasp=0.42, attack=0.03,
                  release=0.35, curve=1.5)
    tt = t(dur)
    sputter = 0.55 + 0.45 * np.sign(np.sin(2.0 * math.pi * 23.0 * tt))
    hiss = bandpass(noise(dur), 1000.0, 5200.0) * adsr(dur, 0.02, dur * 0.2, 0.55, dur * 0.35)
    return saturate(base * 0.55 + hiss * sputter * 0.72, 1.8)


def synth_undead_bloater_gurgle():
    dur = 1.5
    base = _growl(72.0, 44.0, dur, wobble_hz=5.2, rasp=0.58, attack=0.08,
                  release=0.50, curve=0.9)
    tt = t(dur)
    gurgle = 0.5 + 0.5 * np.abs(np.sin(2.0 * math.pi * 6.5 * tt))
    wet = bandpass(noise(dur), 120.0, 850.0) * adsr(dur, 0.05, dur * 0.25, 0.5, dur * 0.45)
    bub = sine(sweep(145.0, 70.0, dur, 1.8), dur) * gurgle * adsr(dur, 0.03, 0.4, 0.4, 0.4)
    return saturate(base * 0.7 + wet * gurgle * 0.55 + bub * 0.35, 2.0)


def synth_undead_stalker_hiss():
    dur = 0.95
    base = _growl(180.0, 255.0, dur, wobble_hz=14.0, rasp=0.42, attack=0.02,
                  release=0.30, curve=1.4)
    hiss = bandpass(noise(dur), 2200.0, 6500.0) * adsr(dur, 0.015, dur * 0.18, 0.5, dur * 0.4)
    claws = highpass(noise(dur), 3200.0) * exp_env(dur, 0.0, 0.04, 1.5)
    return saturate(base * 0.55 + hiss * 0.72 + claws * 0.22, 1.9)


def synth_undead_shielder_grumble():
    dur = 1.2
    base = _growl(96.0, 72.0, dur, wobble_hz=3.1, rasp=0.55, attack=0.07,
                  release=0.40, curve=0.9)
    metal = (sine(310.0, dur) + 0.5 * sine(487.0, dur)) * exp_env(dur, 0.0, 0.18, 1.4)
    clang = bandpass(noise(dur), 600.0, 2800.0) * exp_env(dur, 0.02, 0.14, 1.2)
    return saturate(base * 0.8 + metal * 0.15 + clang * 0.30, 2.0)


def synth_undead_howler_howl():
    dur = 1.9
    n = int(RATE * dur)
    x = np.linspace(0.0, 1.0, n)
    # Two-stage rise, wavering peak and a long falling tail.
    f = 145.0 + 270.0 * np.sin(math.pi * x) ** 1.4 + 125.0 * np.exp(-((x - 0.58) / 0.16) ** 2)
    f *= 1.0 + 0.045 * np.sin(2.0 * math.pi * 8.5 * t(dur))
    phase = 2.0 * math.pi * np.cumsum(f) / RATE
    tone = (np.sin(phase) + 0.38 * np.sin(phase * 2.0) +
            0.22 * np.sin(phase * 3.0) + 0.10 * np.sin(phase * 5.0))
    throat = bandpass(noise(dur), 300.0, 3600.0) * (0.55 + 0.45 * np.sin(phase * 0.5))
    env = np.sin(math.pi * x) ** 0.62 * adsr(dur, 0.09, 0.3, 0.6, 0.55)
    out = _echo((tone + throat * 0.42) * env, 0.11, 0.24)
    return saturate(out, 2.0)


def synth_undead_wraith_wail():
    dur = 1.7
    n = int(RATE * dur)
    x = np.linspace(0.0, 1.0, n)
    f = 330.0 + 190.0 * np.sin(math.pi * x) ** 2
    phase1 = 2.0 * math.pi * np.cumsum(f) / RATE
    phase2 = 2.0 * math.pi * np.cumsum(f * 1.017) / RATE
    tone = np.sin(phase1) + 0.58 * np.sin(phase1 * 1.51) + 0.35 * np.sin(phase2)
    breath = bandpass(noise(dur), 900.0, 5000.0) * 0.28
    env = np.sin(math.pi * x) ** 0.55 * adsr(dur, 0.12, 0.35, 0.58, 0.50)
    out = _echo((tone * 0.55 + breath) * env, 0.16, 0.40)
    return saturate(out, 1.5)


def synth_undead_juggernaut_roar():
    dur = 2.0
    low = _growl(52.0, 32.0, dur, wobble_hz=1.8, rasp=0.68, attack=0.12,
                 release=0.7, curve=0.8)
    mid = _growl(102.0, 58.0, dur, wobble_hz=4.2, rasp=0.62, attack=0.07,
                 release=0.55, curve=1.0)
    buf = low * 0.68 + mid * 0.38
    for i, at in enumerate((0.08, 0.32, 0.58)):
        clank = (sine(430.0 + i * 83.0, 0.22) + 0.5 * sine(710.0 + i * 61.0, 0.22))
        clank *= exp_env(0.22, 0.001, 0.055, 1.8)
        place(buf, clank * 0.16, at)
    buf += sine(sweep(46.0, 26.0, dur, 1.5), dur) * adsr(dur, 0.1, 0.6, 0.5, 0.7) * 0.45
    return saturate(buf + lowpass(noise(dur), 500.0) * exp_env(dur, 0.05, 0.6, 1.0) * 0.22, 2.2)


def synth_undead_necromancer_chant():
    dur = 1.65
    buf = np.zeros(int(RATE * dur))
    for i, (at, f0, f1) in enumerate(((0.0, 112.0, 92.0),
                                      (0.36, 121.0, 100.0),
                                      (0.74, 106.0, 86.0),
                                      (1.12, 118.0, 78.0))):
        seg = _growl(f0, f1, 0.42, wobble_hz=4.0 + i * 0.6, rasp=0.35,
                     attack=0.04, release=0.16, curve=0.9)
        place(buf, seg * (0.72 - i * 0.05), at)
    whisper = bandpass(noise(dur), 1100.0, 4200.0) * adsr(dur, 0.1, 0.4, 0.35, 0.5)
    buf += whisper * 0.22
    buf += sine(sweep(70.0, 55.0, dur, 2.0), dur) * adsr(dur, 0.12, 0.5, 0.35, 0.6) * 0.25
    return saturate(_echo(buf, 0.08, 0.25), 1.8)


def synth_undead_hound_bark():
    dur = 1.0
    buf = np.zeros(int(RATE * dur))
    for i, at in enumerate((0.0, 0.34)):
        bark = _growl(285.0 - i * 25.0, 128.0 - i * 10.0, 0.26, wobble_hz=18.0,
                      rasp=0.86, attack=0.005, release=0.13, curve=1.7)
        place(buf, bark * (1.0 - i * 0.12), at)
    snarl = _growl(150.0, 92.0, dur, wobble_hz=9.0, rasp=0.72, attack=0.02,
                   release=0.35, curve=1.1)
    return saturate(buf + snarl * 0.35, 2.2)


def synth_undead_gas_ghoul_hiss():
    dur = 1.25
    base = _growl(88.0, 62.0, dur, wobble_hz=4.6, rasp=0.57, attack=0.05,
                  release=0.42, curve=0.9)
    tt = t(dur)
    leak = 0.5 + 0.5 * np.abs(np.sin(2.0 * math.pi * 8.0 * tt))
    hiss = bandpass(noise(dur), 1600.0, 6800.0) * adsr(dur, 0.02, dur * 0.25, 0.55, dur * 0.4)
    gurgle = bandpass(noise(dur), 150.0, 900.0) * leak * adsr(dur, 0.05, 0.4, 0.45, 0.4)
    return saturate(base * 0.58 + hiss * leak * 0.6 + gurgle * 0.35, 1.9)


def synth_undead_banshee_scream():
    dur = 1.55
    n = int(RATE * dur)
    x = np.linspace(0.0, 1.0, n)
    f = 560.0 + 820.0 * np.sin(math.pi * x) ** 1.15
    f *= 1.0 + 0.065 * np.sin(2.0 * math.pi * 14.0 * t(dur))
    phase = 2.0 * math.pi * np.cumsum(f) / RATE
    tone = np.sin(phase) + 0.42 * np.sin(phase * 2.0) + 0.24 * np.sin(phase * 3.0)
    phase2 = 2.0 * math.pi * np.cumsum(f * 1.013) / RATE
    tone += 0.35 * np.sin(phase2)
    hiss = bandpass(noise(dur), 1500.0, 6200.0) * 0.32
    env = np.sin(math.pi * x) ** 0.6 * adsr(dur, 0.07, 0.25, 0.62, 0.48)
    out = _echo((tone * 0.55 + hiss) * env, 0.13, 0.30)
    return saturate(out, 1.7)


def synth_undead_behemoth_roar():
    dur = 2.2
    low = _growl(46.0, 29.0, dur, wobble_hz=1.6, rasp=0.66, attack=0.14,
                 release=0.8, curve=0.8)
    mid = _growl(90.0, 52.0, dur, wobble_hz=3.8, rasp=0.62, attack=0.08,
                 release=0.6, curve=1.0)
    sub = sine(sweep(42.0, 24.0, dur, 1.7), dur) * adsr(dur, 0.1, 0.7, 0.55, 0.8)
    grind = bandpass(noise(dur), 180.0, 1800.0) * exp_env(dur, 0.06, 0.65, 1.0)
    return saturate(low * 0.78 + mid * 0.4 + sub * 0.55 + grind * 0.25, 2.4)


def synth_undead_thrower_growl():
    dur = 1.1
    base = _growl(112.0, 68.0, dur, wobble_hz=5.5, rasp=0.66, attack=0.04,
                  release=0.38, curve=1.0)
    throat = bandpass(noise(dur), 380.0, 2600.0) * adsr(dur, 0.03, dur * 0.2, 0.5, dur * 0.4)
    return saturate(base * 0.82 + throat * 0.34, 2.0)


def synth_undead_crawler_leap():
    dur = 0.62
    buf = np.zeros(int(RATE * dur))
    for i, at in enumerate((0.0, 0.045, 0.095, 0.15)):
        click = highpass(noise(0.05), 2200.0) * exp_env(0.05, 0.0, 0.010, 1.5)
        click += sine(1850.0 + i * 240.0, 0.05) * exp_env(0.05, 0.0, 0.012, 2.0) * 0.3
        place(buf, click * (0.75 - i * 0.08), at)
    growl = _growl(300.0, 170.0, dur, wobble_hz=15.0, rasp=0.74, attack=0.01,
                   release=0.24, curve=1.5)
    tt = t(dur)
    whoosh = bandpass(noise(dur), 500.0, 4200.0) * np.sin(math.pi * np.clip(tt / dur, 0, 1)) ** 1.2
    return saturate(buf + growl * 0.55 + whoosh * 0.42, 2.1)


def synth_undead_thrower_throw():
    dur = 0.95
    buf = np.zeros(int(RATE * dur))
    grunt = _growl(145.0, 72.0, 0.38, wobble_hz=8.0, rasp=0.70, attack=0.008,
                   release=0.18, curve=1.4)
    place(buf, grunt * 0.95, 0.0)
    tt = t(0.55)
    whoosh = bandpass(noise(0.55), 320.0, 3200.0) * np.sin(math.pi * tt / 0.55) ** 1.3
    place(buf, whoosh * 0.65, 0.08)
    place(buf, saturate(lowpass(noise(0.45), 360.0) * exp_env(0.45, 0.0, 0.12, 1.4) * 2.0, 2.6) * 0.5, 0.05)
    return saturate(buf, 1.9)


def synth_undead_necromancer_raise():
    dur = 1.3
    buf = np.zeros(int(RATE * dur))
    rise = sine(sweep(74.0, 190.0, dur, 1.5), dur)
    rise *= 0.55 + 0.45 * np.sin(2.0 * math.pi * 6.0 * t(dur))
    rise *= adsr(dur, 0.12, 0.35, 0.55, 0.45)
    buf += rise * 0.35
    whisper = bandpass(noise(dur), 900.0, 4300.0) * adsr(dur, 0.1, 0.35, 0.40, 0.45)
    buf += whisper * 0.35
    for i, at in enumerate((0.18, 0.42, 0.68, 0.92)):
        bone = synth_click(1300.0 + i * 170.0, 0.07, 0.012) * (0.55 - i * 0.06)
        place(buf, bone, at)
    chant = _growl(118.0, 84.0, 0.75, wobble_hz=4.4, rasp=0.34, attack=0.08,
                   release=0.30, curve=0.9)
    place(buf, chant * 0.52, 0.25)
    return saturate(_echo(buf, 0.12, 0.28), 1.8)


def synth_undead_spitter_spit():
    dur = 0.55
    buf = np.zeros(int(RATE * dur))
    tt = t(dur)
    sputter = 0.55 + 0.45 * np.sign(np.sin(2.0 * math.pi * 27.0 * tt))
    hiss = bandpass(noise(dur), 1100.0, 6000.0) * adsr(dur, 0.005, 0.12, 0.35, 0.22)
    buf += hiss * sputter * 0.75
    splat = bandpass(noise(0.28), 140.0, 1300.0) * exp_env(0.28, 0.0, 0.07, 1.5)
    place(buf, splat * 0.65, 0.14)
    place(buf, sine(sweep(170.0, 75.0, 0.25, 1.8), 0.25) * exp_env(0.25, 0.0, 0.06, 1.8) * 0.45, 0.14)
    return saturate(buf, 1.9)


def synth_undead_bloater_burst():
    dur = 1.15
    buf = np.zeros(int(RATE * dur))
    swell = _growl(68.0, 118.0, 0.32, wobble_hz=8.0, rasp=0.60, attack=0.04,
                   release=0.14, curve=1.5)
    place(buf, swell * 0.45, 0.0)
    tt = t(0.85)
    wet = bandpass(noise(0.85), 120.0, 1700.0) * exp_env(0.85, 0.002, 0.16, 1.3)
    place(buf, wet * 1.1, 0.28)
    place(buf, sine(sweep(120.0, 36.0, 0.6, 2.0), 0.6) * exp_env(0.6, 0.0, 0.14, 1.6) * 0.95, 0.29)
    splatter = highpass(noise(0.65), 1200.0) * exp_env(0.65, 0.01, 0.18, 1.2)
    place(buf, splatter * 0.35, 0.34)
    return saturate(buf, 2.2)


def synth_undead_stalker_dash():
    dur = 0.55
    tt = t(dur)
    env = np.sin(math.pi * np.clip(tt / dur, 0, 1)) ** 1.2
    whoosh = bandpass(noise(dur), 700.0, 5200.0) * env
    hiss = highpass(noise(dur), 2400.0) * env
    low = sine(sweep(180.0, 92.0, dur, 1.5), dur) * env * 0.25
    return saturate(whoosh * 0.8 + hiss * 0.32 + low, 1.8)


def synth_undead_behemoth_charge():
    dur = 1.35
    n = int(RATE * dur)
    x = np.linspace(0.0, 1.0, n)
    f = 44.0 + 42.0 * x ** 1.5
    phase = 2.0 * math.pi * np.cumsum(f) / RATE
    rumble = (np.sin(phase) + 0.45 * np.sin(phase * 2.0) + 0.22 * np.sin(phase * 3.0))
    env = np.minimum(1.0, x * 5.0) * (0.55 + 0.45 * x)
    horn = _growl(68.0, 96.0, dur, wobble_hz=2.4, rasp=0.62, attack=0.08,
                  release=0.25, curve=1.2)
    grind = bandpass(noise(dur), 250.0, 2400.0) * env
    return saturate((rumble * env * 0.62 + horn * 0.48 + grind * 0.30), 2.2)


def synth_undead_shielder_clang():
    dur = 0.65
    buf = np.zeros(int(RATE * dur))
    for f, a, d in ((520.0, 0.8, 0.18), (885.0, 0.5, 0.14), (1370.0, 0.38, 0.10),
                    (2140.0, 0.24, 0.07)):
        ring = sine(f, dur) * exp_env(dur, 0.0, d, 1.8)
        ring += 0.35 * sine(f * 1.007, dur) * exp_env(dur, 0.0, d * 0.8, 2.0)
        buf += ring * a * 0.45
    hit = highpass(noise(dur), 1800.0) * exp_env(dur, 0.0, 0.015, 1.5)
    buf += hit * 0.65
    return saturate(buf, 1.7)


def synth_undead_ghost_lady_voice():
    """Ethereal boss voice: breathy wail with a cold two-tone shimmer."""
    dur = 2.1
    n = int(RATE * dur)
    x = np.linspace(0.0, 1.0, n)
    f = 235.0 + 130.0 * np.sin(math.pi * x) ** 1.2
    f *= 1.0 + 0.025 * np.sin(2.0 * math.pi * 5.2 * t(dur))
    phase1 = 2.0 * math.pi * np.cumsum(f) / RATE
    phase2 = 2.0 * math.pi * np.cumsum(f * 1.011) / RATE
    voice = (np.sin(phase1) + 0.4 * np.sin(phase1 * 2.0) +
             0.28 * np.sin(phase2) + 0.15 * np.sin(phase1 * 3.0))
    breath = bandpass(noise(dur), 700.0, 4600.0) * 0.34
    env = np.sin(math.pi * x) ** 0.60 * adsr(dur, 0.16, 0.4, 0.55, 0.55)
    out = _echo((voice * 0.55 + breath) * env, 0.17, 0.36)
    return saturate(out, 1.6)


def synth_undead_ghost_lady_cackle():
    """High, echoed cackle: a cascade of short descending ha-ha pulses."""
    dur = 2.2
    buf = np.zeros(int(RATE * dur))
    for i in range(7):
        at = 0.02 + i * 0.24
        seg_d = 0.18 - i * 0.010
        f0 = 520.0 - i * 24.0
        f1 = 360.0 - i * 18.0
        cackle = _growl(f0, f1, seg_d, wobble_hz=24.0, rasp=0.40,
                        attack=0.008, release=0.10, curve=1.4)
        cackle = _tremolo(cackle, 31.0, 0.28)
        breath = bandpass(noise(seg_d), 1400.0, 5200.0) * exp_env(seg_d, 0.005, 0.06, 1.2)
        place(buf, (cackle * 0.85 + breath * 0.25) * (0.95 - i * 0.08), at)
    whisper = bandpass(noise(dur), 1100.0, 4800.0) * adsr(dur, 0.08, 0.4, 0.30, 0.6)
    buf += whisper * 0.12
    buf = _echo(buf, 0.13, 0.32)
    return saturate(buf, 1.8)


def synth_undead_ghost_lady_lunge():
    """Boss lunge cue: rising shriek into a heavy two-handed swipe."""
    dur = 0.85
    buf = np.zeros(int(RATE * dur))
    shriek = _growl(330.0, 760.0, 0.46, wobble_hz=13.0, rasp=0.45,
                    attack=0.015, release=0.22, curve=1.6)
    place(buf, shriek * 0.9, 0.0)
    tt = t(0.62)
    whoosh = bandpass(noise(0.62), 260.0, 3600.0)
    whoosh *= np.sin(math.pi * np.clip(tt / 0.62, 0.0, 1.0)) ** 1.2
    place(buf, whoosh * 0.72, 0.16)
    place(buf, sine(sweep(120.0, 48.0, 0.5, 1.8), 0.5) *
          exp_env(0.5, 0.0, 0.10, 1.4) * 0.75, 0.25)
    return saturate(_echo(buf, 0.09, 0.20), 2.0)


def synth_undead_phil_voice():
    """Dry stick-insect chitter with a low woody body resonance."""
    dur = 1.15
    buf = np.zeros(int(RATE * dur))
    for i in range(11):
        at = 0.02 + i * 0.085
        click = highpass(noise(0.055), 1800.0) * exp_env(0.055, 0.0, 0.010, 1.6)
        click += sine(1450.0 + (i % 4) * 220.0, 0.055) * exp_env(0.055, 0.0, 0.014, 2.0) * 0.30
        place(buf, click * (0.85 - i * 0.04), at)
    body = _growl(128.0, 92.0, dur, wobble_hz=17.0, rasp=0.55, attack=0.03,
                  release=0.35, curve=0.9)
    wood = bandpass(noise(dur), 260.0, 1500.0) * adsr(dur, 0.03, 0.20, 0.40, 0.35)
    return saturate(buf * 0.72 + body * 0.38 + wood * 0.25, 1.9)


def synth_undead_phil_attack():
    """Mantis-style rearing hiss, jaw click and forward lunge snap."""
    dur = 0.9
    buf = np.zeros(int(RATE * dur))
    rise = _growl(240.0, 720.0, 0.52, wobble_hz=20.0, rasp=0.52, attack=0.01,
                  release=0.18, curve=1.6)
    place(buf, rise * 0.82, 0.0)
    tt = t(0.55)
    snap = bandpass(noise(0.55), 360.0, 4200.0) * np.sin(math.pi * np.clip(tt / 0.55, 0, 1)) ** 1.2
    place(buf, snap * 0.65, 0.25)
    for at in (0.30, 0.39):
        place(buf, synth_click(2200.0, 0.06, 0.010) * 0.8, at)
    place(buf, sine(sweep(150.0, 55.0, 0.4, 1.8), 0.4) *
          exp_env(0.4, 0.0, 0.09, 1.5) * 0.55, 0.32)
    return saturate(buf, 1.9)


# ---------------------------------------------------------------------------
# Undead unique voice/action synthesis, isolated from the legacy RNG stream so
# existing generated effects and music remain byte-identical.
# ---------------------------------------------------------------------------

def isolated_sound(seed, fn):
    state = rng.bit_generator.state
    reseed(seed)
    try:
        return fn()
    finally:
        rng.bit_generator.state = state


def synth_supply_plane():
    dur = 3.0
    n = int(RATE * dur)
    x = np.linspace(0.0, 1.0, n)
    # Doppler fall as the transport passes overhead.
    f = 116.0 - 38.0 * x
    phase = 2.0 * math.pi * np.cumsum(f) / RATE
    engine = (np.sin(phase) + 0.4 * np.sin(phase * 2.0) +
              0.18 * np.sin(phase * 3.0) + 0.08 * np.sin(phase * 5.0))
    engine *= 0.55 + 0.45 * np.sin(2.0 * math.pi * 17.0 * t(dur))
    prop = bandpass(noise(dur), 80.0, 900.0) * 0.5
    env = np.sin(math.pi * x) ** 0.8
    return saturate((engine * 0.6 + prop) * env, 1.5)


def synth_supply_radio():
    dur = 0.42
    buf = np.zeros(int(RATE * dur))
    static = bandpass(noise(dur), 600.0, 3800.0) * exp_env(dur, 0.0, 0.10, 1.0)
    buf += static * 0.30
    for i, f in enumerate((1320.0, 1760.0)):
        beep = sine(f, 0.11) * adsr(0.11, 0.003, 0.02, 0.7, 0.03)
        place(buf, beep * 0.55, 0.04 + i * 0.13)
    return saturate(buf, 1.4)


def synth_ammo_pickup():
    dur = 0.35
    buf = np.zeros(int(RATE * dur))
    # A short metallic rattle of loose rounds in a box, then a latch click.
    for i, at in enumerate((0.0, 0.05, 0.10)):
        rattle = synth_click(1700.0 + i * 260.0, 0.08, 0.012) * (0.8 - i * 0.12)
        place(buf, rattle, at)
    place(buf, synth_click(2600.0, 0.10, 0.014), 0.22)
    place(buf, sine(920.0, 0.16) * exp_env(0.16, 0.001, 0.04, 2.0) * 0.28, 0.22)
    return saturate(buf, 1.4)


def synth_gatling_fire():
    """Short, punchy rotary-gun round with a little mechanical spin."""
    dur = 0.18
    shot = synth_gunshot(body_freq=155.0, duration=dur, punch=0.95, tail=0.06)
    whir = sine(sweep(520.0, 210.0, dur, 1.4), dur) * exp_env(dur, 0.0, 0.05, 1.6)
    chatter = synth_click(1150.0, 0.07, 0.008) * 0.55
    out = shot.copy()
    place(out, whir * 0.22, 0.0)
    place(out, chatter, 0.025)
    return saturate(out, 1.5)


def synth_rpg_launch():
    """Rocket ignition: sharp pop, low backblast and a dying exhaust hiss."""
    dur = 1.05
    out = np.zeros(int(RATE * dur))
    pop = saturate(lowpass(noise(0.25), 420.0) * exp_env(0.25, 0.0, 0.07, 1.5) * 2.4, 3.0)
    place(out, pop * 1.1, 0.0)
    place(out, sine(sweep(130.0, 42.0, 0.55, 2.0), 0.55) *
          exp_env(0.55, 0.0, 0.16, 1.6) * 0.85, 0.0)
    hiss = bandpass(noise(dur), 650.0, 5200.0)
    hiss *= exp_env(dur, 0.02, 0.35, 1.2)
    hiss *= 0.75 + 0.25 * np.sin(2.0 * math.pi * 24.0 * t(dur))
    place(out, hiss * 0.75, 0.03)
    crack = highpass(noise(0.2), 2400.0) * exp_env(0.2, 0.0, 0.03, 1.0)
    place(out, crack * 0.35, 0.0)
    return saturate(out, 1.5)


def synth_plum():
    """Grenade launcher: hollow low pressure thump with a short tube pop."""
    dur = 0.36
    buf = np.zeros(int(RATE * dur))
    # Soft pressure pop from the muzzle.
    pop = lowpass(noise(0.12), 520.0) * exp_env(0.12, 0.0, 0.028, 1.8)
    place(buf, saturate(pop * 1.6, 2.5) * 0.95, 0.0)
    # Hollow "plum" body: a quick downward pitch sweep.
    body = sine(sweep(190.0, 68.0, 0.25, 1.9), 0.25) * exp_env(0.25, 0.0, 0.065, 1.5)
    place(buf, body * 0.90, 0.010)
    # Short mechanical knock as the shell clears the tube.
    place(buf, synth_click(520.0, 0.06, 0.014) * 0.35, 0.0)
    return saturate(buf, 1.5)


def synth_ap_mine_place():
    """Flat metal mine set down: latch click and a small settling thud."""
    dur = 0.34
    buf = np.zeros(int(RATE * dur))
    place(buf, synth_click(1450.0, 0.08, 0.012) * 0.85, 0.02)
    place(buf, saturate(lowpass(noise(0.16), 500.0) *
                        exp_env(0.16, 0.0, 0.04, 1.5) * 1.5, 2.5) * 0.8, 0.07)
    place(buf, synth_click(2100.0, 0.10, 0.015) * 0.7, 0.17)
    place(buf, sine(1180.0, 0.12) * exp_env(0.12, 0.001, 0.03, 2.0) * 0.18, 0.17)
    return saturate(buf, 1.4)


def synth_supply_open():
    """Wooden cargo crate opened: latch snap, creaking lid and loot rattle."""
    dur = 0.85
    buf = np.zeros(int(RATE * dur))
    place(buf, synth_click(1650.0, 0.08, 0.012) * 0.9, 0.0)
    place(buf, synth_click(820.0, 0.12, 0.022) * 0.85, 0.06)
    # Lid hinge creak: slow pitch rise with a rough low-mid noise bed.
    creak_t = t(0.38)
    creak_f = 150.0 + 230.0 * np.sin(math.pi * creak_t / 0.38) ** 1.4
    creak_phase = 2.0 * math.pi * np.cumsum(creak_f) / RATE
    creak = (np.sin(creak_phase) + 0.35 * np.sin(creak_phase * 2.0))
    creak *= np.sin(math.pi * creak_t / 0.38) ** 0.8
    creak *= 0.55 + 0.45 * np.sin(2.0 * math.pi * 33.0 * creak_t)
    place(buf, creak * 0.22, 0.12)
    place(buf, bandpass(noise(0.42), 300.0, 2400.0) *
          exp_env(0.42, 0.03, 0.12, 1.3) * 0.45, 0.10)
    # Gear clatter inside the crate.
    for i, at in enumerate((0.42, 0.48, 0.55)):
        place(buf, synth_click(1500.0 + i * 300.0, 0.09, 0.014) *
              (0.75 - i * 0.12), at)
    return saturate(buf, 1.4)


# ---------------------------------------------------------------------------
# Music (stereo, loops seamlessly)
# ---------------------------------------------------------------------------

def stereo(left, right):
    return np.stack([left, right], axis=1).reshape(-1)


def render_track(seconds, bpm, chords, melody, bass, pad_level, arp=False):
    """Render a simple ambient/electronic loop.

    chords: list of (root_hz, [intervals]) one per bar
    melody: list of (bar, beat, semitones_from_root_of_chord, length_beats)
    bass:   list of (bar, beat, semitones, length_beats)
    """
    beat = 60.0 / bpm
    bar = 4.0 * beat
    n = int(RATE * seconds)
    L = np.zeros(n)
    R = np.zeros(n)

    def note(buf_l, buf_r, start, length, freq, amp, attack=0.01, decay=0.15,
             sustain=0.55, release=0.2, pan=0.0, detune=0.0015):
        length = max(length, 0.02)
        x = t(length)
        env = adsr(length, attack, decay, sustain, release)
        s = np.zeros_like(x)
        # A couple of slightly detuned saw-ish sines make the pad wide and warm.
        for d in (-detune, 0.0, detune):
            f = freq * (1.0 + d)
            s += np.sin(2 * np.pi * f * x) + 0.35 * np.sin(2 * np.pi * f * 2.0 * x)
            s += 0.15 * np.sin(2 * np.pi * f * 3.0 * x)
        s /= 3.0
        s *= env * amp
        gl = math.sqrt(max(0.0, 0.5 * (1.0 - pan)))
        gr = math.sqrt(max(0.0, 0.5 * (1.0 + pan)))
        place(buf_l, s * gl, start)
        place(buf_r, s * gr, start)

    def semis(root, k):
        return root * (2.0 ** (k / 12.0))

    for b, (root, intervals) in enumerate(chords):
        start = b * bar
        # Pad: root + intervals, long and soft.
        for k in intervals:
            note(L, R, start, bar * 1.02, semis(root, k), pad_level, 0.08, 0.3, 0.75, 0.4,
                 pan=(-0.35 if k % 2 else 0.35))
        # Optional arpeggio: 8th notes through the chord.
        if arp:
            step = beat / 2.0
            seq = intervals + intervals[::-1]
            for i in range(8):
                k = seq[i % len(seq)]
                note(L, R, start + i * step, step * 1.1, semis(root, k) * 2.0,
                     pad_level * 0.35, 0.005, 0.05, 0.25, 0.12,
                     pan=0.5 if i % 2 else -0.5)

    for (b, bt, k, ln) in melody:
        root = chords[b][0]
        note(L, R, b * bar + bt * beat, ln * beat, semis(root, k), 0.16,
             0.01, 0.2, 0.6, 0.25, pan=0.15)

    for (b, bt, k, ln) in bass:
        root = chords[b][0]
        start = b * bar + bt * beat
        length = ln * beat
        x = t(length)
        f = semis(root, k - 12) * 0.5
        s = (np.sin(2 * np.pi * f * x) + 0.3 * np.sign(np.sin(2 * np.pi * f * x)))
        s *= adsr(length, 0.01, 0.15, 0.7, 0.15) * 0.35
        place(L, s, start)
        place(R, s, start)

    return L, R


def make_menu_music():
    # Slow, calm loop in A minor: Am - F - C - G, 4 bars, repeated twice.
    bpm = 76
    bar = 60.0 / bpm * 4.0
    chords = [(220.00, [0, 3, 7]),      # Am
              (174.61, [0, 4, 7]),      # F
              (130.81, [0, 4, 7]),      # C
              (196.00, [0, 4, 7])] * 2  # G
    melody = [(0, 0, 12, 1.5), (0, 2, 15, 1.0), (1, 0, 12, 2.0), (1, 2.5, 10, 1.0),
              (2, 0, 19, 1.5), (2, 2, 16, 1.0), (3, 0, 14, 1.5), (3, 2, 12, 2.0),
              (4, 0, 12, 1.0), (4, 1.5, 19, 1.0), (4, 2.5, 15, 1.0),
              (5, 0, 12, 2.0), (6, 0, 16, 1.5), (6, 2, 19, 1.0), (7, 0, 12, 3.0)]
    bass = [(0, 0, 0, 3.5), (1, 0, 0, 3.5), (2, 0, 0, 3.5), (3, 0, 0, 3.5),
            (4, 0, 0, 3.5), (5, 0, 0, 3.5), (6, 0, 0, 3.5), (7, 0, 0, 3.5)]
    L, R = render_track(bar * 8, bpm, chords, melody, bass, pad_level=0.10, arp=True)
    # Seamless loop: crossfade the tail into the head.
    return seamless(L, R)


def make_game_music():
    # A little more driving, lower pad + light pulse.
    bpm = 100
    bar = 60.0 / bpm * 4.0
    chords = [(146.83, [0, 3, 7]),      # Dm
              (130.81, [0, 4, 7]),      # C
              (116.54, [0, 3, 7]),      # Bb
              (110.00, [0, 4, 7])] * 2  # A
    melody = [(0, 0, 12, 0.75), (0, 1, 15, 0.75), (0, 2, 19, 1.5),
              (1, 0, 16, 1.5), (1, 2, 12, 1.0),
              (2, 0, 15, 1.5), (2, 2, 19, 1.0),
              (3, 0, 14, 2.0), (3, 2.5, 16, 1.0),
              (4, 0, 12, 1.0), (4, 1, 15, 1.0), (4, 2, 19, 1.5),
              (5, 0, 16, 1.0), (5, 1, 19, 1.0), (5, 2, 16, 2.0),
              (6, 0, 15, 2.0), (7, 0, 14, 3.0)]
    bass = [(b, 0, 0, 1.0) for b in range(8)] + [(b, 2, 0, 1.0) for b in range(8)]
    L, R = render_track(bar * 8, bpm, chords, melody, bass, pad_level=0.13, arp=False)
    return seamless(L, R)


def seamless(L, R, overlap=1.5):
    """Crossfade the end of a loop into its start so it repeats without a click."""
    k = int(RATE * overlap)
    if k * 2 >= len(L):
        return L, R
    headL, headR = L[:k].copy(), R[:k].copy()
    fade = np.linspace(0.0, 1.0, k)
    L[-k:] = L[-k:] * (1.0 - fade) + headL * fade
    R[-k:] = R[-k:] * (1.0 - fade) + headR * fade
    return L, R


# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------

EFFECTS = {
    # combat
    "pistol_fire":        lambda: synth_gunshot(body_freq=150.0, duration=0.30, punch=0.9, tail=0.10),
    "shotgun_fire":       lambda: synth_gunshot(body_freq=95.0, duration=0.55, punch=1.35, tail=0.18),
    "dry_fire":           lambda: synth_click(1400.0, 0.07, 0.006),
    "reload":             synth_reload,
    "grenade_throw":      lambda: bandpass(noise(0.2), 500.0, 4000.0) * exp_env(0.2, 0.01, 0.05, 1.2),
    "flashbang_throw":    lambda: bandpass(noise(0.18), 900.0, 5000.0) * exp_env(0.18, 0.01, 0.04, 1.2),
    "explosion":          synth_explosion,
    "flashbang_explode":  synth_flashbang,
    # hits
    "hit_flesh":          synth_hit_flesh,
    "bullet_impact":      lambda: synth_click(900.0, 0.12, 0.025) * 0.9
                          + bandpass(noise(0.12), 400.0, 3000.0) * exp_env(0.12, 0.0, 0.02, 1.5) * 0.8,
    "player_damage":      synth_damage,
    "player_death":       synth_death,
    "enemy_death":        lambda: saturate(lowpass(noise(0.5), 600.0) * exp_env(0.5, 0.005, 0.18, 1.3) * 2.0, 3.0)
                          + sine(sweep(300.0, 80.0, 0.5), 0.5) * exp_env(0.5, 0, 0.15, 1.5) * 0.5,
    # movement
    "footstep_1":         lambda: synth_footstep("concrete"),
    "footstep_2":         lambda: synth_footstep("concrete"),
    "footstep_3":         lambda: synth_footstep("concrete"),
    "footstep_4":         lambda: synth_footstep("concrete"),
    "jump":               synth_jump,
    "land":               synth_land,
    # round / bomb
    "round_start":        synth_round_start,
    "round_end":          synth_round_end,
    "bomb_plant":         synth_plant,
    "bomb_beep":          synth_bomb_beep,
    "bomb_defuse":        synth_defuse,
    "bomb_explode":       lambda: synth_explosion(2.6) * 1.0,
    # interface
    "ui_hover":           synth_ui_hover,
    "ui_select":          synth_ui_select,
    "ui_back":            synth_ui_back,
    "pickup":             synth_pickup,
    "help":               synth_help,
    # sniper: deeper body and a longer room tail than the other rifles.
    # Kept last so adding it does not change the RNG sequence of the sounds
    # above (the generator uses one shared seeded RNG).
    "sniper_fire":        lambda: synth_gunshot(body_freq=70.0, duration=0.85, punch=1.7, tail=0.35),
    # Extra combat feedback and the bolt-action / bomb-defusal sounds. Appended
    # so the RNG sequence of the older effects stays unchanged.
    "hitmarker":          synth_hitmarker,
    "kill_bling":         synth_kill_bling,
    "sniper_bolt":        synth_sniper_bolt,
    "sniper_fire_thunder": synth_sniper_fire_thunder,
    "bomb_explode_echo":  synth_bomb_explosion_echo,
    "flame_jet":          synth_flame_jet,
    # Undead mode voices, cargo drops and ammo pickups. Appended last so the
    # RNG stream of every sound above stays unchanged.
    "undead_groan_1":     lambda: synth_undead_groan(0),
    "undead_groan_2":     lambda: synth_undead_groan(1),
    "undead_groan_3":     lambda: synth_undead_groan(2),
    "undead_attack":      synth_undead_attack,
    "undead_death":       synth_undead_death,
    "undead_boss_roar":   synth_undead_boss_roar,
    "undead_special":     synth_undead_special,
    "undead_howl":        synth_undead_howl,
    "supply_plane":       synth_supply_plane,
    "supply_radio":       synth_supply_radio,
    "ammo_pickup":        synth_ammo_pickup,
    # Previously referenced but missing effects (and the opened-crate cue).
    "gatling_fire":       synth_gatling_fire,
    "rpg_launch":         synth_rpg_launch,
    "ap_mine_place":      synth_ap_mine_place,
    "supply_open":        synth_supply_open,
    "undead_screamer":    synth_undead_screamer,
    # Per-kind undead voices and ability cues (isolated seeds preserve the
    # RNG stream of every sound above and the music tracks below).
    "undead_walker_voice":     lambda: isolated_sound(5101, synth_undead_walker_voice),
    "undead_runner_screech":   lambda: isolated_sound(5102, synth_undead_runner_screech),
    "undead_brute_roar":       lambda: isolated_sound(5103, synth_undead_brute_roar),
    "undead_crawler_chitter":  lambda: isolated_sound(5104, synth_undead_crawler_chitter),
    "undead_spitter_hiss":     lambda: isolated_sound(5105, synth_undead_spitter_hiss),
    "undead_bloater_gurgle":   lambda: isolated_sound(5106, synth_undead_bloater_gurgle),
    "undead_stalker_hiss":     lambda: isolated_sound(5107, synth_undead_stalker_hiss),
    "undead_shielder_grumble": lambda: isolated_sound(5108, synth_undead_shielder_grumble),
    "undead_howler_howl":      lambda: isolated_sound(5109, synth_undead_howler_howl),
    "undead_wraith_wail":      lambda: isolated_sound(5110, synth_undead_wraith_wail),
    "undead_juggernaut_roar":  lambda: isolated_sound(5111, synth_undead_juggernaut_roar),
    "undead_necromancer_chant":lambda: isolated_sound(5112, synth_undead_necromancer_chant),
    "undead_hound_bark":       lambda: isolated_sound(5113, synth_undead_hound_bark),
    "undead_gas_ghoul_hiss":   lambda: isolated_sound(5114, synth_undead_gas_ghoul_hiss),
    "undead_banshee_scream":   lambda: isolated_sound(5115, synth_undead_banshee_scream),
    "undead_behemoth_roar":    lambda: isolated_sound(5116, synth_undead_behemoth_roar),
    "undead_thrower_growl":    lambda: isolated_sound(5117, synth_undead_thrower_growl),
    "undead_crawler_leap":     lambda: isolated_sound(5118, synth_undead_crawler_leap),
    "undead_thrower_throw":    lambda: isolated_sound(5119, synth_undead_thrower_throw),
    "undead_necromancer_raise":lambda: isolated_sound(5120, synth_undead_necromancer_raise),
    "undead_spitter_spit":     lambda: isolated_sound(5121, synth_undead_spitter_spit),
    "undead_bloater_burst":    lambda: isolated_sound(5122, synth_undead_bloater_burst),
    "undead_stalker_dash":     lambda: isolated_sound(5123, synth_undead_stalker_dash),
    "undead_behemoth_charge":  lambda: isolated_sound(5124, synth_undead_behemoth_charge),
    "undead_shielder_clang":   lambda: isolated_sound(5125, synth_undead_shielder_clang),
    "undead_ghost_lady_voice": lambda: isolated_sound(5126, synth_undead_ghost_lady_voice),
    "undead_ghost_lady_cackle":lambda: isolated_sound(5127, synth_undead_ghost_lady_cackle),
    "undead_ghost_lady_lunge": lambda: isolated_sound(5128, synth_undead_ghost_lady_lunge),
    "undead_phil_voice":       lambda: isolated_sound(5130, synth_undead_phil_voice),
    "undead_phil_attack":      lambda: isolated_sound(5131, synth_undead_phil_attack),
    # FPV drone rotor hum (looped by repeated short positional plays).
    "drone_hum":               lambda: isolated_sound(5200, synth_drone_hum),
    # Grenade launcher firing thump.
    "plum":                    lambda: isolated_sound(5301, synth_plum),
}


def main(argv):
    check_only = "--check" in argv
    if check_only:
        missing = []
        expected = [os.path.join(EFFECTS_DIR, n + ".wav") for n in EFFECTS]
        expected += [os.path.join(MUSIC_DIR, n + ".wav") for n in ("menu", "game")]
        for p in expected:
            if not os.path.isfile(p):
                missing.append(os.path.relpath(p, ROOT))
        if missing:
            print("Missing audio files:")
            for m in missing:
                print("  " + m)
            return 1
        print("All %d audio files present." % len(expected))
        return 0

    os.makedirs(EFFECTS_DIR, exist_ok=True)
    os.makedirs(MUSIC_DIR, exist_ok=True)

    # Each footstep is the same synthesizer with a fresh noise seed so the
    # four steps don't sound like an exact copy.
    for i, name in enumerate(("footstep_1", "footstep_2", "footstep_3", "footstep_4")):
        reseed(1000 + i)
        write_mono(name, EFFECTS[name]())
    reseed(20251031)

    for name, fn in EFFECTS.items():
        if name.startswith("footstep_"):
            continue
        write_mono(name, fn())
        print("effects/%s.wav" % name)

    L, R = make_menu_music()
    write_wav(os.path.join(MUSIC_DIR, "menu.wav"), stereo(L, R) * 0.7, channels=2)
    print("music/menu.wav")

    L, R = make_game_music()
    write_wav(os.path.join(MUSIC_DIR, "game.wav"), stereo(L, R) * 0.7, channels=2)
    print("music/game.wav")

    print("Done: %d effects in %s" % (len(EFFECTS), os.path.relpath(EFFECTS_DIR, ROOT)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
