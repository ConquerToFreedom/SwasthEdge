#include "ina226.h"
#include "app_config.h"

#define INA226_ADDR (INA226_I2C_ADDR << 1)

#define REG_CONFIG    0x00
#define REG_BUS_V     0x02
#define REG_POWER     0x03
#define REG_CURRENT   0x04
#define REG_CAL       0x05
#define REG_MANUF_ID  0xFE
#define REG_DIE_ID    0xFF

/* AVG=4, VBUSCT=1.1ms, VSHCT=1.1ms, MODE=shunt+bus continuous */
#define INA226_CONFIG 0x1278

static float s_current_lsb = 0.000061035f;   /* A per bit */

static HAL_StatusTypeDef write_reg(I2C_HandleTypeDef *hi2c, uint8_t reg, uint16_t val)
{
    uint8_t b[3] = {reg, (uint8_t)(val >> 8), (uint8_t)(val & 0xFF)};
    return HAL_I2C_Master_Transmit(hi2c, INA226_ADDR, b, 3, 50);
}

static HAL_StatusTypeDef read_reg(I2C_HandleTypeDef *hi2c, uint8_t reg, uint16_t *val)
{
    uint8_t b[2];
    if (HAL_I2C_Master_Transmit(hi2c, INA226_ADDR, &reg, 1, 50) != HAL_OK) return HAL_ERROR;
    if (HAL_I2C_Master_Receive(hi2c, INA226_ADDR, b, 2, 50) != HAL_OK) return HAL_ERROR;
    *val = (uint16_t)((b[0] << 8) | b[1]);
    return HAL_OK;
}

HAL_StatusTypeDef INA226_Init(I2C_HandleTypeDef *hi2c, float shunt_ohm, float max_current_a)
{
    uint16_t id = 0;

    if (read_reg(hi2c, REG_MANUF_ID, &id) != HAL_OK || id != 0x5449)
        return HAL_ERROR;                       /* not an INA226 / wiring issue */

    s_current_lsb = max_current_a / 32768.0f;
    uint16_t cal = (uint16_t)(0.00512f / (s_current_lsb * shunt_ohm));
    if (cal == 0) cal = 1;

    if (write_reg(hi2c, REG_CAL, cal) != HAL_OK)    return HAL_ERROR;
    if (write_reg(hi2c, REG_CONFIG, INA226_CONFIG) != HAL_OK) return HAL_ERROR;
    HAL_Delay(2);
    return HAL_OK;
}

HAL_StatusTypeDef INA226_Read(I2C_HandleTypeDef *hi2c,
                              float *bus_v, float *current_a, float *power_w)
{
    uint16_t raw;

    if (read_reg(hi2c, REG_BUS_V, &raw) != HAL_OK)   return HAL_ERROR;
    *bus_v = (float)raw * 1.25e-3f;                  /* 1.25 mV / LSB */

    if (read_reg(hi2c, REG_CURRENT, &raw) != HAL_OK) return HAL_ERROR;
    *current_a = (float)(int16_t)raw * s_current_lsb;

    if (read_reg(hi2c, REG_POWER, &raw) != HAL_OK)   return HAL_ERROR;
    *power_w = (float)raw * 25.0f * s_current_lsb;   /* 25 * Current_LSB */

    return HAL_OK;
}