"""
Swell Split open-source separation engine (prototype, offline).

Two cascaded stages, each stem defined by subtraction so the three always sum
back to the input exactly:

    input x ──> DeepFilterNet3 (denoise) ──> d ──> WPE (dereverb) ──> v
    noise  = x - d
    reverb = d - v
    voice  = v

Components (all permissive licences, usable in a commercial product):
  - DeepFilterNet 0.5.6, MIT / Apache-2.0, 48 kHz, pretrained DeepFilterNet3
  - nara_wpe 0.0.11, MIT, Weighted Prediction Error dereverberation (classic DSP)

This file is the offline reference used to judge quality. It is NOT real-time:
the WPE here is the batch (whole-file) variant.
"""
from __future__ import annotations

import time
import warnings
from dataclasses import dataclass, field

import numpy as np
from scipy import signal

MODEL_RATE = 48000
_df_cache: dict = {}


def _load_dfn(post_filter: bool = False):
    key = ("dfn3", post_filter)
    if key not in _df_cache:
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            from df.enhance import init_df
            model, state, _ = init_df(post_filter=post_filter, log_level="ERROR", log_file=None)
        _df_cache[key] = (model, state)
    return _df_cache[key]


def denoise_dfn(x: np.ndarray, atten_lim_db: float | None = None, post_filter: bool = False) -> np.ndarray:
    """DeepFilterNet3 on [frames, channels] float32 at 48 kHz. Output is sample-aligned."""
    import torch
    from df.enhance import enhance

    model, state = _load_dfn(post_filter)
    assert state.sr() == MODEL_RATE
    with torch.no_grad():
        out = enhance(model, state, torch.from_numpy(np.ascontiguousarray(x.T)), pad=True,
                      atten_lim_db=atten_lim_db)
    return out.numpy().T.astype(np.float32)


def dereverb_wpe(x: np.ndarray, taps: int = 30, delay: int = 3, iterations: int = 3,
                 n_fft: int = 1024, hop: int = 256, joint_channels: bool = True) -> np.ndarray:
    """Batch WPE on [frames, channels]. Removes late reverberation predicted from
    frames older than `delay` hops; the direct sound and early part are kept.

    With hop 256 at 48 kHz: delay 3 = 16 ms protected, taps 30 = 160 ms of tail modelled.
    """
    from nara_wpe.wpe import wpe

    frames, channels = x.shape
    _, _, Z = signal.stft(x.T.astype(np.float64), fs=MODEL_RATE, nperseg=n_fft, noverlap=n_fft - hop,
                          window="hann", boundary="zeros", padded=True)  # [C, F, T]
    Y = np.transpose(Z, (1, 0, 2))  # [F, D, T]
    if joint_channels or channels == 1:
        out = wpe(Y, taps=taps, delay=delay, iterations=iterations, statistics_mode="full")
    else:
        out = np.concatenate([wpe(Y[:, c:c + 1], taps=taps, delay=delay, iterations=iterations,
                                  statistics_mode="full") for c in range(channels)], axis=1)
    _, y = signal.istft(np.transpose(out, (1, 0, 2)), fs=MODEL_RATE, nperseg=n_fft,
                        noverlap=n_fft - hop, window="hann", boundary=True)
    y = y[:, :frames]
    if y.shape[1] < frames:
        y = np.pad(y, ((0, 0), (0, frames - y.shape[1])))
    return y.T.astype(np.float32)


@dataclass
class OssResult:
    sample_rate: int
    stems: dict[str, np.ndarray]
    seconds: dict[str, float] = field(default_factory=dict)
    config: dict = field(default_factory=dict)

    @property
    def reconstructed(self) -> np.ndarray:
        return self.stems["voice"] + self.stems["reverb"] + self.stems["noise"]


def _resample(x: np.ndarray, src: int, dst: int) -> np.ndarray:
    if src == dst:
        return x
    g = np.gcd(src, dst)
    return signal.resample_poly(x, dst // g, src // g, axis=0).astype(np.float32)


def separate(audio: np.ndarray, sample_rate: int, *, order: str = "denoise_first",
             dereverb: str = "wpe", taps: int = 30, delay: int = 3, iterations: int = 3,
             atten_lim_db: float | None = None, post_filter: bool = False) -> OssResult:
    """Separates [frames, channels] float32 audio into voice / reverb / noise.

    order = "denoise_first": x -> DFN -> WPE   (noise = x - d, reverb = d - v)
    order = "dereverb_first": x -> WPE -> DFN  (reverb = x - w, noise = w - v)
    dereverb = "wpe" | "none" (then reverb is silent and voice = denoised signal)
    """
    audio = np.ascontiguousarray(audio, dtype=np.float32)
    frames = audio.shape[0]
    x = _resample(audio, sample_rate, MODEL_RATE)
    seconds = {}

    def run_dfn(s):
        t0 = time.perf_counter()
        y = denoise_dfn(s, atten_lim_db, post_filter)
        seconds["denoise"] = time.perf_counter() - t0
        return y

    def run_wpe(s):
        if dereverb == "none":
            seconds["dereverb"] = 0.0
            return s.copy()
        t0 = time.perf_counter()
        y = dereverb_wpe(s, taps=taps, delay=delay, iterations=iterations)
        seconds["dereverb"] = time.perf_counter() - t0
        return y

    _load_dfn(post_filter)  # keep model loading out of the timings
    if order == "denoise_first":
        d = run_dfn(x)
        v = run_wpe(d)
        noise, reverb = x - d, d - v
    elif order == "dereverb_first":
        w = run_wpe(x)
        v = run_dfn(w)
        reverb, noise = x - w, w - v
    else:
        raise ValueError(order)

    stems = {"voice": v, "reverb": reverb, "noise": noise}
    if sample_rate != MODEL_RATE:
        stems = {k: _resample(s, MODEL_RATE, sample_rate)[:frames] for k, s in stems.items()}
        stems = {k: np.pad(s, ((0, frames - s.shape[0]), (0, 0))) for k, s in stems.items()}
        # keep the exact-sum property at the host rate: fold the resampling error into noise
        stems["noise"] = audio - stems["voice"] - stems["reverb"]
    return OssResult(sample_rate, stems, seconds,
                     {"order": order, "dereverb": dereverb, "taps": taps, "delay": delay,
                      "iterations": iterations, "atten_lim_db": atten_lim_db, "post_filter": post_filter})
