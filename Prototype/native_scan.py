"""
Replaces the isolator's Python selective scan by the C kernel
(Engine/native/swell_scan.c). Same maths; the package's own function stays the
reference. Call install() once before running the model on CPU.
"""
from __future__ import annotations

import ctypes
import os
from pathlib import Path

import torch

_DLL = Path(__file__).resolve().parent.parent / "Engine" / "native" / "swell_scan.dll"
_lib = None
_original = None


def _load():
    global _lib
    if _lib is None:
        _lib = ctypes.CDLL(os.fspath(_DLL))
        fp = ctypes.c_void_p
        _lib.swell_selective_scan.argtypes = [fp] * 9 + [ctypes.c_int] * 5
        _lib.swell_selective_scan.restype = None
    return _lib


def selective_scan(u, delta, a, b, c, d, z=None, state=None):
    if u.device.type != "cpu":
        return _original(u, delta, a, b, c, d, z, state)
    lib = _load()
    u, delta, b, c = (t.float().contiguous() for t in (u, delta, b, c))
    a, d = a.float().contiguous(), d.float().contiguous()
    zc = None if z is None else z.float().contiguous()
    batch, frames, channels = u.shape
    states = a.shape[-1]
    y = torch.empty_like(u)
    h = (torch.empty(batch, channels, states) if state is None
         else state.float().contiguous().clone())
    if batch * frames * channels:
        lib.swell_selective_scan(y.data_ptr(), h.data_ptr(), u.data_ptr(), delta.data_ptr(), a.data_ptr(),
                                 b.data_ptr(), c.data_ptr(), d.data_ptr(),
                                 None if zc is None else zc.data_ptr(),
                                 batch, frames, channels, states, int(state is not None))
    elif state is None:
        h.zero_()
    return y, h


def install() -> None:
    global _original
    from inworld.voice_isolation import scan
    if _original is None:
        _original = scan.selective_scan
        scan.selective_scan = selective_scan


def uninstall() -> None:
    global _original
    from inworld.voice_isolation import scan
    if _original is not None:
        scan.selective_scan = _original
        _original = None
