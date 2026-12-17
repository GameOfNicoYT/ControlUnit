#include "ControlUnit.h"
#include "Communication/MoxaFrame.h"
#include "Rails/CurrentSensors.h"
#include "Rails/RailShortCircuitDetector.h"
#include "Board.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <vector>

extern "C" void HAL_UART_RxCpltCallback(UART_HandleTypeDef *handle);
extern "C" void HAL_UART_TxCpltCallback(UART_HandleTypeDef *handle);
extern "C" void HAL_UART_ErrorCallback(UART_HandleTypeDef *handle);
extern "C" void HAL_UART_AbortTransmitCpltCallback(UART_HandleTypeDef *handle);
extern "C" void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *handle);
#ifdef STM32G070xx
extern "C" void TIM3_IRQHandler();
#else
extern "C" void TIM2_IRQHandler();
#endif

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

TxCapture moxaTx{board::moxa};
#ifdef CONTROLUNIT_SEPARATE_DEBUG
TxCapture debugTx{board::debug};
DMA_HandleTypeDef debugDma{};
unsigned debugAborts = 0;
#else
TxCapture &debugTx = moxaTx;
#endif
uint16_t testTrackAdc = 0;
uint16_t testSupplyAdc = 0;
bool dmaCompletes = true;
bool stuckLow = false;
uint16_t *adcBuffer = nullptr;
DMA_HandleTypeDef uartDma{};
DMA_HandleTypeDef adcDma{};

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
    unsigned pgCount = 0;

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
        else if (halfBits_ == 20 && address == 7)
        {
            require(word_ == (pgCount % 2 == 0 ? 0x3C8 : 0x3D8),
                    "PG must alternate in normal operation on PA8");
            ++pgCount;
        }
        halfBits_ = 0;
        word_ = 0;
    }

private:
    bool firstHigh_ = false;
    unsigned halfBits_ = 0;
    uint16_t word_ = 0;
};

void runUntilUs(uint32_t end_us, PacketCapture &capture);

void feed(const std::vector<uint16_t> &words, bool corrupt = false, int overrunAt = -1,
          PacketCapture *capture = nullptr)
{
    MoxaFrameEncoder encoder;
    require(encoder.begin(static_cast<uint8_t>(words.size())), "Invalid test request");
    for (uint16_t word : words)
        require(encoder.append(word), "Could not encode test request");

    for (uint16_t index = 0; index < encoder.size(); ++index)
    {
        if (capture)
            runUntilUs(now_us + 87, *capture);
        require(rx != nullptr, "UART was not ready for a request");
        *rx = encoder.data()[index];
        if (corrupt && index == encoder.size() - 1)
            *rx ^= 1;
        rx = nullptr;
        board::moxa.RxState = HAL_UART_STATE_READY;
        if (index == overrunAt)
            board::moxa.ErrorCode = HAL_UART_ERROR_ORE;
        HAL_UART_RxCpltCallback(&board::moxa);
        if (index == overrunAt)
            HAL_UART_ErrorCallback(&board::moxa);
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

void sendWord(uint16_t request, uint16_t expected, PacketCapture *capture = nullptr)
{
    feed({request}, false, -1, capture);
    ControlUnit_Tick();
    const auto response = readReply();
    if (response != std::vector<uint16_t>{expected})
        std::cerr << std::hex << "Request 0x" << request << ", expected 0x" << expected << '\n';
    require(response == std::vector<uint16_t>{expected}, "Unexpected UART reply");
}

void runUntilUs(uint32_t end_us, PacketCapture &capture)
{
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
#ifdef STM32G070xx
        TIM3_IRQHandler();
#else
        TIM2_IRQHandler();
#endif

        if (signal)
            capture.record((gpio.levels & board::railPin) != 0, static_cast<uint16_t>(timer.CCR1 - now_us));
        if (sample && dmaCompletes)
        {
            adcBuffer[0] = testSupplyAdc;
            adcBuffer[1] = testTrackAdc;
            HAL_ADC_ConvCpltCallback(&board::adc);
        }
        ControlUnit_Tick();
    }
    now_us = end_us;
    timer.CNT = static_cast<uint16_t>(now_us);
    ControlUnit_Tick();
}

void runUntil(uint32_t time_ms, PacketCapture &capture)
{
    runUntilUs(time_ms * 1000, capture);
}

void testLiveControl()
{
    PacketCapture capture;
    testTrackAdc = 1861; // R010, gain 50: 2999 mA after integer conversion
    sendWord(0x0100, 0x3000, &capture);
    sendWord(0x1000, 0x4000, &capture);
    sendWord(0x2001, 0x3000, &capture);
    for (unsigned car = 0; car < 6; ++car)
    {
        sendWord(0x0100, 0x3000, &capture);
        sendWord(static_cast<uint16_t>(0xA010 | (car << 8)), 0x30FF, &capture);
    }

    // Let ADC and rail events occur between request bytes and across many timer wraps.
    for (unsigned i = 1; i <= 240; ++i)
    {
        runUntilUs(now_us + 250000, capture);
        sendWord(0x0100, 0x3000, &capture);
        if (i % 8 == 0)
        {
            sendWord(0x0100, 0x3000, &capture);
            sendWord(0x1000, 0x4001, &capture);
        }
    }
    require(capture.pgCount >= 800, "Missing PG packets during live control");
    for (unsigned car = 0; car < 6; ++car)
        require(capture.cars[car].size() >= 790 &&
                capture.cars[car].back() == (0x222 | (car << 6)),
                "A car lost its speed during the live-control sequence");
    sendWord(0x2000, 0x3000, &capture);
    require(gpio.levels == 0 && (timer.DIER & TIM_IT_CC1) == 0, "Rail remained active");

    // A brief spike must be visible even when the last sample is back to normal.
    PacketCapture overload;
    testSupplyAdc = 4095;
    sendWord(0x2AFA, 0x30FF);
    sendWord(0x2001, 0x3000, &overload);
    const uint32_t start = now_us;
    runUntilUs(start + 45000, overload);
    testTrackAdc = 1862; // First ADC code above 3000 mA with R010
    runUntilUs(start + 48000, overload);
    testTrackAdc = 1861;
    runUntilUs(start + 110000, overload);
    const auto window = readReply(debugTx);
    const std::vector<uint16_t> pair{0xFE11, 4095, 0xFE20, 1861, 0xFE29, 6600, 0xFE2A, 2999};
    require(std::search(window.begin(), window.end(), pair.begin(), pair.end()) != window.end(),
            "ADC raw codes and processed currents must match");
    const auto count = std::find(window.begin(), window.end(), 0xFE23);
    require(window.size() >= 12 && window[0] == 0xFFF2 && window[1] == 1 && window.end() - count == 9 &&
            count[1] > 200 && count[1] <= 250 &&
            count[2] == 0xFE24 && count[3] == 2999 &&
            count[4] == 0xFE25 && count[5] == 2999 &&
            count[6] == 0xFE26 && count[7] == 3001 && count[8] == 0xFFFF,
            "Full debug missed a transient between snapshots");
    testTrackAdc = 1862;
    testSupplyAdc = 1000;
    runUntilUs(now_us + 15000, overload);
    require(gpio.levels == 0 && (timer.DIER & TIM_IT_CC1) == 0,
            "Rail remained active at 3001 mA (R010)");
    sendWord(0x1000, 0x4002);
    sendWord(0x1100, 0x4101);
#ifdef STM32G070xx
    require(GPIOD->levels == LED_FAULT_Pin, "Trip must light FAULT and clear RAIL");
#endif
    sendWord(0x2001, 0x3003);
    testTrackAdc = 0;
    testSupplyAdc = 8;
    runUntilUs(start + 210000, overload);
    const auto fault = readReply(debugTx);
    const std::vector<uint16_t> tripPair{0xFE11, 1000, 0xFE20, 1862, 0xFE29, 1611, 0xFE2A, 3001};
    require(std::search(fault.begin(), fault.end(), tripPair.begin(), tripPair.end()) != fault.end(),
            "The trip sample was overwritten by a disabled-rail sample");
    const auto samples = std::find(fault.begin(), fault.end(), 0xFE23);
    require(fault.size() >= 12 && fault[0] == 0xFFF2 && fault[1] == 0xFF && fault[2] == 0x1001 &&
            fault.end() - samples == 9 && samples[1] >= 20 && samples[1] < 60 && samples[7] == 3001,
            "Full debug lost the trip or failed to reset the sample window");
    runUntilUs(start + 310000, overload);
    const auto off = readReply(debugTx);
    const std::vector<uint16_t> offPair{0xFE11, 8, 0xFE20, 0, 0xFE29, 12, 0xFE2A, 0};
    require(std::search(off.begin(), off.end(), offPair.begin(), offPair.end()) != off.end(),
            "ADC diagnostics must refresh at rail OFF, including zero readings");
    sendWord(0x2AFF, 0x30FF);
}
}

RCC_TypeDef *const RCC = &rcc;
#ifdef STM32G070xx
GPIO_TypeDef indicators{};
GPIO_TypeDef *const GPIOD = &indicators;
GPIO_TypeDef *const GPIOB = &gpio;
UART_HandleTypeDef huart1{&uartDma};
#ifdef CONTROLUNIT_SEPARATE_DEBUG
UART_HandleTypeDef huart2{&debugDma};
#else
UART_HandleTypeDef huart2{};
#endif
ADC_HandleTypeDef hadc1{&adcDma};
TIM_HandleTypeDef htim3{{63, UINT16_MAX}, &timer};
uint32_t HAL_RCC_GetPCLK1Freq() { return 64000000; }
HAL_StatusTypeDef HAL_ADCEx_Calibration_Start(ADC_HandleTypeDef *) { return HAL_OK; }
#else
HAL_StatusTypeDef HAL_ADCEx_Calibration_Start(ADC_HandleTypeDef *, uint32_t) { return HAL_OK; }
GPIO_TypeDef *const GPIOA = &gpio;
TIM_TypeDef *const TIM2 = &timer;
UART_HandleTypeDef huart2{&uartDma};
#ifdef CONTROLUNIT_SEPARATE_DEBUG
UART_HandleTypeDef huart1;
void ControlUnit_DebugUartInit()
{
    huart1.hdmatx = &debugDma;
}
#endif
ADC_HandleTypeDef hadc{&adcDma};
TIM_HandleTypeDef htim2{{15, UINT16_MAX}, &timer};

uint32_t HAL_RCC_GetPCLK1Freq() { return 16000000; }
#endif

extern "C" void Error_Handler()
{
    require(false, "ControlUnit initialization failed");
}

uint32_t __get_PRIMASK() { return interruptMask; }
void __disable_irq() { interruptMask = 1; }
void __set_PRIMASK(uint32_t mask) { interruptMask = mask; }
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
#ifdef STM32G070xx
    require((port == GPIOB && pin == GPIO_PIN_13) ||
            (port == GPIOD && (pin == GPIO_PIN_8 || pin == GPIO_PIN_9)), "Unexpected V2 output");
#else
    require(port == GPIOA && pin == GPIO_PIN_8, "Unexpected V1 output");
#endif
    if (level == GPIO_PIN_SET)
        port->levels |= pin;
    else
        port->levels &= ~pin;
}

GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port, uint16_t pin)
{
    if (stuckLow)
        return GPIO_PIN_RESET;
    return (port->levels & pin) != 0 ? GPIO_PIN_SET : GPIO_PIN_RESET;
}

HAL_StatusTypeDef HAL_ADC_Start_DMA(ADC_HandleTypeDef *handle, uint32_t *data, uint32_t size)
{
    if (size != 2)
        return HAL_ERROR;
    adcBuffer = reinterpret_cast<uint16_t *>(data);
    handle->DMA_Handle->interrupts = DMA_IT_TC | DMA_IT_HT | DMA_IT_TE;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *handle, uint8_t *data, uint16_t size)
{
    if (handle != &board::moxa || size != 1 || rx != nullptr)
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
#ifdef CONTROLUNIT_SEPARATE_DEBUG
    if (handle == &board::debug)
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

void testCurrentConversion()
{
    CurrentSensor sensor(10, 10, 50, 50, 3300);
    CurrentSensor legacy(20, 20, 50, 50, 3300);
    CurrentSensor alternate(10, 5, 25, 50, 3000);
    RailLevel level{};
    uint32_t current = 0;
    for (uint16_t raw = 0; raw <= 4095; ++raw)
    {
        const uint32_t expected = static_cast<uint32_t>(
            (uint64_t{raw} * 3300 * 1000) / (4095 * 50 * 10));
        const RailLevel sampled = (raw & 1) ? RailLevel::HIGH : RailLevel::LOW;
        sensor.updateTrack(raw, sampled);
        sensor.updateSupply(raw);
        require(sensor.takeTrackSample(current, level) && current == expected && level == sampled,
                "Deferred track conversion changed the reading or the sampled level");
        require(!sensor.takeTrackSample(current, level), "Track sample was consumed twice");
        require(sensor.readSupplySample(current) && current == expected,
                "Deferred supply conversion changed the reading");

        legacy.updateTrack(raw, sampled);
        require(legacy.takeTrackSample(current, level) && current == (raw * 3300U) / 4095U,
                "20 milliohm conversion changed");

        alternate.updateTrack(raw, sampled);
        alternate.updateSupply(raw);
        const uint32_t scaled = static_cast<uint32_t>(
            (uint64_t{raw} * 3000 * 1000) / (4095 * 25 * 10));
        require(alternate.takeTrackSample(current, level) && current == scaled &&
                alternate.readSupplySample(current) && current == scaled,
                "Non-default sensor scaling changed");
    }

    sensor.updateTrack(4096, RailLevel::HIGH);
    sensor.updateSupply(4096);
    require(!sensor.takeTrackSample(current, level) && !sensor.readSupplySample(current),
            "Out-of-range ADC data accepted");
    sensor.updateTrack(4095, RailLevel::HIGH);
    sensor.updateSupply(4095);
    sensor.onAdcError();
    require(!sensor.takeTrackSample(current, level) && !sensor.readSupplySample(current),
            "ADC error left a stale sample available");

    RailShortCircuitDetector detector(1500, 20);
    for (int i = 0; i < 19; ++i)
        require(detector.check(1501, true) == HAL_OK, "Overcurrent tripped too early");
    sensor.updateTrack(931, RailLevel::HIGH);
    require(sensor.takeTrackSample(current, level) && current == 1500 &&
            detector.check(current, true) == HAL_OK, "1500 mA must reset the counter");
    for (int i = 1; i <= 20; ++i)
    {
        require(detector.check(0, false) == HAL_OK, "LOW must skip the sample");
        sensor.updateTrack(932, RailLevel::HIGH); // 1502 mA
        require(sensor.takeTrackSample(current, level) && current == 1502 &&
                detector.check(current, level == RailLevel::HIGH) == (i == 20 ? HAL_ERROR : HAL_OK),
                "Trip threshold or sample count changed");
    }
}

int main(int argc, char **argv)
{
    testCurrentConversion();
    ControlUnit_Init();
    require(adcDma.interrupts == (DMA_IT_TC | DMA_IT_TE),
            "ADC must keep completion and error IRQs and skip half transfers");
    if (argc == 2 && std::string_view(argv[1]) == "--live-control")
    {
        testLiveControl();
        return 0;
    }

    PacketCapture startup;
    if (argc == 2 && std::string_view(argv[1]) == "--current-loss")
    {
        dmaCompletes = false;
        runUntil(5, startup);
        sendWord(0x0100, 0x3000);
        sendWord(0x2001, 0x3003);
        sendWord(0x1100, 0x4102);
        require(gpio.levels == 0 && !(timer.DIER & TIM_IT_CC1), "Enabled with no DMA");
        dmaCompletes = true;
        runUntil(10, startup);
        sendWord(0x2001, 0x3003);
        sendWord(0xF000, 0x30FF);
        sendWord(0x2001, 0x3000);
        runUntil(17, startup);
        sendWord(0x1000, 0x4001);
        dmaCompletes = false;
        runUntil(19, startup);
        sendWord(0x1100, 0x4102);
        require(gpio.levels == 0 && !(timer.DIER & TIM_IT_CC1), "Missing DMA left output on");
        sendWord(0xF000, 0x30FF);
        sendWord(0x2001, 0x3003);
        dmaCompletes = true;
        stuckLow = true;
        runUntil(24, startup);
        sendWord(0xF000, 0x30FF);
        sendWord(0x2001, 0x3000);
        PacketCapture low;
        runUntil(28, low);
        sendWord(0x1100, 0x4102);
        require(gpio.levels == 0 && !(timer.DIER & TIM_IT_CC1), "LOW-only samples left output on");
        return 0;
    }

    runUntilUs(600, startup);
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

    // One damaged keepalive must neither refresh the watchdog nor stall the next request.
    feed({0x0100}, false, 3);
    ControlUnit_Tick();
    require(moxaTx.data == nullptr && rx != nullptr, "Overrun produced an ACK or left RX disarmed");
    sendWord(0x1000, 0x4001);
    runUntil(1249, capture);
    sendWord(0x1000, 0x4001);
    runUntil(1250, capture);
    require(gpio.levels == 0 && (timer.DIER & TIM_IT_CC1) == 0,
                           "Heartbeat timeout must stop the rail output and signal interrupt");
    sendWord(0x1000, 0x4002);
    sendWord(0x1100, 0x4103);
    sendWord(0x0100, 0x3000);
    sendWord(0x1000, 0x4000);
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
    sendWord(0x0100, 0x3000);
    sendWord(0x2001, 0x3003);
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
    sendWord(0x0100, 0x3000);
    sendWord(0x2001, 0x3003);
    sendWord(0xF000, 0x30FF);

    sendWord(0x2A00, 0x30FF);
    runUntilUs(now_us + 249900, startup);
    adcBuffer[0] = 3000;
    HAL_ADC_ConvCpltCallback(&board::adc);
    now_us += 100;
    ControlUnit_Tick();
#ifdef CONTROLUNIT_SEPARATE_DEBUG
    const auto *activeDebug = debugTx.data;
    require(activeDebug != nullptr && moxaTx.data == nullptr, "Partial debug must use the debug port only");
    sendWord(0x1000, 0x4000);
    require(debugTx.data == activeDebug, "MOXA completion released the debug DMA buffer");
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
    for (unsigned tick = 0; tick < 16 && debugTx.data == nullptr; ++tick)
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

#ifdef CONTROLUNIT_SEPARATE_DEBUG
    sendWord(0x2A00, 0x30FF);
    now_us += 250000;
    ControlUnit_Tick();
    require(debugTx.data != nullptr, "No debug DMA active for the error test");
    debugDma.ErrorCode = HAL_DMA_ERROR_TE;
    board::debug.ErrorCode = HAL_UART_ERROR_DMA;
    HAL_UART_ErrorCallback(&board::debug);
    sendWord(0x1000, 0x4000);
    require(debugAborts == 1 && debugTx.data == nullptr,
            "Debug DMA error did not abort the debug frame");
    ControlUnit_Tick();
    require(readReply(debugTx) == std::vector<uint16_t>{0xF100},
            "Debug did not resume after the abort callback");
#endif
}
