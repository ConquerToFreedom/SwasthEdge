"""Generate the STM32 model.h from the verified int8 export metadata."""

import argparse
import json
from pathlib import Path

import numpy as np


ROOT = Path(__file__).resolve().parent.parent
EXPORT = ROOT / "results"


def c_float(value):
    # Nine significant digits round-trip a IEEE-754 float32 value.
    return f"{float(np.float32(value)):.9g}f"


def c_double(value):
    return f"{float(value):.17g}"


def generate(arena_bytes: int) -> str:
    scaler = json.loads((ROOT / "results" / "scaler.json").read_text())
    meta = json.loads((EXPORT / "export_metadata.json").read_text())
    model = (ROOT / "models" / "swasth_edge_autoencoder_int8.tflite").read_bytes()
    if len(model) != meta["model_bytes"] or len(scaler["means"]) != 12:
        raise ValueError("Model/scaler metadata mismatch")
    means = ",\n".join(f"  {c_double(v)}" for v in scaler["means"])
    stds = ",\n".join(f"  {c_double(v)}" for v in scaler["standard_deviations"])
    rows = ["  " + ", ".join(f"0x{v:02x}" for v in model[i:i+12]) + ","
            for i in range(0, len(model), 12)]
    return f'''/* Generated from normal-only SwasthEdge autoencoder. Do not hand-edit.
 * Features: temp, voltage, current; each mean, population variance,
 * EWMA(alpha=0.3), maximum absolute within-window CUSUM; 10 rows at 1 Hz.
 * Model: 12 -> 8 -> 3 -> 8 -> 12, full int8. Fault data were not training data.
 */
#ifndef SWASTH_EDGE_MODEL_H_
#define SWASTH_EDGE_MODEL_H_

#include <stdint.h>

#define SWASTH_ML_FEATURE_COUNT 12
#define SWASTH_ML_WINDOW_SAMPLES 10
#define SWASTH_ML_MODEL_BYTES {len(model)}
#define TENSOR_ARENA_SIZE_BYTES {arena_bytes}
#define ANOMALY_MSE_THRESHOLD {c_float(meta['int8_threshold_from_new_clean_99th_percentile'])}
#define INPUT_SCALE {c_float(meta['input_scale'])}
#define INPUT_ZERO_POINT {meta['input_zero_point']}
#define OUTPUT_SCALE {c_float(meta['output_scale'])}
#define OUTPUT_ZERO_POINT {meta['output_zero_point']}

/* Order: temp mean/var/EWMA/CUSUM, voltage, then current. */
static const double SWASTH_FEATURE_MEAN[SWASTH_ML_FEATURE_COUNT] = {{
{means}
}};
static const double SWASTH_FEATURE_STD[SWASTH_ML_FEATURE_COUNT] = {{
{stds}
}};

#if defined(__GNUC__) || defined(__clang__)
#define SWASTH_MODEL_ALIGN __attribute__((aligned(16)))
#else
#define SWASTH_MODEL_ALIGN
#endif
static const uint8_t g_autoencoder_model_data[SWASTH_ML_MODEL_BYTES]
    SWASTH_MODEL_ALIGN = {{
{chr(10).join(rows)}
}};

#endif  /* SWASTH_EDGE_MODEL_H_ */
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arena-bytes", type=int, default=4096)
    parser.add_argument("--out", type=Path, default=ROOT.parent / "App" / "model.h")
    args = parser.parse_args()
    if args.arena_bytes < 1024 or args.arena_bytes % 16:
        raise ValueError("Arena must be at least 1024 bytes and a multiple of 16")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(generate(args.arena_bytes), encoding="utf-8")


if __name__ == "__main__":
    main()
