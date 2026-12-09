#ifndef INA226_H
#define INA226_H

#include "main.h"

HAL_StatusTypeDef INA226_Init(I2C_HandleTypeDef *hi2c,
                              float shunt_ohm, float max_current_a);

HAL_StatusTypeDef INA226_Read(I2C_HandleTypeDef *hi2c,
                              float *bus_v, float *current_a, float *power_w);

#endif