"""ear.py: score a recording as the ear hears it (needs mosqito, matplotlib, scipy).
 ear.score(x, noise, fs, cal) -> dict. x: steady part of a move, noise: silence just before. cal: dB SPL of a full scale (0 dBFS)
 rms signal; the headset is NOT calibrated, so an assumed value: compare runs of the same setup only, and look at several cal.
  sone   loudness, ISO 532-1 (Zwicker, stationary), of the spectrum with the background taken off; twice the sone = twice as loud
  dBA    A-weighted level of the same spectrum, 0 dBFS = cal
  acum   sharpness, DIN 45692 (of the same); rough  roughness, Daniel & Weber, asper (raw signal, background included)
  tones  tones standing out of their surroundings by 6 dB or more (ratio of the 1/12 octave around them, noise taken off), as heard
         (A-weighted), loudest first: (Hz, dBA, dB above surroundings)
"""
import warnings; warnings.filterwarnings('ignore')
import numpy as np
from mosqito import loudness_zwst_freq, sharpness_din_from_loudness, roughness_dw
P0 = 2e-5
def aw(f):
    f = np.maximum(f, 1.); f2 = f * f
    return 20 * np.log10(12194**2 * f2 * f2 / ((f2 + 20.6**2) * np.sqrt((f2 + 107.7**2) * (f2 + 737.9**2)) * (f2 + 12194**2))) + 2
def spec(x, fs, N):
    """mean square per bin (sums to the mean square of x), Hann, 75 % overlap. Frames with a click (keyboard, door: power above
    1.5 kHz over 3 times the median frame's) are left out; also returns the share left out"""
    W = np.hanning(N); n = range(0, len(x) - N + 1, N // 4); x = x - x.mean()
    P = np.array([np.abs(np.fft.rfft(x[i:i + N] * W))**2 for i in n]) * 2 / ((W**2).sum() * N); F = np.fft.rfftfreq(N, 1 / fs)
    h = P[:, F >= 1500].sum(1); ok = h <= 3 * np.median(h)
    return F, P[ok].mean(0), 1 - ok.mean()
db = lambda p: 10 * np.log10(np.maximum(p, 1e-20))
def clean(x, noise, fs):
    N = int(fs * .25); F, p, cx = spec(x, fs, N); _, q, cn = spec(noise, fs, N); clean.clicks = max(cx, cn)
    k = (F >= 45) & (F <= 16000)
    return F, np.where(k, np.maximum(p - q, 0), 0), np.where(k, q, 0)
def loud(p, F, cal):
    # amplitude spectrum (rms, Pa) as the function wants it
    N, sp, _ = loudness_zwst_freq(np.sqrt(p * 10**(cal / 10)) * P0, F)
    return float(N), sp
def score(x, noise, fs, cal=110., rough=True):
    F, p, q = clean(x, noise, fs); N, sp = loud(p, F, cal); a = p * 10**(aw(F) / 10)
    r = dict(sone=N, dBA=float(db(a.sum()) + cal), acum=float(sharpness_din_from_loudness(N, sp)), bg_sone=loud(q, F, cal)[0], clicks=clean.clicks)
    if rough: r['rough'] = float(np.mean(roughness_dw(x * 10**(cal / 20) * P0, fs)[0]))
    t = []
    for i in np.argsort(a)[::-1][:200]:
        f = F[i]; w = 10.
        if any(abs(f - o[0]) < max(20, .06 * f) for o in t): continue
        s = abs(F - f) <= w; b = (abs(F - f) > 2 * w) & (F > f / 1.12 - 25) & (F < f * 1.12 + 25)
        d = db(p[s].sum()) - db(np.median((p + q)[b]) * s.sum())
        if d >= 6: t.append((round(float(f)), round(float(db(a[s].sum()) + cal), 1), round(float(d), 1)))
        if len(t) == 5: break
    r['tones'] = t; return r
