#!/usr/bin/env python3
"""uv run --with numpy==2.3.5 --with scipy==1.17.0 tools/generate_sfx.py"""

import hashlib
import subprocess
import warnings
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from scipy import signal
from scipy.io import wavfile

ROOT = Path(__file__).resolve().parents[1]
CACHE = ROOT / "build/foley"
RATE = 44100
GAP = 1024


def fetch(line):
    key, digest, url = line.split()
    path = CACHE / (key + ".wav")
    if not path.exists():
        data = subprocess.check_output(["curl", "-fsSL", "--retry", "4", url])
    else:
        data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"SHA-256 mismatch: {key}")
    if not path.exists():
        path.write_bytes(data)
    return key, path


def ms(t):
    return round(RATE * t / 1000)


def filter_audio(x, hz, mode):
    return signal.sosfilt(signal.butter(3, hz, mode, fs=RATE, output="sos"), x)


CUTS = {
    "wet": (4720, 4120, 195),
    "spin": (385, 272, 298),
    "paper": (415, 0, 29),
    "cut": (126, 127, 235),
    "chips": (185, 472),
}


def recordings():
    CACHE.mkdir(parents=True, exist_ok=True)
    lines = Path(__file__).with_name("sfx_sources.txt").read_text().splitlines()
    groups = {}
    with ThreadPoolExecutor(4) as pool:
        paths = list(pool.map(fetch, lines))
    for key, path in paths:
        family, index = key[:-1], int(key[-1])
        with warnings.catch_warnings():
            warnings.filterwarnings(
                "ignore", "Chunk .* not understood", wavfile.WavFileWarning
            )
            sr, x = wavfile.read(path)
        start = CUTS.get(family, [0] * 4)[index] * sr // 1000
        x = x[start : start + 3 * sr].astype(float)
        if x.ndim == 2:
            x = x.mean(axis=1)
        x = signal.resample_poly(x, RATE, sr)
        x = filter_audio(
            x, 150 if family in ("cut", "paper", "rub", "hit", "wet") else 36, "high"
        )
        onset = np.flatnonzero(abs(x) > 0.06 * max(abs(x[: ms(550)])))[0]
        groups.setdefault(family, []).append(x[max(0, onset - 12) :])
    return groups


@dataclass(frozen=True)
class Layer:
    family: str
    level: float = 1
    rate: float = 1
    delay: int = 0
    length: int = 2000
    variant: int = 0


def mix(sources, layers, take, frames, tier):
    out = np.zeros(frames)
    for layer in layers:
        group = sources[layer.family]
        src = group[(take + layer.variant) % len(group)]
        start = ms(layer.delay)
        rate = layer.rate
        if layer.family in ("log", "wood", "bass", "gong", "skin"):
            rate *= (1, 0.961, 1.046, 1.019)[take]
        n = min(frames - start, ms(layer.length), int(len(src) / rate))
        if n <= 0:
            raise ValueError(layer)
        x = np.interp(np.arange(n) * rate, np.arange(len(src)), src)
        x *= np.minimum(1, np.arange(n) / 22)
        x *= np.sin(np.minimum(1, np.arange(n, 0, -1) / (n * 0.48)) * np.pi / 2) ** 2
        out[start : start + n] += layer.level * x / abs(x).max()
    out = filter_audio(out, 5500 if tier < 2 else 8400, "low")
    b, a = signal.iirpeak(3200, 0.85, fs=RATE)
    out -= (0.59 if tier < 2 else 0.48) * signal.lfilter(b, a, out)
    out = np.tanh(1.45 * out / abs(out).max())
    energy = np.cumsum(np.pad(out**2, (ms(100), 0)))
    rms = np.sqrt(max(energy[ms(100) :] - energy[: -ms(100)]) / ms(100))
    return out * min(0.8 / abs(out).max(), 0.155 / rms)


def score(add):
    L = Layer
    for i, name in enumerate(("enso", "enso_big", "enso_grand")):
        tail = [L("string", 0.47, 0.94, 100), L("gong", 0.42, 0.79, 152)]
        add(
            name,
            580 + i * 250,
            2 + i,
            -24 + i * 2,
            2,
            L("air", 0.7, 0.8),
            L("drum", 1, 1.55, 50, variant=i),
            *tail[:i],
        )
    for i, name in enumerate(("just_d", "just_g", "just_a", "just_high")):
        rate = (1, 1.11, 1.22, 1.33)[i]
        add(
            name,
            425,
            6,
            -17,
            3,
            L("stick", 1, 0.78 * rate),
            L("snap", 0.51, 0.72),
            L("bell", 0.3, 0.54 * rate, 7, variant=2),
            L("jingle", 0.14, 0.76, 11),
        )
    add(
        "deflect",
        113,
        1,
        -30,
        3,
        L("wood", 1, 0.87),
        L("snap", 0.51, 0.83, 2),
        L("air", 0.22, 1.3),
    )
    add("spirits", 960, 0, -44, 3, L("spin", 1, 0.58), L("scrape", 0.15, 1.48, 70))
    add("fuse", 62, 1, -34, 3, L("wet", 0.84, 1.31), L("cut", 0.55, 1.6))
    for i in range(3):
        add(
            f"blast_{i + 1}",
            555,
            3,
            -23,
            1,
            L("snap", 0.9, 0.45, variant=i),
            L("chips", 0.78, 0.9, 18, variant=i),
            L("bass", 1, 0.88, 6, variant=i),
            L("paper", 0.35, 0.5, 50, variant=i),
        )
    add("tanuki", 460, 2, -25, 1, L("skin"), L("skin", 0.86, 1.42, 128, variant=2))
    add(
        "treasure",
        970,
        4,
        -21,
        1,
        L("log"),
        L("chips", 0.66, 1.35, 28),
        L("jingle", 0.76, 0.82, 76),
        L("wire", 0.72, 1.06, 220),
    )
    add(
        "escape",
        440,
        2,
        -26,
        1,
        L("skin"),
        L("skin", 0.65, 0.85, 90, variant=1),
        L("skin", 0.39, 0.74, 166, variant=2),
        L("paper", 0.5, 0.82, 105),
    )
    for i, tone in enumerate("gad"):
        add(
            "daruma_" + tone,
            320,
            2,
            -24,
            2,
            L("log", 1, 1.15 + i * 0.25),
            L("wood", 0.72, 0.6 + i * 0.12),
            L("log", 0.41, 1, 93, variant=1),
            L("log", 0.23, 1, 157, variant=2),
        )
    add("mirror", 484, 5, -23, 2, L("bell", 1, 0.52), L("scrape", 0.55, 1.34, 13))
    add("wall_guard", 139, 1, -31, 3, L("hit", 1, 0.71), L("skin", 0.8, 0.75))
    add("wall_warn", 615, 5, -23, 2, L("chips", 0.83, 0.47), L("scrape", 0.72, 0.55))
    add("wall_rise", 410, 2, -25, 2, L("bass"), L("cut", 0.54, 0.42))
    add("wall_sink", 398, 2, -27, 2, L("paper", 1, 0.55), L("log", 0.47, 0.8, 112))
    add(
        "wall_crumble",
        467,
        2,
        -24,
        2,
        L("chips", 1, 0.68),
        L("hit", 0.83, 0.55),
        L("drum", 0.72, 0.84, 22),
    )
    add(
        "shishiodoshi",
        772,
        3,
        -23,
        3,
        L("wet", 0.47),
        L("log", 1, 1.55, 91),
        L("wood", 0.85, 0.55, 93),
        L("spin", 0.29, 0.65, 148),
    )
    add(
        "torii",
        606,
        2,
        -25,
        2,
        L("clap"),
        L("jingle", 0.63, 0.74, 18),
        L("bell", 0.29, 0.67, 43),
    )
    for name, tail in (("fire", "cut"), ("storm", "bass")):
        add(
            "trinity_" + name,
            930,
            4,
            -20,
            1,
            L("bell", 0.75, 0.52),
            L("bell", 0.7, 0.64, 72, variant=1),
            L("bell", 0.62, 0.8, 142, variant=2),
            L("gong", 0.55, 1, 174),
            L(tail, 0.86, 0.73, 166),
        )
    formations = (
        ("arrows", "wire", "air"),
        ("pincer", "snap", "snap"),
        ("river", "spin", "wet"),
        ("march", "log", "log"),
        ("charge", "drum", "wind"),
        ("ring", "bell", "spin"),
    )
    for i, (name, cue, tail) in enumerate(formations):
        add(
            "formation_" + name,
            520,
            5,
            -22,
            2,
            L(cue, 1, 0.81),
            L(tail, 0.81, 0.73, 72 + i * 17, variant=1),
            L("skin", 0.66, 1.18, 12),
        )
    add("calm", 490, 1, -30, 1, L("wet", 0.47), L("string", 0.8, 0.94, 44))
    add("trial", 572, 2, -25, 1, L("log"), L("gong", 0.55, 1.13, 54))
    add(
        "phoenix",
        310,
        3,
        -24,
        3,
        L("wind"),
        L("cut", 0.55, 1.55),
        L("snap", 0.53, 0.63, 65),
    )
    add(
        "scorched",
        288,
        3,
        -24,
        3,
        L("paper", 1, 0.59),
        L("drum", 0.87),
        L("wet", 0.36, 1.24, 30),
    )
    add(
        "raijin",
        841,
        4,
        -20,
        2,
        L("snap", 1, 0.58),
        L("chips", 0.6, 0.84, 36),
        L("bass", 1, 0.8, 9),
        L("bass", 0.5, 0.76, 186, variant=1),
    )
    add(
        "storm_eye",
        741,
        3,
        -22,
        2,
        L("spin", 0.82, 0.66),
        L("skin"),
        L("gong", 0.39, 1.42, 155),
    )
    add(
        "hail",
        230,
        3,
        -25,
        3,
        L("stick", 1, 0.67),
        L("chips", 0.83, 1.55, 5),
        L("wood", 0.6, 1, 74),
    )
    add(
        "typhoon",
        750,
        3,
        -22,
        2,
        L("air", 1, 0.55),
        L("spin", 0.72, 0.82, 69),
        L("drum", 0.55, 0.84, 114),
    )
    add(
        "selfless",
        884,
        3,
        -24,
        1,
        L("bell", 0.8, 0.45, variant=2),
        L("rub", 0.26, 0.63),
    )
    add(
        "dragon",
        1040,
        4,
        -19,
        2,
        L("bass"),
        L("air", 0.6, 0.45),
        L("scrape", 0.4, 0.6, 70),
        L("gong", 0.45, 0.7, 205),
    )
    add(
        "ougi_card",
        857,
        3,
        -21,
        1,
        L("wood"),
        L("wood", 0.83, 1.14, 95, variant=1),
        L("wood", 0.72, 1.22, 168, variant=2),
        L("drum", 1, 1, 218),
        L("string", 0.65, 0.94, 226),
    )
    add(
        "gold",
        552,
        2,
        -25,
        2,
        L("log"),
        L("jingle", 0.56, 0.91, 34),
        L("bell", 0.29, 0.68, 73),
    )
    add("goal", 520, 2, -25, 2, L("wood", 0.75), L("wire", 1, 1.06, 48))
    add("scroll", 216, 1, -31, 3, L("paper"), L("cut", 0.45, 1.18))
    add(
        "kill",
        195,
        1,
        -29,
        4,
        L("hit", 0.85, 0.82),
        L("skin", 1, 1.06, 3),
        L("wet", 0.48, 1.12, 10, 140),
    )
    for name, string, rate in (
        ("koto_low", "string", 0.94),
        ("koto_high", "wire", 1.06),
        ("shamisen_low", "string", 0.94),
        ("shamisen_high", "wire", 1.06),
    ):
        bite = name.startswith("shamisen")
        add(
            name,
            245 if bite else 335,
            1,
            -33,
            3,
            L(string, 1, rate),
            L("cut" if bite else "rub", 0.4 if bite else 0.16, 1.3, 0, 62),
        )
    for name, rate in (("orb_low", 1), ("orb_high", 1.23)):
        add(
            name,
            127,
            1,
            -33,
            3,
            L("wet", 0.8, 1.4 * rate),
            L("log", 0.73, 2.1 * rate),
            L("wood", 0.27, 0.81 * rate, 5),
        )
    add("harmonic", 290, 1, -32, 3, L("wire", 1, 1.41))
    add("offbeat", 155, 0, -41, 4, L("skin", 1, 1.4))
    add("pulse_kane", 147, 0, -43, 3, L("bell", 0.6, 0.63), L("wood"))
    add(
        "heartbeat",
        430,
        1,
        -34,
        3,
        L("drum", 1, 0.82, 0, 183),
        L("skin", 0.57, 0.72, 184),
    )
    add(
        "slam",
        318,
        2,
        -24,
        4,
        L("snap", 0.83, 0.39),
        L("bass", 1, 0.92, 6),
        L("log", 0.66, 0.79),
        L("chips", 0.39, 0.7, 18),
    )
    add(
        "ignite",
        171,
        1,
        -31,
        3,
        L("cut", 0.74, 0.86),
        L("wet", 1, 1.45),
        L("wind", 0.65, 1.1),
    )
    add(
        "brush",
        104,
        1,
        -36,
        3,
        L("rub", 0.78, 1.3),
        L("cut", 0.73, 1.2),
        L("paper", 0.45, 0.83),
    )
    add(
        "gale",
        286,
        2,
        -25,
        3,
        L("air", 1, 0.75),
        L("cut", 0.59, 1.34, 0, 96),
        L("hit", 0.55, 0.89),
    )
    add(
        "cyclone",
        545,
        2,
        -25,
        3,
        L("spin", 1, 1.04),
        L("wet", 0.4, 0.75),
        L("wind", 0.49, 0.58, 165),
    )
    add(
        "reverse",
        568,
        2,
        -25,
        3,
        L("wind", 0.7, 0.72),
        L("hit", 0.51, 0.96),
        L("spin", 1, 0.76, 68),
        L("wet", 0.48, 1.15, 204),
    )
    add(
        "zap",
        154,
        1,
        -29,
        3,
        L("snap", 0.76, 0.69),
        L("chips", 0.68, 1.36, 8),
        L("wet", 0.52, 1.61),
    )
    add(
        "thunder",
        472,
        2,
        -24,
        4,
        L("snap", 0.79, 0.48),
        L("hit", 0.65, 0.75),
        L("drum", 0.91, 0.94, 3),
        L("paper", 0.45, 0.54, 49),
    )
    add(
        "cataclysm",
        978,
        4,
        -20,
        2,
        L("snap", 1, 0.68),
        L("spin", 0.49, 0.6),
        L("chips", 0.61, 0.47, 30),
        L("bass", 1, 0.74, 7),
        L("gong", 0.35, 0.85, 128),
    )
    add(
        "mountain",
        781,
        5,
        -22,
        3,
        L("air", 0.75, 0.47),
        L("cut", 0.39, 0.58, 0, 156),
        L("spin", 1, 0.48, 64),
        L("scrape", 0.3, 0.75, 75),
    )
    add(
        "shrine",
        986,
        6,
        -15,
        3,
        L("log", 1, 1.34),
        L("clap", 0.76, 0.61),
        L("bass", 0.81, 0.93, 6),
        L("gong", 0.62, 0.86, 9, 780),
    )
    add(
        "blocked",
        432,
        3,
        -23,
        3,
        L("clap", 0.8),
        L("bell", 0.7, 0.68),
        L("jingle", 0.29, 0.7, 15),
    )
    add(
        "surge",
        741,
        3,
        -23,
        2,
        L("string", 1, 0.94),
        L("air", 0.67, 0.55),
        L("wire", 0.73, 1.06, 92),
    )
    add(
        "enter",
        975,
        4,
        -20,
        1,
        L("bass"),
        L("log", 0.72, 0.7),
        L("drum", 0.8, 0.78, 213),
    )
    add(
        "phase",
        943,
        4,
        -20,
        1,
        L("bass", 1, 0.87),
        L("scrape", 0.48, 0.83),
        L("drum", 0.7, 1.05, 115),
        L("bass", 0.72, 1, 258, variant=2),
    )
    add(
        "part",
        420,
        3,
        -23,
        3,
        L("chips", 1, 1.29),
        L("snap", 0.94, 0.86),
        L("bell", 0.34, 0.78, 11),
    )
    add("break", 627, 4, -21, 2, L("chips", 0.8), L("drum"), L("wire", 0.7, 1.06, 45))
    add("extend", 283, 2, -26, 3, L("chips", 0.62, 1.5), L("wire", 0.78, 1.06))
    add("ward", 132, 1, -29, 3, L("wood", 0.94), L("bell", 0.46, 0.69))
    add("arrow", 112, 0, -39, 3, L("string", 1, 1.41), L("air", 0.76, 1.19))
    add("fireball", 129, 0, -39, 3, L("cut", 1, 0.67), L("wind", 0.85, 0.85))
    add("storm_orb", 122, 0, -39, 3, L("chips", 0.82, 1.2), L("snap", 0.79, 0.57))
    add("sickle", 97, 0, -39, 3, L("air", 1, 1.36), L("paper", 0.38))
    add("bounce", 126, 0, -39, 3, L("log", 1, 1.64), L("wood", 0.47, 0.79, 32))
    add("ofuda", 101, 0, -39, 3, L("paper", 1, 1.12), L("rub", 0.45))
    warnings = (
        ("tengu_fire", "cut", 52),
        ("tengu_arrow", "wire", 85),
        ("tengu_storm", "chips", 113),
        ("tengu_vortex", "spin", 147),
        ("nue_dash", "air", 48),
        ("nue_orbs", "log", 98),
        ("nue_cry", "scrape", 141),
        ("ryu_fire", "paper", 64),
        ("ryu_storm", "snap", 78),
        ("ryu_wind", "wind", 92),
        ("ryu_breath", "spin", 116),
        ("ryu_coil", "drum", 139),
        ("ryu_vein", "gong", 165),
    )
    for i, (name, tail, gap) in enumerate(warnings):
        rate = 1.12 if i < 4 else 0.89 if i < 7 else 0.67
        add(
            name,
            392,
            6,
            -16,
            2,
            L("stick", 1, rate * 0.86),
            L("skin", 0.78, rate * 1.45),
            L("wood", 0.94, rate, gap, variant=1),
            L(tail, 0.68, 0.83, gap + 5),
        )
    add("wave", 549, 3, -24, 2, L("skin"), L("string", 0.73, 0.94, 27))
    add(
        "act",
        1100,
        4,
        -21,
        1,
        L("drum"),
        L("wire", 0.8, 1.06, 45),
        L("string", 0.75, 0.94, 207),
        L("jingle", 0.37, 0.8, 213),
    )
    add("pick", 219, 2, -26, 3, L("log", 1, 1.49), L("paper", 0.48, 1.2))
    add("reroll", 270, 1, -30, 3, L("paper", 1, 1.4), L("cut", 0.69, 1.33, 64))
    add("denied", 159, 1, -29, 3, L("skin", 1, 0.83), L("hit", 0.68, 0.77, 61))
    add(
        "defeat",
        1620,
        4,
        -21,
        1,
        L("drum", 1, 0.78),
        L("scrape", 0.3, 0.57),
        L("gong", 0.65, 0.55, 90, variant=1),
        L("log", 0.48, 0.69, 295),
    )
    add(
        "purify",
        478,
        2,
        -26,
        3,
        L("wet", 0.65, 1.25),
        L("jingle", 0.58, 0.6, 47),
        L("wire", 0.52, 1.06, 70),
    )
    add("click", 89, 1, -32, 3, L("wood", 0.82, 0.8), L("paper", 0.44))
    add("stamp", 208, 2, -26, 3, L("log", 1, 1.58), L("hit", 0.73), L("paper", 0.48))


def render():
    sources = recordings()
    index = {}
    bank = bytearray()

    def add(name, duration, tier, db, takes, *layers):
        frames = ms(duration)
        gain = 10 ** (db / 20) / 0.155
        if name.upper() in index:
            raise ValueError(name)
        index[name.upper()] = (len(bank) // 2 + GAP, frames, tier, gain, takes)
        for t in range(takes):
            y = mix(sources, layers, t, frames, tier)
            bank.extend(bytes(2 * GAP))
            bank.extend(np.rint(32767 * y).astype("<i2").tobytes())

    score(add)
    bank.extend(bytes(2 * GAP))
    path = ROOT / "assets/audio/sfx_bank.ogg"
    tmp = CACHE / path.name
    subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-y",
            "-f",
            "s16le",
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
            "4",
            str(tmp),
        ],
        input=bank,
        check=True,
    )
    if len(bank) > 10_000_000 or tmp.stat().st_size > 1_000_000:
        raise ValueError(
            f"Bank exceeds budget: {len(bank)} PCM, {tmp.stat().st_size} OGG"
        )
    print(
        len(index),
        "cues,",
        sum(v[-1] for v in index.values()),
        "takes,",
        len(bank),
        "PCM,",
        tmp.stat().st_size,
        "OGG bytes",
    )
    header = f"""#ifndef INK_SAMPLE_BANK_H
#define INK_SAMPLE_BANK_H

#include <stdint.h>

#define AUDIO_BANK_FRAMES {len(bank) // 2}u
#define AUDIO_BANK_GAP {GAP}u

typedef enum {{
"""
    header += "".join(f"    SFX_{name},\n" for name in index)
    header += """    SFX_COUNT
} AudioSampleId;

typedef struct {
    uint32_t offset;
    uint32_t frames;
    float gain;
    uint8_t tier;
    uint8_t takes;
} AudioClip;

extern const AudioClip k_audio_clips[SFX_COUNT];

#endif
"""
    source = (
        '#include "sample_bank.h"\n\nconst AudioClip k_audio_clips[SFX_COUNT] = {\n'
    )
    for name, (start, n, tier, gain, takes) in index.items():
        source += (
            f"    [SFX_{name}] = {{{start}u, {n}u, {gain:.7f}f, {tier}, {takes}}},\n"
        )
    path.write_bytes(tmp.read_bytes())
    (ROOT / "src/audio/sample_bank.h").write_text(header)
    (ROOT / "src/audio/sample_bank.c").write_text(source + "};\n")


if __name__ == "__main__":
    render()
