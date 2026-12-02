"""
Candidate open-source stages for Swell Split. Each stage is a function
    f(x: [frames, channels] float32 @ 48 kHz) -> same shape, sample-aligned
so stems can be built by subtraction and always sum back to the input.

Stage                Licence      Kind                         Real-time
dfn3                 MIT/Apache   denoiser (DeepFilterNet3)    yes
dpdfnet8             Apache-2.0   denoiser (DPDFNet-8 48k)     yes (20 ms window)
iso_offline          Apache-2.0   voice isolator (Inworld v1)  no (8 s chunks)
iso_rt               Apache-2.0   voice isolator, causal       yes (lookahead 20 ms)
anvuew_room          GPL-3.0      room dereverb (BS-RoFormer)  no (8.7 s chunks)
wpe                  MIT          classic DSP dereverb         batch here
"""
from __future__ import annotations

import warnings

import numpy as np
from scipy import signal

import oss_engine as oe

SR = 48000
_cache: dict = {}


def gcc_phat_lag(reference: np.ndarray, y: np.ndarray, max_lag: int = 9600) -> int:
    """Delay of y relative to reference, by phase-transform cross-correlation.

    Plain cross-correlation is dominated by the low, periodic part of a voice
    and can lock onto a pitch period (it did, on real recordings). PHAT whitens
    the spectrum so every frequency votes equally and the peak is the true delay.
    """
    a = reference.mean(axis=1).astype(np.float64) if reference.ndim == 2 else reference.astype(np.float64)
    b = y.mean(axis=1).astype(np.float64) if y.ndim == 2 else y.astype(np.float64)
    n = min(len(a), len(b))
    size = 1 << int(np.ceil(np.log2(2 * n)))
    cross = np.fft.rfft(b[:n], size) * np.conj(np.fft.rfft(a[:n], size))
    xc = np.fft.irfft(cross / (np.abs(cross) + 1e-12), size)
    lags = np.concatenate([np.arange(0, max_lag + 1), np.arange(-max_lag, 0)])
    vals = np.concatenate([xc[: max_lag + 1], xc[-max_lag:]])
    return int(lags[int(np.argmax(vals))])


def shift(y: np.ndarray, lag: int, length: int) -> np.ndarray:
    """Advances y by `lag` samples (delays it if lag is negative), zero-padded to `length`."""
    out = np.zeros((length,) + y.shape[1:], dtype=y.dtype)
    if lag >= 0:
        seg = y[lag:lag + length]
        out[: len(seg)] = seg
    else:
        seg = y[: length + lag]
        out[-lag:-lag + len(seg)] = seg
    return out


def _align(reference: np.ndarray, y: np.ndarray, max_lag: int = 9600) -> tuple[np.ndarray, int]:
    """Removes a pure delay of y relative to reference."""
    lag = gcc_phat_lag(reference, y, max_lag)
    return shift(y, lag, len(reference)), lag


def _per_channel(fn, x: np.ndarray) -> np.ndarray:
    return np.stack([fn(x[:, c]) for c in range(x.shape[1])], axis=1).astype(np.float32)


# ------------------------------------------------------------------ denoisers

def dfn3(x: np.ndarray) -> np.ndarray:
    return oe.denoise_dfn(x)


def dpdfnet8(x: np.ndarray) -> np.ndarray:
    import dpdfnet
    name = "dpdfnet8_48khz_hr"
    if "dpdfnet" not in _cache:
        dpdfnet.download(name)
        _cache["dpdfnet"] = True
    y = _per_channel(lambda m: dpdfnet.enhance(m.astype(np.float32), sample_rate=SR, model=name)[: len(m)], x)
    y, lag = _align(x, y)
    _cache["dpdfnet_lag"] = lag
    return y


# ------------------------------------------------------------ voice isolators

def _isolator(mode: str):
    key = ("iso", mode)
    if key not in _cache:
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            from inworld import voice_isolation as vi
            if mode == "offline":
                _cache[key] = vi.VoiceIsolator("inworld/voice-isolator")
            else:
                _cache[key] = vi.VoiceIsolator("inworld/voice-isolator", mode="streaming", lookahead_frames=2)
    return _cache[key]


def _iso(x: np.ndarray, mode: str) -> np.ndarray:
    iso = _isolator(mode)

    def one(m):
        y = iso.isolate(m.astype(np.float32), SR)
        y = np.asarray(y, dtype=np.float32).reshape(-1)
        return np.pad(y, (0, max(0, len(m) - len(y))))[: len(m)]

    y = _per_channel(one, x)
    y, lag = _align(x, y)
    _cache[f"iso_{mode}_lag"] = lag
    return y


def iso_offline(x: np.ndarray) -> np.ndarray:
    return _iso(x, "offline")


def iso_rt(x: np.ndarray) -> np.ndarray:
    return _iso(x, "streaming")


# ------------------------------------------------------------------ dereverb

def wpe60(x: np.ndarray) -> np.ndarray:
    return oe.dereverb_wpe(x, taps=60)


def anvuew_room(x: np.ndarray) -> np.ndarray:
    """anvuew dereverb_room (BS-RoFormer, GPL-3.0) through the audiojs ONNX export.

    Layout documented on the model card: 44.1 kHz mono, STFT n_fft 2048 / hop 512 /
    Hann, centred with reflect padding, one segment = 384000 samples = 751 frames,
    tensor [1, 2 (re, im), 1025, 751] in and out; segments every half length.
    """
    import onnxruntime as ort
    import torch
    from huggingface_hub import hf_hub_download

    if "anvuew" not in _cache:
        path = hf_hub_download("audiojs/dereverb-room", "dereverb-room.fp16.onnx")
        _cache["anvuew"] = ort.InferenceSession(path, providers=["CPUExecutionProvider"])
    sess = _cache["anvuew"]
    in_name, out_name = sess.get_inputs()[0].name, sess.get_outputs()[0].name
    seg, step, n_fft, hop = 384000, 192000, 2048, 512
    win = torch.hann_window(n_fft)
    fade = int(0.2 * step)
    w = np.ones(seg, dtype=np.float64)
    ramp = np.linspace(0.0, 1.0, fade)
    w[:fade], w[-fade:] = ramp, ramp[::-1]

    def run_segment(s: np.ndarray) -> np.ndarray:
        spec = torch.stft(torch.from_numpy(s.astype(np.float32)), n_fft, hop, window=win, center=True,
                          pad_mode="reflect", return_complex=True)[:, :751]
        inp = torch.stack([spec.real, spec.imag])[None].numpy().astype(np.float32)
        out = sess.run([out_name], {in_name: inp})[0][0]
        o = torch.complex(torch.from_numpy(out[0]), torch.from_numpy(out[1]))
        return torch.istft(o, n_fft, hop, window=win, center=True, length=seg).numpy()

    def one(m48: np.ndarray) -> np.ndarray:
        m = signal.resample_poly(m48, 147, 160).astype(np.float32)  # 48k -> 44.1k
        n = len(m)
        pad_total = max(seg, int(np.ceil((n + 2 * step) / step)) * step)
        padded = np.zeros(pad_total + seg, dtype=np.float32)
        padded[step:step + n] = m
        acc = np.zeros(len(padded))
        norm = np.zeros(len(padded))
        for start in range(0, len(padded) - seg + 1, step):
            acc[start:start + seg] += run_segment(padded[start:start + seg]) * w
            norm[start:start + seg] += w
        y = (acc / np.maximum(norm, 1e-6))[step:step + n]
        y48 = signal.resample_poly(y, 160, 147)
        return np.pad(y48, (0, max(0, len(m48) - len(y48))))[: len(m48)]

    y = _per_channel(one, x)
    y, lag = _align(x, y, max_lag=2400)
    _cache["anvuew_lag"] = lag
    return y


STAGES = {"dfn3": dfn3, "dpdfnet8": dpdfnet8, "iso_offline": iso_offline, "iso_rt": iso_rt,
          "wpe60": wpe60, "anvuew_room": anvuew_room}
LICENCES = {"dfn3": "MIT/Apache-2.0", "dpdfnet8": "Apache-2.0", "iso_offline": "Apache-2.0",
            "iso_rt": "Apache-2.0", "wpe60": "MIT", "anvuew_room": "GPL-3.0"}
REALTIME = {"dfn3": True, "dpdfnet8": True, "iso_offline": False, "iso_rt": True,
            "wpe60": False, "anvuew_room": False}
