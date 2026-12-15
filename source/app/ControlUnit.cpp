#include "ControlUnit.h"
#include "ControlUnitController.h"
#include "Communication/UartTransport.h"
#include "main.h"
#include "usart.h"

namespace
{
    constexpr ControlUnitConfig config{
        10,   // Bahn-Shunt R27 (R010) in mΩ, gemessen von IC5
        10,   // Versorgungs-Shunt R24 (R010) in mΩ, gemessen von IC6
        50,   // Verstärkung Bahnstrom
        50,   // Verstärkung Versorgungsstrom
        3300, // ADC-Referenzspannung in mV
        3000, // Kurzschlussgrenze in mA
        20    // Anzahl nötiger Überschreitungen
    };

    UartTransport uartTransport{huart2};
    ControlUnit controlUnit{config, uartTransport};
    MoxaWords request{};
    MoxaFrameEncoder reply;
    uint8_t requestIndex = 0;
    TxPriority replyPriority = TxPriority::NORMAL;

    bool processRequest()
    {
        if (requestIndex == request.count)
        {
            if (!uartTransport.tryReceiveFrame(request))
                return false;

            requestIndex = 0;
            reply.begin(request.count);
            replyPriority = TxPriority::NORMAL;
        }

        // Revisit the rail watchdog and current sensor between command words.
        const uint16_t command = request.words[requestIndex++];
        if (command == 0x2000 || command == 0xF000 || command == 0xFFFF)
            replyPriority = TxPriority::CRITICAL;
        reply.append(controlUnit.handleCommand(command));

        if (requestIndex == request.count)
            uartTransport.sendFrame(reply, replyPriority);
        return true;
    }
}

void ControlUnit_Init(void)
{
    if (controlUnit.init() != HAL_OK)
        Error_Handler();

    HAL_NVIC_SetPriority(USART2_IRQn, 2, 0);
    uartTransport.init();
}

void ControlUnit_Tick(void)
{
    controlUnit.tick();

    if (!processRequest())
        controlUnit.tickDebug();

    uartTransport.tick();
}

extern "C" void TIM2_IRQHandler(void)
{
    controlUnit.onRailTimerInterrupt();
}

extern "C" void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart)
{
    if (uart == &huart2)
        uartTransport.onReceiveComplete();
}

extern "C" void HAL_UART_TxCpltCallback(UART_HandleTypeDef *uart)
{
    if (uart == &huart2)
        uartTransport.onTransmitComplete();
}

extern "C" void HAL_UART_AbortTransmitCpltCallback(UART_HandleTypeDef *uart)
{
    if (uart == &huart2)
        uartTransport.onAbortTransmitComplete();
}

extern "C" void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart)
{
    if (uart == &huart2)
        uartTransport.onError();
}
