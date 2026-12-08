#pragma once

#include "stm32l0xx_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

extern UART_HandleTypeDef huart1;
void ControlUnit_DebugUartInit(void);

#ifdef __cplusplus
}
#endif
