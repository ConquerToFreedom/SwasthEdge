#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include "main.h"

/* ---- I2C 7-bit addresses (run the scanner in §8 to confirm) ---- */
#define SHT31_I2C_ADDR     0x44
#define INA226_I2C_ADDR    0x40
#define SSD1306_I2C_ADDR   0x3C
#define DS3231_I2C_ADDR    0x68

/* ---- INA226 board constants: VERIFY YOUR MODULE ---- */
#define INA226_SHUNT_OHM     0.1f    /* R100 = 0.1 ohm, R002 = 0.002 ohm */
#define INA226_MAX_CURRENT   0.25f   /* amps; adjust only after checking load and shunt */

/* ---- Fault-injection pot thresholds (12-bit ADC, 0..4095) ---- */
#define POT_WARN_LEVEL   1500
#define POT_CRIT_LEVEL   3000

/* ---- Physical thresholds (pre-AI fallback) ---- */
#define TEMP_WARN_C   40.0f
#define TEMP_CRIT_C   55.0f
#define CURR_WARN_A    1.2f
#define CURR_CRIT_A    1.8f

/* ---- Modbus ---- */
#define MODBUS_SLAVE_ID   1
#define MODBUS_NUM_REGS   6

typedef enum {
    SYS_NORMAL   = 0,
    SYS_WARNING  = 1,
    SYS_CRITICAL = 2
} sys_state_t;

#endif
