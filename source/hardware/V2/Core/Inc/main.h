/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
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

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32g0xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define SD_MISO_Pin GPIO_PIN_2
#define SD_MISO_GPIO_Port GPIOC
#define SD_MOSI_Pin GPIO_PIN_3
#define SD_MOSI_GPIO_Port GPIOC
#define SD_SCK_Pin GPIO_PIN_0
#define SD_SCK_GPIO_Port GPIOA
#define DISPLAY_SCK_Pin GPIO_PIN_1
#define DISPLAY_SCK_GPIO_Port GPIOA
#define DEBUG_TX_Pin GPIO_PIN_2
#define DEBUG_TX_GPIO_Port GPIOA
#define DEBUG_RX_Pin GPIO_PIN_3
#define DEBUG_RX_GPIO_Port GPIOA
#define DISPLAY_CS_Pin GPIO_PIN_4
#define DISPLAY_CS_GPIO_Port GPIOA
#define DISPLAY_MISO_Pin GPIO_PIN_6
#define DISPLAY_MISO_GPIO_Port GPIOA
#define DISPLAY_MOSI_Pin GPIO_PIN_7
#define DISPLAY_MOSI_GPIO_Port GPIOA
#define MOXA_TX_Pin GPIO_PIN_4
#define MOXA_TX_GPIO_Port GPIOC
#define MOXA_RX_Pin GPIO_PIN_5
#define MOXA_RX_GPIO_Port GPIOC
#define ADC_SUPPLY_Pin GPIO_PIN_2
#define ADC_SUPPLY_GPIO_Port GPIOB
#define ADC_RAIL_Pin GPIO_PIN_10
#define ADC_RAIL_GPIO_Port GPIOB
#define SD_CS_Pin GPIO_PIN_12
#define SD_CS_GPIO_Port GPIOB
#define CARRERA_DATA_Pin GPIO_PIN_13
#define CARRERA_DATA_GPIO_Port GPIOB
#define WIRELESS_CLK_Pin GPIO_PIN_14
#define WIRELESS_CLK_GPIO_Port GPIOB
#define WIRELESS_DATA_Pin GPIO_PIN_15
#define WIRELESS_DATA_GPIO_Port GPIOB
#define LED_DEBUG_RX_Pin GPIO_PIN_9
#define LED_DEBUG_RX_GPIO_Port GPIOA
#define LED_DEBUG_TX_Pin GPIO_PIN_6
#define LED_DEBUG_TX_GPIO_Port GPIOC
#define LED_WIRELESS_Pin GPIO_PIN_7
#define LED_WIRELESS_GPIO_Port GPIOC
#define LED_FAULT_Pin GPIO_PIN_8
#define LED_FAULT_GPIO_Port GPIOD
#define LED_RAIL_Pin GPIO_PIN_9
#define LED_RAIL_GPIO_Port GPIOD
#define LED_STATUS_Pin GPIO_PIN_10
#define LED_STATUS_GPIO_Port GPIOA
#define LED_PWR_Pin GPIO_PIN_11
#define LED_PWR_GPIO_Port GPIOA
#define IR1_Pin GPIO_PIN_9
#define IR1_GPIO_Port GPIOC
#define IR2_Pin GPIO_PIN_0
#define IR2_GPIO_Port GPIOD
#define IR3_Pin GPIO_PIN_1
#define IR3_GPIO_Port GPIOD
#define IR4_Pin GPIO_PIN_2
#define IR4_GPIO_Port GPIOD
#define IR5_Pin GPIO_PIN_3
#define IR5_GPIO_Port GPIOD
#define IR6_Pin GPIO_PIN_4
#define IR6_GPIO_Port GPIOD
#define IR7_Pin GPIO_PIN_5
#define IR7_GPIO_Port GPIOD
#define IR8_Pin GPIO_PIN_6
#define IR8_GPIO_Port GPIOD
#define IR_RES_PB3_Pin GPIO_PIN_3
#define IR_RES_PB3_GPIO_Port GPIOB
#define IR_RES_PB4_Pin GPIO_PIN_4
#define IR_RES_PB4_GPIO_Port GPIOB
#define VENTILATION_EN_Pin GPIO_PIN_10
#define VENTILATION_EN_GPIO_Port GPIOC

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
