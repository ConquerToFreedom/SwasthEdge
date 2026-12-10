/* Host-only parity and arena probe for the exact firmware inference source.
 * Usage: tinyml_host_probe.exe input.csv > scores.csv
 */
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "model_inference.h"

static std::vector<std::string> split_csv(const std::string& line) {
    std::vector<std::string> values;
    std::stringstream stream(line);
    std::string value;
    while (std::getline(stream, value, ',')) values.push_back(value);
    while (values.size() < 6) values.emplace_back();
    return values;
}

static float number_or_zero(const std::string& s) {
    return s.empty() ? 0.0f : std::strtof(s.c_str(), nullptr);
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: tinyml_host_probe input.csv\n";
        return 2;
    }
    if (!swasth_ml_init()) {
        std::cerr << "TFLM AllocateTensors/model verification failed\n";
        return 3;
    }
    std::cerr << "arena_used_bytes=" << swasth_ml_arena_used_bytes() << '\n';
    std::ifstream file(argv[1]);
    if (!file) return 4;
    std::string line;
    std::getline(file, line);  // Header.
    std::cout << "row,mse,anomaly,anomaly_candidate,fault_flags,window_ready,input_clipped\n";
    int row = 0;
    while (std::getline(file, line)) {
        const auto fields = split_csv(line);
        const bool temp_ok = !fields[1].empty();
        const bool humidity_ok = !fields[2].empty();
        const bool power_ok = !fields[3].empty() && !fields[4].empty();
        const auto result = swasth_ml_update(
            number_or_zero(fields[1]), number_or_zero(fields[2]),
            number_or_zero(fields[3]), number_or_zero(fields[4]),
            temp_ok, humidity_ok, power_ok);
        std::cout << row++ << ',';
        if (result.window_ready) std::cout << std::setprecision(9) << result.anomaly_mse;
        std::cout << ',' << static_cast<unsigned>(result.anomaly)
                  << ',' << static_cast<unsigned>(result.anomaly_candidate)
                  << ',' << result.fault_flags
                  << ',' << static_cast<unsigned>(result.window_ready)
                  << ',' << static_cast<unsigned>(result.input_clipped) << '\n';
    }
    return 0;
}
