"""Makes every sound of the mod out of nothing: no recording is used.

    python sounds.py <out folder> [tricks]      (tricks: only those of tricks(), the later half)

El Silbon whistles as the legend of the Llanos has it: do re mi fa, higher and higher, fa tightens, and from there it sinks, sol
la si, or down to the deep do, to one long note that shakes and dies. Deep and thick (m) it foretells the death of a man, thin
and sharp (f) that of a woman. One that sounds close means he is far, and one that sounds far away means he is right behind
you: whistle_1 is in your ear, whistle_4 is a thread of sound lost in the plains, and then the bones in his sack knock along
(beat). It is hollow, as if the wind blew it through the ribs of a skeleton. Needs NumPy and SciPy, and ffmpeg for the MP3s.
"""
import os
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor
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


# Each note: semitones from do, seconds, loudness, from how far above it he slides onto it (below, for the rising ones).
# Whatever he whistles keeps this time, so that the bones can keep it too.
TUNE = {
    "a": [(0, .64, .72, -.9), (2, .57, .80, -.6), (4, .63, .90, -.6), (5, 1.62, 1.0, -.5), (-5, .98, .78, 9.5), (-3, .88, .72, 4.5), (-1, 3.5, .80, 5.5)],
    "b": [(0, .60, .72, -.9), (2, .62, .80, -.6), (4, .68, .90, -.6), (5, 1.85, 1.0, -.5), (-5, .92, .78, 9.5), (-3, .94, .72, 4.5), (-1, 1.15, .74, 5.0), (-12, 3.3, .80, 11.0)],
}


def tune(r, do, take, thick, breath=1.0, bones=1.0):
    """The whole tune in one breath, DO in Hz. THICK 1 is a deep, full whistle, 0 a thin one; BONES: how hollow."""
    f, a, deep, last = [], [], [], len(TUNE[take]) - 1
    for i, (semi, sec, loud, slide) in enumerate(TUNE[take]):
        n = n_of(sec)
        t = np.arange(n) / SR
        u = t / sec
        note = semi + r.normal(0, .06) + slide * np.exp(-t / (.045 if slide < 0 else .055 + .016 * slide))
        shake = np.clip((t - .25) / .5, 0, 1) * .10
        if semi == 5:  # it tightens
            note = note + .45 * np.clip((u - .3) / .7, 0, 1) ** 1.5
            shake = .08 + .30 * u ** 2
        rise = 1 - np.exp(-t / (.05 if slide < 0 else .10))
        loud = loud * (.30 + .70 * rise if i else rise)
        if i == last:  # it shakes, sinks and dies
            note = note - 1.3 * np.clip((u - .5) / .5, 0, 1) ** 1.6
            shake = .10 + .50 * np.clip((u - .12) / .6, 0, 1)
            loud = loud * np.clip((1 - u) * 1.35, 0, 1) ** 1.5
        else:
            loud = loud * (1 - .35 * np.clip((u - .8) / .2, 0, 1))
        f.append(note), a.append(loud * np.ones(n)), deep.append(shake * np.ones(n))
    f, a, deep = np.concatenate(f), np.concatenate(a), gaussian_filter1d(np.concatenate(deep), .03 * SR)
    n = len(f)
    t = np.arange(n) / SR
    f, a = gaussian_filter1d(f, .016 * SR, mode="nearest"), gaussian_filter1d(a, .014 * SR, mode="constant")
    quiver = np.sin(2 * np.pi * np.cumsum(5.0 + .5 * slow(r, n, .6)) / SR)
    f = f + deep * quiver + (.045 * slow(r, n, 3) + .022 * slow(r, n, 19)) * (1 + 2 * deep)
    a = a * (1 + .55 * deep * quiver + .06 * slow(r, n, 7) + .05 * slow(r, n, 31))
    hz = do * 2 ** (f / 12)
    phase = 2 * np.pi * np.cumsum(hz) / SR
    tone = np.sin(phase) + (.030 + .15 * thick) * np.sin(2 * phase + .7) + (.008 + .05 * thick) * np.sin(3 * phase + .2)
    if thick:  # a second one a hair beside it makes it full
        tone = tone + .45 * thick * np.sin(phase + 1.2 + np.cumsum(.9 * slow(r, n, 1.3)) / SR * 6) + .10 * thick * np.sin(phase / 2 + .4)
    gust = a + .30 * gaussian_filter1d(a, .06 * SR)
    # his breath on the note, and a hiss above it
    air = 8.0 * band(r.standard_normal(n), hi=90) * np.sin(phase + .3) + .09 * band(r.standard_normal(n), 2600, 9500) + .04 * r.standard_normal(n)
    # the wind in the ribs: noise that sounds in hollow bones, some of which go with the note
    wind = np.zeros(n)
    for k, g in ((.5, 1.0), (1.5, .55), (.75, .5)):
        wind += g * 7.0 * band(r.standard_normal(n), hi=26) * np.sin(k * phase + r.uniform(0, 6))
    for mid, g in ((230, 1.0), (370, .8), (590, .6), (910, .35)):
        wind += g * 1.6 * band(r.standard_normal(n), mid * .965, mid * 1.035)
    ribs = np.clip(1 + .55 * slow(r, n, 9) + .30 * np.sin(2 * np.pi * np.cumsum(13 + 3 * slow(r, n, 1.5)) / SR), .1, 2.6)
    lag = np.concatenate([np.zeros(n_of(.05)), gust])[:n]
    out = a * tone / (1 + .3 * thick) + .050 * breath * gust * air + .085 * bones * lag * wind * ribs
    before = .10 * breath * breathe(r, .55, 900, 5200, False)  # he draws breath
    return fade(np.concatenate([before / max(1e-9, np.abs(before).max()) * .05 * breath, out]), .02, .05)


LEAD = 0.55  # the breath before the first note


def knock(r, take):
    """The bones in his sack, which knock along with the tune as he walks."""
    at, hits = LEAD, []
    for semi, sec, _, _ in TUNE[take]:
        hits.append((at, 5 if semi == 5 else 4, 1.0 if semi in (5, -1, -12) else .75))
        for k in range(1, int(sec / .62) + 1):  # through the long ones he walks on
            hits.append((at + k * .62 + r.normal(0, .02), int(r.integers(2, 4)), .42 * (1 - .12 * k)))
        at += sec
    return rattle(r, at + .4, [h for h in hits if h[0] < at], .62, .4)


def throat(r, seconds, hz, formants, rough):
    """A dead man's voice: pulses at HZ (a curve over the time), through FORMANTS [(Hz, width, loudness)]."""
    n = n_of(seconds)
    u = np.linspace(0, 1, n)
    f = np.interp(u, np.linspace(0, 1, len(hz)), hz) * (1 + .03 * slow(r, n, 6) + rough * .10 * slow(r, n, 38))
    turn = np.cumsum(f) / SR
    pulse = ((turn % 1) < .16) * (1 + rough * .8 * slow(r, n, 60)) * (1 - .45 * rough * ((turn // 1) % 2))
    x = band(pulse - .16, 40) + .30 * r.standard_normal(n) * (.4 + .6 * (turn % 1 < .4))
    return sum(g * band(x, mid - wide / 2, mid + wide / 2) for mid, wide, g in formants)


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


def save_ears(folder, name, x, peak, mp3=False):
    """One file for each ear: the mod turns them up and down, and so you hear which side it comes from."""
    x = x / np.abs(x).max() * peak
    for ear, keep in (("l", (1, 0)), ("r", (0, 1))):
        save(folder, f"{name}_{ear}", x * keep, np.abs(x * keep).max())
        if mp3:
            wav = os.path.join(folder, f"{name}_{ear}.wav")
            subprocess.run(["ffmpeg", "-y", "-v", "error", "-i", wav, "-map_metadata", "-1", "-c:a", "libmp3lame", "-b:a", "128k", wav[:-3] + "mp3"], check=True)
            os.remove(wav)


# nearness, room, how much of the height is left, his breath, how hollow, loudness
FAR = ((0.95, 2.6, 1.0, 1.3, .8, .85), (0.55, 3.0, .9, 1.0, 1.0, .72), (0.20, 3.6, .75, .7, 1.2, .56), (0.045, 4.4, .6, .4, 1.4, .44))


def whistled(job):
    """One whistle, for a man (m) or a woman (f), from one of the four distances; or the bones that go with it."""
    folder, who, i, take = job
    if who == "beat":
        r = np.random.default_rng(ord(take))
        return save_ears(folder, f"beat_{take}", in_place(knock(r, take).sum(1), r, 0.85, 1.1, .9, 0.5), .6, mp3=True)
    do, thick = {"m": (783.99, 1.0), "f": (1479.98, 0.0)}[who]
    near, room, dark, breath, hollow, peak = FAR[i - 1]
    r = np.random.default_rng(1000 * i + 10 * ord(who) + ord(take))
    x = tune(r, do, take, thick, breath, hollow)
    if near < 0.3:  # the wind takes it away and brings it back
        x = band(x, hi=2300 if thick else 3400) * np.clip(1 + 0.42 * slow(r, len(x), 0.7), 0.15, 1.8)
    save_ears(folder, f"whistle_{who}{i}{take}", in_place(x, r, near, room, dark, 1.0 + room * 0.5), peak, mp3=True)


def main(folder):
    os.makedirs(folder, exist_ok=True)
    with ProcessPoolExecutor(8) as pool:
        list(pool.map(whistled, [(folder, w, i, t) for w in "mf" for i in (1, 2, 3, 4) for t in "ab"] + [(folder, "beat", 0, t) for t in "ab"]))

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
    song = in_place(tune(r2, 783.99, "a", 1.0, 0.4), r2, 0.5, 2.2, 0.8, 2.0)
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

    # shot: the bones jump, and he groans
    r = np.random.default_rng(71)
    x = np.zeros((n_of(3.2), 2))
    dull = ((330, 160, 1.0), (640, 220, .7), (1150, 400, .28), (2500, 900, .10))
    n = n_of(1.9)
    groan = throat(r, 1.9, (92, 118, 96, 74, 60), dull, 1.0) * np.interp(np.linspace(0, 1, n), (0, .05, .3, .75, 1), (0, 1, .85, .45, 0))
    put(x, np.stack([groan, groan], 1) / np.abs(groan).max(), .10, .9)
    n = n_of(.95)
    groan = throat(r, .95, (70, 82, 58), dull, 1.0) * np.sin(np.linspace(0, np.pi, n)) ** 1.2
    put(x, np.stack([groan, groan], 1) / np.abs(groan).max(), 2.1, .38)
    x += .9 * rattle(r, 3.2, [(0.0, 8, 1.0), (.12, 5, .7), (.5, 3, .4), (1.35, 3, .3)], .9, .6)
    x = in_place(x.sum(1), r, .85, 1.4, .8, .6)
    save(folder, "hurt", np.tanh(1.5 * x / np.abs(x).max()), .85)

    # and then his whistle goes up and turns into a scream
    r = np.random.default_rng(72)
    long = 3.1
    n = n_of(long)
    u = np.linspace(0, 1, n)
    hz = np.interp(u, (0, .16, .45, .62, .85, 1), (784, 1046, 2350, 2750, 2300, 1500))
    torn = np.clip((u - .22) / .3, 0, 1)
    phase = 2 * np.pi * np.cumsum(hz * (1 + torn * (.045 * slow(r, n, 70) + .020 * slow(r, n, 160)))) / SR
    shape = np.interp(u, (0, .03, .3, .5, .8, 1), (0, .4, .7, 1, .8, 0))
    x = shape * (np.sin(phase) + .35 * torn * np.sin(2 * phase + 1) + 6 * torn * .5 * band(r.standard_normal(n), hi=320) * np.sin(phase))
    scream = throat(r, long, (150, 190, 330, 390, 340, 210), ((720, 260, 1.0), (1350, 420, .9), (2800, 900, .6), (4100, 1200, .3)), 1.0)
    x = .55 * x + 1.0 * torn * shape * scream / np.abs(scream).max()
    x = np.stack([x, x], 1) + .6 * rattle(r, long, [(.7 + k * .11, 5, .5 + .05 * k) for k in range(12)], 1.0, .8)
    x = in_place(x.sum(1), r, .8, 2.4, 1.0, 1.4)
    save(folder, "rage", np.tanh(1.7 * x / np.abs(x).max()), .95)

    # the car comes off the ground: sheet metal and springs, his groan, and after 1.95 seconds it flies
    r = np.random.default_rng(73)
    x = np.zeros((n_of(3.4), 2))
    n = n_of(2.0)
    u = np.linspace(0, 1, n)
    for k in range(4):  # each creaks as it slips and holds
        slip = np.cumsum(np.interp(u, (0, .3, .7, 1), (14, 30, 24, 40)) * (1 + .5 * slow(r, n, 5)) * r.uniform(.8, 1.2)) / SR
        kick = np.diff(np.floor(slip), prepend=0) * (1 + .5 * r.standard_normal(n))
        rise = r.uniform(.9, 1.1) * np.interp(u, (0, 1), (1, 1.22))
        ring = np.zeros(n_of(.22))
        t = np.arange(len(ring)) / SR
        for hz, g in ((137, 1.0), (211, .9), (318, .8), (487, .6), (733, .4), (1190, .22), (1870, .10)):
            ring += g * np.sin(2 * np.pi * hz * rise.mean() * r.uniform(.94, 1.06) * t + r.uniform(0, 6)) * np.exp(-t / r.uniform(.03, .08))
        creak = fftconvolve(kick, ring)[:n] * np.interp(u, (0, .12, .5, .9, 1), (0, 1, .7, .9, .2)) * np.clip(.5 + .7 * slow(r, n, 1.7), 0, 2)
        put(x, pan(creak / np.abs(creak).max(), r.uniform(-.6, .6)), 0.12 * k, .55)
    for k in range(3):  # and the whole body groans, bent out of its shape
        hz = r.uniform(120, 210) * (1 + .22 * gaussian_filter1d(np.cumsum(r.standard_normal(n)), .10 * SR) / (.5 * np.sqrt(n)) + .25 * u)
        turns = 2 * np.pi * np.cumsum(hz) / SR
        groan = sum(g * np.sin(m * turns + r.uniform(0, 6)) for m, g in ((1, 1.0), (1.59, .7), (2.23, .6), (2.91, .45), (4.17, .3), (5.43, .18)))
        groan *= np.clip(slow(r, n, 2.2) - .1, 0, 2) * (1 + .7 * slow(r, n, 45))
        put(x, pan(groan / np.abs(groan).max(), r.uniform(-.5, .5)), .1, .5)
    low = band(r.standard_normal(n), 35, 120) * np.interp(u, (0, .2, .9, 1), (0, 1, .8, 0))
    put(x, np.stack([low, low], 1) / np.abs(low).max(), .1, .7)
    strain = throat(r, 2.0, (66, 84, 98, 112), dull, 1.0) * np.interp(u, (0, .15, .9, 1), (0, .6, 1, 0))
    put(x, np.stack([strain, strain], 1) / np.abs(strain).max(), .0, .55)
    n = n_of(1.3)
    t = np.linspace(0, 1, n)
    rush = np.zeros((n, 2))
    for lo, hi, mid, g in ((1100, 3200, .16, .5), (450, 1200, .24, .9), (140, 480, .36, 1.2)):  # lower and lower as it goes away
        wind = np.stack([band(r.standard_normal(n), lo, hi), band(r.standard_normal(n), lo, hi)], 1)
        rush += g * wind / wind.std() * np.exp(-.5 * (np.log(t + 1e-4) - np.log(mid)) ** 2 / .55 ** 2)[:, None]
    put(x, rush / np.abs(rush).max(), 1.80, 1.0)
    put(x, np.stack([thud(52, .5)] * 2, 1), 1.93, .8)
    save(folder, "lift", np.tanh(1.3 * fade(x, .01, .3)), .92)


# Spanish, whispered: noise through the shape of a mouth. Vowels by their first three resonances, higher than in a voiced
# word; the rest by where they hiss and how long.
VOWEL = {"a": (980, 1500, 2700), "e": (620, 2050, 2800), "i": (420, 2500, 3200), "o": (640, 1080, 2650), "u": (450, 900, 2500)}
SAY = {
    1: "t e o i g o",                    # te oigo
    2: "n o . k o R a s",                # no corras
    3: "d o n d e e s t a s",            # donde estas
    4: "d a m e . t u s . w e s o s",    # dame tus huesos
    5: "d e t r a s . d e . t i",        # detras de ti
}


def whisper(r, text):
    """Frames of 4 ms: how loud, and the spectrum the noise is given."""
    f = np.fft.rfftfreq(1024, 1 / SR)
    peak = lambda mid, wide: 1 / (1 + ((f - mid) / wide) ** 2)
    vowel = lambda F: peak(F[0], 130) + .85 * peak(F[1], 170) + .45 * peak(F[2], 240) + .10 * peak(4100, 700)
    hiss = lambda mid, wide: np.exp(-.5 * ((f - mid) / wide) ** 2)
    quiet_ = np.zeros(len(f))
    marks = []  # (seconds, spectrum), and between them it glides
    sounds = text.split()
    at = 0.0
    last = VOWEL["e"]
    for i, c in enumerate(sounds):
        after = next((VOWEL[x if x != "w" else "u"] for x in sounds[i:] if x in "aeiouw"), last)
        end = i == len(sounds) - 1
        if c in VOWEL:
            long = r.uniform(.15, .19) * (1.8 if end or sounds[i + 1:] == ["s"] else 1)
            marks += [(at + .025, vowel(VOWEL[c])), (at + long - .02, vowel(VOWEL[c]) * (.35 if end else .9))]
            last = VOWEL[c]
        elif c == ".":
            long = .07
            marks += [(at + .02, quiet_), (at + .05, quiet_)]
        elif c in "tk":
            long = .105
            marks += [(at + .012, quiet_), (at + .062, quiet_), (at + .068, 1.5 * (hiss(4600, 1500) if c == "t" else hiss(1700, 600) + .3 * hiss(3600, 900))), (at + .09, .5 * vowel(after))]
        elif c == "s":
            long = .13 if not end else .30
            marks += [(at + .03, .9 * hiss(6400, 1500)), (at + long - (.03 if not end else .2), .85 * hiss(6400, 1500))]
        elif c in "dg":
            long = .075
            marks += [(at + .035, .30 * vowel((400, 1750, 2700) if c == "d" else (420, 1500, 2100)))]
        elif c in "nm":
            long = .085
            marks += [(at + .02, .22 * vowel((330, 1500 if c == "n" else 1050, 2500))), (at + .065, .22 * vowel((330, 1500 if c == "n" else 1050, 2500)))]
        elif c == "w":
            long = .07
            marks += [(at + .03, .5 * vowel(VOWEL["u"]))]
        elif c == "r":
            long = .05
            marks += [(at + .012, .12 * vowel((480, 1500, 2300))), (at + .035, .5 * vowel(after))]
        else:  # rr
            long = .16
            for k in range(3):
                marks += [(at + .015 + .05 * k, .08 * vowel((480, 1400, 2200))), (at + .040 + .05 * k, .7 * vowel((520, 1450, 2300)))]
        at += long
    marks = [(0.0, quiet_)] + [(t + .06, m) for t, m in marks] + [(at + .16, quiet_)]
    times, shapes = np.array([m[0] for m in marks]), np.array([m[1] for m in marks])
    frames = int((at + .2) * SR / 128)
    where_ = np.clip(np.interp(np.arange(frames) * 128 / SR, times, np.arange(len(times))), 0, len(times) - 1.001)
    k = where_.astype(int)
    shape = shapes[k] + (shapes[k + 1] - shapes[k]) * (where_ - k)[:, None]
    shape = gaussian_filter1d(shape, 1.1, axis=0)
    noise, win, out = r.standard_normal((frames + 8) * 128 + 1024), np.hanning(1024), np.zeros((frames + 8) * 128 + 1024)
    for i in range(frames):
        out[i * 128:i * 128 + 1024] += np.fft.irfft(np.fft.rfft(noise[i * 128:i * 128 + 1024] * win) * shape[i]) * win
    return out * (1 + .12 * slow(r, len(out), 9))


def ring(r, partials, seconds, spread=.05):
    """A struck thing: PARTIALS [(Hz, loudness, how long)]."""
    t = np.arange(n_of(seconds)) / SR
    return sum(g * np.sin(2 * np.pi * hz * r.uniform(1 - spread, 1 + spread) * t + r.uniform(0, 6)) * np.exp(-t / d) for hz, g, d in partials)


def tear(r, seconds, hz, lo=900, hi=7500):
    n = n_of(seconds)
    turns = np.cumsum(np.linspace(hz, hz * 1.5, n) * (1 + .35 * slow(r, n, 40))) / SR
    return fade(band(r.standard_normal(n), lo, hi) * (.25 + np.exp(-7 * (turns % 1))) * np.linspace(.6, 1, n), .002, .03)


def gale(r, seconds, mid, wide=.5):
    n = n_of(seconds)
    t = np.linspace(0, 1, n)
    out = np.zeros(n)
    for lo, hi, shift, g in ((1300, 3600, .75, .5), (500, 1300, 1.0, .9), (150, 500, 1.35, 1.1)):
        x = band(r.standard_normal(n), lo, hi)
        out += g * x / x.std() * np.exp(-.5 * (np.log(t + 1e-4) - np.log(mid * shift)) ** 2 / wide ** 2)
    return fade(out, .01, .05)


def tricks(folder):
    os.makedirs(folder, exist_ok=True)
    dull = ((330, 160, 1.0), (640, 220, .7), (1150, 400, .28), (2500, 900, .10))
    size = lambda x: x / np.abs(x).max()
    r = np.random.default_rng(200)
    mix_ = lambda seconds, *parts: sum_(n_of(seconds), parts)

    def sum_(n, parts):
        out = np.zeros(n)
        for at, gain, x in parts:
            put(out, size(x), at, gain)
        return out

    for i, text in SAY.items():
        x = whisper(np.random.default_rng(300 + i), text)
        x = np.concatenate([size(breathe(r, .35, 500, 2600, False)) * .16, size(x)])
        save_ears(folder, f"es_{i}", in_place(x, r, .97, .8, .9, .25), .75)
    for i in range(1, 5):  # the same bones over your head: an outer ear lets more through at 8 kHz from up there, and less below
        b = np.random.default_rng(70 + i)
        x = rattle(b, 0.9, [(0.02, 2, .8), (0.02 + b.uniform(.10, .18), 3, 1), (b.uniform(.3, .42), 2, .5)][: 2 + i % 2], .9, .35).sum(1)
        save_ears(folder, f"up_bones_{i}", in_place(.45 * x + 2.2 * band(x, 6800, 9600), b, .9, .8, 1.3, .4), .6)

    n = n_of(1.9)
    strain = throat(r, 1.9, (58, 74, 86, 72, 50), dull, 1.0) * np.interp(np.linspace(0, 1, n), (0, .1, .6, 1), (0, .8, 1, 0)) * (1 + .3 * np.sin(np.arange(n) / SR * 2 * np.pi * 11))
    save(folder, "groan", in_place(np.tanh(1.6 * size(strain)), r, .9, 1.2, .8, .4), .85)
    save(folder, "thud", mix_(.8, (0, 1, thud(50, .5)), (0, .6, thud(88, .22)), (0, .35, cloth(r, .25, 200, 2600)), (.02, .3, rattle(r, .5, [(0, 4, 1)], .7).sum(1))), .9)
    n = n_of(1.6)
    roar = throat(r, 1.6, (30, 38, 33, 26), ((170, 110, 1.0), (430, 200, .6), (900, 400, .3)), 1.0)
    save(folder, "gator", np.tanh(1.8 * size(size(roar) + .28 * size(band(r.standard_normal(n), 1200, 7000)) * np.linspace(1, .2, n)) * np.sin(np.linspace(0, np.pi, n)) ** .5), .85)
    save(folder, "swish", gale(r, 1.0, .3), .7)
    metal = ((180, 1, .09), (330, .8, .08), (610, .6, .07), (1130, .5, .05), (2050, .35, .04), (3700, .2, .03))
    save(folder, "rip", mix_(1.1, (0, 1, tear(r, .6, 70, 500, 6000)), *[(r.uniform(0, .5), r.uniform(.3, .8), ring(r, metal, .4, .2)) for _ in range(9)], (.52, 1, ring(r, metal, .5))), .85)
    for i in (1, 2):
        save(folder, f"tear_{i}", tear(r, r.uniform(.16, .21), 150 + 25 * i), .7)
    save(folder, "tear_3", mix_(1.4, (0, 1, tear(r, .8, 120)), (.7, .8, thud(60, .4)), (.7, .5, cloth(r, .5))), .85)
    save(folder, "clack", rattle(r, .4, [(0, 2, .8), (.09, 2, .6)], .9, .3).sum(1), .6)
    save(folder, "dust", fade(band(r.standard_normal(n_of(.24)), 1600, 7000) * np.sin(np.linspace(0, np.pi, n_of(.24))) ** 1.5, .01, .05), .45)
    save(folder, "umbrella", mix_(.9, (0, .5, bone(r, .4, 1.3)), (.10, 1, fade(band(r.standard_normal(n_of(.30)), 140, 1100) * np.exp(-np.linspace(0, 6, n_of(.30))), .012, .05)), (.13, .6, thud(95, .2)), (.24, .3, cloth(r, .5, 400, 3000))), .75)

    def syllables(hz, many, long, gap, formants, rough):
        parts = []
        for k in range(many):
            m = n_of(long)
            v = throat(r, long, (hz * (1 - .05 * k) * 1.08, hz * (1 - .05 * k) * .9), formants, rough)
            v = size(v) * np.sin(np.linspace(0, np.pi, m)) ** .8 + .35 * size(band(r.standard_normal(m), 900, 4000)) * np.exp(-np.linspace(0, 7, m))
            parts.append((k * gap, 1 - .09 * k, v))
        return mix_(many * gap + .3, *parts)

    save(folder, "laugh", in_place(syllables(96, 6, .15, .23, ((560, 200, 1.0), (1150, 300, .7), (2500, 700, .25)), .9), r, .85, 1.4, .9, .6), .8)
    small_ = ((900, 260, 1.0), (2100, 500, .9), (3800, 900, .5))
    save(folder, "mini_laugh", syllables(470, 7, .07, .105, small_, .35), .6)
    save(folder, "mini_hurt", size(throat(r, .28, (900, 1250, 700), small_, .3)) * np.interp(np.linspace(0, 1, n_of(.28)), (0, .1, 1), (0, 1, 0)), .7)
    n = n_of(1.8)
    u = np.linspace(0, 1, n)
    fall = np.sin(2 * np.pi * np.cumsum(np.interp(u, (0, .12, 1), (900, 1900, 420)) * (1 + .05 * np.sin(2 * np.pi * 9 * u * 1.8))) / SR)
    save(folder, "mini_die", in_place((fall + .5 * size(throat(r, 1.8, (700, 1400, 380), small_, .4))) * np.interp(u, (0, .04, .5, 1), (0, 1, .6, 0)), r, .7, 1.6, 1.0, .8), .8)
    save(folder, "bell", mix_(1.5, *[(at + k / 23, .75 + .25 * (k % 2), ring(r, ((2380, 1, .22), (2415, .8, .2), (5050, .5, .10), (7300, .3, .05)), .5, .002)) for at in (0, .55) for k in range(8)]), .7)
    save(folder, "kick", mix_(.3, (0, 1, thud(120, .16)), (0, .5, cloth(r, .1, 500, 4000))), .8)
    sheet = ((92, 1, .16), (147, .9, .13), (233, .6, .10), (410, .4, .07), (880, .25, .04))
    bang = mix_(.7, (0, 1, ring(r, sheet, .6)), (0, .7, thud(70, .3)), (.05, .25, rattle(r, .3, [(0, 3, 1)], .6).sum(1)))
    save(folder, "bang", bang, .95)
    shards = [(r.exponential(.16), r.uniform(.1, .5), ring(r, ((r.uniform(2800, 8500), 1, r.uniform(.02, .07)), (r.uniform(5000, 12000), .6, .02)), .3)) for _ in range(70)]
    save(folder, "glass", mix_(1.3, (0, 1, bang), (.02, .9, fade(band(r.standard_normal(n_of(.12)), 2500, 11000) * np.exp(-np.linspace(0, 6, n_of(.12))), .001, .02)), *shards), .95)
    can = ((260, 1, .20), (395, .9, .18), (640, .8, .15), (1010, .6, .11), (1730, .5, .08), (2900, .3, .05))
    save(folder, "bins", in_place(mix_(2.4, (0, 1, thud(60, .4)), *[(r.exponential(.42), r.uniform(.25, 1), ring(r, can, .7, .25)) for _ in range(22)]), r, .85, 1.3, 1.2, .5), .95)
    n = n_of(1.8)
    t = np.arange(n) / SR
    stab = sum(np.sin(2 * np.pi * hz * t * (1 + .004 * np.sin(2 * np.pi * 6.3 * t + hz)) + k * np.sin(2 * np.pi * hz * t)) / (1 + i * .12) for i, hz in enumerate((523, 554, 740, 784, 1109, 1175, 1568, 1661, 2217, 2349)) for k in (1.6,))
    save(folder, "sting", in_place(size(stab) * np.exp(-t / .5) * np.clip(t / .006, 0, 1) + .8 * np.concatenate([thud(40, .9), np.zeros(n - n_of(.9))]), r, .8, 1.8, 1.2, .8), .95)

    # the giant: the same tune two octaves down, his feet, and how he ends
    g = np.random.default_rng(220)
    save(folder, "giant", in_place(np.tanh(1.3 * size(tune(g, 196.0, "b", 1.0, .6, 1.6))), g, .45, 4.2, .8, 2.5), .9)
    n = n_of(1.5)
    quake = lambda sec, hi: size(band(g.standard_normal(n_of(sec)), 28, hi)) * np.exp(-np.linspace(0, 5.5, n_of(sec)))
    save(folder, "step", mix_(1.9, (0, 1, thud(31, 1.0)), (0, .8, thud(52, .5)), (.02, .6, quake(1.4, 260)), (.05, .16, cloth(g, .9, 700, 5000))), .97)
    long = 3.4
    n = n_of(long)
    roar = throat(g, long, (52, 66, 60, 44, 30), ((210, 110, 1.0), (420, 150, .8), (820, 260, .35), (1900, 700, .12)), 1.0)
    save(folder, "giant_die", in_place(np.tanh(2 * size(roar)) * np.interp(np.linspace(0, 1, n), (0, .04, .6, 1), (0, 1, .8, 0)), g, .6, 3.6, .8, 2), .95)
    save(folder, "giant_fall", mix_(5.0, (0, 1, thud(27, 1.8)), (0, .9, thud(44, 1.0)), (0, .9, quake(3.8, 320)), (.1, .3, cloth(g, 2.6, 500, 5200)), (.1, .35, rattle(g, 3, [(k * .12, 7, 1 - k * .05) for k in range(14)], .8).sum(1))), .98)
    x = tune(np.random.default_rng(230), 1479.98, "a", 0.0, .5, .3)
    x = np.interp(np.arange(0, len(x) - 1, 1.62), np.arange(len(x)), x)  # a small man whistles fast and high
    save_ears(folder, "wmini", in_place(x, r, .8, 1.4, 1.0, .5), .6, mp3=True)

    # he burns: a loop; its last half second runs into its first
    n = n_of(5.5)
    fire = size(band(r.standard_normal(n), 70, 650) * np.clip(1 + .5 * slow(r, n, 6), .2, 2)) * .55 + .10 * size(band(r.standard_normal(n), 900, 5000)) * np.clip(1 + .6 * slow(r, n, 9), 0, 3)
    for _ in range(120):
        put(fire, fade(band(r.standard_normal(n_of(.02)), 1500, 9000) * np.exp(-np.linspace(0, 8, n_of(.02))), .0005, .004), r.uniform(0, 5.4), r.uniform(.1, .7) ** 2)
    k = n_of(.5)
    w = np.linspace(0, 1, k)
    fire[:k] = fire[:k] * np.sqrt(w) + fire[-k:] * np.sqrt(1 - w)
    save(folder, "crackle", fire[:-k], .7)

    # someone comes in two: bones that crack, cloth and skin that give, and what is wet about it; and a half that hits the ground
    b = np.random.default_rng(240)

    def wet(seconds, many):
        parts = []
        for _ in range(many):  # a bubble: a tone that climbs as it bursts
            m = n_of(b.uniform(.03, .09))
            hz = b.uniform(180, 760) * np.linspace(1, b.uniform(1.3, 2.4), m)
            parts.append((b.uniform(0, seconds * .8) * b.uniform(.3, 1), b.uniform(.2, 1), np.sin(2 * np.pi * np.cumsum(hz) / SR) * np.exp(-np.linspace(0, 5, m)) * np.clip(np.linspace(0, 12, m), 0, 1)))
        m = n_of(seconds)
        slop = band(b.standard_normal(m), 260, 2100) * np.clip(slow(b, m, 22), 0, None) ** 1.5 * np.linspace(1, .1, m)
        return mix_(seconds, (0, .8, slop), *parts)

    snap = lambda lo, hi, sec: fade(band(b.standard_normal(n_of(sec)), lo, hi) * np.exp(-np.linspace(0, 7, n_of(sec))), .0004, .004)
    cracks = [(at + abs(b.normal(0, .006)), loud, snap(900, 6500, .035)) for at, loud in ((0, 1), (.03, .7), (.05, .9), (.085, .6), (.12, .8), (.17, .4))]
    save(folder, "split", in_place(mix_(1.5, *cracks, (0, 1, thud(74, .3)), (.02, .75, tear(b, .42, 95, 600, 6500)), (.05, 1, wet(1.0, 34)), (.12, .5, thud(48, .5))), b, .93, .9, .9, .4), .97)
    save(folder, "splat", in_place(mix_(.8, (0, 1, thud(82, .22)), (0, .9, wet(.45, 18)), (0, .35, snap(300, 3000, .09))), b, .9, .8, .9, .3), .85)


if __name__ == "__main__":
    if sys.argv[2:] != ["tricks"]:
        main(sys.argv[1])
    tricks(sys.argv[1])
