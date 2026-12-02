"""
Exports the Inworld Voice Isolator network (Apache-2.0) to ONNX for the C++
plugin.

Graph contract (STFT / ISTFT stay outside, in the host code):
    input   "spectrum"   float32 [1, 1025, T, 2]   STFT of the 48 kHz mono chunk
                                                   (n_fft 2048, hop 480, periodic Hann,
                                                   centred, reflect padding), (re, im)
    output  "correction" float32 [1, 1025, T, 2]   voice = audio + ISTFT(correction)

The Mamba recurrence is exported as one custom operator, swell::SelectiveScan
(inputs u, delta, a, b, c, d, z -> y), implemented by Engine/native/swell_scan.c
and registered in ONNX Runtime by the Swell custom-op library.

    python export_onnx.py [--mode offline|streaming] [--frames 100]
"""
from __future__ import annotations

import argparse
import json
import warnings
from pathlib import Path

import torch

ROOT = Path(__file__).resolve().parent.parent


class _ScanFn(torch.autograd.Function):
    @staticmethod
    def forward(ctx, u, delta, a, b, c, d, z):
        from inworld.voice_isolation import scan
        return scan.selective_scan_reference(u, delta, a, b, c, d, z)[0]

    @staticmethod
    def symbolic(g, u, delta, a, b, c, d, z):
        return g.op("swell::SelectiveScan", u, delta, a, b, c, d, z)


def _scan_for_export(u, delta, a, b, c, d, z=None, state=None):
    assert z is not None and state is None, "export covers the whole-chunk gated scan only"
    return _ScanFn.apply(u.float(), delta.float(), a, b.float(), c.float(), d, z.float()), None


class Core(torch.nn.Module):
    """spectrum (re, im) -> complex correction (re, im), real arithmetic only."""

    def __init__(self, model):
        super().__init__()
        self.model = model

    def forward(self, spectrum: torch.Tensor) -> torch.Tensor:
        m = self.model
        components = spectrum.permute(0, 2, 1, 3)                      # [B, T, bins, 2]
        features = torch.stack([enc(components[:, :, s:e].flatten(2))
                                for (s, e), enc in zip(m.edges, m.encoders)], dim=1)
        features = features + m.band_embedding[None, :, None]
        if m.config.lookahead_frames_choices:
            features = features + m.lookahead_embedding(m.lookahead_index)[None, None, None]
        causal = not m.offline
        film = m.film()
        for index, block in enumerate(m.blocks):
            features = block(features, causal)
            if film is not None:
                features = features * (1 + film[index, 0]) + film[index, 1]
        raw = m.denoise_decoder(features)                              # [B, bins, T, 4]
        re, im = spectrum[..., 0], spectrum[..., 1]
        mask = 2 * torch.tanh(raw[..., :2])
        comp = torch.tanh(raw[..., 2:])
        norm = torch.sqrt((comp * comp).sum(-1, keepdim=True)).clamp(min=1)
        magnitude = torch.sqrt(re * re + im * im)
        residual = comp / norm * (m.config.correction_bound * magnitude[..., None])
        out_re = re * mask[..., 0] - im * mask[..., 1] + residual[..., 0]
        out_im = re * mask[..., 1] + im * mask[..., 0] + residual[..., 1]
        return torch.stack((out_re, out_im), dim=-1)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", default="offline", choices=["offline", "streaming"])
    ap.add_argument("--frames", type=int, default=100)
    ap.add_argument("--out", default=str(ROOT / "Engine" / "models"))
    args = ap.parse_args()

    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        from inworld import voice_isolation as vi
        from inworld.voice_isolation import scan
        iso = (vi.VoiceIsolator("inworld/voice-isolator", device="cpu") if args.mode == "offline" else
               vi.VoiceIsolator("inworld/voice-isolator", device="cpu", mode="streaming", lookahead_frames=2))
    model = iso.model.float().eval()
    scan.selective_scan = _scan_for_export
    core = Core(model).eval()

    bins = model.config.n_fft // 2 + 1
    dummy = torch.randn(1, bins, args.frames, 2) * 0.1
    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)
    path = out_dir / f"voice_isolator_{args.mode}.onnx"
    with torch.inference_mode(False), torch.no_grad(), warnings.catch_warnings():
        warnings.simplefilter("ignore")
        torch.onnx.export(core, (dummy,), str(path), input_names=["spectrum"], output_names=["correction"],
                          dynamic_axes={"spectrum": {2: "frames"}, "correction": {2: "frames"}},
                          opset_version=17, custom_opsets={"swell": 1}, do_constant_folding=True)
        reference = core(dummy)
    torch.save({"spectrum": dummy, "correction": reference}, out_dir / f"voice_isolator_{args.mode}.check.pt")
    meta = {"source": "inworld/voice-isolator", "licence": "Apache-2.0", "mode": args.mode,
            "config": model.config.to_dict(), "lookahead_frames": model.lookahead_frames,
            "parameters": model.num_params, "bands": len(model.edges),
            "input": "spectrum float32 [1, bins, T, 2]", "output": "correction float32 [1, bins, T, 2]"}
    (out_dir / f"voice_isolator_{args.mode}.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
    print(f"wrote {path} ({path.stat().st_size / 1e6:.0f} MB)")


if __name__ == "__main__":
    main()
