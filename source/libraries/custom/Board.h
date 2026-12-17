#pragma once
#include "main.h"

#if defined(STM32G070xx)
// CubeMX generates the V2 handles in main.c.
extern "C" {
extern TIM_HandleTypeDef htim3;
extern ADC_HandleTypeDef hadc1;
extern UART_HandleTypeDef huart1;
extern UART_HandleTypeDef huart2;
}
#else
#include "tim.h"
#include "adc.h"
#include "usart.h"
#ifdef CONTROLUNIT_DEBUG_USART1
#include "DebugUart.h"
#endif
#endif

namespace board
{
#if defined(STM32G070xx)
inline auto &timer = htim3;
inline auto &adc = hadc1;
inline auto &moxa = huart1;
inline auto &debug = huart2;
constexpr auto timerIrq = TIM3_IRQn;
constexpr auto moxaIrq = USART1_IRQn;
constexpr auto apbDividerMask = RCC_CFGR_PPRE;
constexpr uint32_t clockHz = 64000000U;
// Single DATA line: LOW actively discharges the rail, including during STOP.
constexpr auto railPin = CARRERA_DATA_Pin;
inline auto railPort() { return CARRERA_DATA_GPIO_Port; }
inline auto calibrate() { return HAL_ADCEx_Calibration_Start(&adc); }
#else
inline auto &timer = htim2;
inline auto &adc = hadc;
inline auto &moxa = huart2;
#ifdef CONTROLUNIT_DEBUG_USART1
inline auto &debug = huart1;
#endif
constexpr auto timerIrq = TIM2_IRQn;
constexpr auto moxaIrq = USART2_IRQn;
constexpr auto apbDividerMask = RCC_CFGR_PPRE1;
constexpr uint32_t clockHz = 16000000U;
constexpr auto railPin = CARERRA_DATA_Pin;
inline auto railPort() { return CARERRA_DATA_GPIO_Port; }
inline auto calibrate() { return HAL_ADCEx_Calibration_Start(&adc, ADC_SINGLE_ENDED); }
#endif
}
