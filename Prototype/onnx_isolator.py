"""
The voice isolator run through ONNX Runtime, with the STFT / chunking done in
plain numpy-style code. This is the reference for the C++ engine: same graph,
same framing (n_fft 2048, hop 480, periodic Hann, centred with reflect
padding), same 8 s windows with a 2 s linear crossfade.
"""
from __future__ import annotations

import sys
from pathlib import Path

import numpy as np
import torch

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "Benchmarks"))
from check_onnx import session  # noqa: E402

SR, N_FFT, HOP = 48000, 2048, 480


class OnnxIsolator:
    def __init__(self, model: str | Path | None = None, threads: int = 0,
                 chunk_seconds: float = 8.0, overlap_seconds: float = 2.0):
        path = Path(model) if model else ROOT / "Engine" / "models" / "voice_isolator_offline.onnx"
        self.sess = session(path, threads)
        self.window = torch.hann_window(N_FFT)
        self.chunk = int(chunk_seconds * SR)
        self.overlap = min(int(overlap_seconds * SR), self.chunk // 2)

    def _pass(self, audio: np.ndarray) -> np.ndarray:
        a = torch.from_numpy(np.ascontiguousarray(audio, dtype=np.float32))[None]
        spec = torch.stft(a, N_FFT, HOP, window=self.window, center=True,
                          pad_mode="reflect" if a.shape[-1] > N_FFT // 2 else "constant", return_complex=True)
        inp = torch.view_as_real(spec).numpy().astype(np.float32)          # [1, bins, T, 2]
        out = self.sess.run(None, {"spectrum": inp})[0]
        corr = torch.view_as_complex(torch.from_numpy(np.ascontiguousarray(out)))
        y = torch.istft(corr, N_FFT, HOP, window=self.window, center=True, length=a.shape[-1])
        return audio + y[0].numpy()

    def isolate(self, audio: np.ndarray) -> np.ndarray:
        """Mono float32 at 48 kHz -> isolated voice, same length, sample-aligned."""
        n, chunk, overlap = len(audio), self.chunk, self.overlap
        if n <= chunk:
            return self._pass(audio).astype(np.float32)
        out = np.zeros(n, dtype=np.float64)
        weight = np.zeros(n, dtype=np.float64)
        starts = list(range(0, n - chunk, chunk - overlap)) + [n - chunk]
        for index, start in enumerate(starts):
            end = start + chunk
            w = np.ones(chunk)
            if index > 0:
                fade_in = starts[index - 1] + chunk - overlap - start
                w[:fade_in] = 0.0
                w[fade_in:fade_in + overlap] = np.linspace(0.0, 1.0, overlap)
            if end < n:
                w[-overlap:] = np.linspace(1.0, 0.0, overlap)
            out[start:end] += self._pass(audio[start:end]) * w
            weight[start:end] += w
        return (out / np.maximum(weight, 1e-6)).astype(np.float32)
