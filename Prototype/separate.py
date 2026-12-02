"""
Swell Split prototype: WAV -> voice.wav / reverb.wav / noise.wav / reconstructed.wav

    python separate.py input.wav [--out out_dir] [--mode ULTRA|STUDIO|LIVE]
                                 [--model file.rapidly] [--block 512]

Stems are written as 32-bit float at the input sample rate, latency-compensated
and NOT normalised, so voice + reverb + noise can be compared with the input.

Licence: set RAPIDLY_LICENSE_KEY (or RAPIDLY_LICENSE_FILE) to a key issued by
Rapidly Labs. Without one the SDK runs in its watermarked demo mode and every
output of this script is audibly degraded by the SDK.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path

import numpy as np
import soundfile as sf

import rapidly_binding as rb
import swell_engine as se


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("input")
    ap.add_argument("--out", default=None)
    ap.add_argument("--mode", choices=list(se.MODES), default="ULTRA")
    ap.add_argument("--model", default=None, help="explicit .rapidly file (overrides --mode)")
    ap.add_argument("--block", type=int, default=512, help="emulated DAW buffer size")
    args = ap.parse_args()

    in_path = Path(args.input)
    out_dir = Path(args.out) if args.out else in_path.parent / f"{in_path.stem}_split"
    out_dir.mkdir(parents=True, exist_ok=True)
    model = args.model or se.MODES[args.mode]

    licence = rb.add_license_from_env()  # before any processor is created

    meta = sf.info(str(in_path))
    audio, sr = sf.read(str(in_path), dtype="float32", always_2d=True)
    duration = audio.shape[0] / sr
    print(f"input      : {in_path.name}")
    print(f"             {sr} Hz, {meta.channels} ch, {meta.subtype}, {meta.format}, "
          f"{audio.shape[0]} frames ({duration:.2f} s), peak {se.db(np.max(np.abs(audio))):.2f} dBFS")
    if sr != 48000:
        print(f"             note: models are trained at 48 kHz; the engine resamples {sr} Hz internally")
    print(f"model      : {model}")
    print(f"licence    : {licence}")
    print(f"engine     : {rb.engine_binary_path().name}, vector library {rb.vector_library()}")

    res = se.separate(audio, sr, model=model, block_size=args.block)

    for name, x in res.stems.items():
        sf.write(out_dir / f"{name}.wav", x, sr, subtype="FLOAT")
    recon = res.reconstructed
    sf.write(out_dir / "reconstructed.wav", recon, sr, subtype="FLOAT")

    total_proc = sum(res.seconds[c] for c in se.COMPONENT_BUS)
    report = {
        "input": {"file": str(in_path), "sample_rate": sr, "channels": meta.channels,
                  "subtype": meta.subtype, "frames": int(audio.shape[0]), "seconds": round(duration, 3)},
        "model": model, "licence": licence, "block_size": args.block,
        "engine": {"vector_library": rb.vector_library(), "busses": res.bus_names,
                   "model_sample_rate": res.info.model_sample_rate, "model_channels": res.info.model_channels,
                   "stft_block": res.info.block_size, "stft_hop": res.info.hop_size},
        "latency": {"reported_samples": res.reported_latency,
                    "reported_ms": round(1000 * res.reported_latency / sr, 3),
                    "realtime_max_holdback_samples": res.max_holdback,
                    "realtime_max_holdback_ms": round(1000 * res.max_holdback / sr, 3),
                    "frames_pushed_before_first_output": res.first_output_after,
                    "released_stream_offset_samples": res.stream_offset,
                    "xcorr_peak": round(res.stream_offset_corr, 4),
                    "applied_alignment_samples": res.applied_offset},
        "reconstruction": {
            "stems_sum_vs_input_db": round(se.residual_db(audio, recon), 2),
            "engine_unity_mix_vs_input_db": round(se.residual_db(audio, res.engine_sum), 2),
            "stems_sum_vs_engine_unity_mix_db": round(se.residual_db(res.engine_sum, recon), 2),
            "max_abs_error_stems_sum_vs_input": float(np.max(np.abs(recon - audio)))},
        "levels_dbfs_rms": {"input": round(se.db(se.rms(audio)), 2),
                            **{k: round(se.db(se.rms(v)), 2) for k, v in res.stems.items()}},
        "peaks_dbfs": {k: round(se.db(np.max(np.abs(v))), 2) for k, v in res.stems.items()},
        "timing": {"seconds_per_stem": {k: round(v, 3) for k, v in res.seconds.items()},
                   "three_stems_seconds": round(total_proc, 3),
                   "realtime_factor_three_stems": round(duration / total_proc, 1),
                   "cpu_load_three_stems_percent_of_one_core": round(100 * total_proc / duration, 2)},
        "memory_mb": {"rss_before_engine": round(res.rss_before_mb, 1),
                      "rss_after_loading_4_processors": round(res.rss_after_load_mb, 1),
                      "process_peak": round(res.rss_peak_mb, 1)},
    }
    (out_dir / "report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")

    lat, rec, tim, mem = report["latency"], report["reconstruction"], report["timing"], report["memory_mb"]
    print(f"busses     : {res.bus_names}  (STFT {res.info.block_size}/{res.info.hop_size}, model {res.info.model_channels} ch)")
    print(f"latency    : reported {lat['reported_samples']} smp ({lat['reported_ms']} ms); real-time hold-back at block "
          f"{args.block}: {lat['realtime_max_holdback_samples']} smp ({lat['realtime_max_holdback_ms']} ms)")
    print(f"alignment  : released stream offset vs input {lat['released_stream_offset_samples']} smp "
          f"(xcorr {lat['xcorr_peak']}), stems are sample-aligned with the input")
    print(f"levels     : " + ", ".join(f"{k} {v} dB" for k, v in report["levels_dbfs_rms"].items()))
    print(f"reconstruct: voice+reverb+noise vs input      {rec['stems_sum_vs_input_db']} dB")
    print(f"             engine unity mix vs input        {rec['engine_unity_mix_vs_input_db']} dB")
    print(f"             voice+reverb+noise vs unity mix  {rec['stems_sum_vs_engine_unity_mix_db']} dB")
    print(f"timing     : 3 stems in {tim['three_stems_seconds']} s -> {tim['realtime_factor_three_stems']}x realtime "
          f"({tim['cpu_load_three_stems_percent_of_one_core']} % of one core)")
    print(f"memory     : RSS {mem['rss_before_engine']} -> {mem['rss_after_loading_4_processors']} MB after loading, "
          f"peak {mem['process_peak']} MB (includes the audio arrays of this script)")
    print(f"written    : {out_dir}")
    if licence.startswith("none") or "REJECTED" in licence:
        print("WARNING    : no valid Rapidly key -> SDK demo mode, outputs are watermarked by the SDK.")


if __name__ == "__main__":
    main()
