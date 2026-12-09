#include "ds3231.h"
#include "app_config.h"

#define DS3231_ADDR (DS3231_I2C_ADDR << 1)
#define STATUS_REG  0x0F

static uint8_t from_bcd(uint8_t value)
{
    return (uint8_t)(10U * (value >> 4) + (value & 0x0FU));
}

static uint8_t to_bcd(uint8_t value)
{
    return (uint8_t)(((value / 10U) << 4) | (value % 10U));
}

/* DS3231 day-of-week is 1..7; choose 1=Sunday. */
static uint8_t day_of_week(uint16_t year, uint8_t month, uint8_t day)
{
    static const uint8_t offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    uint16_t y = year - (month < 3U);
    return (uint8_t)(((y + y / 4U - y / 100U + y / 400U +
                        offsets[month - 1U] + day) % 7U) + 1U);
}

DS3231_Result DS3231_Read(I2C_HandleTypeDef *hi2c, DS3231_DateTime *dt)
{
    uint8_t status, b[7];
    if (dt == NULL) return DS3231_IO_ERROR;
    if (HAL_I2C_Mem_Read(hi2c, DS3231_ADDR, STATUS_REG, I2C_MEMADD_SIZE_8BIT,
                         &status, 1, 50) != HAL_OK) return DS3231_IO_ERROR;
    if (status & 0x80U) return DS3231_UNSET;
    if (HAL_I2C_Mem_Read(hi2c, DS3231_ADDR, 0x00, I2C_MEMADD_SIZE_8BIT,
                         b, sizeof b, 50) != HAL_OK) return DS3231_IO_ERROR;

    dt->second = from_bcd(b[0] & 0x7FU);
    dt->minute = from_bcd(b[1] & 0x7FU);
    if (b[2] & 0x40U) {  /* 12-hour mode */
        uint8_t h = from_bcd(b[2] & 0x1FU);
        dt->hour = (uint8_t)((h % 12U) + ((b[2] & 0x20U) ? 12U : 0U));
    } else {
        dt->hour = from_bcd(b[2] & 0x3FU);
    }
    dt->day = from_bcd(b[4] & 0x3FU);
    dt->month = from_bcd(b[5] & 0x1FU);
    dt->year = (uint16_t)(2000U + from_bcd(b[6]) +
                          ((b[5] & 0x80U) ? 100U : 0U));
    if (dt->second > 59U || dt->minute > 59U || dt->hour > 23U ||
        dt->day < 1U || dt->day > 31U ||
        dt->month < 1U || dt->month > 12U) return DS3231_UNSET;
    return DS3231_OK;
}

HAL_StatusTypeDef DS3231_Set(I2C_HandleTypeDef *hi2c,
                             const DS3231_DateTime *dt)
{
    if (dt == NULL || dt->year < 2000U || dt->year > 2099U ||
        dt->month < 1U || dt->month > 12U ||
        dt->day < 1U || dt->day > 31U || dt->hour > 23U ||
        dt->minute > 59U || dt->second > 59U) return HAL_ERROR;
    static const uint8_t month_days[] =
        {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    uint8_t max_day = month_days[dt->month - 1U];
    if (dt->month == 2U && dt->year % 4U == 0U) max_day = 29U;
    if (dt->day > max_day) return HAL_ERROR;

    uint8_t b[7] = {
        to_bcd(dt->second), to_bcd(dt->minute), to_bcd(dt->hour),
        to_bcd(day_of_week(dt->year, dt->month, dt->day)),
        to_bcd(dt->day),
        to_bcd(dt->month),
        to_bcd((uint8_t)(dt->year % 100U))
    };
    if (HAL_I2C_Mem_Write(hi2c, DS3231_ADDR, 0x00, I2C_MEMADD_SIZE_8BIT,
                          b, sizeof b, 50) != HAL_OK) return HAL_ERROR;

    /* Clear OSF only after the new date/time has been written successfully. */
    uint8_t status;
    if (HAL_I2C_Mem_Read(hi2c, DS3231_ADDR, STATUS_REG, I2C_MEMADD_SIZE_8BIT,
                         &status, 1, 50) != HAL_OK) return HAL_ERROR;
    status &= (uint8_t)~0x80U;
    return HAL_I2C_Mem_Write(hi2c, DS3231_ADDR, STATUS_REG,
                             I2C_MEMADD_SIZE_8BIT, &status, 1, 50);
}
