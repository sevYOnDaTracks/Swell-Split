"""
Compares the Rapidly speech-denoise-dereverb models on a fixture with known
references (Tests/make_test_fixture.py). Everything printed is measured from the
real engine output; nothing is estimated.

    python compare_models.py [fixture_dir] [--rates 44100 48000 96000] [--block 512]

Writes Benchmarks/results/models.json and models.md.

Without a Rapidly key the SDK watermarks its output (bursts of degraded audio),
so quality numbers measured in demo mode are pessimistic and vary run to run.
The licence state is stored with the results.
"""
from __future__ import annotations

import argparse
import json
import os
import platform
import sys
import time
from pathlib import Path

import numpy as np
import psutil
import soundfile as sf
from pystoi import stoi
from scipy.signal import resample_poly

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "Prototype"))
import rapidly_binding as rb  # noqa: E402
import swell_engine as se  # noqa: E402

MODELS = [
    "speech-denoise-dereverb-11ms.v1.1.rapidly",
    "speech-denoise-dereverb-21ms.v1.1.rapidly",
    "speech-denoise-dereverb-32ms.v1.1.rapidly",
    "speech-denoise-dereverb-micro-32ms.v1.1.rapidly",
    "speech-denoise-dereverb-96ms.v1.1.rapidly",
]


def load_fixture(d: Path, rate: int) -> dict[str, np.ndarray]:
    out = {}
    for name in ("mix", "ref_voice", "ref_reverb", "ref_noise"):
        x, sr = sf.read(str(d / f"{name}.wav"), dtype="float32", always_2d=True)
        if sr != rate:
            g = np.gcd(sr, rate)
            x = resample_poly(x, rate // g, sr // g, axis=0).astype(np.float32)
        out[name] = x
    return out


def mono(x: np.ndarray) -> np.ndarray:
    return x.mean(axis=1)


def processor_memory_mb(model: str, channels: int, rate: int, count: int = 30) -> float:
    """RSS growth for three processors (what the plugin needs).

    Measured over `count` processors and scaled, because the RSS delta of only
    three small processors is below the allocator's noise.
    """
    proc = psutil.Process(os.getpid())
    before = proc.memory_info().rss
    ps = [rb.Processor(model, channels, rate) for _ in range(count)]
    warm = np.zeros((4096, channels), dtype=np.float32)
    for p in ps:
        for _ in range(8):
            p.push(warm)
    after = proc.memory_info().rss
    for p in ps:
        p.close()
    return (after - before) / 1e6 * 3 / count


def evaluate(fx: dict[str, np.ndarray], rate: int, model: str, block: int) -> dict:
    mix = fx["mix"]
    channels = mix.shape[1]
    mem = processor_memory_mb(model, channels, rate)
    res = se.separate(mix, rate, model=model, block_size=block)
    dur = mix.shape[0] / rate
    t3 = sum(res.seconds[c] for c in se.COMPONENT_BUS)
    v, r, n = res.stems["voice"], res.stems["reverb"], res.stems["noise"]
    ref_v = fx["ref_voice"]

    row = {
        "model": model, "host_rate": rate, "channels": channels, "block": block,
        "latency_reported_smp": res.reported_latency,
        "latency_reported_ms": round(1000 * res.reported_latency / rate, 2),
        "realtime_holdback_smp": res.max_holdback,
        "stream_offset_smp": res.stream_offset,
        # separation quality against the true references
        "voice_si_sdr_db": round(se.si_sdr(ref_v, v), 2),
        "input_si_sdr_db": round(se.si_sdr(ref_v, mix), 2),
        "voice_sdr_db": round(se.sdr(ref_v, v), 2),
        "voice_stoi": round(float(stoi(mono(ref_v), mono(v), rate, extended=False)), 3),
        "input_stoi": round(float(stoi(mono(ref_v), mono(mix), rate, extended=False)), 3),
        "reverb_si_sdr_db": round(se.si_sdr(fx["ref_reverb"], r), 2),
        "noise_si_sdr_db": round(se.si_sdr(fx["ref_noise"], n), 2),
        # what is left of reverb / noise inside the voice stem (projection residual)
        "voice_residual_vs_ref_db": round(se.residual_db(ref_v, v), 2),
        # reconstruction
        "recon_stems_vs_input_db": round(se.residual_db(mix, res.reconstructed), 2),
        "recon_unity_mix_vs_input_db": round(se.residual_db(mix, res.engine_sum), 2),
        # spectral / transient preservation of the voice stem, relative to the dry reference
        "voice_hf_8k_16k_delta_db": round(se.band_level_db(v, rate, 8000, 16000) - se.band_level_db(ref_v, rate, 8000, 16000), 2),
        "voice_hf_16k_20k_delta_db": round(se.band_level_db(v, rate, 16000, 20000) - se.band_level_db(ref_v, rate, 16000, 20000), 2),
        "voice_onset_sharpness_db": round(se.onset_sharpness(v, rate), 2),
        "ref_onset_sharpness_db": round(se.onset_sharpness(ref_v, rate), 2),
        # cost
        "seconds_3_stems": round(t3, 3),
        "realtime_factor_3_stems": round(dur / t3, 1),
        "cpu_percent_one_core_3_stems": round(100 * t3 / dur, 2),
        "memory_3_processors_mb": round(mem, 1),
    }
    if channels == 2:
        side_in = mix[:, 0] - mix[:, 1]
        side_out = res.reconstructed[:, 0] - res.reconstructed[:, 1]
        row["stereo_side_recon_vs_input_db"] = round(se.residual_db(side_in, side_out), 2)
        row["voice_side_to_mid_db"] = round(se.db(se.rms(v[:, 0] - v[:, 1]) / se.rms(v[:, 0] + v[:, 1])), 2)
        row["reverb_side_to_mid_db"] = round(se.db(se.rms(r[:, 0] - r[:, 1]) / se.rms(r[:, 0] + r[:, 1])), 2)
    return row


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("fixture", nargs="?", default=str(ROOT / "Tests" / "fixtures" / "speech_mono"))
    ap.add_argument("--rates", type=int, nargs="+", default=[48000])
    ap.add_argument("--block", type=int, default=512)
    ap.add_argument("--models", nargs="+", default=MODELS)
    ap.add_argument("--tag", default="models")
    args = ap.parse_args()

    licence = rb.add_license_from_env()
    rows = []
    for rate in args.rates:
        fx = load_fixture(Path(args.fixture), rate)
        for model in args.models:
            row = evaluate(fx, rate, model, args.block)
            rows.append(row)
            print(json.dumps(row))

    out_dir = ROOT / "Benchmarks" / "results"
    out_dir.mkdir(parents=True, exist_ok=True)
    meta = {
        "date": time.strftime("%Y-%m-%d %H:%M:%S"), "licence": licence,
        "fixture": str(Path(args.fixture).resolve().relative_to(ROOT)),
        "machine": platform.processor(), "os": platform.platform(),
        "logical_cpus": psutil.cpu_count(), "python": platform.python_version(),
        "sdk_binary": rb.engine_binary_path().name, "vector_library": rb.vector_library(),
    }
    (out_dir / f"{args.tag}.json").write_text(json.dumps({"meta": meta, "rows": rows}, indent=2), encoding="utf-8")

    cols = [("model", "model"), ("host_rate", "rate"), ("latency_reported_ms", "lat ms"),
            ("voice_si_sdr_db", "voice SI-SDR"), ("input_si_sdr_db", "input SI-SDR"),
            ("voice_stoi", "STOI"), ("input_stoi", "STOI in"),
            ("reverb_si_sdr_db", "reverb SI-SDR"), ("noise_si_sdr_db", "noise SI-SDR"),
            ("recon_stems_vs_input_db", "recon dB"), ("voice_hf_8k_16k_delta_db", "HF 8-16k"),
            ("realtime_factor_3_stems", "RTF x3"), ("cpu_percent_one_core_3_stems", "CPU %"),
            ("memory_3_processors_mb", "RAM MB")]
    lines = [f"Licence: {licence} — {meta['date']} — {meta['machine']}", "",
             "| " + " | ".join(h for _, h in cols) + " |", "|" + "---|" * len(cols)]
    for r in rows:
        r2 = dict(r, model=r["model"].replace("speech-denoise-dereverb-", "").replace(".v1.1.rapidly", ""))
        lines.append("| " + " | ".join(str(r2[k]) for k, _ in cols) + " |")
    (out_dir / f"{args.tag}.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("\n".join(lines))


if __name__ == "__main__":
    main()
