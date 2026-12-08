#include "ControlUnit.h"
#include "Communication/MoxaFrame.h"
#include "adc.h"
#include "tim.h"
#include "usart.h"
#ifdef CONTROLUNIT_DEBUG_USART1
#include "DebugUart.h"
#endif

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <vector>

extern "C" void HAL_UART_RxCpltCallback(UART_HandleTypeDef *handle);
extern "C" void HAL_UART_TxCpltCallback(UART_HandleTypeDef *handle);
extern "C" void HAL_UART_ErrorCallback(UART_HandleTypeDef *handle);
extern "C" void HAL_UART_AbortTransmitCpltCallback(UART_HandleTypeDef *handle);
extern "C" void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *handle);
extern "C" void TIM2_IRQHandler();

namespace
{
GPIO_TypeDef gpio{};
RCC_TypeDef rcc{};
TIM_TypeDef timer{};
uint32_t now_us = 0;
uint32_t interruptMask = 0;
uint8_t *rx = nullptr;
struct TxCapture
{
    UART_HandleTypeDef &uart;
    const uint8_t *data = nullptr;
    uint16_t size = 0;
    bool busy = false;
};

TxCapture moxaTx{huart2};
#ifdef CONTROLUNIT_DEBUG_USART1
TxCapture debugTx{huart1};
DMA_HandleTypeDef debugDma{};
unsigned debugAborts = 0;
#else
TxCapture &debugTx = moxaTx;
#endif
uint16_t testTrackAdc = 0;
uint16_t *adcBuffer = nullptr;
DMA_HandleTypeDef uartDma{};

void require(bool condition, const char *message)
{
    if (!condition)
    {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

struct PacketCapture
{
    std::vector<uint16_t> cars[6];

    void record(bool high, uint16_t duration_us)
    {
        if (duration_us == 50)
        {
            if (halfBits_ % 2 == 0)
                firstHigh_ = high;
            else
            {
                require(firstHigh_ != high, "Wrong Manchester polarity on PA8");
                word_ = static_cast<uint16_t>((word_ << 1) | (firstHigh_ ? 1U : 0U));
            }
            ++halfBits_;
            return;
        }

        require(high && halfBits_ != 0 && duration_us + halfBits_ * 50 == 7500,
                "Wrong packet timing or idle level on PA8");
        const unsigned address = (word_ >> 6) & 7;
        if (halfBits_ == 20 && address < 6)
            cars[address].push_back(word_);
        halfBits_ = 0;
        word_ = 0;
    }

private:
    bool firstHigh_ = false;
    unsigned halfBits_ = 0;
    uint16_t word_ = 0;
};

void feed(const std::vector<uint16_t> &words, bool corrupt = false)
{
    MoxaFrameEncoder encoder;
    require(encoder.begin(static_cast<uint8_t>(words.size())), "Invalid test request");
    for (uint16_t word : words)
        require(encoder.append(word), "Could not encode test request");

    for (uint16_t index = 0; index < encoder.size(); ++index)
    {
        require(rx != nullptr, "UART was not ready for a request");
        *rx = encoder.data()[index];
        if (corrupt && index == encoder.size() - 1)
            *rx ^= 1;
        rx = nullptr;
        huart2.RxState = HAL_UART_STATE_READY;
        HAL_UART_RxCpltCallback(&huart2);
    }
}

std::vector<uint16_t> readReply(TxCapture &wire = moxaTx)
{
    require(wire.data != nullptr, "No UART reply on the expected port");
    MoxaFrameDecoder decoder;
    MoxaWords response{};
    for (uint16_t index = 0; index < wire.size; ++index)
    {
        const bool valid = decoder.push(wire.data[index], response);
        require(valid == (index == wire.size - 1), "UART reply was not exactly one complete frame");
    }
    wire.data = nullptr;
    HAL_UART_TxCpltCallback(&wire.uart);
    return {response.words, response.words + response.count};
}

void sendWord(uint16_t request, uint16_t expected)
{
    feed({request});
    ControlUnit_Tick();
    const auto response = readReply();
    if (response != std::vector<uint16_t>{expected})
        std::cerr << std::hex << "Request 0x" << request << ", expected 0x" << expected << '\n';
    require(response == std::vector<uint16_t>{expected}, "Unexpected UART reply");
}

void runUntil(uint32_t time_ms, PacketCapture &capture)
{
    const uint32_t end_us = time_ms * 1000;
    while (now_us < end_us)
    {
        const auto sampleDelay = static_cast<uint16_t>(timer.CCR4 - now_us);
        const uint32_t signalDelay = (timer.DIER & TIM_IT_CC1) != 0
            ? static_cast<uint16_t>(timer.CCR1 - now_us) : 65536;
        const uint32_t delay = std::min<uint32_t>(signalDelay, sampleDelay);
        require(delay != 0, "Timer did not schedule the next compare");
        if (delay > end_us - now_us)
            break;

        now_us += delay;
        timer.CNT = static_cast<uint16_t>(now_us);
        const bool sample = delay == sampleDelay;
        const bool signal = delay == signalDelay;
        timer.SR = (sample ? TIM_FLAG_CC4 : 0) | (signal ? TIM_FLAG_CC1 : 0);
        TIM2_IRQHandler();

        if (signal)
            capture.record((gpio.levels & GPIO_PIN_8) != 0, static_cast<uint16_t>(timer.CCR1 - now_us));
        if (sample)
        {
            adcBuffer[0] = 0;
            adcBuffer[1] = testTrackAdc;
            HAL_ADC_ConvCpltCallback(&hadc);
        }
        ControlUnit_Tick();
    }
    now_us = end_us;
    timer.CNT = static_cast<uint16_t>(now_us);
    ControlUnit_Tick();
}
}

GPIO_TypeDef *const GPIOA = &gpio;
RCC_TypeDef *const RCC = &rcc;
TIM_TypeDef *const TIM2 = &timer;
UART_HandleTypeDef huart2{&uartDma};
#ifdef CONTROLUNIT_DEBUG_USART1
UART_HandleTypeDef huart1;
void ControlUnit_DebugUartInit()
{
    huart1.hdmatx = &debugDma;
}
#endif
ADC_HandleTypeDef hadc;
TIM_HandleTypeDef htim2{{15, UINT16_MAX}, &timer};

extern "C" void Error_Handler()
{
    require(false, "ControlUnit initialization failed");
}

uint32_t __get_PRIMASK() { return interruptMask; }
void __disable_irq() { interruptMask = 1; }
void __set_PRIMASK(uint32_t mask) { interruptMask = mask; }
uint32_t HAL_RCC_GetPCLK1Freq() { return 16000000; }
uint32_t HAL_GetTick() { return now_us / 1000; }
void HAL_NVIC_SetPriority(IRQn_Type, uint32_t, uint32_t) {}
void HAL_NVIC_ClearPendingIRQ(IRQn_Type) {}
void HAL_NVIC_EnableIRQ(IRQn_Type) {}
void HAL_NVIC_DisableIRQ(IRQn_Type) {}

HAL_StatusTypeDef HAL_TIM_OC_Start_IT(TIM_HandleTypeDef *handle, uint32_t channel)
{
    if (channel != TIM_CHANNEL_4)
        return HAL_ERROR;
    handle->Instance->DIER |= TIM_FLAG_CC4;
    return HAL_OK;
}

void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState level)
{
    if (level == GPIO_PIN_SET)
        port->levels |= pin;
    else
        port->levels &= ~pin;
}

GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port, uint16_t pin)
{
    return (port->levels & pin) != 0 ? GPIO_PIN_SET : GPIO_PIN_RESET;
}

HAL_StatusTypeDef HAL_ADCEx_Calibration_Start(ADC_HandleTypeDef *, uint32_t) { return HAL_OK; }
HAL_StatusTypeDef HAL_ADC_Start_DMA(ADC_HandleTypeDef *, uint32_t *data, uint32_t size)
{
    if (size != 2)
        return HAL_ERROR;
    adcBuffer = reinterpret_cast<uint16_t *>(data);
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *handle, uint8_t *data, uint16_t size)
{
    require(handle == &huart2, "Only USART2 should receive commands");
    if (size != 1 || rx != nullptr)
        return HAL_ERROR;
    rx = data;
    handle->RxState = HAL_UART_STATE_BUSY_RX;
    handle->ErrorCode = HAL_UART_ERROR_NONE;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_Transmit_DMA(UART_HandleTypeDef *handle, const uint8_t *data, uint16_t size)
{
    if (handle != &moxaTx.uart && handle != &debugTx.uart)
        return HAL_ERROR;
    TxCapture &wire = handle == &moxaTx.uart ? moxaTx : debugTx;
    if (size < 7 || wire.data != nullptr)
        return HAL_ERROR;
    if (wire.busy)
        return HAL_BUSY;
    wire.data = data;
    wire.size = size;
    return HAL_OK;
}

uint32_t HAL_UART_GetError(UART_HandleTypeDef *handle) { return handle->ErrorCode; }
HAL_StatusTypeDef HAL_UART_AbortTransmit_IT(UART_HandleTypeDef *handle)
{
#ifdef CONTROLUNIT_DEBUG_USART1
    if (handle == &huart1)
    {
        ++debugAborts;
        debugTx.data = nullptr;
        HAL_UART_AbortTransmitCpltCallback(handle);
        return HAL_OK;
    }
#else
    (void)handle;
#endif
    return HAL_ERROR;
}

int main()
{
    ControlUnit_Init();

    sendWord(0x0000, 0x3000);
    feed({0xFFFF}, true);
    ControlUnit_Tick();
    require(moxaTx.data == nullptr, "Corrupted command received a reply");
    sendWord(0x1000, 0x4000);
    sendWord(0x2001, 0x3003);
    sendWord(0xA351, 0x3003);
    feed({0x0100, 0x2001, 0x1000});
    ControlUnit_Tick();
    require(moxaTx.data == nullptr, "Batch replied before handling all words");
    ControlUnit_Tick();
    require(moxaTx.data == nullptr, "Batch replied before handling all words");
    ControlUnit_Tick();
    require(readReply() == std::vector<uint16_t>{0x3000, 0x3000, 0x4001},
            "Batch response did not preserve command order");
    sendWord(0xA651, 0x3002);
    sendWord(0xA351, 0x30FF);
    sendWord(0xA070, 0x30FF);

    PacketCapture capture;
    runUntil(250, capture);
    require(capture.cars[3] == std::vector<uint16_t>{0x2CA, 0x2EA, 0x2EA},
                           "A single UART command must repeat speed and pulse lane change once");
    sendWord(0x0100, 0x3000);
    sendWord(0xA390, 0x30FF);

    runUntil(500, capture);
    require(capture.cars[3].back() == 0x2F2,
                           "A new command must replace the stored speed");
    require(capture.cars[0].size() > 3 &&
                           std::all_of(capture.cars[0].begin(), capture.cars[0].end(),
                                       [](uint16_t word) { return word == 0x22E; }),
                           "Updating one car must leave the other car's command active");

    runUntil(1249, capture);
    sendWord(0x1000, 0x4001);
    runUntil(1250, capture);
    require(gpio.levels == 0 && (timer.DIER & TIM_IT_CC1) == 0,
                           "Heartbeat timeout must stop the rail output and signal interrupt");
    sendWord(0x1000, 0x4002);
    sendWord(0x1100, 0x4103);
    sendWord(0x0100, 0x3000);
    sendWord(0x2001, 0x3003);
    sendWord(0xF000, 0x30FF);
    sendWord(0x2001, 0x3000);

    PacketCapture restarted;
    runUntil(1325, restarted);
    require(restarted.cars[0] == std::vector<uint16_t>{0x220} &&
                           restarted.cars[3] == std::vector<uint16_t>{0x2E0},
                           "Re-enabling must restart all cars at speed zero");
    sendWord(0x2000, 0x3000);
    sendWord(0x1000, 0x4000);

    feed(std::vector<uint16_t>(Moxa::maxWordCount, 0x1000));
    for (unsigned tick = 0; tick < 96 && moxaTx.data == nullptr; ++tick)
        ControlUnit_Tick();
    require(readReply() == std::vector<uint16_t>(Moxa::maxWordCount, 0x4000),
            "Maximum-size command batch did not produce a matching reply");

    sendWord(0x2001, 0x3000);
    moxaTx.busy = true;
    for (unsigned i = 0; i < 16; ++i)
    {
        feed({0x1000});
        ControlUnit_Tick();
    }
    feed({0xFFFF});
    ControlUnit_Tick();
    require(gpio.levels == 0 && (timer.DIER & TIM_IT_CC1) == 0,
            "A critical shutdown depended on UART availability");
    moxaTx.busy = false;
    ControlUnit_Tick();
    require(readReply() == std::vector<uint16_t>{0x30FF}, "Critical reply did not use the reserved slot");
    for (unsigned i = 0; i < 11; ++i)
    {
        ControlUnit_Tick();
        require(readReply() == std::vector<uint16_t>{0x4001}, "Normal queue content changed");
    }
    sendWord(0x1100, 0x4102);
    sendWord(0xF000, 0x30FF);
    sendWord(0x2001, 0x3000);
    moxaTx.busy = true;
    feed({0x1000});
    ControlUnit_Tick();
    testTrackAdc = 4095;
    PacketCapture overload;
    runUntil(1375, overload);
    require(gpio.levels == 0 && (timer.DIER & TIM_IT_CC1) == 0,
            "Short circuit did not shut down the rail under UART load");
    moxaTx.busy = false;
    ControlUnit_Tick();
    require(readReply() == std::vector<uint16_t>{0x4001}, "Pending TX was lost after HAL_BUSY");
    sendWord(0x1100, 0x4101);
    sendWord(0xF000, 0x30FF);

    sendWord(0x2A00, 0x30FF);
    adcBuffer[0] = 3000;
    HAL_ADC_ConvCpltCallback(&hadc);
    now_us += 250000;
    ControlUnit_Tick();
#ifdef CONTROLUNIT_DEBUG_USART1
    const auto *activeDebug = debugTx.data;
    require(activeDebug != nullptr && moxaTx.data == nullptr, "Partial debug must use USART1 only");
    sendWord(0x1000, 0x4000);
    require(debugTx.data == activeDebug, "USART2 completion released the USART1 DMA buffer");
#endif
    require(readReply(debugTx) == std::vector<uint16_t>{0xF200}, "Partial short format is wrong");
    ControlUnit_Tick();
    require(readReply(debugTx) == std::vector<uint16_t>{0xF100}, "Partial fault status is wrong");
    ControlUnit_Tick();
    const auto current = readReply(debugTx);
    require(current.size() == 2 && current[0] == 0xFF40 && current[1] > 0xFF,
            "Partial long format is wrong");
    ControlUnit_Tick();
    require(readReply(debugTx) == std::vector<uint16_t>{0xF701}, "Partial uptime is wrong");
    ControlUnit_Tick();
    require(readReply(debugTx) == std::vector<uint16_t>{0xFE60, 1}, "Partial extended format is wrong");

    now_us = 4097000000U;
    sendWord(0xF000, 0x30FF);
    sendWord(0x2AFA, 0x30FF);
    now_us += 100000;
    for (unsigned tick = 0; tick < 10 && debugTx.data == nullptr; ++tick)
        ControlUnit_Tick();
    const auto full = readReply(debugTx);
    require(full.size() >= 4 && full[0] == 0xFFF2 && full[1] == 0 && full[2] == 0x1000 &&
            full.back() == 0xFFFF, "Full debug sequence was not sent as one frame");
    const std::vector<uint16_t> uptime{0xF700, 0x1001};
    require(std::search(full.begin(), full.end(), uptime.begin(), uptime.end()) != full.end(),
            "Full 24-bit entry missing");
    require(std::find(full.begin(), full.end(), 0xFE60) != full.end(), "Full extended entry missing");
    sendWord(0x2AFF, 0x30FF);
    now_us += 250000;
    ControlUnit_Tick();
    require(debugTx.data == nullptr && moxaTx.data == nullptr, "Developer mode did not stop sending");

#ifdef CONTROLUNIT_DEBUG_USART1
    sendWord(0x2A00, 0x30FF);
    now_us += 250000;
    ControlUnit_Tick();
    require(debugTx.data != nullptr, "No debug DMA active for the error test");
    debugDma.ErrorCode = HAL_DMA_ERROR_TE;
    huart1.ErrorCode = HAL_UART_ERROR_DMA;
    HAL_UART_ErrorCallback(&huart1);
    sendWord(0x1000, 0x4000);
    require(debugAborts == 1 && debugTx.data == nullptr,
            "USART1 DMA error did not abort the debug frame");
    ControlUnit_Tick();
    require(readReply(debugTx) == std::vector<uint16_t>{0xF100},
            "USART1 did not resume after the abort callback");
#endif
}
