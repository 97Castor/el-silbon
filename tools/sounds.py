"""Makes every sound of the mod out of nothing: no recording is used.

    python sounds.py <out folder>

El Silbon whistles the scale, do re mi fa rising, then sol la si from below. As the legend has it, a whistle that sounds
close means he is far, and one that sounds far away means he is right behind you: whistle_1 is loud and near by,
whistle_4 is a thread of sound lost in the plains. Needs NumPy and SciPy.
"""
import os
import sys
import wave

import numpy as np
from scipy.ndimage import gaussian_filter1d
from scipy.signal import butter, fftconvolve, sosfilt

SR = 32000
DO, RE, MI, FA, SOL, LA, SI = 1046.5, 1174.7, 1318.5, 1396.9, 784.0, 880.0, 987.8


def n_of(seconds):
    return int(round(seconds * SR))


def band(x, lo=None, hi=None, order=2):
    if lo and hi:
        sos = butter(order, [lo, hi], "band", fs=SR, output="sos")
    else:
        sos = butter(order, lo or hi, "high" if lo else "low", fs=SR, output="sos")
    return sosfilt(sos, x, axis=0)


def slow(r, n, hz):
    """Noise that wanders about HZ times a second, of size 1."""
    few = int(n / SR * hz * 8) + 40
    x = gaussian_filter1d(r.standard_normal(few), 1.6)
    return np.interp(np.linspace(10, few - 11, n), np.arange(few), x / np.std(x))


def fade(x, a=0.005, b=0.02):
    x = x.copy()
    a, b = max(1, n_of(a)), max(1, n_of(b))
    x[:a] = (x[:a].T * np.linspace(0, 1, a)).T
    x[-b:] = (x[-b:].T * np.linspace(1, 0, b) ** 2).T
    return x


def put(out, x, at, gain=1.0):
    i = n_of(at)
    x = x[:max(0, len(out) - i)]
    out[i:i + len(x)] += gain * x


def pan(x, p):
    """P from -1, left, to 1."""
    a = (p + 1) * np.pi / 4
    return np.stack([x * np.cos(a), x * np.sin(a)], 1) * 1.2


def plain(r, seconds, dark=1.0):
    """The answer of open country at night: a late, dark tail and a few echoes off the tree line."""
    n = n_of(seconds)
    t = np.arange(n) / SR
    out = np.zeros((n, 2))
    for c in range(2):
        x = r.standard_normal(n)
        lo, mid = band(x, hi=700 * dark), band(x, 700 * dark, 2600 * dark)
        out[:, c] = (lo * 0.7 * np.exp(-6.9 * t / seconds) + mid * np.exp(-6.9 * t / (0.62 * seconds))) * np.clip(t / 0.09, 0, 1)
        out[:, c] *= 0.030
        for d, g in ((0.171, 0.30), (0.297, 0.22), (0.463, 0.13), (0.702, 0.07)):
            k = n_of(d * r.uniform(0.94, 1.06))
            out[k:k + 40, c] += g * np.hanning(40) / 20
    return out


def whistle(r, notes, tempo=1.0, breath=1.0):
    """NOTES: (Hz, seconds, loudness). One breath, sliding from note to note, the way a man whistles to himself."""
    f, a = [], []
    for i, (hz, sec, loud) in enumerate(notes):
        n = n_of(sec * tempo * r.uniform(0.94, 1.07))
        t = np.linspace(0, 1, n)
        cents = r.normal(0, 7) - 65 * np.exp(-t * n / SR / 0.05) * (1.4 if i == 0 else 0.5)
        if i == len(notes) - 1:
            cents = cents - 55 * t ** 2.2  # the last one sinks as the breath runs out
        f.append(np.log2(hz) + cents / 1200)
        dip = 1 - (0.55 if i else 1.0) * np.exp(-t * n / SR / 0.035)
        end = np.clip((1 - t) * 1.6, 0, 1) ** 1.3 if i == len(notes) - 1 else 1 - 0.22 * t
        a.append(loud * dip * end)
    f, a = np.concatenate(f), np.concatenate(a)
    n = len(f)
    t = np.arange(n) / SR
    f = gaussian_filter1d(f, 0.022 * SR, mode="nearest")
    a = gaussian_filter1d(a, 0.012 * SR, mode="constant")
    deep = np.clip(np.cumsum(np.concatenate([[0], np.abs(np.diff(f)) < 2e-5])) / SR / n * SR * 3, 0, 1)
    rate = 5.1 + 0.35 * slow(r, n, 0.8)
    shake = np.sin(2 * np.pi * np.cumsum(rate) / SR)
    f = f + (13 * deep * shake + 4 * slow(r, n, 3) + 2.2 * slow(r, n, 23)) / 1200
    phase = 2 * np.pi * np.cumsum(2 ** f) / SR
    a = a * (1 + 0.10 * shake * deep + 0.07 * slow(r, n, 7) + 0.05 * slow(r, n, 40))
    tone = np.sin(phase) + 0.045 * np.sin(2 * phase + 0.7) + 0.012 * np.sin(3 * phase)
    # the air: a narrow band that rides on the note, and a hiss above it
    ride = band(r.standard_normal(n), hi=95)
    air = 9.0 * ride * np.sin(phase + 0.3) + 0.10 * band(r.standard_normal(n), 2600, 9500) + 0.05 * r.standard_normal(n)
    gust = a + 0.35 * gaussian_filter1d(a, 0.05 * SR)
    out = a * tone + 0.055 * breath * gust * air
    return fade(np.concatenate([np.zeros(n_of(0.02)), out]), 0.01, 0.05)


def scale(r):
    return [(DO, .62, .78), (RE, .58, .84), (MI, .62, .92), (FA, 1.45, 1.0), (SOL, .86, .74), (LA, .84, .80), (SI, 2.7, .86)]


def in_place(x, r, near, seconds, dark=1.0, tail=2.5):
    """X where it is heard: NEAR 1 is beside you, 0 is all echo."""
    x = np.concatenate([x, np.zeros(n_of(tail))])
    far = fftconvolve(np.stack([x, x], 1), plain(r, seconds, dark), axes=0)[:len(x)]
    out = near * np.stack([x, x], 1) + (1 - 0.75 * near) * 1.5 * far
    return fade(out, 0.01, 0.6)


def bone(r, size=1.0, bright=1.0):
    """One dry, hollow knock. SIZE 1 is a thigh bone, 0.4 a finger."""
    n = n_of(0.16)
    t = np.arange(n) / SR
    base = r.uniform(520, 820) / size ** 0.8
    out = np.zeros(n)
    for k, ratio in enumerate((1.0, 1.83, 2.77, 4.1, 5.6)):
        hz = base * ratio * r.uniform(0.93, 1.07)
        if hz < 13000:
            out += (0.8 ** k if bright >= 1 else (0.8 * bright) ** k) * np.sin(2 * np.pi * hz * t + r.uniform(0, 6)) * np.exp(-t / (r.uniform(0.010, 0.026) * size ** 0.4 / ratio ** 0.55))
    tick = r.standard_normal(n) * np.exp(-t / 0.0011)
    return fade((out * 0.5 + 0.5 * bright * band(tick, 1500)) * r.uniform(0.75, 1.1), 0.0006, 0.02)


def rattle(r, seconds, hits, bright=1.0, width=0.6):
    """HITS: (when, how many bones, loudness)."""
    out = np.zeros((n_of(seconds), 2))
    for at, many, loud in hits:
        for _ in range(many):
            put(out, pan(bone(r, r.uniform(0.38, 1.05), bright), r.uniform(-width, width)), max(0, at + abs(r.normal(0, 0.035))), loud * r.uniform(0.3, 1.0) ** 1.5)
    return out


def cloth(r, seconds, lo=300, hi=3800):
    n = n_of(seconds)
    t = np.linspace(0, 1, n)
    grain = np.clip(slow(r, n, 34), 0, None) * 0.7 + 0.4
    return band(r.standard_normal(n), lo, hi) * grain * np.sin(np.pi * t) ** 1.5


def thud(hz=62, seconds=0.35, drop=0.35):
    t = np.arange(n_of(seconds)) / SR
    return np.sin(2 * np.pi * hz * (t - drop * t ** 2 / 2 / seconds)) * np.exp(-t / (seconds / 4.5)) * np.clip(t / 0.004, 0, 1)


def breathe(r, seconds, lo, hi, out_=True):
    n = n_of(seconds)
    t = np.linspace(0, 1, n)
    shape = t ** 0.5 * (1 - t) ** 1.6 * 2.6 if out_ else t ** 1.4 * (1 - t) ** 0.4 * 1.9
    x = band(r.standard_normal(n), lo, hi)
    return (x + 0.7 * band(x, lo * 1.4, lo * 2.0)) * shape * (1 + 0.16 * slow(r, n, 13))


def save(folder, name, x, peak):
    x = np.atleast_2d(x.T).T
    x = x - x.mean(0)
    x = x / np.abs(x).max() * peak
    with wave.open(os.path.join(folder, name + ".wav"), "wb") as w:
        w.setnchannels(x.shape[1])
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((x * 32767).astype("<i2").tobytes())
    print(f"{name:12} {len(x) / SR:5.1f} s  {x.shape[1]} ch")


def save_ears(folder, name, x, peak):
    """One file for each ear: the mod turns them up and down, and so you hear which side he comes from."""
    x = x / np.abs(x).max() * peak
    for ear, keep in (("l", (1, 0)), ("r", (0, 1))):
        save(folder, f"{name}_{ear}", x * keep, np.abs(x * keep).max())


def main(folder):
    os.makedirs(folder, exist_ok=True)
    # four distances, two takes of each, so it is never quite the same whistle
    for i, (near, room, dark, tempo, breath, peak) in enumerate(((0.95, 2.6, 1.0, 1.0, 1.0, .82), (0.55, 3.0, .9, 1.04, .9, .70), (0.20, 3.6, .75, 1.1, .7, .55), (0.045, 4.4, .6, 1.2, .5, .42)), 1):
        for take in "ab":
            r = np.random.default_rng(100 * i + ord(take))
            x = whistle(r, scale(r), tempo, breath)
            if near < 0.3:  # the wind takes it away and brings it back
                x = band(x, hi=2400) * np.clip(1 + 0.42 * slow(r, len(x), 0.7), 0.15, 1.8)
            save(folder, f"whistle_{i}{take}", in_place(x, r, near, room, dark, 1.2 + room * 0.6), peak)

    r = np.random.default_rng(7)
    for i in range(1, 5):  # he has moved: a few bones settle in the sack
        many = [(0.02, 2, .8), (0.02 + r.uniform(.10, .18), 3, 1), (r.uniform(.3, .42), 2, .5)][: 2 + i % 2]
        x = rattle(r, 0.9, many, 0.7, 0.35)
        save_ears(folder, f"bones_{i}", in_place(x.sum(1), r, 0.8, 1.2, 1.0, 0.5), .6)

    # the rush: his feet, faster and faster, the sack beating on his back, his breath
    at, step, hits, x = 0.0, 0.30, [], np.zeros((n_of(5.0), 2))
    while at < 4.9:
        up = min(1.0, at / 3.2)
        hits.append((at, 3 + int(5 * up), 0.35 + 0.65 * up))
        foot = thud(r.uniform(58, 74), 0.22) + 0.35 * fade(band(r.standard_normal(n_of(0.22)), 250, 1800) * np.exp(-np.arange(n_of(0.22)) / SR / 0.03), 0.002)
        put(x, np.stack([foot, foot], 1), at, 0.45 + 0.75 * up)
        at += step
        step = max(0.115, step * 0.93)
    x += 0.85 * rattle(r, 5.0, hits, 1.0, 0.7)
    n = len(x)
    rise = np.linspace(0, 1, n) ** 1.7
    hiss = band(r.standard_normal((n, 2)), 500, 5200) * (rise * (0.6 + 0.4 * np.abs(slow(r, n, 9))))[:, None]
    save_ears(folder, "rush", fade(x + 0.30 * hiss, 0.005, 0.02), .92)

    # while you look at him: a loop without a seam, so all of it is made of whole turns
    n = n_of(16.0)
    t = np.arange(n) / SR
    turn = lambda hz: round(hz * 16) / 16
    f = np.fft.rfftfreq(n, 1 / SR)

    def noise(mid, wide):
        s = (r.standard_normal(len(f)) + 1j * r.standard_normal(len(f))) * np.exp(-0.5 * ((f - mid) / wide) ** 2)
        s = np.fft.irfft(s, n)
        return s / np.std(s)

    x = np.zeros((n, 2))
    for c in range(2):
        low = sum(g * np.sin(2 * np.pi * turn(hz) * t + r.uniform(0, 6)) for hz, g in ((41.2, .9), (43.7, .8), (61.7, .35), (87.3, .22), (92.5, .2)))
        swell = 0.72 + 0.28 * np.sin(2 * np.pi * t / 8 + c * 0.6)
        ache = sum(g * np.sin(2 * np.pi * turn(hz) * t + r.uniform(0, 6)) * (0.5 + 0.5 * np.sin(2 * np.pi * t * k / 16 + c + k)) for hz, g, k in ((SI / 2, .05, 3), (DO / 2, .05, 2), (SI, .022, 5), (DO, .022, 4)))
        x[:, c] = low * swell + 0.34 * noise(170, 46) * (0.7 + 0.3 * np.sin(2 * np.pi * t * 3 / 16 + 1)) + 0.05 * noise(2100, 500) + ache
    save(folder, "stare", x, .75)

    # gone between two blinks: his whistle's tail backwards, then one dry knock
    x = in_place(band(whistle(r, [(SI, .5, 1)]), hi=2500), r, 0.0, 1.0, 0.8, 0.4)[::-1][-n_of(0.42):]
    x = np.concatenate([x / np.abs(x).max() * 0.6 * (np.linspace(0, 1, len(x)) ** 2)[:, None], np.zeros((n_of(0.5), 2))])
    put(x, pan(bone(r, 1.0), 0.1), 0.42, 0.9)
    put(x, pan(bone(r, 0.5), -0.2), 0.49, 0.35)
    save(folder, "gone", fade(x, 0.02, 0.2), .6)

    # right behind you
    x = np.concatenate([breathe(r, 1.0, 420, 2400, False) * 0.6, np.zeros(n_of(0.18)), breathe(r, 2.1, 260, 1700)])
    rasp = 1 + 0.5 * np.sign(np.sin(2 * np.pi * np.cumsum(24 + 5 * slow(r, len(x), 3)) / SR))
    save(folder, "breath", fade(x * gaussian_filter1d(rasp, 40), 0.05, 0.3), .5)

    # caught
    x = np.zeros((n_of(3.0), 2))
    t = np.arange(n_of(1.6)) / SR
    drop = np.sin(2 * np.pi * np.cumsum(34 + 60 * np.exp(-t / 0.16)) / SR) * np.exp(-t / 0.42)
    put(x, np.stack([drop, drop], 1), 0.0, 1.0)
    x += 1.1 * rattle(r, 3.0, [(0.0, 9, 1.0), (0.09, 6, .8), (0.34, 5, .5), (0.62, 4, .3)], 1.1, 0.9)
    put(x, np.stack([cloth(r, 0.55, 200, 5200), cloth(r, 0.55, 200, 5200)], 1), 0.03, 0.9)
    save(folder, "caught", np.tanh(1.4 * fade(x, 0.001, 0.5)), .98)

    # in the sack, on his back: his steps, the bones beside your head, his whistle through the cloth
    long = 11.0
    x = np.zeros((n_of(long), 2))
    for i in range(int(long / 0.72)):
        at = 0.25 + i * 0.72 + r.normal(0, 0.02)
        side = -1 if i % 2 else 1
        put(x, pan(thud(48, 0.4), 0.25 * side), at, 1.0)
        put(x, pan(cloth(r, 0.6, 180, 2300), 0.4 * side), at + 0.05, 0.34)
        x += rattle(r, long, [(at + 0.10, int(r.integers(2, 5)), .42)], 0.85, 0.95)
    r2 = np.random.default_rng(55)
    song = in_place(whistle(r2, scale(r2), 1.12, 0.4), r2, 0.5, 2.2, 0.8, 2.0)
    put(x, band(band(song, hi=1150), hi=1500), 1.3, 0.55)
    for i in range(9):
        put(x, pan(breathe(r, 0.42, 350, 1500, i % 2 == 1), 0.0), 0.7 + i * 0.62, 0.30 * (1 - i / 11))
    at, beat = 0.4, 0.62
    while at < long - 1:
        for d, g in ((0, 1.0), (0.17, 0.7)):
            put(x, np.stack([thud(55, 0.2, 0.2)] * 2, 1), at + d, 0.55 * g)
        at += beat
        beat *= 1.035
    out = np.ones(len(x))
    k = n_of(3.2)
    out[-k:] = np.linspace(1, 0, k) ** 1.6
    save(folder, "sack", fade(x * out[:, None], 0.15, 0.1), .85)


if __name__ == "__main__":
    main(sys.argv[1])
