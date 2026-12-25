#!/usr/bin/env python3
"""Render the original CC0 INKSTORM one-shots and their C index.

From the project root, with FFmpeg (libvorbis) on PATH:
uv run --with numpy==2.5.5 --with scipy==1.18.1 tools/generate_sfx.py

Durations and gesture offsets are in seconds. Decay constants are amplitude
e-folding times. Keep the generator and the generated bank and index together.
"""

import subprocess
from pathlib import Path

import numpy as np
from scipy import signal

ROOT = Path(__file__).resolve().parents[1]
RATE = 44100
D, G, A = 293.6648, 391.9954, 440.0
BED, SMALL, MID, BIG, RARE = range(5)
rng = np.random.default_rng(0x51A73)
tau = 2 * np.pi


def clock(length):
    return np.arange(round(length * RATE)) / RATE


def unit(x):
    return x / max(1e-9, np.max(abs(x)))


def band(x, lo, hi, order=2):
    return signal.sosfilt(signal.butter(order, [lo, hi], "bandpass", fs=RATE, output="sos"), x)


def air(t, lo, hi):
    x = band(rng.standard_normal(t.size), lo, hi)
    return x / max(1e-9, np.std(x))


def shape(t, attack, decay):
    return -np.expm1(-t / attack) * np.exp(-t / decay)


def place(dst, at, src, gain=1):
    i = round(at * RATE)
    n = min(len(src), len(dst) - i)
    if n > 0:
        dst[i : i + n] += src[:n] * gain


def mix(length, *parts):
    x = np.zeros(round(length * RATE))
    for part in parts:
        place(x, *part)
    return x


def modes(t, f, ratios, amps, decay, damping, split=0, bend=0):
    # Frequency falls with the tension after the strike. Higher modes lose
    # energy faster; imperfectly circular castings split each pair of modes.
    phase = tau * f * (t + bend * 0.028 * (1 - np.exp(-t / 0.028)))
    y = np.zeros_like(t)
    for r, a in zip(ratios, amps, strict=True):
        if f * r > 15800:
            continue
        wave = np.sin(r * phase)
        if split:
            delta = split if r == 1 else split * rng.uniform(0.57, 1.49) * r**0.42
            wave += rng.uniform(0.45, 0.83) * np.sin(r * phase + tau * delta * t)
        y += a * wave * np.exp(-t * r**damping / decay)
    return y


def wood(f, length=0.28, bamboo=False):
    t = clock(length)
    # The air column outlasts the much brighter flexural modes of the culm.
    ratios = (
        [1, 1.94, 2.71, 3.12, 4.63, 5.89, 7.42, 9.28]
        if bamboo
        else [1, 1.48, 2.755, 3.82, 5.39, 6.87, 8.95, 11.24]
    )
    body = modes(
        t, f, ratios, [1, 0.39, 0.56, 0.27, 0.21, 0.22, 0.13, 0.08], length / 5, 1.23, bend=0.025
    )
    tap = air(t, 640, 8000) * shape(t, 0.00023, 0.0039)
    return unit(body * -np.expm1(-t / 0.00049) + 0.44 * tap)


def clap():
    return mix(
        0.096,
        (0, wood(2180, 0.086)),
        (0.00073, wood(3160, 0.06), 0.71),
        (0.0019, wood(930, 0.062), 0.74),
    )


def drum(f, length=0.48, bend=0.29, stick=0.27):
    t = clock(length)
    skin = modes(
        t,
        f,
        [1, 1.59, 2.14, 2.296, 2.65, 2.92, 3.51, 4.1, 5.72, 7.03],
        [1, 0.55, 0.31, 0.24, 0.33, 0.23, 0.18, 0.12, 0.094, 0.055],
        length * 0.215,
        0.91,
        bend=bend,
    )
    rim = air(t, 480, 4600) * shape(t, 0.00035, 0.0065)
    shell = air(t, 110, 670) * shape(t, 0.0008, 0.033)
    return unit(skin * -np.expm1(-t / 0.0012) + stick * (rim + 0.88 * shell))


def metal(f, length, kind="rin", beat=2.3):
    t = clock(length)
    ratios = {
        "rin": [1, 2.687, 4.79, 5.83, 7.41, 9.74, 12.13, 14.04],
        "suzu": [1, 1.497, 2.23, 2.94, 3.82, 4.31, 5.37, 6.58],
        "kane": [1, 1.51, 2.34, 2.79, 3.31, 4.68, 6.93, 8.31],
        "mirror": [1, 1.081, 1.46, 1.83, 2.319, 2.91, 3.14, 4.19],
        "bonsho": [1, 1.87, 2.447, 2.93, 4.082, 5.29, 7.16, 9.875],
    }[kind]
    soft = kind in ("rin", "bonsho")
    body = modes(
        t,
        f,
        ratios,
        [1, 0.32 if soft else 0.65, 0.37, 0.24, 0.19, 0.13, 0.11, 0.065],
        length * 0.28,
        0.73,
        split=beat,
    )
    hit = air(t, 380, 2700 if soft else 7400) * shape(t, 0.00023, 0.007)
    return unit(body * -np.expm1(-t / (0.004 if soft else 0.0008)) + (0.27 if soft else 0.49) * hit)


def pluck(f, length=0.62, kind="koto"):
    t = clock(length)
    b, pos, buzz = {
        "koto": (0.00014, 0.19, 0.06),
        "shamisen": (0.00027, 0.115, 0.32),
        "biwa": (0.00044, 0.153, 0.52),
    }[kind]
    pos += rng.uniform(-0.013, 0.013)
    string = np.zeros_like(t)
    # A stiff string plucked at pos has nodes at multiples of 1/pos.
    for n in range(1, 36):
        hz = f * n * np.sqrt((1 + b * n * n) / (1 + b))
        if hz > 14500:
            break
        env = np.exp(-t * (2.8 + n**1.26 * 0.68) / length)
        string += (
            np.sin(tau * hz * (t + 0.00028 * (1 - np.exp(-t / 0.018))))
            * env
            * np.sin(np.pi * n * pos)
            / n**1.27
        )
    # Intermittent bridge contact (sawari), with a larger contact area for biwa.
    rasp = band(np.maximum(string - 0.18, 0), 1120, 7100)
    pick = air(t, 1100, 6400) * shape(t, 0.00028, 0.005)
    body = band(string, 290, 860) * 0.23 + band(string, 900, 1470) * 0.16
    return unit(string + buzz * unit(rasp) + body + (0.22 + buzz * 0.45) * pick)


def breath(f, length, kind="shinobue"):
    t = clock(length)
    horn = kind == "hora"
    rough = kind == "shaku"
    wind = air(t, 160 if horn else 580, 2850 if horn else 5900)
    drift = np.interp(t, t[::385], rng.standard_normal(len(t[::385])))
    pressure = 1 + 0.064 * drift + 0.07 * np.sin(tau * (5.6 * t + 0.36 * t * t))
    pitch = 1 + 0.0045 * drift + 0.009 * np.sin(tau * 5.2 * t) - 0.057 * np.exp(-t / 0.019)
    if horn:
        # A lip change between two adjacent resonances, with a breath break.
        pitch += 0.498 / (1 + np.exp(-(t - 0.16) / 0.005))
        pressure *= 1 - 0.66 * np.exp(-(((t - 0.16) / 0.019) ** 2))
    if rough:
        pressure *= 0.87 + 0.13 * np.sin(tau * 33 * t)
        pitch *= 1 - 0.048 * t / length
    phase = tau * f * np.cumsum(pitch) / RATE
    wave = np.zeros_like(t)
    for n in range(1, 17 if horn else 8):
        if n * f > 14000:
            break
        a = (1.7 if horn and 2 <= n <= 4 else 1) / n ** (1.1 if horn else 1.8)
        wave += a * np.sin(n * phase + 0.012 * n * wind)
    hiss = 0.42 if rough else 0.095
    jet = air(t, f * 0.89, f * 1.115) + 0.52 * air(t, 1.8 * f, 2.18 * f)
    source = jet + wind * 0.26 if kind == "spirit" else wave + hiss * (wind + jet)
    return unit(
        source
        * pressure
        * -np.expm1(-t / (0.022 if horn else 0.009))
        * np.minimum(1, (length - t) / (0.39 * length))
    )


def texture(length, lo, hi, grain=0.012, rise=0.006):
    t = clock(length)
    knots = t[:: round(grain * RATE)]
    rub = np.interp(t, knots, rng.uniform(0.2, 1, len(knots)))
    return unit(air(t, lo, hi) * rub * shape(t, rise, length / 3.7))


def scatter(length, n, make, lo=0.008, hi=0.02):
    y = mix(length)
    at = 0
    for i in range(n):
        place(y, at, make(i), rng.uniform(0.52, 1) * (1 - 0.42 * i / n))
        at += rng.uniform(lo, hi)
    return unit(y)


def bells():
    return scatter(0.73, 11, lambda i: metal(rng.choice([D, G, A]) * 4, 0.45, "suzu", 5 + i))


def flame(length):
    embers = scatter(length, round(length * 71), lambda i: texture(0.024, 820, 5700, 0.002, 0.0004))
    return mix(
        length,
        (0, texture(length, 88, 810, 0.023, 0.022)),
        (0, embers, 0.23),
        (0, texture(length * 0.7, 430, 2400, 0.009, 0.001), 0.52),
    )


def drop(f, length):
    t = clock(length)
    # Damped bubble, followed by a much quieter splash.
    water = modes(
        t, f, [1, 2.01, 3.54, 5.38], [1, 0.26, 0.15, 0.071], length / 5.8, 1.05, bend=-0.065
    )
    return unit(water * -np.expm1(-t / 0.0014) + 0.24 * air(t, 1240, 4600) * shape(t, 0.001, 0.009))


def creak(f, length):
    y = mix(length)
    at = 0
    while at < length * 0.82:
        place(y, at, wood(f * rng.uniform(0.91, 1.07), 0.064), rng.uniform(0.27, 1))
        at += rng.uniform(0.004, 0.03) * (1.2 - at / length)
    return unit(y)


def gliss(notes, step, length=0.74):
    return mix(length, *((i * step, pluck(f), 0.9**i) for i, f in enumerate(notes)))


def room(x, garden=False):
    # Sparse early reflections give way to a dark diffuse tail outdoors.
    t = clock(0.36 if garden else 0.18)
    ir = air(t, 140, 4400) * shape(t, 0.035, 0.045 if garden else 0.024)
    ir[:400] = 0
    ir *= 0.11 / np.linalg.norm(ir)
    for i, gain in enumerate([0.14, -0.09, 0.072, -0.05, 0.036]):
        ir[round(RATE * (0.013 + i * 0.009) * (1.8 if garden else 1))] += gain
    return x + signal.fftconvolve(x, ir)[: len(x)]


def ink():
    for i, length in enumerate([1.2, 1.5, 2.6]):
        x = mix(
            length,
            (0, texture(0.06, 410, 4200, 0.007, 0.001), 0.66),
            (0.075, drum(D, 0.39, 0.11, 0.33)),
            (0.075, metal(D * 4, 1.15), 0.34),
        )
        if i:
            place(x, 0.075, drum(550, 0.28, 0.085, 0.68), 0.74)
            place(x, 0.115, gliss([D, G, A], 0.04, 1.28), 0.65)
        if i == 2:
            place(x, 0.145, metal(D / 4, 2.45, "bonsho", 0.91), 0.72)
            place(x, 0.212, bells(), 0.4)
        yield ["enso", "enso_big", "enso_grand"][i], MID + i, x
    for key, f in zip(["d", "g", "a", "high"], [D, G, A, D * 2], strict=True):
        # The short contact lives at 2–3 kHz. Let the lower body of the
        # clappers carry weight under the ringing bell, especially on D7.
        strike = mix(
            0.55,
            (0, clap()),
            (0.001, wood(556, 0.104), 0.71),
            (0.005, metal(f * 4, 0.545, "suzu", 5), 0.34),
        )
        if key == "high":
            place(strike, 0.005, metal(D * 4, 0.41, "suzu", 5), 0.18)
        yield "just_" + key, BIG, strike
    yield (
        "deflect",
        SMALL,
        mix(
            0.12,
            (0, wood(735, 0.116, True)),
            (0.009, wood(516, 0.082, True), 0.49),
            (0, texture(0.08, 1190, 6100, 0.003, 0.0003), 0.39),
        ),
    )


def enemies():
    yield "spirits", BED, breath(2 * G, 1.12, "spirit")
    yield (
        "fuse",
        SMALL,
        mix(
            0.069,
            (0, texture(0.065, 1600, 8100, 0.002, 0.0004)),
            (0.012, texture(0.037, 770, 5600, 0.003, 0.0003), 0.67),
        ),
    )
    for i in range(3):
        shards = scatter(0.32, 7 + i, lambda _: wood(rng.uniform(1510, 4980), 0.088), 0.004, 0.017)
        yield (
            f"blast_{i + 1}",
            BIG,
            mix(
                0.82,
                (0, drum(45, 0.76, 10 / 45, 0.5)),
                (0, shards, 0.54),
                (0.018, texture(0.78, 110, 1930), 0.64),
            ),
        )
    yield (
        "tanuki",
        MID,
        mix(
            0.69,
            (0, drum(195, 0.23, 0.19, 0.13)),
            (0.151, drum(285, 0.24, 0.24, 0.14), 0.8),
            (0.218, breath(G * 2, 0.095), 0.29),
            (0.281, breath(A * 2, 0.26), 0.37),
        ),
    )
    coins = scatter(
        0.81, 15, lambda _: metal(rng.uniform(1660, 2210), 0.23, "kane", 13), 0.013, 0.04
    )
    yield (
        "treasure",
        RARE,
        mix(
            1.81,
            (0, coins, 0.68),
            (0.017, gliss([D, G, A, 2 * D, 2 * G, 2 * A, 4 * D], 0.051, 1.1)),
            (0.387, metal(4 * D, 1.42, "kane"), 0.49),
        ),
    )
    yield (
        "escape",
        MID,
        mix(
            0.69,
            (0, drum(104, 0.22)),
            (0.061, drum(86, 0.31), 0.67),
            (0.122, drum(76, 0.41), 0.41),
            (0.073, texture(0.61, 620, 4100, 0.029), 0.44),
        ),
    )
    for key, f in zip(["g", "a", "d"], [G, A, D * 2], strict=True):
        yield (
            "daruma_" + key,
            BIG,
            mix(
                0.55,
                (0, wood(f, 0.41)),
                (0.118, wood(608, 0.109), 0.4),
                (0.205, wood(496, 0.098), 0.25),
                (0.26, wood(415, 0.087), 0.16),
            ),
        )
    yield "mirror", MID, metal(A * 2, 0.88, "mirror", 3)
    dirt = scatter(0.59, 43, lambda _: wood(rng.uniform(280, 1400), 0.059), 0.002, 0.021)
    yield "wall_guard", MID, mix(0.19, (0, wood(171, 0.13)), (0.014, dirt, 0.24))
    yield (
        "wall_warn",
        MID,
        mix(
            0.88,
            (0, creak(113, 0.28)),
            (0.196, creak(146, 0.49), 0.72),
            (0, texture(0.84, 73, 380), 0.9),
        ),
    )
    yield (
        "wall_rise",
        MID,
        mix(0.63, (0, drum(73, 0.61)), (0, dirt, 0.4), (0, texture(0.49, 65, 560), 0.64)),
    )
    yield "wall_sink", MID, mix(0.74, (0, dirt), (0.023, texture(0.61, 176, 1300), 0.78))
    yield (
        "wall_crumble",
        MID,
        mix(0.81, (0, wood(117, 0.22)), (0.02, dirt, 0.91), (0.026, texture(0.71, 85, 980), 0.78)),
    )


def stage():
    yield (
        "shishiodoshi",
        BIG,
        mix(
            1.26,
            (0, drop(G * 2, 0.135), 0.37),
            (0.048, texture(0.16, 560, 4600), 0.26),
            (0.15, wood(420, 0.54, True)),
            (0.158, wood(1950, 0.064), 0.49),
            (0.228, wood(410, 0.31, True), 0.25),
            (0.309, texture(0.94, 167, 2380, 0.031, 0.095), 0.63),
        ),
    )
    hands = mix(
        0.16, (0, texture(0.105, 760, 5700, 0.002, 0.0006)), (0.003, wood(620, 0.092), 0.62)
    )
    yield "torii", MID, mix(0.81, (0, bells(), 0.75), (0.132, hands))
    for elem in ("fire", "storm"):
        x = mix(
            2.31,
            *((i * 0.07, metal(f * 2, 0.82, "kane"), 0.64) for i, f in enumerate([D, G, A])),
            (0.213, metal(D / 4, 2.09, "bonsho", 1.28)),
        )
        if elem == "fire":
            place(x, 0.235, flame(1.25), 0.91)
        else:
            place(x, 0.238, texture(1.58, 44, 366, 0.045), 1.21)
            place(x, 0.392, drum(78, 0.94), 0.74)
        yield "trinity_" + elem, RARE, x


def milestones():
    horn = breath(D / 2, 0.474, "hora")
    signs = {
        "arrows": creak(510, 0.53),
        "pincer": mix(0.68, (0, drum(123, 0.39)), (0.152, drum(85, 0.49))),
        "river": mix(
            0.83,
            (0, breath(2 * A, 0.54), 0.68),
            *((0.085 + i * 0.068, drum(100 + i, 0.24), 0.51) for i in range(7)),
        ),
        "march": mix(0.65, *((i * 0.162, wood(350 + i * 4, 0.22)) for i in range(3))),
        "charge": mix(
            0.64, *((i * 0.066, drum(255 + i, 0.17, 0.11, 0.62), 0.61 + 0.06 * i) for i in range(7))
        ),
        "ring": mix(0.97, (0, bells()), (0.126, metal(A * 2, 0.81, "kane"), 0.81)),
    }
    for name, sign in signs.items():
        yield (
            "formation_" + name,
            BIG,
            mix(0.44 + len(sign) / RATE, (0, horn), (0.407, unit(sign), 0.87)),
        )
    yield "calm", SMALL, mix(0.86, (0, drop(2 * D, 0.49)), (0.212, drop(2 * A, 0.62), 0.73))
    yield (
        "trial",
        MID,
        mix(0.78, (0, metal(D / 4, 0.32, "bonsho")), (0.069, pluck(D / 2, 0.69, "biwa"))),
    )
    crest = mix(
        0.79, (0, clap()), (0.091, clap(), 0.87), (0.121, gliss([D, A, 2 * D], 0.064), 0.88)
    )
    yield (
        "phoenix",
        BIG,
        mix(
            0.38,
            (0, breath(D * 2, 0.131)),
            (0.06, breath(G * 2, 0.12)),
            (0.12, breath(A * 2, 0.25)),
        ),
    )
    yield "scorched", BIG, flame(0.31)
    yield (
        "raijin",
        BIG,
        mix(
            1.29,
            (0, crest),
            (0.181, drum(82, 0.76)),
            (0.307, drum(61, 0.93)),
            (0.226, texture(0.86, 51, 1130), 0.73),
        ),
    )
    yield (
        "storm_eye",
        BIG,
        mix(1.19, (0, crest), (0.097, texture(1.07, 146, 1480, 0.051, 0.153), 1.16)),
    )
    yield "hail", BIG, scatter(0.27, 6, lambda _: wood(rng.uniform(590, 1170), 0.095), 0.012, 0.026)
    yield "typhoon", BIG, mix(1.13, (0, crest), (0.161, breath(D, 0.93, "shaku"), 1.17))
    yield "selfless", BIG, metal(D * 2, 1.23, "rin", 1.4)
    yield (
        "dragon",
        RARE,
        mix(
            1.53,
            (0, crest),
            (0.201, breath(D / 2, 1.29, "shaku"), 0.94),
            *((0.202 + i * 0.081, drum(97 - 4 * i, 0.51), 0.69 + 0.046 * i) for i in range(8)),
        ),
    )
    yield (
        "ougi_card",
        RARE,
        mix(
            1.38,
            *((at, clap(), 0.75) for at in [0, 0.135, 0.232, 0.296, 0.34]),
            (0.389, drum(68, 0.96)),
            (0.427, gliss([D, A, 2 * D], 0.089, 0.94)),
        ),
    )
    yield (
        "gold",
        MID,
        mix(1.06, (0, metal(2060, 0.246, "kane", 11), 0.67), (0.078, metal(A * 2, 0.98))),
    )
    yield (
        "goal",
        MID,
        mix(
            0.93,
            (0, wood(232, 0.143)),
            (0, texture(0.14, 310, 3900, 0.003, 0.001), 0.48),
            (0.041, metal(D * 2, 0.88), 0.55),
        ),
    )
    yield (
        "scroll",
        SMALL,
        mix(
            0.46,
            (0, texture(0.4, 421, 4320, 0.012, 0.002)),
            (0.112, texture(0.3, 655, 5500, 0.018, 0.048), 0.72),
            (0.308, wood(365, 0.13), 0.33),
        ),
    )


def battle():
    yield "kill", SMALL, drum(136, 0.245, 0.25, 0.25)
    for voice in ("koto", "shamisen", "orb"):
        for suffix, f in [("low", D), ("high", A)]:
            y = drop(2 * f, 0.167) if voice == "orb" else pluck(f, 0.399, voice)
            yield f"{voice}_{suffix}", SMALL, y
    yield "harmonic", SMALL, pluck(4 * D, 0.31)
    yield "offbeat", BED, drum(255, 0.176, 0.09, 0.55)
    yield "pulse_kane", BED, metal(2 * A, 0.235, "kane")
    yield (
        "heartbeat",
        SMALL,
        mix(0.57, (0, drum(68, 0.31, 0.17, 0.09)), (0.184, drum(79, 0.36, 0.13, 0.07), 0.65)),
    )
    yield (
        "slam",
        MID,
        mix(
            0.37,
            (0, drum(85, 0.35)),
            (0, wood(193, 0.124), 0.78),
            (0.004, texture(0.21, 130, 1570), 0.52),
        ),
    )
    yield "ignite", SMALL, flame(0.217)


def render():
    bank = []
    index = []
    offset = 0
    for score in (ink, enemies, stage, milestones, battle):
        for name, tier, y in score():
            # Leave space for Vorbis pre-echo outside each playback window.
            gap = np.zeros(1024)
            y = band(y, 34, 11300)
            if name.startswith("enso"):
                pos = round(0.06 * RATE)
                y[pos - 132 : pos] *= np.linspace(1, 0, 132)
                y[pos : round(0.075 * RATE)] = 0
                y = np.concatenate((y[:pos], room(y[pos:])))
            else:
                y = room(y, name in ("shishiodoshi", "calm"))
            y *= np.minimum(1, np.arange(len(y), 0, -1) / min(0.035 * RATE, len(y) / 5)) ** 2
            y *= np.minimum(1, np.arange(len(y)) / 12)
            y = 0.82 * unit(y)
            # Equalise the strongest 100 ms, not the whole reverberant tail.
            sums = np.cumsum(np.pad(y * y, (4410, 0)))
            rms = np.sqrt(np.max(sums[4410:] - sums[:-4410]) / 4410)
            gain = 10 ** ((-21 + [-20, -9, -4, 0, 3][tier]) / 20) / rms
            index.append((name.upper(), offset + len(gap), len(y), tier, gain))
            bank.extend((gap, y))
            offset += len(gap) + len(y)
    bank.append(gap)
    pcm = np.concatenate(bank).astype("<f4")
    path = ROOT / "assets/audio/sfx_bank.ogg"
    subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-y",
            "-f",
            "f32le",
            "-ar",
            str(RATE),
            "-ac",
            "1",
            "-i",
            "-",
            "-bitexact",
            "-serial_offset",
            "715",
            "-c:a",
            "libvorbis",
            "-q:a",
            "5",
            str(path),
        ],
        input=pcm.tobytes(),
        check=True,
    )
    if path.stat().st_size > 1_000_000:
        raise ValueError("Sound bank exceeds budget")
    print(
        f"{len(index)} cues, {len(pcm)} frames, {len(pcm) / RATE:.2f}s, {path.stat().st_size} bytes"
    )
    banner = "/* Generated by tools/generate_sfx.py. Keep in sync with sfx_bank.ogg. */\n"
    header = (
        banner
        + """#ifndef INK_SAMPLE_BANK_H
#define INK_SAMPLE_BANK_H

#include <stdint.h>

"""
    )
    header += f"#define AUDIO_BANK_FRAMES {len(pcm)}u\n\ntypedef enum {{\n"
    header += "".join(f"    SFX_{name},\n" for name, *_ in index)
    header += """    SFX_COUNT
} AudioSampleId;

typedef struct {
    uint32_t offset;
    uint32_t frames;
    uint8_t tier;
    float gain;
} AudioClip;

extern const AudioClip k_audio_clips[SFX_COUNT];

#endif
"""
    source = (
        banner
        + """#include "sample_bank.h"

const AudioClip k_audio_clips[SFX_COUNT] = {
"""
    )
    for name, start, n, tier, gain in index:
        source += f"    [SFX_{name}] = {{{start}u, {n}u, {tier}, {gain:.7f}f}},\n"
    source += "};\n"
    (ROOT / "src/audio/sample_bank.h").write_text(header, encoding="utf-8")
    (ROOT / "src/audio/sample_bank.c").write_text(source, encoding="utf-8")


if __name__ == "__main__":
    render()
