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
int __io_putchar(int ch) {
    extern UART_HandleTypeDef huart2;
    HAL_UART_Transmit(&huart2, (uint8_t*)&ch, 1, 100);
    return ch;
}

// --- SOFTWARE I2C DRIVER (Bit-Bang) ---
#define SDA_PIN GPIO_PIN_9
#define SCL_PIN GPIO_PIN_8
#define I2C_PORT GPIOB

// Fast, precise delay (approx 10-20 microseconds) - ~50kHz clock
void I2C_Delay(void) {
    for(volatile int i=0; i<2000; i++); 
}

void BitBang_Start(void) {
    HAL_GPIO_WritePin(I2C_PORT, SDA_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(I2C_PORT, SCL_PIN, GPIO_PIN_SET);
    I2C_Delay();
    HAL_GPIO_WritePin(I2C_PORT, SDA_PIN, GPIO_PIN_RESET);
    I2C_Delay();
    HAL_GPIO_WritePin(I2C_PORT, SCL_PIN, GPIO_PIN_RESET);
    I2C_Delay();
}

void BitBang_Stop(void) {
    HAL_GPIO_WritePin(I2C_PORT, SDA_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(I2C_PORT, SCL_PIN, GPIO_PIN_SET);
    I2C_Delay();
    HAL_GPIO_WritePin(I2C_PORT, SDA_PIN, GPIO_PIN_SET);
    I2C_Delay();
}

uint8_t BitBang_WriteByte(uint8_t data) {
    for (int i = 0; i < 8; i++) {
        if (data & 0x80) HAL_GPIO_WritePin(I2C_PORT, SDA_PIN, GPIO_PIN_SET);
        else             HAL_GPIO_WritePin(I2C_PORT, SDA_PIN, GPIO_PIN_RESET);
        data <<= 1;
        I2C_Delay();
        HAL_GPIO_WritePin(I2C_PORT, SCL_PIN, GPIO_PIN_SET);
        I2C_Delay();
        HAL_GPIO_WritePin(I2C_PORT, SCL_PIN, GPIO_PIN_RESET);
        I2C_Delay();
    }
    HAL_GPIO_WritePin(I2C_PORT, SDA_PIN, GPIO_PIN_SET); // Release SDA for ACK
    I2C_Delay();
    HAL_GPIO_WritePin(I2C_PORT, SCL_PIN, GPIO_PIN_SET);
    I2C_Delay();
    uint8_t ack = HAL_GPIO_ReadPin(I2C_PORT, SDA_PIN);
    HAL_GPIO_WritePin(I2C_PORT, SCL_PIN, GPIO_PIN_RESET);
    I2C_Delay();
    return ack; 
}

uint8_t BitBang_ReadByte(uint8_t ack) {
    uint8_t data = 0;
    HAL_GPIO_WritePin(I2C_PORT, SDA_PIN, GPIO_PIN_SET); 
    for (int i = 0; i < 8; i++) {
        I2C_Delay();
        HAL_GPIO_WritePin(I2C_PORT, SCL_PIN, GPIO_PIN_SET);
        I2C_Delay();
        data <<= 1;
        if (HAL_GPIO_ReadPin(I2C_PORT, SDA_PIN)) data |= 1;
        HAL_GPIO_WritePin(I2C_PORT, SCL_PIN, GPIO_PIN_RESET);
        I2C_Delay();
    }
    if (ack) HAL_GPIO_WritePin(I2C_PORT, SDA_PIN, GPIO_PIN_RESET); 
    else     HAL_GPIO_WritePin(I2C_PORT, SDA_PIN, GPIO_PIN_SET);   
    I2C_Delay();
    HAL_GPIO_WritePin(I2C_PORT, SCL_PIN, GPIO_PIN_SET);
    I2C_Delay();
    HAL_GPIO_WritePin(I2C_PORT, SCL_PIN, GPIO_PIN_RESET);
    I2C_Delay();
    HAL_GPIO_WritePin(I2C_PORT, SDA_PIN, GPIO_PIN_SET); 
    return data;
}

void SHT31_Reset_BitBang(void) {
    BitBang_Start();
    BitBang_WriteByte(0x88); 
    BitBang_WriteByte(0x30); 
    BitBang_WriteByte(0xA2); 
    BitBang_Stop();
    HAL_Delay(20);
}

HAL_StatusTypeDef SHT31_Read_BitBang(float *temp_c, float *rh_pct) {
    BitBang_Start();
    if (BitBang_WriteByte(0x88) != 0) { BitBang_Stop(); printf("Err: Addr W\r\n"); return HAL_ERROR; }
    // Using 0x24, 0x0B (High repeatability, no clock stretching)
    if (BitBang_WriteByte(0x24) != 0) { BitBang_Stop(); printf("Err: 0x24\r\n"); return HAL_ERROR; }
    if (BitBang_WriteByte(0x0B) != 0) { BitBang_Stop(); printf("Err: 0x0B\r\n"); return HAL_ERROR; }
    BitBang_Stop();

    HAL_Delay(20); // 20ms is plenty for measurement

    BitBang_Start();
    if (BitBang_WriteByte(0x89) != 0) { BitBang_Stop(); printf("Err: Addr R\r\n"); return HAL_ERROR; } 
    
    uint8_t rx[6];
    for (int i = 0; i < 5; i++) rx[i] = BitBang_ReadByte(1); 
    rx[5] = BitBang_ReadByte(0);                             
    BitBang_Stop();

    uint16_t raw_t = (uint16_t)((rx[0] << 8) | rx[1]);
    uint16_t raw_h = (uint16_t)((rx[3] << 8) | rx[4]);

    *temp_c = -45.0f + 175.0f * (float)raw_t / 65535.0f;
    *rh_pct = 100.0f * (float)raw_h / 65535.0f;
    
    return HAL_OK;
}

void BitBang_I2C_Init(void) {
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    __HAL_RCC_GPIOB_CLK_ENABLE();
    GPIO_InitStruct.Pin = SDA_PIN | SCL_PIN;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(I2C_PORT, &GPIO_InitStruct);
    
    HAL_GPIO_WritePin(I2C_PORT, SDA_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(I2C_PORT, SCL_PIN, GPIO_PIN_SET);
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
  printf("  SwasthEdge Data Collection (Bit-Bang)\r\n");
  printf("====================================\r\n");

  HAL_Delay(1000); 
  
  BitBang_I2C_Init();
  SHT31_Reset_BitBang(); // Send reset command via software
  printf("SHT31 Reset Complete.\r\n");

  printf("Time_ms,Temp_C,Humidity\r\n"); // CSV Header
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */
    /* USER CODE BEGIN 3 */

    float temp = 0.0f, hum = 0.0f;
    
    // Use the Bit-Bang read function!
    if (SHT31_Read_BitBang(&temp, &hum) == HAL_OK) {
        printf("%lu,%.2f,%.2f\r\n", 
               (unsigned long)HAL_GetTick(), 
               temp, hum);
    } else {
        printf("%lu,ERR,ERR\r\n", (unsigned long)HAL_GetTick());
    }
    
    HAL_Delay(1000); // 1Hz sampling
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
