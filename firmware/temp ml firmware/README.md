# Temporary TinyML firmware package

This folder keeps the tested STM32 TinyML work together on `main` without
replacing the current firmware project. It was assembled from the tested
`temp-ml_firmware` branch.

- `App/model.h`, `App/model_inference.cc`, and `App/model_inference.h` contain
  the INT8 model, feature extraction, and fault checks.
- `Core/Src/main.c` and `Makefile` are the corresponding firmware integration.
- `ml/` contains the source data, trained model, TFLite export, Python scripts,
  calibration values, score files, and the detailed validation report.

The package is a source snapshot. The parent `firmware/Makefile` on `main` does
not build files from this subfolder automatically. See [ml/README.md](ml/README.md)
for reproduction steps, validation counts, and the integration boundary.
