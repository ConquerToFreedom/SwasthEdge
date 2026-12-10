"""Train the SwasthEdge normal-only autoencoder (pipeline steps 1–4).

Usage:
    python ml/scripts/train_autoencoder.py

The input is assumed to be in acquisition order. One 10-row window is treated
as approximately 10 seconds, because the supplied timestamps omit seconds.
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path

os.environ.setdefault("TF_CPP_MIN_LOG_LEVEL", "2")
os.environ.setdefault("TF_NUM_INTRAOP_THREADS", "2")
os.environ.setdefault("TF_NUM_INTEROP_THREADS", "2")

import numpy as np
import pandas as pd
import tensorflow as tf


SIGNALS = ("temp_c", "voltage_v", "current_ma")
STATS = ("mean", "variance", "ewma", "cusum")
FEATURE_NAMES = tuple(f"{signal}_{stat}" for signal in SIGNALS for stat in STATS)
WINDOW = 10
ALPHA = 0.3
TRAIN_FRACTION = 0.8


def features_for_window(window: np.ndarray) -> np.ndarray:
    """Return 12 features from a 10x3 array in SIGNALS/STATS order.

    Variance is population variance (divide by 10). EWMA starts at the first
    sample and returns its value after sample 10. CUSUM is the largest absolute
    cumulative excursion from the *window's* mean: max_t |sum_{i<=t}(x_i-mean)|.
    Unlike the final sum around a window mean, this is not identically zero.
    """
    if window.shape != (WINDOW, len(SIGNALS)):
        raise ValueError(f"Expected {WINDOW}x{len(SIGNALS)} window")
    means = np.mean(window, axis=0)
    variances = np.var(window, axis=0, ddof=0)
    ewma = window[0].copy()
    for sample in window[1:]:
        ewma = ALPHA * sample + (1.0 - ALPHA) * ewma
    cusum = np.max(np.abs(np.cumsum(window - means, axis=0)), axis=0)
    return np.column_stack((means, variances, ewma, cusum)).reshape(-1)


def make_windows(data: np.ndarray) -> np.ndarray:
    if len(data) < WINDOW:
        raise ValueError(f"Need at least {WINDOW} rows")
    return np.stack(
        [features_for_window(data[i : i + WINDOW]) for i in range(len(data) - WINDOW + 1)]
    )


def build_model() -> tf.keras.Model:
    inputs = tf.keras.Input(shape=(len(FEATURE_NAMES),))
    x = tf.keras.layers.Dense(8, activation="relu")(inputs)
    x = tf.keras.layers.Dense(3, activation="relu")(x)
    x = tf.keras.layers.Dense(8, activation="relu")(x)
    outputs = tf.keras.layers.Dense(len(FEATURE_NAMES), activation="linear")(x)
    model = tf.keras.Model(inputs, outputs, name="swasth_edge_autoencoder")
    model.compile(optimizer=tf.keras.optimizers.Adam(), loss="mse")
    return model


def run_pipeline(csv_path: Path, output_dir: Path, model_path: Path,
                 epochs: int = 500, seed: int = 42) -> dict:
    tf.keras.utils.set_random_seed(seed)
    output_dir.mkdir(parents=True, exist_ok=True)

    frame = pd.read_csv(csv_path)
    required = ("timestamp", *SIGNALS)
    missing = [name for name in required if name not in frame.columns]
    if missing:
        raise ValueError(f"Missing CSV columns: {missing}")
    if frame[list(SIGNALS)].isna().any().any():
        raise ValueError("Signal columns contain missing values")
    samples = frame[list(SIGNALS)].to_numpy(dtype=np.float64)
    if not np.isfinite(samples).all():
        raise ValueError("Signal columns contain nonfinite values")

    # Split raw rows first. Train and validation windows cannot share samples.
    split_row = int(len(samples) * TRAIN_FRACTION)
    train_features = make_windows(samples[:split_row])
    val_features = make_windows(samples[split_row:])

    # Fit the scaler on normal *training* windows only; validation is held out.
    mean = train_features.mean(axis=0)
    std = train_features.std(axis=0, ddof=0)
    if np.any(std <= 0):
        raise ValueError("At least one feature has zero training standard deviation")
    train_norm = ((train_features - mean) / std).astype(np.float32)
    val_norm = ((val_features - mean) / std).astype(np.float32)

    model = build_model()
    history = model.fit(
        train_norm,
        train_norm,
        epochs=epochs,
        batch_size=32,
        shuffle=False,
        verbose=0,
        callbacks=[
            tf.keras.callbacks.EarlyStopping(
                monitor="loss", patience=20, min_delta=1e-5, restore_best_weights=True
            )
        ],
    )
    reconstructed = model.predict(val_norm, verbose=0)
    val_mse = np.mean(np.square(val_norm - reconstructed), axis=1, dtype=np.float64)
    threshold = float(np.percentile(val_mse, 99))

    model_path.parent.mkdir(parents=True, exist_ok=True)
    model.save(model_path)
    scaler = {
        "feature_names": FEATURE_NAMES,
        "means": mean.tolist(),
        "standard_deviations": std.tolist(),
        "normalization": "(feature - mean) / standard_deviation",
        "fitted_on": "chronological training portion of normal_board.csv only",
        "window_rows": WINDOW,
        "ewma_alpha": ALPHA,
        "variance_ddof": 0,
        "cusum_definition": "max_t(abs(sum_{i=1..t}(x_i - window_mean)))",
    }
    (output_dir / "scaler.json").write_text(json.dumps(scaler, indent=2) + "\n")
    pd.DataFrame({"feature": FEATURE_NAMES, "mean": mean, "standard_deviation": std}).to_csv(
        output_dir / "scaler.csv", index=False, float_format="%.17g"
    )
    pd.DataFrame(history.history).to_csv(output_dir / "training_history.csv", index=False)
    pd.DataFrame({
        "validation_window_index": np.arange(len(val_mse)),
        "last_source_row_index": split_row + np.arange(WINDOW - 1, WINDOW - 1 + len(val_mse)),
        "mse": val_mse,
        "above_threshold": val_mse > threshold,
    }).to_csv(output_dir / "validation_mse.csv", index=False)
    metrics = {
        "source_csv": csv_path.name,
        "source_rows": len(samples),
        "train_rows": split_row,
        "validation_rows": len(samples) - split_row,
        "train_windows": len(train_features),
        "validation_windows": len(val_features),
        "split": "chronological raw-row 80/20, then independent stride-1 windows",
        "seed": seed,
        "epochs_requested": epochs,
        "epochs_run": len(history.history["loss"]),
        "best_epoch": int(np.argmin(history.history["loss"]) + 1),
        "best_training_loss": float(np.min(history.history["loss"])),
        "validation_mse_median": float(np.median(val_mse)),
        "validation_mse_99th_percentile": threshold,
        "anomaly_threshold": threshold,
        "validation_windows_above_threshold": int(np.sum(val_mse > threshold)),
        "tensorflow_version": tf.__version__,
    }
    (output_dir / "training_metrics.json").write_text(json.dumps(metrics, indent=2) + "\n")
    return metrics


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    root = Path(__file__).resolve().parent.parent
    parser.add_argument("--csv", type=Path, default=root / "data" / "normal_board.csv")
    parser.add_argument("--out", type=Path, default=root / "results")
    parser.add_argument("--model-out", type=Path, default=root / "models" / "model.keras")
    parser.add_argument("--epochs", type=int, default=500)
    parser.add_argument("--seed", type=int, default=42)
    args = parser.parse_args()
    print(json.dumps(run_pipeline(args.csv, args.out, args.model_out,
                                  args.epochs, args.seed), indent=2))


if __name__ == "__main__":
    main()
