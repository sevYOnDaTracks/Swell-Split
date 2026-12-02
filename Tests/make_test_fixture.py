"""
Builds a labelled test mixture with known ground truth, for objective metrics.

    mix = dry voice + reverb tail + noise

This is test INPUT only (the engine output is never synthesised). The voice is
rendered by the Windows speech synthesiser (SAPI, local, no network); the room
is a synthetic exponentially-decaying impulse response; the noise is pink noise
plus mains hum. Because every component is known, SI-SDR / STOI can be computed
against true references. It is not a substitute for real recordings: use
separate.py on real material for listening tests.

Usage: python make_test_fixture.py [out_dir] [--stereo] [--snr 10] [--rt60 0.7]
"""
from __future__ import annotations

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy import signal

SR = 48000
TEXT_FR = (
    "Bonjour et bienvenue. Ceci est un enregistrement de test pour Swell Split. "
    "La séparation doit isoler la voix directe, la réverbération de la pièce, "
    "et le bruit de fond, sans dégrader les consonnes ni les sifflantes. "
    "Six chats suisses chassent seize souris sous soixante sapins."
)
TEXT_EN = (
    "This is a test recording for Swell Split. The quick brown fox jumps over "
    "the lazy dog. She sells sea shells by the sea shore. Peter Piper picked a "
    "peck of pickled peppers, and the crisp transients must stay sharp."
)


def sapi_tts(text: str, voice_hint: str, out_wav: Path) -> None:
    script = (
        "Add-Type -AssemblyName System.Speech;"
        "$s = New-Object System.Speech.Synthesis.SpeechSynthesizer;"
        f"$v = $s.GetInstalledVoices() | Where-Object {{ $_.VoiceInfo.Name -like '*{voice_hint}*' }} | Select-Object -First 1;"
        "if ($v) { $s.SelectVoice($v.VoiceInfo.Name) };"
        "$fmt = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(48000,"
        "[System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen,"
        "[System.Speech.AudioFormat.AudioChannel]::Mono);"
        f"$s.SetOutputToWaveFile('{out_wav}', $fmt);"
        f"$s.Speak('{text.replace(chr(39), chr(39) * 2)}');"
        "$s.Dispose()"
    )
    subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", script], check=True)


def synth_rir(rt60: float, rng: np.random.Generator, predelay_ms: float = 12.0) -> np.ndarray:
    """Reverb-only impulse response (no direct path): decaying filtered noise."""
    n = int(SR * rt60 * 1.3)
    t = np.arange(n) / SR
    env = 10.0 ** (-3.0 * t / rt60)  # -60 dB at t = rt60
    tail = rng.standard_normal(n) * env
    sos = signal.butter(2, [120, 9000], btype="band", fs=SR, output="sos")
    tail = signal.sosfilt(sos, tail)
    pre = int(SR * predelay_ms / 1000)
    return np.concatenate([np.zeros(pre), tail])


def pink_noise(n: int, rng: np.random.Generator) -> np.ndarray:
    white = rng.standard_normal(n)
    spec = np.fft.rfft(white)
    f = np.fft.rfftfreq(n, 1 / SR)
    f[0] = f[1]
    return np.fft.irfft(spec / np.sqrt(f), n)


def rms(x: np.ndarray) -> float:
    return float(np.sqrt(np.mean(np.square(x)) + 1e-20))


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("out_dir", nargs="?", default=str(Path(__file__).parent / "fixtures" / "speech_fr_en"))
    ap.add_argument("--stereo", action="store_true")
    ap.add_argument("--snr", type=float, default=10.0, help="voice-to-noise ratio in dB")
    ap.add_argument("--drr", type=float, default=3.0, help="direct-to-reverb ratio in dB")
    ap.add_argument("--rt60", type=float, default=0.7)
    ap.add_argument("--seed", type=int, default=7)
    args = ap.parse_args()
    if sys.platform != "win32":
        sys.exit("This fixture generator uses the Windows speech synthesiser.")

    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(args.seed)

    parts = []
    with tempfile.TemporaryDirectory() as tmp:
        for text, hint in ((TEXT_FR, "Hortense"), (TEXT_EN, "Zira")):
            wav = Path(tmp) / f"{hint}.wav"
            sapi_tts(text, hint, wav)
            x, sr = sf.read(wav, dtype="float32")
            assert sr == SR
            parts += [x, np.zeros(int(0.5 * SR), dtype=np.float32)]
    voice = np.concatenate([np.zeros(int(0.5 * SR), dtype=np.float32)] + parts)
    voice = voice / (np.max(np.abs(voice)) + 1e-9) * 0.5  # -6 dBFS peak
    n = len(voice)
    channels = 2 if args.stereo else 1

    def per_channel(make):
        return np.stack([make(c) for c in range(channels)], axis=1).astype(np.float32)

    dry = per_channel(lambda c: voice)  # centred direct sound
    rirs = [synth_rir(args.rt60, rng) for _ in range(channels)]  # decorrelated room per side
    reverb = per_channel(lambda c: signal.fftconvolve(voice, rirs[c])[:n])
    reverb *= rms(dry) / rms(reverb) * 10 ** (-args.drr / 20)

    hum_t = np.arange(n) / SR
    hum = 0.3 * np.sin(2 * np.pi * 50 * hum_t) + 0.15 * np.sin(2 * np.pi * 150 * hum_t)
    noise = per_channel(lambda c: pink_noise(n, rng) / rms(pink_noise(n, rng)) + hum)
    noise *= rms(dry) / rms(noise) * 10 ** (-args.snr / 20)

    mix = dry + reverb + noise
    peak = float(np.max(np.abs(mix)))
    if peak > 0.98:  # one common gain keeps the components summing to the mix
        g = 0.98 / peak
        dry, reverb, noise, mix = dry * g, reverb * g, noise * g, mix * g

    for name, x in (("mix", mix), ("ref_voice", dry), ("ref_reverb", reverb), ("ref_noise", noise)):
        sf.write(out / f"{name}.wav", x, SR, subtype="FLOAT")
    print(f"wrote {out}  ({n / SR:.1f} s, {channels} ch, SNR {args.snr} dB, DRR {args.drr} dB, RT60 {args.rt60} s)")


if __name__ == "__main__":
    main()
