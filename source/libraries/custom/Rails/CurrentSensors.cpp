#include "CurrentSensors.h"
#include "Board.h"

namespace
{
CurrentSensor *activeSensor = nullptr;
}

CurrentSensor::CurrentSensor(uint32_t trackShunt_mOhm,
                             uint32_t supplyShunt_mOhm,
                             uint32_t trackGain,
                             uint32_t supplyGain,
                             uint32_t adcReference_mV)
    : trackGainShunt_(static_cast<uint64_t>(trackGain) * trackShunt_mOhm),
      supplyGainShunt_(static_cast<uint64_t>(supplyGain) * supplyShunt_mOhm),
      adcReference_mV_(adcReference_mV)
{
}

HAL_StatusTypeDef CurrentSensor::init()
{
    if ((activeSensor != nullptr && activeSensor != this) ||
        trackGainShunt_ == 0 || supplyGainShunt_ == 0 || adcReference_mV_ == 0 ||
        trackGainShunt_ > UINT64_MAX / 4095 || supplyGainShunt_ > UINT64_MAX / 4095)
        return HAL_ERROR;

    trackSampleValid_ = false;
    supplyRaw_ = invalidRaw;
    pendingTrackLevelValid_ = false;

    // HAL kalibriert den ADC vor dem Start der Messungen.
    if (board::calibrate() != HAL_OK)
        return HAL_ERROR;

    activeSensor = this;
    // HAL startet den ADC mit zyklischem DMA fuer zwei 16-Bit-Werte.
    if (HAL_ADC_Start_DMA(&board::adc, reinterpret_cast<uint32_t *>(adcBuffer_), 2) != HAL_OK)
    {
        activeSensor = nullptr;
        return HAL_ERROR;
    }
    // Der Bahntimer läuft noch nicht. Erst nach beiden Kanälen ist die Probe vollständig.
    __HAL_DMA_DISABLE_IT(board::adc.DMA_Handle, DMA_IT_HT);
    return HAL_OK;
}

void CurrentSensor::onSampleTrigger(RailLevel level)
{
    const uint32_t previousMask = __get_PRIMASK();
    __disable_irq();
    // Ein weiterer Trigger vor der DMA-Rueckmeldung macht die Zuordnung ungueltig.
    if (pendingTrackLevelValid_)
        pendingTrackLevelValid_ = false;
    else
    {
        pendingTrackLevel_ = level;
        pendingTrackLevelValid_ = true;
    }
    __set_PRIMASK(previousMask);
}

bool CurrentSensor::convert(uint16_t raw, uint64_t gainShunt, uint32_t &current_mA) const
{
    if (raw > 4095 || gainShunt == 0 || adcReference_mV_ == 0 ||
        gainShunt > UINT64_MAX / 4095)
        return false;

    // R010 × 50 ergibt 500, R020 × 50 ergibt 1000. Erst am Ende abrunden.
    if ((gainShunt == 500 || gainShunt == 1000) && adcReference_mV_ <= UINT32_MAX / (4095U * 2U))
    {
        const uint32_t factor = gainShunt == 500 ? 2U : 1U;
        current_mA = (raw * adcReference_mV_ * factor) / 4095U;
        return true;
    }
    const uint64_t current =
        (static_cast<uint64_t>(raw) * adcReference_mV_ * 1000) / (4095 * gainShunt);
    if (current > UINT32_MAX)
        return false;
    current_mA = static_cast<uint32_t>(current);
    return true;
}

void CurrentSensor::updateTrack(uint16_t raw, RailLevel level)
{
    trackRaw_ = raw;
    trackOutput_ = level;
    trackSampleValid_ = raw <= 4095;
}

void CurrentSensor::updateSupply(uint16_t raw)
{
    supplyRaw_ = raw;
}

uint32_t CurrentSensor::trackCurrent_mA() const
{
    uint32_t current_mA = 0;
    convert(trackRaw_, trackGainShunt_, current_mA);
    return current_mA;
}

uint32_t CurrentSensor::supplyCurrent_mA() const
{
    uint32_t current_mA = 0;
    readSupplySample(current_mA);
    return current_mA;
}

RailLevel CurrentSensor::trackOutput() const
{
    return trackOutput_;
}

bool CurrentSensor::hasValidTrackSample() const
{
    uint32_t ignored;
    return trackSampleValid_ && convert(trackRaw_, trackGainShunt_, ignored);
}

bool CurrentSensor::hasValidSupplySample() const
{
    uint32_t ignored;
    return readSupplySample(ignored);
}

bool CurrentSensor::readSupplySample(uint32_t &current_mA) const
{
    return convertSupply(supplyRaw_, current_mA);
}

bool CurrentSensor::convertSupply(uint16_t raw, uint32_t &current_mA) const
{
    return convert(raw, supplyGainShunt_, current_mA);
}

bool CurrentSensor::takeTrackSample(uint32_t &current_mA, RailLevel &level, RawPair *pair)
{
    const uint32_t previousMask = __get_PRIMASK();
    __disable_irq();
    const bool available = trackSampleValid_;
    const uint16_t raw = trackRaw_;
    if (available)
    {
        level = trackOutput_;
        if (pair)
            *pair = {supplyRaw_, raw};
        trackSampleValid_ = false;
    }
    __set_PRIMASK(previousMask);
    // Auch bei abweichenden Sensorkonfigurationen außerhalb der IRQ-Sperre rechnen.
    return available && convert(raw, trackGainShunt_, current_mA);
}

void CurrentSensor::onDmaComplete()
{
    const uint32_t previousMask = __get_PRIMASK();
    __disable_irq();
    const bool hasLevel = pendingTrackLevelValid_;
    const RailLevel level = pendingTrackLevel_;
    pendingTrackLevelValid_ = false;
    __set_PRIMASK(previousMask);

    // DMA aktualisiert den Puffer unabhängig vom Prozessor.
    const volatile uint16_t *samples = adcBuffer_;
    updateSupply(samples[0]);
    // Der zweite DMA-Wert ist Bahn; ohne passenden Trigger-Pegel keine gueltige Probe.
    if (hasLevel)
        updateTrack(samples[1], level);
    else
        trackSampleValid_ = false;
}

void CurrentSensor::onAdcError()
{
    trackSampleValid_ = false;
    supplyRaw_ = invalidRaw;
    pendingTrackLevelValid_ = false;
}

extern "C" void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *adc)
{
    // HAL meldet eine vollstaendige DMA-Sequenz mit beiden Kanaelen.
    if (adc == &board::adc && activeSensor != nullptr)
        activeSensor->onDmaComplete();
}

extern "C" void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *adc)
{
    if (adc == &board::adc && activeSensor != nullptr)
        activeSensor->onAdcError();
}
