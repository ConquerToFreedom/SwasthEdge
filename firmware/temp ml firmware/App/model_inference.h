#ifndef SWASTH_EDGE_MODEL_INFERENCE_H_
#define SWASTH_EDGE_MODEL_INFERENCE_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Direct faults are separate from the autoencoder anomaly indication. */
#define SWASTH_FAULT_TEMP_HUMIDITY_MISSING 0x0001u
#define SWASTH_FAULT_POWER_SENSOR_MISSING  0x0002u
#define SWASTH_FAULT_ALL_READINGS_MISSING  0x0004u
#define SWASTH_FAULT_HEATING_ABOVE_BASE    0x0008u
#define SWASTH_FAULT_LOAD_SPIKE            0x0010u

typedef struct {
    float anomaly_mse;       /* Valid only when window_ready is set. */
    float baseline_temp_c;   /* Median of first ten fault-free samples. */
    uint16_t fault_flags;    /* Direct, individually testable fault bits. */
    uint8_t model_ready;     /* TFLM AllocateTensors succeeded. */
    uint8_t window_ready;    /* Ten consecutive complete samples received. */
    uint8_t anomaly;         /* Two consecutive windows exceeded threshold. */
    uint8_t anomaly_candidate; /* This window exceeded threshold. */
    uint8_t input_clipped;   /* A normalized feature saturated INT8. */
} SwasthMlResult;

/* Return 1 after model/schema/operator/arena checks, otherwise 0. */
uint8_t swasth_ml_init(void);

/* Call once per 1 Hz sensor sample. Missing readings are flagged immediately.
 * Temperature/current/voltage units are degC/mA/V, respectively. The reported
 * temperature includes the existing PC0 pot injection when it is valid.
 */
SwasthMlResult swasth_ml_update(float temp_c, float humidity_pct,
                                float voltage_v, float current_ma,
                                uint8_t temp_valid, uint8_t humidity_valid,
                                uint8_t power_valid);

/* Reports actual TFLM arena use on this target after initialization. */
size_t swasth_ml_arena_used_bytes(void);

#ifdef __cplusplus
}
#endif

#endif  /* SWASTH_EDGE_MODEL_INFERENCE_H_ */
