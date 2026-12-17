#include "Board.h"
#include "ControlUnitController.h"

namespace
{
    constexpr uint16_t sampleInterval_us = 400;
    constexpr uint16_t sampleOffset_us = 20;
    constexpr uint16_t maxCompareLatency_us = 15;
    // Bei 400 µs Raster müssen auch bei ausgeschalteter Bahn Messpaare ankommen.
    // Für HIGH zusätzlich den Startversatz und ein komplettes PRG-Paket zulassen.
    constexpr uint32_t sampleTimeout_ms = 2;
    constexpr uint32_t highTimeout_ms = 4;
    static_assert(sampleInterval_us % SignalGenerator::halfBit_us == 0);
    static_assert(maxCompareLatency_us < sampleOffset_us);

    uint16_t elapsedSince(uint16_t compare)
    {
        return static_cast<uint16_t>(board::timer.Instance->CNT - compare);
    }
    uint8_t faultCode(RailPowerState state)
    {
        switch (state)
        {
        case RailPowerState::OFF:
        case RailPowerState::ON:
            return 0;
        case RailPowerState::SHORT_CIRCUIT:
            return 1;
        case RailPowerState::FAULT:
            return 2;
        case RailPowerState::COMMUNICATION_TIMEOUT:
            return 3;
        }
        return 0xFF;
    }
}

ControlUnit::ControlUnit(const ControlUnitConfig &config, const UartTransport &moxa, TXQueue &debugTx)
    : dev_(moxa, debugTx),
      currentSensor_(config.trackShunt_mOhm,
                     config.supplyShunt_mOhm,
                     config.trackGain,
                     config.supplyGain,
                     config.adcReference_mV),
      detector_(config.shortCircuitLimit_mA,
                config.requiredSamples)
{
}

HAL_StatusTypeDef ControlUnit::init()
{
    rail_.init();

    // Der Bahntimer zählt mit 1 MHz und springt nach 65535 auf 0.
    if (HAL_RCC_GetPCLK1Freq() != board::clockHz ||
        (RCC->CFGR & board::apbDividerMask) != 0U ||
        board::timer.Init.Prescaler != board::clockHz / 1000000U - 1U || board::timer.Init.Period != UINT16_MAX)
        return HAL_ERROR;

    HAL_NVIC_SetPriority(DMA1_Channel1_IRQn, 1, 0);
    if (currentSensor_.init() != HAL_OK)
        return HAL_ERROR;

    board::timer.Instance->CCR4 = sampleOffset_us;
    __HAL_TIM_CLEAR_FLAG(&board::timer, TIM_FLAG_CC4);
    HAL_NVIC_ClearPendingIRQ(board::timerIrq);
    HAL_NVIC_SetPriority(board::timerIrq, 0, 0);
    HAL_NVIC_EnableIRQ(board::timerIrq);
    if (HAL_TIM_OC_Start_IT(&board::timer, TIM_CHANNEL_4) != HAL_OK)
    {
        HAL_NVIC_DisableIRQ(board::timerIrq);
        return HAL_ERROR;
    }

    return HAL_OK;
}

void ControlUnit::onRailTimerInterrupt()
{
    const uint32_t pending = board::timer.Instance->SR & board::timer.Instance->DIER;
    if ((pending & TIM_FLAG_CC1) != 0U)
    {
        __HAL_TIM_CLEAR_FLAG(&board::timer, TIM_FLAG_CC1);
        const auto compare = static_cast<uint16_t>(board::timer.Instance->CCR1);
        if (elapsedSince(compare) <= maxCompareLatency_us)
        {
            rail_.applySignalLevel(nextSignalStep_.level);
            board::timer.Instance->CCR1 = static_cast<uint16_t>(compare + nextSignalStep_.duration_us);
            // Bereite den nächsten Pegel erst nach der zeitkritischen Ausgabe vor.
            nextSignalStep_ = signalGenerator_.nextTimedLevel();
        }
        else
        {
            stopRailSignal();
            rail_.setFault();
        }
    }

    if ((pending & TIM_FLAG_CC4) != 0U)
    {
        __HAL_TIM_CLEAR_FLAG(&board::timer, TIM_FLAG_CC4);
        onTrackSampleTrigger();
    }
}

void ControlUnit::onTrackSampleTrigger()
{
    const auto compare = static_cast<uint16_t>(board::timer.Instance->CCR4);
    const uint16_t elapsed = elapsedSince(compare);
    // Bei verspätetem IRQ den nächsten Compare auf demselben Abtastraster setzen.
    uint32_t nextCompare = compare + sampleInterval_us;
    if (elapsed >= sampleInterval_us - maxCompareLatency_us)
        nextCompare += ((elapsed + maxCompareLatency_us) / sampleInterval_us) * sampleInterval_us;
    board::timer.Instance->CCR4 = static_cast<uint16_t>(nextCompare);

    if (elapsed > maxCompareLatency_us)
    {
        currentSensor_.onAdcError();
        return;
    }

    const RailLevel level =
        HAL_GPIO_ReadPin(board::railPort(), board::railPin) == GPIO_PIN_SET
            ? RailLevel::HIGH
            : RailLevel::LOW;
    currentSensor_.onSampleTrigger(level);
}

bool ControlUnit::startRailSignal()
{
    // Bei OFF ist CC1 gesperrt. Die Vorbereitung darf CC4 und MOXA nicht blockieren.
    if (rail_.state() != RailPowerState::OFF)
        return rail_.state() == RailPowerState::ON;

    const uint32_t now = HAL_GetTick();
    if (recentSamples_ < 2 || now - lastTrackSampleAt_ms_ >= sampleTimeout_ms)
    {
        measurementFault_ = true;
        rail_.setFault();
        return false;
    }

    detector_.reset();
    hasHighTrackSample_ = false;
    lastHighTrackSampleAt_ms_ = now;
    signalGenerator_.reset();
    nextSignalStep_ = signalGenerator_.nextTimedLevel();

    const uint32_t previousMask = __get_PRIMASK();
    __disable_irq();

    if (rail_.state() == RailPowerState::OFF)
    {
        rail_.enable();

        // Alle Signalpegel beginnen auf demselben Halbbitraster. CH4 misst
        // sampleOffset_us nach diesem Rasterpunkt.
        board::timer.Instance->CCR1 = static_cast<uint16_t>(board::timer.Instance->CCR4 - sampleOffset_us + sampleInterval_us);
        __HAL_TIM_CLEAR_FLAG(&board::timer, TIM_FLAG_CC1);
        __HAL_TIM_ENABLE_IT(&board::timer, TIM_IT_CC1);
    }

    const bool enabled = rail_.state() == RailPowerState::ON;
    __set_PRIMASK(previousMask);
    return enabled;
}

void ControlUnit::stopRailSignal()
{
    __HAL_TIM_DISABLE_IT(&board::timer, TIM_IT_CC1);
}

void ControlUnit::tick()
{
    const uint32_t now = HAL_GetTick();
    if (heartbeatReceived_ && now - lastHeartbeat_ms_ >= heartbeatTimeout_ms_)
    {
        heartbeatReceived_ = false;
        stopRailSignal();
        rail_.onCommunicationTimeout();
        return;
    }

    // Auch beim Ausfall von CC4 oder DMA muss die Hauptschleife abschalten.
    if (now - lastTrackSampleAt_ms_ >= sampleTimeout_ms)
        recentSamples_ = 0;
    if (rail_.state() == RailPowerState::ON &&
        (recentSamples_ < 2 || now - lastHighTrackSampleAt_ms_ >= highTimeout_ms))
    {
        stopRailSignal();
        rail_.setFault();
        measurementFault_ = true;
        return;
    }

    uint32_t current_mA;
    RailLevel level;
    CurrentSensor::RawPair pair;
    if (!currentSensor_.takeTrackSample(current_mA, level, &pair))
        return;
    lastTrackSampleAt_ms_ = now;
    ++processedPairs_;
    if (recentSamples_ < 2)
        ++recentSamples_;
    const bool active = rail_.state() == RailPowerState::ON;
    const bool high = active && level == RailLevel::HIGH;
    if (active && detector_.check(current_mA, high) == HAL_ERROR)
    {
        stopRailSignal();
        rail_.onShortCircuit();
    }

    if (high)
    {
        lastHighTrackCurrent_mA_ = current_mA;
        lastHighTrackSampleAt_ms_ = now;
        hasHighTrackSample_ = true;
        dev_.recordHighCurrent(current_mA);
    }

    // Letzte HIGH-Probe des Fensters auch bei Abschaltung erhalten.
    // Ohne HIGH (z. B. Bahn AUS) die letzte reguläre ADC-Sequenz zeigen.
    if (high || !debugPairHigh_)
    {
        debugPair_ = pair;
        debugTrack_mA_ = current_mA;
        debugPairHigh_ = high;
        debugPairValid_ = true;
    }
}

void ControlUnit::tickDebug()
{
    const uint32_t now = HAL_GetTick();
    if (!dev_.isDue(now))
    {
        dev_.advanceFullDebug();
        return;
    }

    const auto state = rail_.state();
    uint32_t supplyCurrent_mA = 0;
    const bool supplyValid = recentSamples_ >= 2 && currentSensor_.readSupplySample(supplyCurrent_mA);
    uint32_t pairedSupply_mA = 0;
    const bool pairValid = debugPairValid_ && recentSamples_ >= 2 &&
        currentSensor_.convertSupply(debugPair_.supply, pairedSupply_mA) &&
        pairedSupply_mA <= UINT16_MAX && debugTrack_mA_ <= UINT16_MAX;
    const DebugTelemetry telemetry{
        static_cast<uint8_t>(state),
        faultCode(state),
        state == RailPowerState::ON && hasHighTrackSample_ &&
            now - lastHighTrackSampleAt_ms_ < highTimeout_ms,
        supplyValid,
        lastHighTrackCurrent_mA_,
        supplyCurrent_mA,
        processedPairs_,
        measurementFault_,
        pairValid,
        debugPair_.supply,
        debugPair_.track,
        static_cast<uint16_t>(pairedSupply_mA),
        static_cast<uint16_t>(debugTrack_mA_)
    };
    dev_.send(telemetry, now);
    debugPairHigh_ = false;
    debugPairValid_ = false;
}

void ControlUnit::Req_ResetFault()
{
    stopRailSignal();
    rail_.disable();
    rail_.resetFault();
    detector_.reset();
    measurementFault_ = false;
}

uint16_t ControlUnit::handleCommand(uint16_t word)
{
    constexpr uint16_t ack = 0x3000;
    constexpr uint16_t changed = 0x30FF;
    constexpr uint16_t unknownCommand = 0x3001;
    constexpr uint16_t invalidArgument = 0x3002;
    constexpr uint16_t invalidState = 0x3003;

    switch (word >> 12)
    {
    case 0x0:               // Communication
        if (word == 0x0100) // RUN_KEEPALIVE
        {
            // A new controller session may recover from a communication timeout.
            // Keep the rail off until SET_STATUS explicitly enables it again.
            if (rail_.state() == RailPowerState::COMMUNICATION_TIMEOUT)
                rail_.resetFault();
            lastHeartbeat_ms_ = HAL_GetTick();
            heartbeatReceived_ = true;
            return ack;
        }
        return word == 0x0000 ? ack : invalidArgument;

    case 0x1: // GET_STATUS
    {
        const bool railPowerRequested = word == 0x1000;
        if (!railPowerRequested && word != 0x1100)
            return invalidArgument;

        const auto state = rail_.state();
        const uint8_t fault = faultCode(state);
        if (fault == 0xFF)
            return invalidState;
        if (!railPowerRequested)
            return 0x4100 | fault;
        return fault != 0 ? 0x4002 : (state == RailPowerState::ON ? 0x4001 : 0x4000);
    }

    case 0x2: // SET_STATUS
        if (word == 0x2000)
        {
            stopRailSignal();
            rail_.disable();
            detector_.reset();
            return ack;
        }
        if (word == 0x2001)
        {
            if (!heartbeatReceived_)
                return invalidState;

            return startRailSignal() ? ack : invalidState;
        }
        if (word == 0x2A00)
            dev_.setMode(DebugMode::PARTIAL_DEBUG, HAL_GetTick());
        else if (word == 0x2AFA)
        {
            debugPairValid_ = false;
            debugPairHigh_ = false;
            dev_.setMode(DebugMode::FULL_DEBUG, HAL_GetTick());
        }
        else if (word == 0x2AFF)
            dev_.setMode(DebugMode::NO_DEBUG, HAL_GetTick());
        else
            return invalidArgument;
        return changed;

    case 0xA: // SEND_CAR_COMMAND
    {
        const uint8_t address = (word >> 8) & 0xF;
        const uint8_t speed = (word >> 4) & 0xF;
        const uint8_t laneChange = word & 0xF;
        if (address >= SignalGenerator::carCount || laneChange > 1)
            return invalidArgument;

        // Der Timer liest die Fahrdaten beim Vorbereiten des jeweiligen Telegramms.
        const uint32_t previousMask = __get_PRIMASK();
        __disable_irq();
        const bool accepted = rail_.state() == RailPowerState::ON &&
                              signalGenerator_.setCarCommand(address, speed, laneChange != 0);
        __set_PRIMASK(previousMask);
        return accepted ? changed : invalidState;
    }

    case 0xF:
        if (word == 0xF000) // RESET_ERROR
        {
            Req_ResetFault();
            return changed;
        }
        if (word == 0xFFFF) // ENTER_ERROR_MODE
        {
            stopRailSignal();
            rail_.setFault();
            return changed;
        }
        return unknownCommand;

    default:
        return unknownCommand;
    }
}
