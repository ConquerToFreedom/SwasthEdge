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
#include "model.h"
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

int __io_putchar(int ch) {
    extern UART_HandleTypeDef huart2;
    HAL_UART_Transmit(&huart2, (uint8_t*)&ch, 1, 100);
    return ch;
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
  HAL_Delay(400);  /* Allow the DS3231 and other modules to power up. */
  uint8_t sht_ok = SHT31_Init(&hi2c1) == HAL_OK;
  uint8_t ina_ok = INA226_Init(&hi2c1, INA226_SHUNT_OHM,
                               INA226_MAX_CURRENT) == HAL_OK;
  uint8_t oled_ok = HAL_I2C_IsDeviceReady(&hi2c1,
                          SSD1306_I2C_ADDR << 1, 2, 50) == HAL_OK;
  uint8_t rtc_ok = HAL_I2C_IsDeviceReady(&hi2c1,
                          DS3231_I2C_ADDR << 1, 2, 50) == HAL_OK;
  if (oled_ok) OLED_Init(&hi2c1);
  /* Serial output is CSV only, including on startup. */
  printf("timestamp,temp_c,humidity_pct,voltage_v,current_ma,power_mw\r\n");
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
    uint8_t sht_valid = sht_ok &&
                        SHT31_Read(&hi2c1, &temp, &humidity) == HAL_OK;
    uint8_t ina_valid = ina_ok &&
                        INA226_Read(&hi2c1, &bus_v, &current_a, &power_w) == HAL_OK;
    DS3231_Result rtc_status = rtc_ok ? DS3231_Read(&hi2c1, &now)
                                       : DS3231_IO_ERROR;
    char line[24];

    /* Empty fields become NaN in pandas; never turn a read error into zero. */
    if (rtc_status == DS3231_OK)
        printf("%04u-%02u-%02u %02u:%02u:%02u", now.year, now.month,
               now.day, now.hour, now.minute, now.second);
    printf(",");
    if (sht_valid) printf("%.2f,%.2f", temp, humidity);
    else           printf(",");
    printf(",");
    if (ina_valid)
        printf("%.3f,%.3f,%.3f", bus_v, current_a * 1000.0f,
               power_w * 1000.0f);
    else
        printf(",,");
    printf("\r\n");

    if (oled_ok) {
        OLED_Clear();
        OLED_PrintLine(0, "SWASTHEDGE READINGS");
        if (sht_valid) {
            snprintf(line, sizeof line, "TEMP: %.2f C", temp);
            OLED_PrintLine(1, line);
            snprintf(line, sizeof line, "RH: %.2f %%", humidity);
            OLED_PrintLine(2, line);
        } else {
            OLED_PrintLine(1, "SHT31: ERR");
        }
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
