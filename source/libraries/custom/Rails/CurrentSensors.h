#pragma once

#include <stdint.h>

#include "stm32l0xx_hal.h"
#include "RailPowerLowLevel.h"

class CurrentSensor
{
public:
    CurrentSensor(uint32_t trackShunt_mOhm,
                  uint32_t supplyShunt_mOhm,
                  uint32_t trackGain,
                  uint32_t supplyGain,
                  uint32_t adcReference_mV);

    /** @brief Kalibriert den ADC und startet die DMA-Messung. */
    HAL_StatusTypeDef init();

    /** @brief Uebergibt den Bahnpegel zum Zeitpunkt eines ADC-Triggers. */
    void onSampleTrigger(RailLevel level);

    /** @brief Speichert einen ADC-Bahnwert mit dem zugehörigen Pegel. */
    void updateTrack(uint16_t raw, RailLevel level);

    /** @brief Speichert einen ADC-Versorgungswert. */
    void updateSupply(uint16_t raw);

    /** @brief Liefert den zuletzt berechneten Bahnstrom. */
    uint32_t trackCurrent_mA() const;

    /** @brief Liefert den zuletzt berechneten Versorgungsstrom. */
    uint32_t supplyCurrent_mA() const;

    /** @brief Liefert den Pegel der letzten gueltigen Bahnprobe. */
    RailLevel trackOutput() const;

    /** @brief Meldet eine gueltige Bahnprobe mit zugeordnetem Pegel. */
    bool hasValidTrackSample() const;

    /** @brief Meldet eine gueltige Versorgungsprobe. */
    bool hasValidSupplySample() const;

    /** @brief Liest und skaliert eine konsistente Versorgungsprobe für die Telemetrie. */
    bool readSupplySample(uint32_t &current_mA) const;

    struct RawPair
    {
        uint16_t supply;
        uint16_t track;
    };

    /** @brief Entnimmt Bahnprobe, Pegel und optional beide ADC-Codes derselben Sequenz. */
    bool takeTrackSample(uint32_t &current_mA, RailLevel &level, RawPair *pair = nullptr);
    bool convertSupply(uint16_t raw, uint32_t &current_mA) const;

    /** @brief Verarbeitet eine vollstaendige ADC-DMA-Sequenz. */
    void onDmaComplete();

    /** @brief Markiert ADC-Messwerte nach einem Fehler als ungueltig. */
    void onAdcError();

private:
    bool convert(uint16_t raw, uint64_t gainShunt, uint32_t &current_mA) const;

    const uint64_t trackGainShunt_;
    const uint64_t supplyGainShunt_;
    const uint32_t adcReference_mV_;
    static constexpr uint16_t invalidRaw = UINT16_MAX;
    volatile uint16_t trackRaw_ = invalidRaw;
    volatile uint16_t supplyRaw_ = invalidRaw;
    volatile RailLevel trackOutput_ = RailLevel::LOW;
    volatile bool trackSampleValid_ = false;
    volatile RailLevel pendingTrackLevel_ = RailLevel::LOW;
    volatile bool pendingTrackLevelValid_ = false;
    alignas(uint32_t) uint16_t adcBuffer_[2]{};
};
