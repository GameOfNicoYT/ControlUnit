#include "ControlUnit.h"
#include "ControlUnitController.h"
#include "Communication/UartTransport.h"
#include "Board.h"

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

    UartTransport uartTransport{board::moxa};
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

    HAL_NVIC_SetPriority(board::moxaIrq, 2, 0);
    uartTransport.init();
}

void ControlUnit_Tick(void)
{
    controlUnit.tick();

    if (!processRequest())
        controlUnit.tickDebug();

    uartTransport.tick();
#if defined(STM32G070xx)
    static auto displayed = RailPowerState::OFF;
    const auto state = controlUnit.railState();
    if (displayed != state)
    {
        displayed = state;
        const bool active = state == RailPowerState::ON;
        const bool fault = !active && state != RailPowerState::OFF;
        HAL_GPIO_WritePin(LED_RAIL_GPIO_Port, LED_RAIL_Pin, active ? GPIO_PIN_SET : GPIO_PIN_RESET);
        HAL_GPIO_WritePin(LED_FAULT_GPIO_Port, LED_FAULT_Pin, fault ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }
#endif
}

#if defined(STM32G070xx)
extern "C" void TIM3_IRQHandler(void)
#else
extern "C" void TIM2_IRQHandler(void)
#endif
{
    controlUnit.onRailTimerInterrupt();
}

extern "C" void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart)
{
    if (uart == &board::moxa)
        uartTransport.onReceiveComplete();
}

extern "C" void HAL_UART_TxCpltCallback(UART_HandleTypeDef *uart)
{
    if (uart == &board::moxa)
        uartTransport.onTransmitComplete();
}

extern "C" void HAL_UART_AbortTransmitCpltCallback(UART_HandleTypeDef *uart)
{
    if (uart == &board::moxa)
        uartTransport.onAbortTransmitComplete();
}

extern "C" void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart)
{
    if (uart == &board::moxa)
        uartTransport.onError();
}
