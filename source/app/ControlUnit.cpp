#include "ControlUnit.h"
#include "ControlUnitController.h"
#include "Communication/UartTransport.h"
#include "main.h"
#include "usart.h"

#ifdef CONTROLUNIT_DEBUG_USART1
#include "DebugUart.h"
#endif

namespace
{
    constexpr ControlUnitConfig config{
        20,   // Bahn-Shunt in mΩ
        20,   // Versorgungs-Shunt in mΩ
        50,   // Verstärkung Bahnstrom
        50,   // Verstärkung Versorgungsstrom
        3300, // ADC-Referenzspannung in mV
        1500, // Kurzschlussgrenze in mA
        20    // Anzahl nötiger Überschreitungen
    };

    UartTransport moxa{huart2};
#ifdef CONTROLUNIT_DEBUG_USART1
    TXQueue debugTx{huart1};
#else
    TXQueue &debugTx = moxa.transmitter();
#endif
    ControlUnit controlUnit{config, moxa, debugTx};
    MoxaWords request{};
    MoxaFrameEncoder reply;
    uint8_t requestIndex = 0;
    TxPriority replyPriority = TxPriority::NORMAL;

    TXQueue *transmitterFor(UART_HandleTypeDef *uart)
    {
        if (uart == &huart2)
            return &moxa.transmitter();
#ifdef CONTROLUNIT_DEBUG_USART1
        if (uart == &huart1)
            return &debugTx;
#endif
        return nullptr;
    }

    bool processRequest()
    {
        if (requestIndex == request.count)
        {
            if (!moxa.tryReceiveFrame(request))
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
            moxa.sendFrame(reply, replyPriority);
        return true;
    }
}

void ControlUnit_Init(void)
{
    if (controlUnit.init() != HAL_OK)
        Error_Handler();

#ifdef CONTROLUNIT_DEBUG_USART1
    ControlUnit_DebugUartInit();
#endif
    HAL_NVIC_SetPriority(USART2_IRQn, 2, 0);
    moxa.init();
}

void ControlUnit_Tick(void)
{
    controlUnit.tick();

    if (!processRequest())
        controlUnit.tickDebug();

    moxa.tick();
#ifdef CONTROLUNIT_DEBUG_USART1
    debugTx.tick();
#endif
}

extern "C" void TIM2_IRQHandler(void)
{
    controlUnit.onRailTimerInterrupt();
}

extern "C" void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart)
{
    if (uart == &huart2)
        moxa.onReceiveComplete();
}

extern "C" void HAL_UART_TxCpltCallback(UART_HandleTypeDef *uart)
{
    if (auto *tx = transmitterFor(uart))
        tx->onTxComplete();
}

extern "C" void HAL_UART_AbortTransmitCpltCallback(UART_HandleTypeDef *uart)
{
    if (auto *tx = transmitterFor(uart))
        tx->onAbortComplete();
}

extern "C" void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart)
{
    if (uart == &huart2)
        moxa.onError();
#ifdef CONTROLUNIT_DEBUG_USART1
    else if (uart == &huart1)
        debugTx.onUartError(HAL_UART_GetError(uart));
#endif
}
