#include "sht31.h"
#include "app_config.h"

#define SHT31_ADDR (SHT31_I2C_ADDR << 1)

static uint8_t crc8(const uint8_t *d, uint8_t len)
{
    uint8_t crc = 0xFF;
    for (uint8_t i = 0; i < len; i++) {
        crc ^= d[i];
        for (uint8_t b = 0; b < 8; b++)
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
    }
    return crc;
}

HAL_StatusTypeDef SHT31_Init(I2C_HandleTypeDef *hi2c)
{
    uint8_t soft_reset[2] = {0x30, 0xA2};
    if (HAL_I2C_Master_Transmit(hi2c, SHT31_ADDR, soft_reset, 2, 50) != HAL_OK)
        return HAL_ERROR;
    HAL_Delay(5);
    return HAL_OK;
}

HAL_StatusTypeDef SHT31_Read(I2C_HandleTypeDef *hi2c, float *temp_c, float *rh_pct)
{
    /* Single-shot, high repeatability, clock-stretching disabled */
    uint8_t cmd[2] = {0x24, 0x00};
    uint8_t rx[6];

    if (HAL_I2C_Master_Transmit(hi2c, SHT31_ADDR, cmd, 2, 50) != HAL_OK)
        return HAL_ERROR;
    HAL_Delay(30);                                   /* measurement time */
    if (HAL_I2C_Master_Receive(hi2c, SHT31_ADDR, rx, 6, 50) != HAL_OK)
        return HAL_ERROR;

    if (crc8(rx, 2) != rx[2] || crc8(&rx[3], 2) != rx[5])
        return HAL_ERROR;                            /* corrupted frame */

    uint16_t raw_t = (uint16_t)((rx[0] << 8) | rx[1]);
    uint16_t raw_h = (uint16_t)((rx[3] << 8) | rx[4]);

    *temp_c = -45.0f + 175.0f * (float)raw_t / 65535.0f;
    *rh_pct = 100.0f * (float)raw_h / 65535.0f;
    return HAL_OK;
}    