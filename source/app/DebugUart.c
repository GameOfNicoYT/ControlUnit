#include "DebugUart.h"

UART_HandleTypeDef huart1;
static DMA_HandleTypeDef debugTxDma;

void ControlUnit_DebugUartInit(void)
{
    __HAL_RCC_USART1_CONFIG(RCC_USART1CLKSOURCE_PCLK2);
    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();

    huart1.Instance = USART1;
    huart1.Init.BaudRate = 115200;
    huart1.Init.WordLength = UART_WORDLENGTH_8B;
    huart1.Init.StopBits = UART_STOPBITS_1;
    huart1.Init.Parity = UART_PARITY_NONE;
    huart1.Init.Mode = UART_MODE_TX;
    huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling = UART_OVERSAMPLING_16;
    huart1.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
    huart1.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
    if (HAL_UART_Init(&huart1) != HAL_OK)
        return;

    debugTxDma.Instance = DMA1_Channel2;
    debugTxDma.Init.Request = DMA_REQUEST_3;
    debugTxDma.Init.Direction = DMA_MEMORY_TO_PERIPH;
    debugTxDma.Init.PeriphInc = DMA_PINC_DISABLE;
    debugTxDma.Init.MemInc = DMA_MINC_ENABLE;
    debugTxDma.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    debugTxDma.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    debugTxDma.Init.Mode = DMA_NORMAL;
    debugTxDma.Init.Priority = DMA_PRIORITY_LOW;
    if (HAL_DMA_Init(&debugTxDma) != HAL_OK)
        return;
    __HAL_LINKDMA(&huart1, hdmatx, debugTxDma);

    GPIO_InitTypeDef gpio = {
        .Pin = GPIO_PIN_9,
        .Mode = GPIO_MODE_AF_PP,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_LOW,
        .Alternate = GPIO_AF4_USART1
    };
    HAL_GPIO_Init(GPIOA, &gpio);

    HAL_NVIC_SetPriority(DMA1_Channel2_3_IRQn, 3, 0);
    HAL_NVIC_EnableIRQ(DMA1_Channel2_3_IRQn);
    HAL_NVIC_SetPriority(USART1_IRQn, 3, 0);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
}

void DMA1_Channel2_3_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&debugTxDma);
}

void USART1_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart1);
}
