"""
Swell Split separation core (prototype).

Maps the Rapidly "speech-denoise-dereverb" busses to the three Swell Split
components. The same structure is what the plugin's RapidlyEngine will do:

    input ──┬─> processor A (Dialogue solo) ─> Voice
            ├─> processor B (Reverb solo)   ─> Reverb
            └─> processor C (Noise solo)    ─> Noise

because the SDK only exposes one mixed output per processor (bus gains), three
processors fed with the same input are needed to obtain the stems separately.
"""
from __future__ import annotations

import os
import time
from dataclasses import dataclass, field

import numpy as np
import psutil

import rapidly_binding as rb

# Swell component -> Rapidly bus name (exactly as reported by the engine).
COMPONENT_BUS = {"voice": "Dialogue", "reverb": "Reverb", "noise": "Noise"}

# Modes offered by the plugin, mapped to models that really ship in SDK v1.2.0.
MODES = {
    "LIVE": "speech-denoise-dereverb-11ms.v1.1.rapidly",
    "STUDIO": "speech-denoise-dereverb-32ms.v1.1.rapidly",
    "ULTRA": "speech-denoise-dereverb-96ms.v1.1.rapidly",
}
DEFAULT_MODEL = MODES["ULTRA"]


def db(x: float) -> float:
    return 20.0 * np.log10(max(float(x), 1e-12))


def rms(x: np.ndarray) -> float:
    return float(np.sqrt(np.mean(np.square(x, dtype=np.float64)) + 1e-30))


def measure_delay(reference: np.ndarray, delayed: np.ndarray, max_lag: int) -> tuple[int, float]:
    """Integer delay of `delayed` relative to `reference` (mono), by cross-correlation.

    Returns (lag_samples, normalised correlation at that lag).
    """
    n = min(len(reference), len(delayed))
    a = reference[:n].astype(np.float64)
    b = delayed[:n].astype(np.float64)
    size = 1 << int(np.ceil(np.log2(2 * n)))
    xc = np.fft.irfft(np.fft.rfft(b, size) * np.conj(np.fft.rfft(a, size)), size)[: max_lag + 1]
    lag = int(np.argmax(xc))
    norm = np.sqrt(np.sum(a * a) * np.sum(b * b)) + 1e-30
    return lag, float(xc[lag] / norm)


@dataclass
class SeparationResult:
    sample_rate: int
    model: str
    stems: dict[str, np.ndarray]            # latency-compensated, aligned with the input
    engine_sum: np.ndarray                  # engine's own mix with all bus gains at 1 (aligned)
    reported_latency: int                   # RapidlyProcessorInfo.latencyInSamples (host samples)
    stream_offset: int                      # offset of the released stream vs input (xcorr); 0 on SDK 1.2.0
    stream_offset_corr: float
    applied_offset: int                     # samples removed to align the outputs
    max_holdback: int                       # real-time latency: worst (pushed - released) frames
    first_output_after: int                 # frames pushed before the engine released anything
    info: rb.ProcessorInfo
    bus_names: list[str]
    seconds: dict[str, float] = field(default_factory=dict)
    rss_before_mb: float = 0.0
    rss_after_load_mb: float = 0.0
    rss_peak_mb: float = 0.0

    @property
    def reconstructed(self) -> np.ndarray:
        return self.stems["voice"] + self.stems["reverb"] + self.stems["noise"]


def _rss_mb() -> float:
    return psutil.Process(os.getpid()).memory_info().rss / 1e6


def _peak_mb() -> float:
    mi = psutil.Process(os.getpid()).memory_info()
    return getattr(mi, "peak_wset", mi.rss) / 1e6


def separate(audio: np.ndarray, sample_rate: int, model: str = DEFAULT_MODEL,
             block_size: int = 512, latency_override: int | None = None) -> SeparationResult:
    """Separates [frames, channels] float32 audio into voice / reverb / noise.

    `block_size` emulates the DAW buffer size: the three processors are fed
    block by block, exactly as the plugin will do.
    """
    audio = np.ascontiguousarray(audio, dtype=np.float32)
    frames, channels = audio.shape
    rss_before = _rss_mb()

    names = list(COMPONENT_BUS) + ["sum"]
    procs = {n: rb.Processor(model, channels, sample_rate) for n in names}
    try:
        info = procs["sum"].info()
        bus_names = procs["sum"].bus_names()
        missing = [b for b in COMPONENT_BUS.values() if b not in bus_names]
        if missing:
            raise RuntimeError(f"{model} has busses {bus_names}; missing {missing}. "
                               "Swell Split needs a speech-denoise-dereverb model.")
        for comp, bus in COMPONENT_BUS.items():
            procs[comp].solo_bus(bus_names.index(bus))
        procs["sum"].set_bus_gains([1.0] * len(bus_names))
        rss_loaded = _rss_mb()

        # Feed `pad` extra frames of silence so the tail can be recovered after
        # the latency is removed. The pad covers the worst case at any host rate.
        pad = int(np.ceil(info.latency_samples * max(1.0, sample_rate / info.model_sample_rate))) + 4 * info.block_size
        padded = np.concatenate([audio, np.zeros((pad, channels), dtype=np.float32)])

        raw, seconds = {}, {}
        for n in names:
            t0 = time.perf_counter()
            raw[n] = procs[n].process_stream(padded, block_size)
            seconds[n] = time.perf_counter() - t0
        holdback = max(p.max_holdback for p in procs.values())
        first_out = max(p.first_output_after or 0 for p in procs.values())
    finally:
        for p in procs.values():
            p.close()

    mono_in = padded.mean(axis=1)
    measured, corr = measure_delay(mono_in, raw["sum"].mean(axis=1), pad)
    applied = measured if latency_override is None else latency_override

    stems = {c: raw[c][applied:applied + frames] for c in COMPONENT_BUS}
    return SeparationResult(
        sample_rate=sample_rate, model=model, stems=stems,
        engine_sum=raw["sum"][applied:applied + frames],
        reported_latency=info.latency_samples, stream_offset=measured,
        stream_offset_corr=corr, applied_offset=applied,
        max_holdback=holdback, first_output_after=first_out,
        info=info, bus_names=bus_names, seconds=seconds,
        rss_before_mb=rss_before, rss_after_load_mb=rss_loaded, rss_peak_mb=_peak_mb())


# --------------------------------------------------------------------------- metrics

def residual_db(reference: np.ndarray, estimate: np.ndarray) -> float:
    """Level of (estimate - reference) relative to reference, in dB (lower is better)."""
    return db(rms(estimate - reference) / max(rms(reference), 1e-12))


def si_sdr(reference: np.ndarray, estimate: np.ndarray) -> float:
    """Scale-invariant SDR in dB (mono or per-channel average)."""
    if reference.ndim == 2:
        return float(np.mean([si_sdr(reference[:, c], estimate[:, c]) for c in range(reference.shape[1])]))
    r = reference.astype(np.float64) - np.mean(reference)
    e = estimate.astype(np.float64) - np.mean(estimate)
    target = (np.dot(e, r) / (np.dot(r, r) + 1e-30)) * r
    return float(10 * np.log10((np.sum(target ** 2) + 1e-30) / (np.sum((e - target) ** 2) + 1e-30)))


def sdr(reference: np.ndarray, estimate: np.ndarray) -> float:
    """Plain SDR in dB: sensitive to gain errors, unlike SI-SDR."""
    return -residual_db(reference, estimate)


def band_level_db(x: np.ndarray, sample_rate: int, lo: float, hi: float) -> float:
    """Level of the signal in [lo, hi] Hz, dBFS, via the long-term power spectrum."""
    m = x.mean(axis=1) if x.ndim == 2 else x
    spec = np.abs(np.fft.rfft(m.astype(np.float64))) ** 2
    f = np.fft.rfftfreq(len(m), 1 / sample_rate)
    sel = (f >= lo) & (f < hi)
    return float(10 * np.log10(2 * np.sum(spec[sel]) / len(m) ** 2 + 1e-30))


def onset_sharpness(x: np.ndarray, sample_rate: int) -> float:
    """Mean of the top 5% positive jumps of the 5 ms RMS envelope, in dB per frame.

    A transient-preservation indicator: compare estimate against reference.
    """
    m = x.mean(axis=1) if x.ndim == 2 else x
    hop = int(sample_rate * 0.005)
    n = len(m) // hop
    env = np.sqrt(np.mean(m[: n * hop].reshape(n, hop).astype(np.float64) ** 2, axis=1) + 1e-12)
    d = np.diff(20 * np.log10(env + 1e-6))
    d = d[d > 0]
    if len(d) == 0:
        return 0.0
    k = max(1, len(d) // 20)
    return float(np.mean(np.sort(d)[-k:]))
