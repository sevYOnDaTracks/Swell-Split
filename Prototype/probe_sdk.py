"""Queries every shipped model through the real engine and prints what it reports."""
import json
import sys

import rapidly_binding as rb


def main() -> None:
    sr = float(sys.argv[1]) if len(sys.argv) > 1 else 48000.0
    rows = []
    print("engine binary :", rb.engine_binary_path())
    print("vector library:", rb.vector_library())
    print("licence       :", rb.add_license_from_env())
    for model in rb.list_models():
        with rb.Processor(model, 1, sr) as p:
            info = p.info()
            busses = p.bus_names()
            row = {
                "model": model.name,
                "size_kb": round(model.stat().st_size / 1024),
                "host_sr": sr,
                "model_sr": info.model_sample_rate,
                "model_channels": info.model_channels,
                "latency_samples": info.latency_samples,
                "latency_ms": round(1000 * info.latency_samples / sr, 2),
                "block": info.block_size,
                "hop": info.hop_size,
                "busses": busses,
                "default_bus_gains": [round(p.get_param(rb.PARAM_BUS_GAINS + i), 4) for i in range(len(busses))],
                "default_bus_sens": [round(p.get_param(rb.PARAM_BUS_SENSITIVITIES + i), 4) for i in range(len(busses))],
                "max_atten": p.get_param(rb.PARAM_MAXATTENUATION),
                "max_atten_range": p.param_range(rb.PARAM_MAXATTENUATION),
                "sensitivity": p.get_param(rb.PARAM_SENSITIVITY),
                "mask_extrap": p.get_param(rb.PARAM_MASKEXTRAPOLATION),
                "bus_gain_range": p.param_range(rb.PARAM_BUS_GAINS),
            }
            rows.append(row)
            print(json.dumps(row))


if __name__ == "__main__":
    main()
