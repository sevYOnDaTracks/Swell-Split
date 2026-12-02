"""
Compares open-source candidates for the three Swell Split stems on a fixture
with known references. Every number comes from real model output.

Part 1 - each stage alone, on partial mixtures:
    voice+noise  -> how well it removes noise
    voice+reverb -> how well it removes reverb
    clean voice  -> how much it damages a clean voice
Part 2 - complete three-stem chains on the full mix:
    noise  = x - D(x)          D = denoiser (keeps the room)
    voice  = V(.)              V = isolator / dereverb
    reverb = D(x) - voice

    python compare_candidates.py [fixture_dir] [--tag candidates_mono] [--save-audio]
"""
from __future__ import annotations

import argparse
import json
import platform
import sys
import time
import traceback
from pathlib import Path

import numpy as np
import soundfile as sf
from pystoi import stoi

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "Prototype"))
import oss_stages as st  # noqa: E402
import swell_engine as se  # noqa: E402

SR = 48000


def mono(x):
    return x.mean(axis=1)


def proj_db(component, stem):
    c, s = mono(component).astype(np.float64), mono(stem).astype(np.float64)
    return se.db(abs(np.dot(s, c)) / (np.dot(c, c) + 1e-30))


def hf(est, ref, lo, hi):
    return round(se.band_level_db(est, SR, lo, hi) - se.band_level_db(ref, SR, lo, hi), 1)


def timed(fn, x):
    t0 = time.perf_counter()
    y = fn(x)
    return y, time.perf_counter() - t0


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("fixture", nargs="?", default=str(ROOT / "Tests" / "fixtures" / "speech_mono"))
    ap.add_argument("--tag", default="candidates_mono_48k")
    ap.add_argument("--stages", nargs="+", default=list(st.STAGES))
    ap.add_argument("--save-audio", action="store_true")
    ap.add_argument("--seconds", type=float, default=0.0, help="use only the first N seconds (heavy models)")
    args = ap.parse_args()

    fx = {}
    for name in ("mix", "ref_voice", "ref_reverb", "ref_noise"):
        fx[name], rate = sf.read(str(Path(args.fixture) / f"{name}.wav"), dtype="float32", always_2d=True)
    assert rate == SR
    if args.seconds > 0:
        fx = {k: x[: int(args.seconds * SR)] for k, x in fx.items()}
    v, r, n, mix = fx["ref_voice"], fx["ref_reverb"], fx["ref_noise"], fx["mix"]
    dur = len(mix) / SR

    # ---------------------------------------------------------------- part 1
    stage_rows, on_mix, failed = [], {}, {}
    for name in args.stages:
        fn = st.STAGES[name]
        try:
            fn(mix[: SR])  # load / download outside the timing
            y_mix, secs = timed(fn, mix)
            y_vn, y_vr, y_v = fn(v + n), fn(v + r), fn(v)
        except Exception as e:  # report, never fake
            failed[name] = f"{type(e).__name__}: {e}"
            traceback.print_exc()
            continue
        on_mix[name] = y_mix
        row = {
            "stage": name, "licence": st.LICENCES[name], "realtime_capable": st.REALTIME[name],
            "realtime_factor": round(dur / secs, 1),
            "delay_removed_smp": st._cache.get({"dpdfnet8": "dpdfnet_lag", "iso_offline": "iso_offline_lag",
                                                "iso_rt": "iso_streaming_lag", "anvuew_room": "anvuew_lag"}.get(name, ""), 0),
            # noise removal (voice + noise in)
            "vn_si_sdr_db": round(se.si_sdr(v, y_vn), 1), "vn_input_si_sdr_db": round(se.si_sdr(v, v + n), 1),
            "vn_noise_left_db": round(proj_db(n, y_vn), 1),
            "vn_hf_8_16k_db": hf(y_vn, v, 8000, 16000),
            # reverb removal (voice + reverb in)
            "vr_si_sdr_db": round(se.si_sdr(v, y_vr), 1), "vr_input_si_sdr_db": round(se.si_sdr(v, v + r), 1),
            "vr_reverb_left_db": round(proj_db(r, y_vr), 1),
            "vr_stoi": round(float(stoi(mono(v), mono(y_vr), SR)), 3),
            # transparency on clean voice
            "clean_si_sdr_db": round(se.si_sdr(v, y_v), 1),
            "clean_level_db": round(se.db(se.rms(y_v) / se.rms(v)), 2),
            "clean_hf_8_16k_db": hf(y_v, v, 8000, 16000), "clean_hf_16_22k_db": hf(y_v, v, 16000, 22000),
            # full mix
            "mix_si_sdr_db": round(se.si_sdr(v, y_mix), 1), "mix_input_si_sdr_db": round(se.si_sdr(v, mix), 1),
            "mix_stoi": round(float(stoi(mono(v), mono(y_mix), SR)), 3),
        }
        stage_rows.append(row)
        print(json.dumps(row), flush=True)

    # ---------------------------------------------------------------- part 2
    chains = [
        ("dfn3 | iso_offline(mix)", "dfn3", "iso_offline", "mix"),
        ("dfn3 | iso_rt(mix)", "dfn3", "iso_rt", "mix"),
        ("dfn3 | iso_rt(denoised)", "dfn3", "iso_rt", "denoised"),
        ("dpdfnet8 | iso_rt(mix)", "dpdfnet8", "iso_rt", "mix"),
        ("dfn3 | anvuew_room(denoised)", "dfn3", "anvuew_room", "denoised"),
        ("dfn3 | wpe60(denoised)", "dfn3", "wpe60", "denoised"),
    ]
    chain_rows = []
    for label, dn, vx, src in chains:
        if dn not in on_mix or vx not in on_mix:
            continue
        d = on_mix[dn]
        voice = on_mix[vx] if src == "mix" else st.STAGES[vx](d)
        noise, reverb = mix - d, d - voice
        row = {
            "chain": label,
            "all_realtime": st.REALTIME[dn] and st.REALTIME[vx],
            "licences": f"{st.LICENCES[dn]} + {st.LICENCES[vx]}",
            "voice_si_sdr_db": round(se.si_sdr(v, voice), 2),
            "voice_stoi": round(float(stoi(mono(v), mono(voice), SR)), 3),
            "reverb_si_sdr_db": round(se.si_sdr(r, reverb), 2),
            "noise_si_sdr_db": round(se.si_sdr(n, noise), 2),
            "noise_left_in_voice_db": round(proj_db(n, voice), 1),
            "reverb_left_in_voice_db": round(proj_db(r, voice), 1),
            "voice_kept_db": round(proj_db(v, voice), 2),
            "voice_leak_into_reverb_db": round(proj_db(v, reverb), 1),
            "voice_leak_into_noise_db": round(proj_db(v, noise), 1),
            "voice_hf_8_16k_db": hf(voice, v, 8000, 16000),
            "recon_db": round(se.residual_db(mix, voice + reverb + noise), 1),
        }
        chain_rows.append(row)
        print(json.dumps(row), flush=True)
        if args.save_audio:
            d_out = ROOT / "Tests" / "output" / args.tag / label.replace(" | ", "__").replace("(", "_").replace(")", "")
            d_out.mkdir(parents=True, exist_ok=True)
            for k, x in (("voice", voice), ("reverb", reverb), ("noise", noise), ("reconstructed", voice + reverb + noise)):
                sf.write(d_out / f"{k}.wav", x, SR, subtype="FLOAT")

    out_dir = ROOT / "Benchmarks" / "results"
    out_dir.mkdir(parents=True, exist_ok=True)
    meta = {"date": time.strftime("%Y-%m-%d %H:%M:%S"), "machine": platform.processor(),
            "fixture": str(Path(args.fixture).resolve().relative_to(ROOT)), "seconds": round(dur, 2), "failed": failed}
    (out_dir / f"{args.tag}.json").write_text(
        json.dumps({"meta": meta, "stages": stage_rows, "chains": chain_rows}, indent=2), encoding="utf-8")

    def table(rows, cols):
        out = ["| " + " | ".join(h for _, h in cols) + " |", "|" + "---|" * len(cols)]
        return out + ["| " + " | ".join(str(r[k]) for k, _ in cols) + " |" for r in rows]

    lines = [f"{meta['date']} - {meta['machine']}", "", "## Stages alone", ""]
    if stage_rows:
        lines.append(f"inputs: voice+noise SI-SDR {stage_rows[0]['vn_input_si_sdr_db']} dB, "
                     f"voice+reverb SI-SDR {stage_rows[0]['vr_input_si_sdr_db']} dB, mix SI-SDR {stage_rows[0]['mix_input_si_sdr_db']} dB\n")
    lines += table(stage_rows, [("stage", "stage"), ("licence", "licence"), ("realtime_capable", "RT"),
                                ("realtime_factor", "speed x"), ("vn_si_sdr_db", "denoise SI-SDR"),
                                ("vr_si_sdr_db", "dereverb SI-SDR"), ("vr_reverb_left_db", "reverb left"),
                                ("clean_si_sdr_db", "clean SI-SDR"), ("clean_hf_8_16k_db", "clean HF 8-16k"),
                                ("clean_hf_16_22k_db", "clean HF 16-22k"), ("mix_si_sdr_db", "mix SI-SDR"), ("mix_stoi", "mix STOI")])
    lines += ["", "## Three-stem chains on the full mix", ""]
    lines += table(chain_rows, [("chain", "chain"), ("all_realtime", "RT"), ("voice_si_sdr_db", "voice SI-SDR"),
                                ("voice_stoi", "STOI"), ("reverb_si_sdr_db", "reverb SI-SDR"),
                                ("noise_si_sdr_db", "noise SI-SDR"), ("noise_left_in_voice_db", "noise left"),
                                ("reverb_left_in_voice_db", "reverb left"), ("voice_hf_8_16k_db", "HF 8-16k"),
                                ("recon_db", "recon")])
    if failed:
        lines += ["", "Failed stages: " + json.dumps(failed)]
    (out_dir / f"{args.tag}.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("\n".join(lines))


if __name__ == "__main__":
    main()
