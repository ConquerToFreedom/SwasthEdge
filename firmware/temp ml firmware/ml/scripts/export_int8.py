"""Export the trained 12-feature autoencoder to fully-int8 TFLite.

Representative windows come only from the original healthy training rows and
the new five-minute healthy session. The latter also calibrates the int8 MSE
threshold. Fault recordings are used only for testing the export.
"""

import json
import os
from pathlib import Path

os.environ.setdefault("TF_CPP_MIN_LOG_LEVEL", "2")

import numpy as np
import pandas as pd
import tensorflow as tf

from train_autoencoder import FEATURE_NAMES, SIGNALS, WINDOW, make_windows


ROOT = Path(__file__).resolve().parent.parent
DATA = ROOT / "data"
OUT = ROOT / "results"
OUT.mkdir(exist_ok=True)
source = pd.read_csv(DATA / "normal_board.csv")
metrics = json.loads((ROOT / "results" / "training_metrics.json").read_text())
scaler = json.loads((ROOT / "results" / "scaler.json").read_text())
mean = np.asarray(scaler["means"])
std = np.asarray(scaler["standard_deviations"])
assert tuple(scaler["feature_names"]) == FEATURE_NAMES
model = tf.keras.models.load_model(ROOT / "models" / "model.keras")

train_rows = metrics["train_rows"]
train_features = make_windows(source.loc[: train_rows - 1, list(SIGNALS)].to_numpy(np.float64))
train_normalized = ((train_features - mean) / std).astype(np.float32)
new_clean = pd.read_csv(DATA / "normal_same_setup_5min_clean.csv")
clean_features = make_windows(new_clean[list(SIGNALS)].to_numpy(np.float64))
clean_normalized = ((clean_features - mean) / std).astype(np.float32)
train_rep_indices = np.linspace(0, len(train_normalized) - 1, 256, dtype=int)
clean_rep_indices = np.linspace(0, len(clean_normalized) - 1, 256, dtype=int)
representatives = np.concatenate(
    [train_normalized[train_rep_indices], clean_normalized[clean_rep_indices]], axis=0
)


def representative_data():
    for sample in representatives:
        yield [sample.reshape(1, -1)]


converter = tf.lite.TFLiteConverter.from_keras_model(model)
converter.optimizations = [tf.lite.Optimize.DEFAULT]
converter.representative_dataset = representative_data
converter.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
converter.inference_input_type = tf.int8
converter.inference_output_type = tf.int8
tflite = converter.convert()
(ROOT / "models" / "swasth_edge_autoencoder_int8.tflite").write_bytes(tflite)

interpreter = tf.lite.Interpreter(model_content=tflite, num_threads=1)
interpreter.allocate_tensors()
input_info = interpreter.get_input_details()[0]
output_info = interpreter.get_output_details()[0]
if tuple(input_info["shape"]) != (1, len(FEATURE_NAMES)) or input_info["dtype"] != np.int8:
    raise ValueError(f"Unexpected model input: {input_info}")
if tuple(output_info["shape"]) != (1, len(FEATURE_NAMES)) or output_info["dtype"] != np.int8:
    raise ValueError(f"Unexpected model output: {output_info}")
input_scale, input_zero = input_info["quantization"]
output_scale, output_zero = output_info["quantization"]
ops = [item["op_name"] for item in interpreter._get_ops_details()]


def score_file(path: Path, name: str, start_row: int = 0) -> dict:
    frame = pd.read_csv(path)
    signals = frame[list(SIGNALS)].to_numpy(np.float64)
    rows = []
    for i in range(start_row, len(frame) - WINDOW + 1):
        window = signals[i : i + WINDOW]
        if not np.isfinite(window).all():
            rows.append((i + WINDOW - 1, False, np.nan, 0))
            continue
        features = make_windows(window)[0]
        x = ((features - mean) / std).astype(np.float32)
        unbounded = np.rint(x / input_scale + input_zero)
        clipped = int(np.count_nonzero((unbounded < -128) | (unbounded > 127)))
        q = np.clip(unbounded, -128, 127).astype(np.int8).reshape(1, -1)
        interpreter.set_tensor(input_info["index"], q)
        interpreter.invoke()
        out = interpreter.get_tensor(output_info["index"])[0]
        x_hat = (out.astype(np.float32) - output_zero) * output_scale
        mse = float(np.mean(np.square(x - x_hat), dtype=np.float64))
        rows.append((i + WINDOW - 1, True, mse, clipped))
    table = pd.DataFrame(rows, columns=["end_row", "complete_window", "int8_mse", "clipped_input_features"])
    if "uptime_ms" in frame:
        table.insert(1, "end_uptime_s", frame.uptime_ms.iloc[table.end_row].to_numpy() / 1000)
    table.to_csv(OUT / f"{name}_int8_scores.csv", index=False, float_format="%.17g")
    valid = table[table.complete_window]
    return {
        "file": path.name,
        "rows": len(frame),
        "complete_windows": len(valid),
        "unscorable_windows": len(table) - len(valid),
        "median_mse": float(valid.int8_mse.median()) if len(valid) else None,
        "max_mse": float(valid.int8_mse.max()) if len(valid) else None,
        "windows_with_input_clipping": int((valid.clipped_input_features > 0).sum()),
    }


files = {
    "normal_validation": (DATA / "normal_board.csv", train_rows),
    "new_clean": (DATA / "normal_same_setup_5min_clean.csv", 0),
    "fault_load": (DATA / "fault_load.csv", 0),
    "fault_disconnect": (DATA / "fault_disconnect.csv", 0),
    "fault_bus_loss": (DATA / "fault_bus_loss_during_pot_adjustment.csv", 0),
    "fault_self_heating_pot": (DATA / "fault_self_heating_pot_clean.csv", 0),
    "fault_self_heating": (DATA / "fault_self_heating_clean.csv", 0),
}
dataset_summary = [score_file(path, name, start) for name, (path, start) in files.items()]
clean_scores = pd.read_csv(OUT / "new_clean_int8_scores.csv")
threshold = float(np.percentile(clean_scores.loc[clean_scores.complete_window, "int8_mse"], 99))
for name in files:
    table = pd.read_csv(OUT / f"{name}_int8_scores.csv")
    flag = table.int8_mse > threshold
    table["above_int8_threshold"] = flag.fillna(False)
    table["two_consecutive_alarms"] = flag.fillna(False) & flag.fillna(False).shift(fill_value=False)
    table.to_csv(OUT / f"{name}_int8_scores.csv", index=False, float_format="%.17g")
    item = next(s for s in dataset_summary if s["file"] == files[name][0].name)
    item["windows_above_int8_threshold"] = int(table.above_int8_threshold.sum())
    item["two_consecutive_alarm_windows"] = int(table.two_consecutive_alarms.sum())

metadata = {
    "model_bytes": len(tflite),
    "features": FEATURE_NAMES,
    "architecture": "12-8-3-8-12 dense autoencoder",
    "representative_original_training_windows": len(train_rep_indices),
    "representative_new_clean_windows": len(clean_rep_indices),
    "input_dtype": str(input_info["dtype"]),
    "input_shape": input_info["shape"].tolist(),
    "input_scale": float(input_scale),
    "input_zero_point": int(input_zero),
    "output_dtype": str(output_info["dtype"]),
    "output_shape": output_info["shape"].tolist(),
    "output_scale": float(output_scale),
    "output_zero_point": int(output_zero),
    "ops": ops,
    "int8_threshold_from_new_clean_99th_percentile": threshold,
    "score_definition": "mean((unclipped_normalized_feature - dequantized_reconstruction)^2) across 12 features",
    "datasets": dataset_summary,
    "tensorflow_version": tf.__version__,
}
(OUT / "export_metadata.json").write_text(json.dumps(metadata, indent=2) + "\n")
print(json.dumps(metadata, indent=2))
