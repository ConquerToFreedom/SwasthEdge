#ifndef SHT31_H
#define SHT31_H
#include "main.h"

HAL_StatusTypeDef SHT31_Init(I2C_HandleTypeDef *hi2c);
HAL_StatusTypeDef SHT31_Read(I2C_HandleTypeDef *hi2c, float *temp_c, float *rh_pct);

#endif