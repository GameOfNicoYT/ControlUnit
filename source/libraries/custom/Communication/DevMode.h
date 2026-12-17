#pragma once

#include "MoxaFrame.h"

class UartTransport;
class TXQueue;

enum class DebugMode
{
    NO_DEBUG,
    PARTIAL_DEBUG,
    FULL_DEBUG,
};

enum class DebugID : uint8_t
{
    // Partial
    SYSTEM_STATE = 0x0,
    ERROR_CODE = 0x1,
    RAIL_POWER_STATE = 0x2,
    SUPPLY_VOLTAGE = 0x3,
    SUPPLY_CURRENT = 0x4,
    RAIL_CURRENT = 0x5,
    SHORT_CIRCUIT_COUNT = 0x6,
    UPTIME = 0x7,

    // Full
    TICK_DURATION = 0x8,
    MAX_TICK_DURATION = 0x9,
    UART_RX_COUNT = 0xA,
    UART_TX_COUNT = 0xB,
    UART_ERROR_COUNT = 0xC,
    DEBUG_DROP_COUNT = 0xD,

    // extra
    EXTENDED = 0xE,
    RESERVED = 0xF
};

enum class ExtendedDebugID : uint8_t
{
    SYSTEM_RESET_REASON = 0x00,

    SUPPLY_VOLTAGE_RAW = 0x10,
    SUPPLY_CURRENT_RAW = 0x11,

    RAIL_CURRENT_RAW = 0x20,
    RAIL_OUTPUT_ENABLED = 0x21,
    RAIL_OUTPUT_LOCKED = 0x22,
    RAIL_HIGH_COUNT = 0x23,
    RAIL_HIGH_MIN_MA = 0x24,
    RAIL_HIGH_MEAN_MA = 0x25,
    RAIL_HIGH_MAX_MA = 0x26,
    ADC_PROCESSED_PAIRS = 0x27,
    ADC_MEASUREMENT_FAULT = 0x28,
    ADC_SUPPLY_MA = 0x29,
    ADC_RAIL_MA = 0x2A,

    SC_LIMIT = 0x30,
    SC_OVER_LIMIT_COUNT = 0x31,
    SC_REQUIRED_SAMPLES = 0x32,
    SC_FAULT_ACTIVE = 0x33,

    SIGNAL_PACKET_COUNT = 0x40,
    SIGNAL_PACKET_INTERVAL = 0x41,
    SIGNAL_GENERATOR_STATE = 0x42,

    CAR_1_CONTROL = 0x50,
    CAR_2_CONTROL = 0x51,
    CAR_3_CONTROL = 0x52,
    CAR_4_CONTROL = 0x53,
    CAR_5_CONTROL = 0x54,
    CAR_6_CONTROL = 0x55,

    UART_CRC_ERRORS = 0x60,
    UART_FRAMING_ERRORS = 0x61,
    UART_TIMEOUT_COUNT = 0x62,
    UART_TX_BUFFER_USAGE = 0x63,
    UART_RX_BUFFER_USAGE = 0x64,

    MIN_TICK_DURATION = 0x70,
    AVG_TICK_DURATION = 0x71,
    TICKS_PER_SECOND = 0x72,

    MCU_TEMPERATURE = 0x80,
    MCU_SUPPLY_VOLTAGE = 0x81,

    ACTIVE_DEBUG_MODE = 0x90,
    DEBUG_BUFFER_USAGE = 0x91,

    RESERVED = 0xFF
};

struct DebugTelemetry
{
    uint8_t railPowerState;
    uint8_t faultCode;
    bool trackCurrentValid;
    bool supplyCurrentValid;
    uint32_t trackCurrent_mA;
    uint32_t supplyCurrent_mA;
    uint16_t processedPairs;
    bool measurementFault;
    bool pairValid;
    uint16_t supplyRaw;
    uint16_t railRaw;
    uint16_t pairedSupply_mA;
    uint16_t pairedRail_mA;
};

class DevMode
{
public:
    DevMode(const UartTransport &moxa, TXQueue &debugTx) : moxa_(moxa), debugTx_(debugTx) {}

    void setMode(DebugMode mode, uint32_t now);
    void recordHighCurrent(uint32_t current_mA);
    bool isDue(uint32_t now) const;
    void advanceFullDebug();
    void send(const DebugTelemetry &telemetry, uint32_t now);

private:
    void sendPartialDebug(const DebugTelemetry &telemetry, uint32_t uptime_s);
    void sendFullDebug(const DebugTelemetry &telemetry, uint32_t uptime_s);
    void sendDebugValue(DebugID id, uint32_t value);
    void sendDebugValue(ExtendedDebugID id, uint16_t value);

    const UartTransport &moxa_;
    TXQueue &debugTx_;
    MoxaWords fullDebug_{};
    MoxaFrameEncoder fullDebugEncoder_;
    uint8_t fullDebugIndex_ = 0;
    uint32_t lastDebugTick_ = 0;
    DebugMode mode_ = DebugMode::NO_DEBUG;
    struct HighCurrentWindow
    {
        uint32_t sum = 0;
        uint16_t count = 0;
        uint16_t min = UINT16_MAX;
        uint16_t max = 0;
    } high_{};
};
