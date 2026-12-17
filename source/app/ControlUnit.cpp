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

    UartTransport moxa{board::moxa};
#ifdef CONTROLUNIT_SEPARATE_DEBUG
    TXQueue debugTx{board::debug};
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
        if (uart == &board::moxa)
            return &moxa.transmitter();
#ifdef CONTROLUNIT_SEPARATE_DEBUG
        if (uart == &board::debug)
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
    HAL_NVIC_SetPriority(board::moxaIrq, 2, 0);
    moxa.init();
}

void ControlUnit_Tick(void)
{
    controlUnit.tick();

    if (!processRequest())
        controlUnit.tickDebug();

    moxa.tick();
#ifdef CONTROLUNIT_SEPARATE_DEBUG
    debugTx.tick();
#endif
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
    if (uart == &board::moxa)
        moxa.onError();
#ifdef CONTROLUNIT_SEPARATE_DEBUG
    else if (uart == &board::debug)
        debugTx.onUartError(HAL_UART_GetError(uart));
#endif
}
