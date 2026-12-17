#pragma once

#include <stdint.h>

#include "PlatformHal.h"

#include "Communication/DevMode.h"
#include "Rails/CurrentSensors.h"
#include "Rails/RailPower.h"
#include "Rails/RailShortCircuitDetector.h"
#include "Rails/SignalGenerator.h"

/** @brief Messparameter und Grenzwerte für die Bahnüberwachung. */
struct ControlUnitConfig
{
    uint32_t trackShunt_mOhm;       ///< Shuntwiderstand des Bahnausgangs in Milliohm.
    uint32_t supplyShunt_mOhm;      ///< Shuntwiderstand der Versorgung in Milliohm.
    uint32_t trackGain;            ///< Verstärkungsfaktor der Bahnstrommessung.
    uint32_t supplyGain;           ///< Verstärkungsfaktor der Versorgungsstrommessung.
    uint32_t adcReference_mV;      ///< ADC-Referenzspannung in Millivolt.
    uint32_t shortCircuitLimit_mA; ///< Kurzschlussgrenze für den Bahnstrom in Milliampere.
    uint8_t requiredSamples;       ///< Anzahl der Grenzwertüberschreitungen bis zur Abschaltung.
};

/**
 * @brief Koordiniert die Bahnversorgung, Stromüberwachung und Befehle der SPS.
 */
class ControlUnit
{
public:
    /**
     * @brief Erstellt die ControlUnit mit den Parametern der Bahnüberwachung.
     * @param[in] config Messparameter und Grenzwerte für Stromsensor und Kurzschlussdetektor.
     */
    ControlUnit(const ControlUnitConfig &config, const UartTransport &moxa, TXQueue &debugTx);

    /**
     * @brief Initialisiert die Bahn im Zustand OFF und startet die Stromüberwachung.
     * @pre CubeMX hat GPIO, ADC, DMA und Bahntimer initialisiert.
     * @retval HAL_OK Stromsensor und Bahntimer-Interrupt wurden erfolgreich gestartet.
     * @retval HAL_ERROR Der Stromsensor oder der Start von Bahntimer ist fehlgeschlagen.
     */
    HAL_StatusTypeDef init();

    /**
     * @brief Prüft den Betriebs-Heartbeat und wertet verfügbare Bahnstrommessungen aus.
     * @details Bei erkanntem Kurzschluss sperrt RailPower den Bahnausgang.
     * @pre init() wurde erfolgreich abgeschlossen.
     */
    void tick();
    void tickDebug();
    RailPowerState railState() const { return rail_.state(); }

    /// @brief Verarbeitet Signal- und Strommess-Compare von Bahntimer.
    void onRailTimerInterrupt();

    /**
     * @brief Quittiert den Bahnfehler und hält den Bahnausgang ausgeschaltet.
     * @details Setzt auch den Zähler des Kurzschlussdetektors zurück.
     */
    void Req_ResetFault();

    /**
     * @brief Verarbeitet ein MOXA-Befehlswort in der Hauptschleife.
     * @param[in] word Empfangenes 16-Bit-Befehlswort.
     * @return Das 16-Bit-Antwortwort für die SPS.
     */
    uint16_t handleCommand(uint16_t word);

private:
    static constexpr uint32_t heartbeatTimeout_ms_ = 1000;

    void onTrackSampleTrigger();
    bool startRailSignal();
    void stopRailSignal();

    DevMode dev_;
    RailPower rail_;
    SignalGenerator signalGenerator_;
    SignalGenerator::TimedLevel nextSignalStep_{};
    CurrentSensor currentSensor_;
    RailShortCircuitDetector detector_;
    uint32_t lastHeartbeat_ms_ = 0;
    bool heartbeatReceived_ = false;
    bool hasHighTrackSample_ = false;
    uint32_t lastHighTrackSampleAt_ms_ = 0;
    uint32_t lastHighTrackCurrent_mA_ = 0;
    uint32_t lastTrackSampleAt_ms_ = 0;
    uint16_t processedPairs_ = 0;
    uint8_t recentSamples_ = 0;
    bool measurementFault_ = false;
    CurrentSensor::RawPair debugPair_{};
    uint32_t debugTrack_mA_ = 0;
    bool debugPairValid_ = false;
    bool debugPairHigh_ = false;
};
