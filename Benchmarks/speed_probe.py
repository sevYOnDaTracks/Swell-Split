"""
Where does the Inworld Voice Isolator spend its time on this CPU, and how much
faster can it go? Real timings only.

    python speed_probe.py [--seconds 6] [--mode offline|streaming] [--profile]
"""
from __future__ import annotations

import argparse
import sys
import time
import warnings
from pathlib import Path

import numpy as np
import soundfile as sf
import torch

ROOT = Path(__file__).resolve().parent.parent
SR = 48000


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--seconds", type=float, default=6.0)
    ap.add_argument("--mode", default="offline")
    ap.add_argument("--threads", type=int, nargs="+", default=[0])
    ap.add_argument("--block-frames", type=int, nargs="+", default=[4])
    ap.add_argument("--profile", action="store_true")
    args = ap.parse_args()

    x, rate = sf.read(str(ROOT / "Tests" / "fixtures" / "speech_mono" / "mix.wav"), dtype="float32", always_2d=True)
    assert rate == SR
    x = x[: int(args.seconds * SR), 0].copy()
    print(f"torch {torch.__version__}, default threads {torch.get_num_threads()}, clip {len(x) / SR:.1f} s", flush=True)

    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        from inworld import voice_isolation as vi

    for threads in args.threads:
        if threads:
            torch.set_num_threads(threads)
        for block in (args.block_frames if args.mode == "streaming" else [0]):
            if args.mode == "offline":
                iso = vi.VoiceIsolator("inworld/voice-isolator")
            else:
                iso = vi.VoiceIsolator("inworld/voice-isolator", mode="streaming", lookahead_frames=2,
                                       block_frames=block)
            iso.isolate(x[:SR], SR)  # warm-up
            if args.profile:
                from torch.profiler import ProfilerActivity, profile
                with profile(activities=[ProfilerActivity.CPU]) as prof:
                    iso.isolate(x, SR)
                print(prof.key_averages().table(sort_by="self_cpu_time_total", row_limit=18), flush=True)
            t0 = time.perf_counter()
            iso.isolate(x, SR)
            secs = time.perf_counter() - t0
            print(f"mode={args.mode} threads={torch.get_num_threads()} block={block} "
                  f"-> {secs:.1f} s for {len(x) / SR:.1f} s = {len(x) / SR / secs:.3f}x realtime", flush=True)


if __name__ == "__main__":
    sys.exit(main())
