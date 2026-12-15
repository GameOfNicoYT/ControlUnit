#include "DevMode.h"
#include "UartTransport.h"

namespace
{
class FullDebugSequence
{
public:
    FullDebugSequence(MoxaWords &frame, DebugID id, uint16_t value) : frame_(frame)
    {
        frame_.words[0] = 0xFFF0 | static_cast<uint8_t>(id);
        frame_.words[1] = value;
        frame_.count = 2;
    }

    void append(DebugID id, uint32_t value)
    {
        const uint8_t z = static_cast<uint8_t>(id);
        if (z >= 0xE || value > 0xFFFFFF)
            return;

        if (value <= 0xFFF)
            appendWords(static_cast<uint16_t>((z << 12) | value), 0, 1);
        else
            appendWords(0xF000 | (z << 8) | (value >> 16), static_cast<uint16_t>(value), 2);
    }

    void append(ExtendedDebugID id, uint16_t value)
    {
        const uint8_t z = static_cast<uint8_t>(id);
        if (z != 0xFF)
            appendWords(0xFE00 | z, value, 2);
    }

    void finish()
    {
        if (overflow_)
            frame_.count = 0;
        else
            frame_.words[frame_.count++] = 0xFFFF;
    }

private:
    void appendWords(uint16_t first, uint16_t second, uint8_t wordCount)
    {
        if (frame_.count + wordCount >= Moxa::maxWordCount)
        {
            overflow_ = true;
            return;
        }
        frame_.words[frame_.count++] = first;
        if (wordCount == 2)
            frame_.words[frame_.count++] = second;
    }

    MoxaWords &frame_;
    bool overflow_ = false;
};
}

void DevMode::setMode(DebugMode mode, uint32_t now)
{
    mode_ = mode;
    high_ = {};
    fullDebug_.count = 0;
    lastDebugTick_ = now;
}

// Main loop only, after the safety check. A 16-bit count bounds the 32-bit sum.
void DevMode::recordHighCurrent(uint32_t current_mA)
{
    if (mode_ != DebugMode::FULL_DEBUG || current_mA > UINT16_MAX || high_.count == UINT16_MAX)
        return;
    const auto sample = static_cast<uint16_t>(current_mA);
    ++high_.count;
    high_.sum += sample;
    if (sample < high_.min)
        high_.min = sample;
    if (sample > high_.max)
        high_.max = sample;
}

bool DevMode::isDue(uint32_t now) const
{
    return mode_ != DebugMode::NO_DEBUG && fullDebug_.count == 0 &&
        now - lastDebugTick_ >= (mode_ == DebugMode::PARTIAL_DEBUG ? 250U : 100U);
}

void DevMode::advanceFullDebug()
{
    constexpr uint8_t wordsPerTick = 4;
    for (uint8_t i = 0; i < wordsPerTick && fullDebug_.count != 0; ++i)
    {
        fullDebugEncoder_.append(fullDebug_.words[fullDebugIndex_++]);
        if (fullDebugIndex_ == fullDebug_.count)
        {
            transport_.sendFrame(fullDebugEncoder_, TxPriority::FULL);
            fullDebug_.count = 0;
        }
    }
}

void DevMode::send(const DebugTelemetry &telemetry, uint32_t now)
{
    lastDebugTick_ = now;
    if (mode_ == DebugMode::PARTIAL_DEBUG)
        sendPartialDebug(telemetry, now / 1000);
    else if (mode_ == DebugMode::FULL_DEBUG)
        sendFullDebug(telemetry, now / 1000);
}

void DevMode::sendDebugValue(DebugID id, uint32_t value)
{
    const uint8_t z = static_cast<uint8_t>(id);
    if (z >= 0xE || value > 0xFFFFF)
        return;

    uint16_t words[2];
    if (value <= 0xFF)
    {
        words[0] = 0xF000 | (z << 8) | value;
        transport_.sendWords(words, 1, TxPriority::PARTIAL);
    }
    else
    {
        words[0] = 0xFF00 | (z << 4) | (value >> 16);
        words[1] = static_cast<uint16_t>(value);
        transport_.sendWords(words, 2, TxPriority::PARTIAL);
    }
}

void DevMode::sendDebugValue(ExtendedDebugID id, uint16_t value)
{
    const uint8_t z = static_cast<uint8_t>(id);
    if (z != 0xFF)
    {
        const uint16_t words[] = {static_cast<uint16_t>(0xFE00 | z), value};
        transport_.sendWords(words, 2, TxPriority::PARTIAL);
    }
}

void DevMode::sendPartialDebug(const DebugTelemetry &telemetry, uint32_t uptime_s)
{
    sendDebugValue(DebugID::RAIL_POWER_STATE, telemetry.railPowerState);
    sendDebugValue(DebugID::ERROR_CODE, telemetry.faultCode);
    if (telemetry.trackCurrentValid)
        sendDebugValue(DebugID::RAIL_CURRENT, telemetry.trackCurrent_mA);
    if (telemetry.supplyCurrentValid)
        sendDebugValue(DebugID::SUPPLY_CURRENT, telemetry.supplyCurrent_mA);
    sendDebugValue(DebugID::UPTIME, uptime_s);
    sendDebugValue(ExtendedDebugID::UART_CRC_ERRORS, static_cast<uint16_t>(transport_.crcErrors()));
}

void DevMode::sendFullDebug(const DebugTelemetry &telemetry, uint32_t uptime_s)
{
    FullDebugSequence sequence(fullDebug_, DebugID::RAIL_POWER_STATE, telemetry.railPowerState);
    sequence.append(DebugID::ERROR_CODE, telemetry.faultCode);
    if (telemetry.trackCurrentValid)
        sequence.append(DebugID::RAIL_CURRENT, telemetry.trackCurrent_mA);
    if (telemetry.supplyCurrentValid)
        sequence.append(DebugID::SUPPLY_CURRENT, telemetry.supplyCurrent_mA);
    sequence.append(DebugID::UPTIME, uptime_s);
    sequence.append(DebugID::UART_RX_COUNT, transport_.receivedFrames());
    sequence.append(DebugID::UART_TX_COUNT, transport_.transmittedFrames());
    sequence.append(DebugID::UART_ERROR_COUNT, transport_.uartErrors());
    sequence.append(DebugID::DEBUG_DROP_COUNT, transport_.droppedDebugFrames());
    sequence.append(ExtendedDebugID::UART_CRC_ERRORS, static_cast<uint16_t>(transport_.crcErrors()));
    sequence.append(ExtendedDebugID::UART_FRAMING_ERRORS, static_cast<uint16_t>(transport_.framingErrors()));
    sequence.append(ExtendedDebugID::UART_TIMEOUT_COUNT, static_cast<uint16_t>(transport_.receiveTimeouts()));
    sequence.append(ExtendedDebugID::ADC_PROCESSED_PAIRS, telemetry.processedPairs);
    sequence.append(ExtendedDebugID::ADC_MEASUREMENT_FAULT, telemetry.measurementFault);
    if (telemetry.pairValid)
    {
        sequence.append(ExtendedDebugID::SUPPLY_CURRENT_RAW, telemetry.supplyRaw);
        sequence.append(ExtendedDebugID::RAIL_CURRENT_RAW, telemetry.railRaw);
        sequence.append(ExtendedDebugID::ADC_SUPPLY_MA, telemetry.pairedSupply_mA);
        sequence.append(ExtendedDebugID::ADC_RAIL_MA, telemetry.pairedRail_mA);
    }
    sequence.append(ExtendedDebugID::RAIL_HIGH_COUNT, high_.count);
    if (high_.count != 0)
    {
        sequence.append(ExtendedDebugID::RAIL_HIGH_MIN_MA, high_.min);
        sequence.append(ExtendedDebugID::RAIL_HIGH_MEAN_MA, static_cast<uint16_t>(high_.sum / high_.count));
        sequence.append(ExtendedDebugID::RAIL_HIGH_MAX_MA, high_.max);
    }
    high_ = {};
    sequence.finish();
    fullDebugEncoder_.begin(fullDebug_.count);
    fullDebugIndex_ = 0;
}
