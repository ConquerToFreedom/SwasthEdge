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

#include <stdio.h>
#include <math.h>
#include <string.h>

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
/* Redirect printf to UART2 (debug output via ST-Link VCP) */
int __io_putchar(int ch) {
    extern UART_HandleTypeDef huart2;
    HAL_UART_Transmit(&huart2, (uint8_t*)&ch, 1, 100);
    return ch;
}

/* Non-blocking blink counter */
static uint32_t blink_counter = 0;

/* Timer callback — called by HAL on timer events */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim) {
    if (htim->Instance == TIM6) {
        /* 10 Hz — sampling tick */
        blink_counter++;
    }
    if (htim->Instance == TIM7) {
        /* 1 Hz — inference tick */
    }
    if (htim->Instance == TIM14) {
        /* 20 Hz — watchdog feed */
        HAL_GPIO_TogglePin(GPIOA, GPIO_PIN_1);  // WDI toggle
    }
}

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
  printf("\r\n\r\n====================================\r\n");
  printf("  SwasthEdge Hardware Test\r\n");
  printf("====================================\r\n");

  /* Initialize Hardware */
  OLED_Init(&hi2c1);
  OLED_PrintLine(0, "HW TEST");
  OLED_Update();

  if (SHT31_Init(&hi2c1) != HAL_OK) OLED_PrintLine(1, "SHT31 FAIL");
  else                              OLED_PrintLine(1, "SHT31 OK");
  
  if (INA226_Init(&hi2c1, INA226_SHUNT_OHM, INA226_MAX_CURRENT) != HAL_OK) 
      OLED_PrintLine(2, "INA226 FAIL");
  else 
      OLED_PrintLine(2, "INA226 OK");

  OLED_Update();
  HAL_Delay(2000); // 2-second delay to read the boot status on the OLED

  printf("Hardware Init Complete. Entering Data Loop...\r\n");

   printf("Scanning I2C bus...\r\n");
  for (uint8_t i = 1; i < 128; i++) {
      if (HAL_I2C_IsDeviceReady(&hi2c1, (uint16_t)(i << 1), 2, 10) == HAL_OK) {
          printf("Found device at address: 0x%02X\r\n", i);
      }
  }
  printf("Scan complete.\r\n");
  
  /* USER CODE END 2 */

    /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */
    /* USER CODE BEGIN 3 */

    // 1. Toggle Green LED to show the board is alive
    HAL_GPIO_TogglePin(GPIOB, GPIO_PIN_4);

    // 2. Read Sensors
    float temp_c = 0.0f, rh = 0.0f;
    float bus_v = 0.0f, cur_a = 0.0f, pwr_w = 0.0f;
    
    HAL_StatusTypeDef sht_status = SHT31_Read(&hi2c1, &temp_c, &rh);
    HAL_StatusTypeDef ina_status = INA226_Read(&hi2c1, &bus_v, &cur_a, &pwr_w);

    // 3. Update OLED Screen
    char line[24];
    
    if (sht_status == HAL_OK) {
        snprintf(line, sizeof line, "T:%.1fC  H:%.0f%%", temp_c, rh);
    } else {
        snprintf(line, sizeof line, "T:ERR     H:ERR");
    }
    OLED_PrintLine(1, line);
    
    if (ina_status == HAL_OK) {
        snprintf(line, sizeof line, "V:%.2fV I:%.2fA", bus_v, cur_a);
    } else {
        snprintf(line, sizeof line, "V:ERR    I:ERR");
    }
    OLED_PrintLine(2, line);
    
    OLED_PrintLine(3, "DATA STREAMING...");
    OLED_Update();

    // 4. Print CSV to Laptop over USART2 (10 Hz)
    // Format: Time_ms, Temp_C, Humidity, Voltage_V, Current_A, Power_W
    printf("%lu,%.2f,%.2f,%.3f,%.3f,%.3f\r\n", 
           (unsigned long)HAL_GetTick(), 
           temp_c, rh, 
           bus_v, cur_a, pwr_w);

    // 5. 10Hz Loop Delay
    HAL_Delay(100);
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
