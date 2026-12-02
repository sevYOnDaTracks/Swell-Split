"""
Splits the residual R = input - voice into Reverb and Noise.

Why: the first prototype used two different models (reverb = DeepFilterNet(x) -
isolator(x)). Their voice estimates differ slightly, so the difference of the
two contained voice, with opposite sign in the reverb and noise stems.

Here only ONE voice estimate is used. The residual R is shared between the two
stems with a real mask in the STFT domain:

    noise  = R * m        m = min(1, N / |R|^2)
    reverb = R * (1 - m)

N is the stationary noise floor of the residual, tracked per frequency with a
running low percentile (the floor seen in the gaps of the speech). What exceeds
the floor follows the speech in time: that is the room.

Properties: voice + reverb + noise == input exactly; no second neural model;
cheap (one STFT). Limit: a non-stationary noise (door, keyboard, music) rises
above the floor and is routed to the reverb stem.
"""
from __future__ import annotations

import numpy as np
from scipy import signal
from scipy.ndimage import percentile_filter, uniform_filter1d

SR = 48000


def split_residual(x: np.ndarray, voice: np.ndarray, sample_rate: int = SR, *,
                   n_fft: int = 2048, hop: int = 512, window_s: float = 3.0,
                   percentile: float = 25.0, over_subtraction: float = 1.5,
                   freq_smooth_bins: int = 5) -> tuple[np.ndarray, np.ndarray]:
    """Returns (reverb, noise), both [frames, channels], with reverb + noise == x - voice."""
    x = np.asarray(x, dtype=np.float32)
    voice = np.asarray(voice, dtype=np.float32)
    frames, channels = x.shape
    residual = x - voice

    _, _, R = signal.stft(residual.T.astype(np.float64), fs=sample_rate, nperseg=n_fft,
                          noverlap=n_fft - hop, window="hann", boundary="zeros", padded=True)  # [C, F, T]
    power = np.abs(R) ** 2

    # Stationary floor: low percentile of the residual power over a few seconds.
    # For exponentially distributed power the p-th percentile is -ln(1 - p) times
    # the mean, so the percentile is rescaled to estimate the mean noise power.
    win = max(3, int(round(window_s * sample_rate / hop)) | 1)
    floor = percentile_filter(power, percentile, size=(1, 1, win), mode="nearest")
    floor /= -np.log(1.0 - percentile / 100.0)
    if freq_smooth_bins > 1:
        floor = uniform_filter1d(floor, size=freq_smooth_bins, axis=1, mode="nearest")
    floor *= over_subtraction

    mask = np.minimum(1.0, floor / np.maximum(power, 1e-20))
    _, noise = signal.istft(R * mask, fs=sample_rate, nperseg=n_fft, noverlap=n_fft - hop,
                            window="hann", boundary=True)
    noise = noise[:, :frames]
    if noise.shape[1] < frames:
        noise = np.pad(noise, ((0, 0), (0, frames - noise.shape[1])))
    noise = noise.T.astype(np.float32)
    reverb = residual - noise  # exact complement
    return reverb, noise


def match_voice_to_input(x: np.ndarray, voice: np.ndarray, sample_rate: int = SR, *,
                         n_fft: int = 2048, hop: int = 512, smooth_octaves: float = 1 / 3,
                         limits: tuple[float, float] = (0.25, 2.0)) -> tuple[np.ndarray, np.ndarray]:
    """Re-equalises the isolated voice so that it is the part of the INPUT that
    it explains, instead of the model's own tonal rendering.

    A neural isolator may brighten or re-balance the voice. Then (input - voice)
    contains voice. For every frequency the real gain H(f) that minimises the
    energy of input - H*voice is the least-squares projection
        H(f) = Re<X, V> / <V, V>        (summed over time, smoothed over frequency)
    Returns (matched_voice, H) with H on the rfft bins.
    """
    x = np.asarray(x, dtype=np.float32)
    voice = np.asarray(voice, dtype=np.float32)
    frames = x.shape[0]
    kw = dict(fs=sample_rate, nperseg=n_fft, noverlap=n_fft - hop, window="hann")
    f, _, X = signal.stft(x.T.astype(np.float64), boundary="zeros", padded=True, **kw)
    _, _, V = signal.stft(voice.T.astype(np.float64), boundary="zeros", padded=True, **kw)
    num = np.sum(np.real(X * np.conj(V)), axis=(0, 2))
    den = np.sum(np.abs(V) ** 2, axis=(0, 2))
    # fractional-octave smoothing of numerator and denominator (stable where the voice is weak)
    edges_lo = f * 2 ** (-smooth_octaves / 2)
    edges_hi = f * 2 ** (smooth_octaves / 2)
    cn, cd = np.concatenate([[0], np.cumsum(num)]), np.concatenate([[0], np.cumsum(den)])
    lo = np.searchsorted(f, edges_lo, side="left")
    hi = np.maximum(np.searchsorted(f, edges_hi, side="right"), lo + 1)
    H = (cn[hi] - cn[lo]) / np.maximum(cd[hi] - cd[lo], 1e-20)
    H = np.clip(H, *limits)
    _, y = signal.istft(V * H[None, :, None], boundary=True, **kw)
    y = y[:, :frames]
    if y.shape[1] < frames:
        y = np.pad(y, ((0, 0), (0, frames - y.shape[1])))
    return y.T.astype(np.float32), H


def mask_voice_from_input(x: np.ndarray, voice_estimate: np.ndarray, sample_rate: int = SR, *,
                          n_fft: int = 1024, hop: int = 256, max_gain: float = 1.0,
                          time_smooth_frames: int = 1) -> np.ndarray:
    """Builds the Voice stem as a FILTERED PART OF THE INPUT.

    The isolator's output is used only as a magnitude guide:
        M = min(max_gain, |V| / |X|)      voice = ISTFT(M * X)
    The stem keeps the input's phase and can never contain more energy than the
    input in any time-frequency cell. Consequences:
      - nothing is re-synthesised or re-equalised: the tone is the recording's own;
      - input - voice is a clean complement (what the mask rejected), so the
        Reverb / Noise stems do not contain an out-of-phase copy of the voice.
    Cost: slightly less 'dry' than the model's direct output on heavy reverb.
    """
    x = np.asarray(x, dtype=np.float32)
    v = np.asarray(voice_estimate, dtype=np.float32)
    frames = x.shape[0]
    kw = dict(fs=sample_rate, nperseg=n_fft, noverlap=n_fft - hop, window="hann")
    _, _, X = signal.stft(x.T.astype(np.float64), boundary="zeros", padded=True, **kw)
    _, _, V = signal.stft(v.T.astype(np.float64), boundary="zeros", padded=True, **kw)
    mask = np.minimum(max_gain, np.abs(V) / np.maximum(np.abs(X), 1e-10))
    if time_smooth_frames > 1:
        mask = uniform_filter1d(mask, size=time_smooth_frames, axis=2, mode="nearest")
    _, y = signal.istft(X * mask, boundary=True, **kw)
    y = y[:, :frames]
    if y.shape[1] < frames:
        y = np.pad(y, ((0, 0), (0, frames - y.shape[1])))
    return y.T.astype(np.float32)


def phase_match_voice(x: np.ndarray, voice: np.ndarray, *, pre: int = 64, post: int = 192,
                      regularisation: float = 1e-3) -> tuple[np.ndarray, np.ndarray]:
    """Re-times the isolated voice onto the recording with a short FIR filter.

    A neural isolator returns a clean voice whose phase may differ from the
    recording (device and loudspeaker phase response, first reflections). Then
    input - voice is not 'the room': it is the input plus an out-of-phase voice.

    The least-squares (Wiener) filter h of `pre + post` taps, covering only
    -pre..+post samples (about -1.3..+4 ms at 48 kHz), is solved per channel:
        minimise || x - h * voice ||^2
    h * voice is the voice as it sits in the recording; x - h * voice is what a
    few milliseconds of filtering cannot explain: the room tail and the noise.
    The filter is far too short to recreate reverberation.
    Returns (matched_voice, filters[channels, taps]).
    """
    from scipy.linalg import solve_toeplitz

    x = np.asarray(x, dtype=np.float32)
    voice = np.asarray(voice, dtype=np.float32)
    frames, channels = x.shape
    taps = pre + post
    size = 1 << int(np.ceil(np.log2(2 * frames)))
    out = np.zeros_like(x)
    filters = np.zeros((channels, taps))
    for c in range(channels):
        v = voice[:, c].astype(np.float64)
        d = x[:, c].astype(np.float64)
        Vf, Df = np.fft.rfft(v, size), np.fft.rfft(d, size)
        r_vv = np.fft.irfft(Vf * np.conj(Vf), size)          # autocorrelation of the voice
        r_vd = np.fft.irfft(Df * np.conj(Vf), size)          # r_vd[k] = sum d[n] v[n - k]
        col = r_vv[:taps].copy()
        col[0] *= 1.0 + regularisation
        rhs = np.concatenate([r_vd[-pre:], r_vd[:post]]) if pre > 0 else r_vd[:post]   # lags -pre..post-1
        h = solve_toeplitz(col, rhs)
        filters[c] = h
        y = signal.fftconvolve(v, h)[pre:pre + frames]      # h[j] applies at lag j - pre
        out[:, c] = y
    return out.astype(np.float32), filters


def stems_from_voice(x: np.ndarray, voice_estimate: np.ndarray, sample_rate: int = SR) -> dict[str, np.ndarray]:
    """Full Swell Split decomposition from one isolated-voice estimate.

    voice  = the estimate, re-timed onto the recording (phase_match_voice)
    noise  = stationary floor of (input - voice)
    reverb = the rest of (input - voice)
    The three stems sum to the input exactly.
    """
    voice, _ = phase_match_voice(x, voice_estimate)
    reverb, noise = split_residual(x, voice, sample_rate)
    return {"voice": voice, "reverb": reverb, "noise": noise}
