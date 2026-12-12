/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "i2c.h"
#include "spi.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "model_inference.h"
#include "state_machine.h"
#include "feature_extraction.h"
#include "health_fusion.h"
#include "app_config.h"
#include "sht31.h"
#include "ina226.h"
#include "oled.h"
#include "ds3231.h"

#include <stdio.h>
#include <math.h>

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define SENSOR_DRIFT_INJECTION 0  /* Set to 0 after collecting fault_drift.csv. */

/* Three consecutive samples confirm a direct fault or healthy recovery.
 * At the current 1 Hz sampling rate, this spans about two seconds.
 */
#define FAULT_CONFIRM_SAMPLES 3U
#define HEALTHY_START_SAMPLES 3U
#define CRITICAL_MIN_OFF_MS 5000U

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
/* Declarations also belong in ina226.h; keep these for older local headers. */
HAL_StatusTypeDef INA226_Init(I2C_HandleTypeDef *hi2c,
                              float shunt_ohm, float max_current_a);
HAL_StatusTypeDef INA226_Read(I2C_HandleTypeDef *hi2c,
                              float *bus_v, float *current_a, float *power_w);

#if SENSOR_DRIFT_INJECTION
/* PC0 / Arduino A5 / ADC1 channel 10. The checked-in project has no ADC HAL
 * driver, so this single-channel conversion uses the device registers. */
static void DriftADC_Init(void)
{
    __HAL_RCC_ADC1_CLK_ENABLE();
    /* PCLK2 = 90 MHz in SystemClock_Config; ADC /4 = 22.5 MHz. */
    ADC->CCR = (ADC->CCR & ~ADC_CCR_ADCPRE) | ADC_CCR_ADCPRE_0;
    ADC1->CR2 = 0U;
    ADC1->CR1 = 0U;             /* 12-bit, single conversion. */
    ADC1->SQR1 = 0U;            /* One conversion in the sequence. */
    ADC1->SQR3 = 10U;           /* First conversion: PC0 = ADC1_IN10. */
    ADC1->SMPR1 = (ADC1->SMPR1 & ~ADC_SMPR1_SMP10) | ADC_SMPR1_SMP10_2;
    ADC1->CR2 = ADC_CR2_ADON;   /* Software trigger, right aligned. */
}

static uint8_t DriftADC_Read(uint16_t *raw)
{
    ADC1->SR = 0U;             /* Discard any previous completion flag. */
    ADC1->CR2 |= ADC_CR2_SWSTART;
    uint32_t start = HAL_GetTick();
    while ((ADC1->SR & ADC_SR_EOC) == 0U) {
        if (HAL_GetTick() - start >= 10U) return 0U;
    }
    *raw = (uint16_t)(ADC1->DR & 0x0FFFU);
    return 1U;
}
#endif

int __io_putchar(int ch) {
    extern UART_HandleTypeDef huart2;
    HAL_UART_Transmit(&huart2, (uint8_t*)&ch, 1, 100);
    return ch;
}

/* PB7 must be open-drain with no internal pull resistors.
 * Relay IN is externally pulled toward 5 V by the relay module.
 */
static uint8_t relay_motor_command = 0U;
static SwasthEdgeState output_state = STATE_NORMAL;
static uint16_t decision_fault_flags = 0U;

static void Relay_Init(void)
{
    __HAL_RCC_GPIOB_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, GPIO_PIN_SET);

    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = GPIO_PIN_7;
    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &gpio);
    relay_motor_command = 0U;
}

static void Relay_SetMotorEnabled(uint8_t enabled)
{
    enabled = enabled ? 1U : 0U;
    if (enabled == relay_motor_command) return;

    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7,
                      enabled ? GPIO_PIN_RESET : GPIO_PIN_SET);
    relay_motor_command = enabled;
}

static void LEDs_Init(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_4 | GPIO_PIN_5, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_0, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_7, GPIO_PIN_RESET);

    GPIO_InitTypeDef gpio = {0};
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Pin = GPIO_PIN_4 | GPIO_PIN_5;
    HAL_GPIO_Init(GPIOB, &gpio);
    gpio.Pin = GPIO_PIN_0;
    HAL_GPIO_Init(GPIOA, &gpio);
    gpio.Pin = GPIO_PIN_7;
    HAL_GPIO_Init(GPIOC, &gpio);

    /* All LEDs stay off during setup. The first sensor result selects
     * the indication. A valid healthy result immediately selects green.
     */
}

static void LEDs_SetState(SwasthEdgeState state)
{
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_4 | GPIO_PIN_5, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_0, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_7, GPIO_PIN_RESET);

    switch (state) {
    case STATE_NORMAL:
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_4, GPIO_PIN_SET);
        break;
    case STATE_WARNING:
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_5, GPIO_PIN_SET);
        break;
    case STATE_DEGRADED:
        HAL_GPIO_WritePin(GPIOC, GPIO_PIN_7, GPIO_PIN_SET);
        break;
    case STATE_CRITICAL:
        HAL_GPIO_WritePin(GPIOA, GPIO_PIN_0, GPIO_PIN_SET);
        break;
    default:
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_5, GPIO_PIN_SET);
        break;
    }
}

static void Outputs_Update(const SwasthMlResult *result)
{
    static uint8_t fault_streak[3] = {0U, 0U, 0U};
    static uint8_t healthy_streak = 0U;
    static uint8_t healthy_startup_seen = 0U;
    static uint32_t critical_started_ms = 0U;
    static const uint16_t monitored_faults[3] = {
        SWASTH_FAULT_TEMP_HUMIDITY_MISSING,
        SWASTH_FAULT_POWER_SENSOR_MISSING,
        SWASTH_FAULT_LOAD_SPIKE
    };
    uint8_t active_count = 0U;
    uint8_t confirmed_count = 0U;
    const uint32_t now_ms = HAL_GetTick();

    /* Controlled demo decisions use sensor availability and load faults.
     * ALL_READINGS_MISSING duplicates the individual missing-reading bits.
     * The exploratory +0.15 C heating flag and ML scores remain in the CSV,
     * but require calibration before driving the motor/state decisions.
     */
    decision_fault_flags = 0U;
    for (uint8_t i = 0U; i < 3U; ++i) {
        if (result->fault_flags & monitored_faults[i]) {
            decision_fault_flags |= monitored_faults[i];
            active_count++;
            if (fault_streak[i] < FAULT_CONFIRM_SAMPLES) fault_streak[i]++;
            if (fault_streak[i] >= FAULT_CONFIRM_SAMPLES) confirmed_count++;
        } else {
            fault_streak[i] = 0U;
        }
    }

    if (active_count == 0U) {
        if (healthy_streak < HEALTHY_START_SAMPLES) healthy_streak++;
    } else {
        healthy_streak = 0U;
    }
    if (healthy_streak >= HEALTHY_START_SAMPLES) healthy_startup_seen = 1U;

    if (output_state == STATE_CRITICAL) {
        /* Hold the trip until ALL monitored conditions clear for three
         * readings and the relay has been commanded off for five seconds.
         * Unsigned subtraction also handles HAL tick wraparound.
         */
        if (healthy_streak >= HEALTHY_START_SAMPLES &&
            (uint32_t)(now_ms - critical_started_ms) >= CRITICAL_MIN_OFF_MS) {
            output_state = STATE_NORMAL;
        }
    } else if (confirmed_count >= 2U) {
        output_state = STATE_CRITICAL;
        critical_started_ms = now_ms;
    } else if (confirmed_count == 1U) {
        output_state = STATE_DEGRADED;
    } else if (active_count != 0U) {
        output_state = STATE_WARNING;
    } else {
        /* ML window readiness is logged separately from healthy state. */
        output_state = STATE_NORMAL;
    }

    LEDs_SetState(output_state);
    Relay_SetMotorEnabled(healthy_startup_seen &&
                          output_state != STATE_CRITICAL);
}

/* All four modules share hardware I2C1: PB8=SCL, PB9=SDA. */
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_SPI1_Init();
  MX_TIM3_Init();
  MX_TIM6_Init();
  MX_TIM7_Init();
  MX_TIM14_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();
  MX_I2C1_Init();

  /* USER CODE BEGIN 2 */
  Relay_Init();
  LEDs_Init();

#if SENSOR_DRIFT_INJECTION
  /* MX_GPIO_Init already configures PC0 as analog with no pull resistors. */
  DriftADC_Init();
#endif
  HAL_Delay(400);  /* Allow the DS3231 and other modules to power up. */
  uint8_t sht_ok = SHT31_Init(&hi2c1) == HAL_OK;
  uint8_t ina_ok = INA226_Init(&hi2c1, INA226_SHUNT_OHM,
                               INA226_MAX_CURRENT) == HAL_OK;
  uint8_t oled_ok = HAL_I2C_IsDeviceReady(&hi2c1,
                          SSD1306_I2C_ADDR << 1, 2, 50) == HAL_OK;
  uint8_t rtc_ok = HAL_I2C_IsDeviceReady(&hi2c1,
                          DS3231_I2C_ADDR << 1, 2, 50) == HAL_OK;
  if (oled_ok) OLED_Init(&hi2c1);
  /* ML scores remain diagnostic. Outputs_Update uses confirmed direct
   * sensor-availability and load evidence for the four demo indications.
   */
  (void)swasth_ml_init();
  /* Serial output is CSV only, including on startup. */
  printf("uptime_ms,temp_c,humidity_pct,voltage_v,current_ma,power_mw,"
         "ml_mse,ml_anomaly,ml_candidate,ml_fault_flags,ml_ready,ml_input_clipped,"
         "ml_arena_used_bytes,state,motor_enabled,decision_fault_flags,ml_window_ready\r\n");
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */
    /* USER CODE BEGIN 3 */
    uint32_t sample_start = HAL_GetTick();
    float temp = 0.0f, humidity = 0.0f;
    float bus_v = 0.0f, current_a = 0.0f, power_w = 0.0f;
    DS3231_DateTime now = {0};
    /* Recover from an initialization failure without requiring a reset. */
    if (!sht_ok) sht_ok = SHT31_Init(&hi2c1) == HAL_OK;
    if (!ina_ok) ina_ok = INA226_Init(&hi2c1, INA226_SHUNT_OHM,
                                     INA226_MAX_CURRENT) == HAL_OK;
    uint8_t sht_valid = sht_ok &&
                        SHT31_Read(&hi2c1, &temp, &humidity) == HAL_OK;
    uint8_t ina_valid = ina_ok &&
                        INA226_Read(&hi2c1, &bus_v, &current_a, &power_w) == HAL_OK;
    float drift_offset = 0.0f;
    uint8_t pot_valid = 1U;
#if SENSOR_DRIFT_INJECTION
    uint16_t pot_raw = 0U;
    pot_valid = DriftADC_Read(&pot_raw);
    if (pot_valid) drift_offset = 15.0f * (float)pot_raw / 4095.0f;
#endif
    DS3231_Result rtc_status = rtc_ok ? DS3231_Read(&hi2c1, &now)
                                       : DS3231_IO_ERROR;
    SwasthMlResult ml = swasth_ml_update(
        temp + drift_offset, humidity, bus_v, current_a * 1000.0f,
        (uint8_t)(sht_valid && pot_valid), sht_valid, ina_valid);
    Outputs_Update(&ml);
    char line[24];

    /* Uptime works even if the DS3231 has no backup cell or its time is unset.
     * Empty sensor fields become NaN in pandas; never report failed reads as 0. */
    printf("%lu,", (unsigned long)sample_start);
    if (sht_valid && pot_valid) printf("%.2f", temp + drift_offset);
    printf(",");
    if (sht_valid) printf("%.2f", humidity);
    printf(",");
    if (ina_valid)
        printf("%.3f,%.3f,%.3f", bus_v, current_a * 1000.0f,
               power_w * 1000.0f);
    else
        printf(",,");
    printf(",");
    if (ml.window_ready) printf("%.6g", ml.anomaly_mse);
    printf(",%u,%u,%u,%u,%u,%lu,%s,%u,%u,%u\r\n", (unsigned)ml.anomaly,
           (unsigned)ml.anomaly_candidate,
           (unsigned)ml.fault_flags, (unsigned)ml.model_ready,
           (unsigned)ml.input_clipped,
           (unsigned long)swasth_ml_arena_used_bytes(),
           state_machine_get_name_by_state(output_state),
           (unsigned)relay_motor_command,
           (unsigned)decision_fault_flags,
           (unsigned)ml.window_ready);

    if (oled_ok) {
        OLED_Clear();
#if SENSOR_DRIFT_INJECTION
        /* Diagnostic: knob endpoints should read approximately 0 and 4095. */
        if (pot_valid) {
            snprintf(line, sizeof line, "POT:%4u OFF:%4.1f", pot_raw,
                     drift_offset);
            OLED_PrintLine(0, line);
        } else {
            OLED_PrintLine(0, "POT ADC: ERR");
        }
        if (sht_valid && pot_valid) {
            snprintf(line, sizeof line, "SIM: %.2f C", temp + drift_offset);
            OLED_PrintLine(1, line);
            snprintf(line, sizeof line, "REAL:%.2f RH:%.1f", temp, humidity);
            OLED_PrintLine(2, line);
        } else {
            OLED_PrintLine(1, sht_valid ? "POT ADC: ERR" : "SHT31: ERR");
        }
#else
        snprintf(line, sizeof line, "STATE: %s",
                 state_machine_get_name_by_state(output_state));
        OLED_PrintLine(0, line);
        if (sht_valid) {
            snprintf(line, sizeof line, "TEMP: %.2f C", temp);
            OLED_PrintLine(1, line);
            snprintf(line, sizeof line, "RH: %.2f %%", humidity);
            OLED_PrintLine(2, line);
        } else {
            OLED_PrintLine(1, "SHT31: ERR");
        }
#endif
        if (ina_valid) {
            snprintf(line, sizeof line, "BUS: %.3f V", bus_v);
            OLED_PrintLine(3, line);
            snprintf(line, sizeof line, "CURR: %.2f mA", current_a * 1000.0f);
            OLED_PrintLine(4, line);
            snprintf(line, sizeof line, "POWER: %.2f mW", power_w * 1000.0f);
            OLED_PrintLine(5, line);
        } else {
            OLED_PrintLine(3, "INA226: ERR");
        }
        if (rtc_status == DS3231_OK) {
            snprintf(line, sizeof line, "%04u-%02u-%02u", now.year, now.month, now.day);
            OLED_PrintLine(6, line);
            snprintf(line, sizeof line, "%02u:%02u:%02u", now.hour, now.minute,
                     now.second);
            OLED_PrintLine(7, line);
        } else {
            OLED_PrintLine(6, rtc_status == DS3231_UNSET ? "RTC: SET TIME"
                                                        : "RTC: ERR");
        }
        OLED_Update();
    }
    uint32_t elapsed = HAL_GetTick() - sample_start;
    if (elapsed < 1000U) HAL_Delay(1000U - elapsed);
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 360;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 2;
  RCC_OscInitStruct.PLL.PLLR = 2;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Activate the Over-Drive mode
  */
  if (HAL_PWREx_EnableOverDrive() != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
