"""
Measures the open-source engine (DeepFilterNet3 + WPE) on a fixture with known
references. Every number is computed from real engine output.

    python compare_oss.py [fixture_dir] [--tag oss_mono] [--save-audio]

Run with the Python 3.11 environment: Prototype/.venv311
"""
from __future__ import annotations

import argparse
import json
import platform
import sys
import time
from pathlib import Path

import numpy as np
import soundfile as sf
from pystoi import stoi

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "Prototype"))
import oss_engine as oe  # noqa: E402
import swell_engine as se  # noqa: E402  (metrics only; the Rapidly binary is not loaded)

CONFIGS = [
    ("DFN3 only (no dereverb)", dict(dereverb="none")),
    ("DFN3 -> WPE taps30", dict(order="denoise_first", taps=30)),
    ("DFN3 -> WPE taps60", dict(order="denoise_first", taps=60)),
    ("DFN3 -> WPE taps60 delay2", dict(order="denoise_first", taps=60, delay=2)),
    ("WPE taps60 -> DFN3", dict(order="dereverb_first", taps=60)),
    ("DFN3+postfilter -> WPE taps60", dict(order="denoise_first", taps=60, post_filter=True)),
]


def mono(x):
    return x.mean(axis=1)


def proj_db(component: np.ndarray, stem: np.ndarray) -> float:
    """How much of a known component leaks into a stem: level of the stem's
    projection on that component, relative to the component (0 dB = all of it)."""
    c = mono(component).astype(np.float64)
    s = mono(stem).astype(np.float64)
    return se.db(abs(np.dot(s, c)) / (np.dot(c, c) + 1e-30))


def evaluate(fx: dict, rate: int, name: str, kw: dict) -> tuple[dict, oe.OssResult]:
    mix = fx["mix"]
    res = oe.separate(mix, rate, **kw)
    v, r, n = res.stems["voice"], res.stems["reverb"], res.stems["noise"]
    ref_v, ref_r, ref_n = fx["ref_voice"], fx["ref_reverb"], fx["ref_noise"]
    dur = mix.shape[0] / rate
    total = sum(res.seconds.values())
    row = {
        "config": name,
        "voice_si_sdr_db": round(se.si_sdr(ref_v, v), 2),
        "input_si_sdr_db": round(se.si_sdr(ref_v, mix), 2),
        "voice_stoi": round(float(stoi(mono(ref_v), mono(v), rate, extended=False)), 3),
        "input_stoi": round(float(stoi(mono(ref_v), mono(mix), rate, extended=False)), 3),
        "reverb_si_sdr_db": round(se.si_sdr(ref_r, r), 2),
        "noise_si_sdr_db": round(se.si_sdr(ref_n, n), 2),
        # leakage of each true component into the voice stem (lower = better removal)
        "noise_left_in_voice_db": round(proj_db(ref_n, v), 1),
        "reverb_left_in_voice_db": round(proj_db(ref_r, v), 1),
        # how much of the true voice is kept in the voice stem (0 dB = intact)
        "voice_kept_in_voice_db": round(proj_db(ref_v, v), 2),
        "voice_lost_to_reverb_db": round(proj_db(ref_v, r), 1),
        "voice_lost_to_noise_db": round(proj_db(ref_v, n), 1),
        "recon_vs_input_db": round(se.residual_db(mix, res.reconstructed), 1),
        "voice_hf_8k_16k_delta_db": round(se.band_level_db(v, rate, 8000, 16000) - se.band_level_db(ref_v, rate, 8000, 16000), 2),
        "voice_hf_16k_20k_delta_db": round(se.band_level_db(v, rate, 16000, 20000) - se.band_level_db(ref_v, rate, 16000, 20000), 2),
        "voice_onset_sharpness_db": round(se.onset_sharpness(v, rate), 2),
        "ref_onset_sharpness_db": round(se.onset_sharpness(ref_v, rate), 2),
        "denoise_seconds": round(res.seconds["denoise"], 2),
        "dereverb_seconds": round(res.seconds["dereverb"], 2),
        "realtime_factor": round(dur / total, 1),
    }
    return row, res


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("fixture", nargs="?", default=str(ROOT / "Tests" / "fixtures" / "speech_mono"))
    ap.add_argument("--tag", default="oss_mono_48k")
    ap.add_argument("--save-audio", action="store_true", help="write the stems of every config")
    args = ap.parse_args()

    fx = {}
    for name in ("mix", "ref_voice", "ref_reverb", "ref_noise"):
        fx[name], rate = sf.read(str(Path(args.fixture) / f"{name}.wav"), dtype="float32", always_2d=True)

    rows = []
    for name, kw in CONFIGS:
        row, res = evaluate(fx, rate, name, kw)
        rows.append(row)
        print(json.dumps(row))
        if args.save_audio:
            d = ROOT / "Tests" / "output" / args.tag / name.replace(" ", "_").replace(">", "").replace("(", "").replace(")", "").replace("+", "_")
            d.mkdir(parents=True, exist_ok=True)
            for k, x in res.stems.items():
                sf.write(d / f"{k}.wav", x, rate, subtype="FLOAT")
            sf.write(d / "reconstructed.wav", res.reconstructed, rate, subtype="FLOAT")

    out_dir = ROOT / "Benchmarks" / "results"
    out_dir.mkdir(parents=True, exist_ok=True)
    meta = {"date": time.strftime("%Y-%m-%d %H:%M:%S"), "fixture": str(Path(args.fixture).resolve().relative_to(ROOT)),
            "machine": platform.processor(), "python": platform.python_version(),
            "engine": "DeepFilterNet 0.5.6 (DeepFilterNet3) + nara_wpe 0.0.11, offline, CPU"}
    (out_dir / f"{args.tag}.json").write_text(json.dumps({"meta": meta, "rows": rows}, indent=2), encoding="utf-8")

    cols = [("config", "config"), ("voice_si_sdr_db", "voice SI-SDR"), ("voice_stoi", "STOI"),
            ("noise_left_in_voice_db", "noise left"), ("reverb_left_in_voice_db", "reverb left"),
            ("voice_kept_in_voice_db", "voice kept"), ("reverb_si_sdr_db", "reverb SI-SDR"),
            ("noise_si_sdr_db", "noise SI-SDR"), ("voice_hf_8k_16k_delta_db", "HF 8-16k"),
            ("recon_vs_input_db", "recon"), ("realtime_factor", "RTF")]
    lines = [f"{meta['engine']} - {meta['date']}",
             f"input: SI-SDR {rows[0]['input_si_sdr_db']} dB, STOI {rows[0]['input_stoi']}", "",
             "| " + " | ".join(h for _, h in cols) + " |", "|" + "---|" * len(cols)]
    lines += ["| " + " | ".join(str(r[k]) for k, _ in cols) + " |" for r in rows]
    (out_dir / f"{args.tag}.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("\n".join(lines))


if __name__ == "__main__":
    main()
