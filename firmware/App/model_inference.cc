#include "model_inference.h"

#include <cmath>
#include <cstdint>

#include "model.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"

namespace {

struct Sample {
    float temp_c;
    float voltage_v;
    float current_ma;
};

alignas(16) uint8_t tensor_arena[TENSOR_ARENA_SIZE_BYTES];
Sample samples[SWASTH_ML_WINDOW_SAMPLES] = {};
float baseline_samples[SWASTH_ML_WINDOW_SAMPLES] = {};
uint8_t sample_count = 0;
uint8_t next_sample = 0;
uint8_t baseline_count = 0;
uint8_t anomaly_streak = 0;
bool baseline_ready = false;
float baseline_temp_c = 0.0f;
bool initialized = false;
tflite::micro::MicroInterpreter* interpreter = nullptr;
TfLiteTensor* input_tensor = nullptr;
TfLiteTensor* output_tensor = nullptr;

float median_of_ten(const float* input) {
    float copy[SWASTH_ML_WINDOW_SAMPLES];
    for (int i = 0; i < SWASTH_ML_WINDOW_SAMPLES; ++i) copy[i] = input[i];
    for (int i = 1; i < SWASTH_ML_WINDOW_SAMPLES; ++i) {
        float value = copy[i];
        int j = i - 1;
        while (j >= 0 && copy[j] > value) {
            copy[j + 1] = copy[j];
            --j;
        }
        copy[j + 1] = value;
    }
    return 0.5f * (copy[4] + copy[5]);
}

void compute_features(double* features) {
    for (int channel = 0; channel < 3; ++channel) {
        double values[SWASTH_ML_WINDOW_SAMPLES];
        double sum = 0.0;
        for (int i = 0; i < SWASTH_ML_WINDOW_SAMPLES; ++i) {
            const Sample& sample = samples[(next_sample + i) % SWASTH_ML_WINDOW_SAMPLES];
            values[i] = channel == 0 ? sample.temp_c
                       : channel == 1 ? sample.voltage_v : sample.current_ma;
            sum += values[i];
        }
        const double mean = sum / SWASTH_ML_WINDOW_SAMPLES;
        double variance_sum = 0.0;
        double ewma = values[0];
        double cumulative = 0.0;
        double max_abs_cusum = 0.0;
        for (int i = 0; i < SWASTH_ML_WINDOW_SAMPLES; ++i) {
            const double delta = values[i] - mean;
            variance_sum += delta * delta;
            if (i > 0) ewma = 0.3 * values[i] + 0.7 * ewma;
            cumulative += delta;
            if (std::fabs(cumulative) > max_abs_cusum)
                max_abs_cusum = std::fabs(cumulative);
        }
        const int base = channel * 4;
        features[base] = mean;
        features[base + 1] = variance_sum / SWASTH_ML_WINDOW_SAMPLES;
        features[base + 2] = ewma;
        features[base + 3] = max_abs_cusum;
    }
}

}  // namespace

extern "C" uint8_t swasth_ml_init(void) {
    if (initialized) return 1;
    const tflite::Model* model = tflite::GetModel(g_autoencoder_model_data);
    if (model == nullptr || model->version() != TFLITE_SCHEMA_VERSION) return 0;

    static tflite::micro::MicroMutableOpResolver<1> resolver;
    if (resolver.AddFullyConnected() != kTfLiteOk) return 0;
    static tflite::micro::MicroInterpreter static_interpreter(
        model, resolver, tensor_arena, sizeof(tensor_arena));
    if (static_interpreter.AllocateTensors() != kTfLiteOk) return 0;
    TfLiteTensor* in = static_interpreter.input(0);
    TfLiteTensor* out = static_interpreter.output(0);
    if (in == nullptr || out == nullptr ||
        in->type != kTfLiteInt8 || out->type != kTfLiteInt8 ||
        in->bytes != SWASTH_ML_FEATURE_COUNT ||
        out->bytes != SWASTH_ML_FEATURE_COUNT) return 0;
    interpreter = &static_interpreter;
    input_tensor = in;
    output_tensor = out;
    initialized = true;
    return 1;
}

extern "C" SwasthMlResult swasth_ml_update(float temp_c, float humidity_pct,
                                              float voltage_v, float current_ma,
                                              uint8_t temp_valid,
                                              uint8_t humidity_valid,
                                              uint8_t power_valid) {
    SwasthMlResult result = {};
    result.model_ready = initialized ? 1u : 0u;
    temp_valid = temp_valid && std::isfinite(temp_c);
    humidity_valid = humidity_valid && std::isfinite(humidity_pct);
    power_valid = power_valid && std::isfinite(voltage_v) && std::isfinite(current_ma);

    if (!temp_valid || !humidity_valid)
        result.fault_flags |= SWASTH_FAULT_TEMP_HUMIDITY_MISSING;
    if (!power_valid) result.fault_flags |= SWASTH_FAULT_POWER_SENSOR_MISSING;
    if ((!temp_valid || !humidity_valid) && !power_valid)
        result.fault_flags |= SWASTH_FAULT_ALL_READINGS_MISSING;

    if (power_valid && current_ma > 10.0f && voltage_v < 3.47f)
        result.fault_flags |= SWASTH_FAULT_LOAD_SPIKE;
    if (baseline_ready) {
        result.baseline_temp_c = baseline_temp_c;
        if (temp_valid && temp_c > baseline_temp_c + 0.15f)
            result.fault_flags |= SWASTH_FAULT_HEATING_ABOVE_BASE;
    }

    if (!temp_valid || !humidity_valid || !power_valid) {
        sample_count = 0;
        next_sample = 0;
        anomaly_streak = 0;
        if (!baseline_ready) baseline_count = 0;
        return result;
    }

    if (!baseline_ready) {
        if (current_ma > 8.0f || (result.fault_flags & SWASTH_FAULT_LOAD_SPIKE)) {
            baseline_count = 0;
        } else {
            baseline_samples[baseline_count++] = temp_c;
            if (baseline_count == SWASTH_ML_WINDOW_SAMPLES) {
                baseline_temp_c = median_of_ten(baseline_samples);
                baseline_ready = true;
                result.baseline_temp_c = baseline_temp_c;
            }
        }
    }

    samples[next_sample] = {temp_c, voltage_v, current_ma};
    next_sample = (next_sample + 1) % SWASTH_ML_WINDOW_SAMPLES;
    if (sample_count < SWASTH_ML_WINDOW_SAMPLES) ++sample_count;
    if (sample_count < SWASTH_ML_WINDOW_SAMPLES || !initialized) return result;

    double features[SWASTH_ML_FEATURE_COUNT];
    compute_features(features);
    float normalized[SWASTH_ML_FEATURE_COUNT];
    for (int i = 0; i < SWASTH_ML_FEATURE_COUNT; ++i) {
        normalized[i] = static_cast<float>(
            (features[i] - SWASTH_FEATURE_MEAN[i]) / SWASTH_FEATURE_STD[i]);
        const double scaled = std::nearbyint(
            static_cast<double>(normalized[i]) / INPUT_SCALE + INPUT_ZERO_POINT);
        int quantized;
        if (scaled < -128.0) {
            quantized = -128;
            result.input_clipped = 1;
        } else if (scaled > 127.0) {
            quantized = 127;
            result.input_clipped = 1;
        } else {
            quantized = static_cast<int>(scaled);
        }
        input_tensor->data.int8[i] = static_cast<int8_t>(quantized);
    }
    if (interpreter->Invoke() != kTfLiteOk) return result;

    double total_sq_error = 0.0;
    for (int i = 0; i < SWASTH_ML_FEATURE_COUNT; ++i) {
        const float reconstructed =
            (static_cast<int>(output_tensor->data.int8[i]) - OUTPUT_ZERO_POINT)
            * OUTPUT_SCALE;
        const float difference = normalized[i] - reconstructed;
        total_sq_error += static_cast<double>(difference) * difference;
    }
    result.anomaly_mse = static_cast<float>(total_sq_error / SWASTH_ML_FEATURE_COUNT);
    result.window_ready = 1;
    result.anomaly_candidate = result.anomaly_mse > ANOMALY_MSE_THRESHOLD ? 1u : 0u;
    anomaly_streak = result.anomaly_candidate
                         ? (anomaly_streak < 2 ? anomaly_streak + 1 : 2)
                         : 0;
    result.anomaly = anomaly_streak >= 2 ? 1u : 0u;
    return result;
}

extern "C" size_t swasth_ml_arena_used_bytes(void) {
    return initialized ? interpreter->arena_used_bytes() : 0u;
}
