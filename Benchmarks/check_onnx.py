"""
Checks the exported ONNX model against PyTorch and times it in ONNX Runtime.

    python check_onnx.py [--mode offline] [--model path.onnx] [--threads 8] [--frames 400 800]
"""
from __future__ import annotations

import argparse
import time
from pathlib import Path

import numpy as np
import onnxruntime as ort
import torch

ROOT = Path(__file__).resolve().parent.parent
OPS = ROOT / "Engine" / "native" / "swell_ort_ops.dll"


def session(path: Path, threads: int = 0) -> ort.InferenceSession:
    so = ort.SessionOptions()
    so.register_custom_ops_library(str(OPS))
    if threads:
        so.intra_op_num_threads = threads
    return ort.InferenceSession(str(path), so, providers=["CPUExecutionProvider"])


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", default="offline")
    ap.add_argument("--model", default="")
    ap.add_argument("--threads", type=int, default=0)
    ap.add_argument("--frames", type=int, nargs="+", default=[400])
    args = ap.parse_args()
    models = ROOT / "Engine" / "models"
    path = Path(args.model) if args.model else models / f"voice_isolator_{args.mode}.onnx"
    check = torch.load(models / f"voice_isolator_{args.mode}.check.pt")
    x, ref = check["spectrum"].numpy(), check["correction"].numpy()

    t0 = time.perf_counter()
    sess = session(path, args.threads)
    print(f"{path.name}: loaded in {time.perf_counter() - t0:.1f} s, onnxruntime {ort.__version__}")
    y = sess.run(None, {"spectrum": x})[0]
    err = 20 * np.log10(np.sqrt(np.mean((y - ref) ** 2)) / np.sqrt(np.mean(ref ** 2)) + 1e-30)
    print(f"difference with PyTorch: {err:.1f} dB")

    rng = np.random.default_rng(0)
    for frames in args.frames:
        spec = (rng.standard_normal((1, x.shape[1], frames, 2)) * 0.1).astype(np.float32)
        sess.run(None, {"spectrum": spec})
        t0 = time.perf_counter()
        sess.run(None, {"spectrum": spec})
        secs = time.perf_counter() - t0
        print(f"{frames} frames ({frames / 100:.1f} s of audio): {secs:.2f} s = {frames / 100 / secs:.2f}x realtime")


if __name__ == "__main__":
    main()
