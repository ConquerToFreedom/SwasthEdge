#ifndef DS3231_H
#define DS3231_H

#include "main.h"

typedef struct {
    uint16_t year;
    uint8_t month, day, hour, minute, second;
} DS3231_DateTime;

typedef enum {
    DS3231_OK = 0,
    DS3231_UNSET,      /* Oscillator stopped; time must be set */
    DS3231_IO_ERROR
} DS3231_Result;

DS3231_Result DS3231_Read(I2C_HandleTypeDef *hi2c, DS3231_DateTime *dt);
HAL_StatusTypeDef DS3231_Set(I2C_HandleTypeDef *hi2c,
                             const DS3231_DateTime *dt);

#endif
