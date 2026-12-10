# SwasthEdge TinyML export and firmware check

This package contains the tested **1 Hz, 12-feature autoencoder** built from the breadboard
recordings. It is smaller than the future 10 Hz, 240-input Autoencoder + Random
Forest design in the supplied `Architecture.md`. The firmware uses the available 1 Hz sensor
stream; this package does not implement the architecture's Random Forest or
controller-health inputs.

## Files and reproduction

- `models/model.keras`: original normal-only Keras model.
- `models/swasth_edge_autoencoder_int8.tflite`: full INT8 export (4,144 bytes).
- `results/scaler.json`: 12 training-only means and standard deviations.
- `results/export_metadata.json`: quantization parameters and validation counts.
- `scripts/train_autoencoder.py`: source of the 10-row feature math and training.
- `scripts/export_int8.py`: normal-only representative calibration and fault-file
  scoring. It reproduced the checked-in TFLite SHA-256 hash with TensorFlow 2.21.0.
- `scripts/generate_model_header.py`: regenerates the package's `../App/model.h`.
- `results/*_int8_scores.csv` and `results/host_*.csv`: per-window scores from
  Python TFLite and the same C++ source used by firmware.

From the repository root with Python, NumPy, pandas, and TensorFlow installed:

```text
python "firmware/temp ml firmware/ml/scripts/export_int8.py"
python "firmware/temp ml firmware/ml/scripts/generate_model_header.py"
```

Training is optional because the trained model is included. To retrain it,
run `python "firmware/temp ml firmware/ml/scripts/train_autoencoder.py"` first. This trains on only the
chronological first 80% of `normal_board.csv`; its final 20% is held out.
Re-training can change the export, threshold, and all validation scores.

## What the firmware computes

Each 10 complete 1 Hz readings yield 12 features: for temperature, voltage,
and current, a mean, population variance, EWMA with alpha 0.3, and maximum
absolute prefix CUSUM around that window's mean. The firmware normalizes
those features using the saved training scaler. The INT8 autoencoder returns
a reconstruction; the mean squared error compares the **unclipped normalized**
features with the dequantized reconstruction. Its INT8 threshold is
**19.8414472**, the 99th percentile of 291 windows from the separate clean
five-minute recording. Fault recordings did not train or calibrate the model.
Two consecutive above-threshold windows confirm a model alarm. The raw
above-threshold state remains available as `ml_candidate` in serial output.
The new clean run's median MSE is 14.39, versus 0.42 on the held-out portion
of the original normal run. This large session shift is why the INT8 threshold
was recalibrated using the new healthy recording. Small future drifts may be
missed, and more healthy sessions are needed before claiming general accuracy.

Missing SHT31 temperature/humidity or INA226 voltage/current readings raise
direct fault flags immediately. A missing reading also clears the ML window;
ten complete readings are needed before model scoring resumes. Separate direct
checks flag temperature above the startup baseline by 0.15 C and a load spike
when current exceeds 10 mA while voltage is below 3.47 V. The baseline is the
median of the first ten consecutive valid readings with current at most 8 mA.
These direct thresholds are exploratory and require on-board validation. A
temperature fault already active at boot can contaminate the startup baseline.
Humidity is checked for disconnection but is not among the autoencoder's 12
features, so humidity drift is not covered by the learned model.

| Recording | Complete ML windows | Model candidates | Confirmed model alarms | Direct missing-reading rows | Direct heating rows | Direct load rows |
|---|---:|---:|---:|---:|---:|---:|
| New clean, 300 rows | 291 | 3 | 0 | 0 | 0 | 0 |
| Fault load, 193 rows | 184 | 118 | 111 | 0 | 0 | 55 |
| Fault disconnect, 157 rows | 46 | 0 | 0 | 66 | 0 | 0 |
| Bus loss during pot adjustment, 64 rows | 35 | 23 | 22 | 20 | 20 | 1 |
| Self heating with pot, 304 rows | 295 | 284 | 278 | 0 | 178 | 0 |
| Self heating, 305 rows | 196 | 196 | 185 | 10 | 175 | 0 |

These are window or row counts, not classification accuracy. The CSVs do not
mark exact fault start and stop times, and consecutive windows overlap. The
20-row bus outage and the SHT disconnect are recognized by missing-reading
rules; their blank fields are never filled with estimated values. A clipped
INT8 input is recorded separately. Extreme fault windows may clip, so their
MSE magnitude is less reliable than the direct fault flags.

## STM32 integration and memory

The packaged `../Core/Src/main.c` calls `swasth_ml_update()` once per sensor sample and
adds `ml_mse`, `ml_anomaly`, `ml_candidate`, `ml_fault_flags`, `ml_ready`,
`ml_input_clipped`, and `ml_arena_used_bytes` to the serial CSV. Model output is
diagnostic; it does not control the relay. The direct flags are bit values 1
(SHT reading absent), 2 (INA reading absent), 4 (both absent), 8 (temperature
above baseline), and 16 (load spike).

The final STM32F446RE ARM build links successfully with GNU Arm Embedded GCC
13.3.0: `text=78,372`, `data=480`, and `bss=8,440` bytes. The model is 4,144
bytes and the configured tensor arena is **4,096 bytes (4 KiB)**. On the desktop
TFLite Micro host build, `arena_used_bytes()` reports **1,712 bytes**. The exact
arena use and inference latency on STM32 require a run on the board; the serial
CSV reports target arena use so it can be checked. Stack and heap headroom are
also not measured by the linker's static-RAM figures.

The five packaged firmware files are a snapshot of the tested integration.
The existing `firmware/` project on `main` does not compile this subfolder
automatically. To build this version, copy the packaged `App/`, `Core/Src/main.c`,
and `Makefile` changes into the corresponding locations in the parent project,
then run `make -C firmware` with an ARM GNU toolchain. A successful link is a
size and compile check; board runtime remains unverified.
