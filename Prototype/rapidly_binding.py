"""
Thin ctypes binding over the Rapidly SDK C API (include/RapidlyEngine.h, v1.2.0).

Only functions declared in the public header are used. The binding loads the
engine binary and the model files straight from ThirdParty/rapidly-sdk, so the
prototype does not depend on the PyPI wheel layout.

The C API returns ONE mixed output stream per processor: the sum of the model's
output busses weighted by RAPIDLY_PARAM_BUS_GAINS + busIndex. There is no call
that returns several busses at once, so a stem is obtained by running a
processor with that bus at gain 1 and the others at gain 0.
"""
from __future__ import annotations

import ctypes
import os
import platform
from dataclasses import dataclass
from pathlib import Path

import numpy as np

SDK_ROOT = Path(os.environ.get(
    "RAPIDLY_SDK_ROOT",
    Path(__file__).resolve().parent.parent / "ThirdParty" / "rapidly-sdk"))
MODELS_DIR = SDK_ROOT / "models"

PARAM_MAXATTENUATION = 0x0001
PARAM_SENSITIVITY = 0x0002
PARAM_MASKEXTRAPOLATION = 0x0003
PARAM_BUS_GAINS = 0x0100
PARAM_BUS_SENSITIVITIES = 0x0200


class _ProcessorInfo(ctypes.Structure):
    _fields_ = [
        ("sampleRate", ctypes.c_double),
        ("numOfModelChannels", ctypes.c_int32),
        ("latencyInSamples", ctypes.c_int32),
        ("blockSize", ctypes.c_int32),
        ("hopSize", ctypes.c_int32),
    ]


@dataclass(frozen=True)
class ProcessorInfo:
    model_sample_rate: float
    model_channels: int
    latency_samples: int
    block_size: int
    hop_size: int


def engine_binary_path() -> Path:
    system = platform.system()
    machine = platform.machine().lower()
    if system == "Windows":
        sub = "windows-x86" if platform.architecture()[0] == "32bit" else "windows-x64"
        return SDK_ROOT / "bin" / sub / "RapidlyEngine.dll"
    if system == "Darwin":
        return SDK_ROOT / "bin" / "macos" / "libRapidlyEngine.dylib"  # universal
    if system == "Linux":
        sub = "linux-arm64" if machine in ("aarch64", "arm64") else "linux-x64"
        return SDK_ROOT / "bin" / sub / "libRapidlyEngine.so"
    raise RuntimeError(f"Unsupported platform: {system}/{machine}")


def _load() -> ctypes.CDLL:
    path = engine_binary_path()
    if not path.exists():
        raise FileNotFoundError(f"Rapidly engine binary not found: {path}")
    lib = ctypes.cdll.LoadLibrary(str(path))
    vp, i32, f32 = ctypes.c_void_p, ctypes.c_int32, ctypes.c_float
    fptr = ctypes.POINTER(ctypes.c_float)
    sig = {
        "rapidlyAddLicense": ([ctypes.c_char_p], ctypes.c_bool),
        "rapidlyCreateProcessor": ([ctypes.c_char_p, i32, ctypes.c_double], vp),
        "rapidlyDeleteProcessor": ([vp], None),
        "rapidlyAddAudioInterleaved": ([vp, fptr, i32], None),
        "rapidlyGetNumOfPendingSamples": ([vp], i32),
        "rapidlyGetAudioInterleaved": ([vp, fptr, i32], ctypes.c_bool),
        "rapidlyResetProcessorState": ([vp], None),
        "rapidlyGetProcessorInfo": ([vp, ctypes.POINTER(_ProcessorInfo)], None),
        "rapidlyGetParameterValue": ([vp, i32], f32),
        "rapidlySetParameterValue": ([vp, i32, f32], None),
        "rapidlyGetNumOfOutputBusses": ([vp], i32),
        "rapidlyGetOutputBusName": ([vp, i32, ctypes.c_char_p, i32], None),
        "rapidlyGetParameterRange": ([vp, i32, fptr, fptr], None),
        "rapidlyGetVectorArithmeticWrapperName": ([ctypes.c_char_p, i32], None),
    }
    for name, (argtypes, restype) in sig.items():
        fn = getattr(lib, name)
        fn.argtypes, fn.restype = argtypes, restype
    return lib


_lib: ctypes.CDLL | None = None


def lib() -> ctypes.CDLL:
    global _lib
    if _lib is None:
        _lib = _load()
    return _lib


def add_license(key: str) -> bool:
    """Registers a key issued by Rapidly. Must be called before creating processors."""
    return bool(lib().rapidlyAddLicense(key.encode()))


def add_license_from_env() -> str:
    """Official licence path only: key from RAPIDLY_LICENSE_KEY or a key file.

    Returns a short status string for reports. Never prints the key.
    """
    key = os.environ.get("RAPIDLY_LICENSE_KEY", "").strip()
    key_file = os.environ.get("RAPIDLY_LICENSE_FILE", "").strip()
    if not key and key_file and Path(key_file).exists():
        key = Path(key_file).read_text(encoding="utf-8").strip()
    if not key:
        return "none (watermarked demo mode)"
    ok = add_license(key)
    kind = key[:3]
    return f"{kind}… accepted" if ok else f"{kind}… REJECTED (watermarked demo mode)"


def vector_library() -> str:
    buf = ctypes.create_string_buffer(256)
    lib().rapidlyGetVectorArithmeticWrapperName(buf, 256)
    return buf.value.decode("utf-8", "replace")


def list_models() -> list[Path]:
    return sorted(MODELS_DIR.glob("*.rapidly"))


class Processor:
    """One Rapidly processor. Single-threaded use, as required by the SDK."""

    def __init__(self, model_path: str | Path, channels: int, sample_rate: float):
        model_path = Path(model_path)
        if not model_path.exists():
            model_path = MODELS_DIR / model_path.name
        self._lib = lib()
        self.channels = int(channels)
        self.sample_rate = float(sample_rate)
        self.handle = self._lib.rapidlyCreateProcessor(
            str(model_path).encode(), self.channels, self.sample_rate)
        if not self.handle:
            raise RuntimeError(f"Unable to load Rapidly model file: {model_path}")
        self.model_path = model_path
        self.frames_pushed = 0
        self.frames_pulled = 0
        self.max_holdback = 0          # worst (pushed - pulled) seen after a push
        self.first_output_after = None  # frames pushed before the first release

    def close(self) -> None:
        if getattr(self, "handle", None):
            self._lib.rapidlyDeleteProcessor(self.handle)
            self.handle = None

    __del__ = close

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    # -- info ---------------------------------------------------------------
    def info(self) -> ProcessorInfo:
        raw = _ProcessorInfo()
        self._lib.rapidlyGetProcessorInfo(self.handle, ctypes.byref(raw))
        return ProcessorInfo(raw.sampleRate, raw.numOfModelChannels,
                             raw.latencyInSamples, raw.blockSize, raw.hopSize)

    def bus_names(self) -> list[str]:
        names = []
        for i in range(self._lib.rapidlyGetNumOfOutputBusses(self.handle)):
            buf = ctypes.create_string_buffer(256)
            self._lib.rapidlyGetOutputBusName(self.handle, i, buf, 256)
            names.append(buf.value.decode("utf-8", "replace"))
        return names

    # -- parameters ---------------------------------------------------------
    def get_param(self, index: int) -> float:
        return float(self._lib.rapidlyGetParameterValue(self.handle, index))

    def set_param(self, index: int, value: float) -> None:
        self._lib.rapidlySetParameterValue(self.handle, index, float(value))

    def param_range(self, index: int) -> tuple[float, float]:
        lo, hi = ctypes.c_float(), ctypes.c_float()
        self._lib.rapidlyGetParameterRange(self.handle, index, ctypes.byref(lo), ctypes.byref(hi))
        return lo.value, hi.value

    def set_bus_gains(self, gains: list[float]) -> None:
        for i, g in enumerate(gains):
            self.set_param(PARAM_BUS_GAINS + i, g)

    def solo_bus(self, bus_index: int) -> None:
        n = self._lib.rapidlyGetNumOfOutputBusses(self.handle)
        self.set_bus_gains([1.0 if i == bus_index else 0.0 for i in range(n)])

    def reset(self) -> None:
        self._lib.rapidlyResetProcessorState(self.handle)

    # -- audio --------------------------------------------------------------
    def push(self, block: np.ndarray) -> np.ndarray:
        """Feeds [frames, channels] float32 and returns whatever output is ready.

        Output length differs from input length (latency + hop-sized release),
        so the pending count is read before every pull, as the SDK requires.
        """
        block = np.ascontiguousarray(block, dtype=np.float32)
        if block.ndim != 2 or block.shape[1] != self.channels:
            raise ValueError("block must be [frames, channels]")
        self._lib.rapidlyAddAudioInterleaved(
            self.handle, block.ctypes.data_as(ctypes.POINTER(ctypes.c_float)), block.shape[0])
        pending = self._lib.rapidlyGetNumOfPendingSamples(self.handle)
        self.frames_pushed += block.shape[0]
        self.frames_pulled += max(pending, 0)
        self.max_holdback = max(self.max_holdback, self.frames_pushed - self.frames_pulled)
        if pending > 0 and self.first_output_after is None:
            self.first_output_after = self.frames_pushed
        if pending <= 0:
            return np.zeros((0, self.channels), dtype=np.float32)
        out = np.empty((pending, self.channels), dtype=np.float32)
        ok = self._lib.rapidlyGetAudioInterleaved(
            self.handle, out.ctypes.data_as(ctypes.POINTER(ctypes.c_float)), pending)
        if not ok:
            raise RuntimeError("rapidlyGetAudioInterleaved failed")
        return out

    def process_stream(self, audio: np.ndarray, block_size: int = 4096) -> np.ndarray:
        """Runs a whole [frames, channels] signal through the processor.

        Returns exactly len(audio) frames, in the order the engine released them.
        Measured on SDK 1.2.0: the released stream is already aligned with the
        input (output frame 0 corresponds to input frame 0); the latency shows up
        only as frames held back in real time (see max_holdback). Silence is fed
        at the end to flush the tail, as the SDK documents.
        """
        total = audio.shape[0]
        chunks, got = [], 0
        for start in range(0, total, block_size):
            out = self.push(audio[start:start + block_size])
            chunks.append(out)
            got += out.shape[0]
        silence = np.zeros((block_size, self.channels), dtype=np.float32)
        guard = 0
        while got < total:
            out = self.push(silence)
            chunks.append(out)
            got += out.shape[0]
            guard += 1
            if guard > 10_000:
                raise RuntimeError("engine did not release the expected amount of audio")
        return np.concatenate(chunks, axis=0)[:total]
