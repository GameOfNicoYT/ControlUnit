#pragma once
#include "stm32l0xx_hal.h"

extern "C" {
extern GPIO_TypeDef *const GPIOB;
extern GPIO_TypeDef *const GPIOD;
constexpr uint16_t GPIO_PIN_9 = 1U << 9;
constexpr uint16_t GPIO_PIN_13 = 1U << 13;
constexpr uint32_t RCC_CFGR_PPRE = 7U << 12;
constexpr auto USART1_IRQn = USART2_IRQn;
constexpr auto TIM3_IRQn = TIM2_IRQn;
HAL_StatusTypeDef HAL_ADCEx_Calibration_Start(ADC_HandleTypeDef *);
}
