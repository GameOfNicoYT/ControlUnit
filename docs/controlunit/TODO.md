# ControlUnit – TODO

Stand 15. Dezember 2026. Das ADC-Raster wurde am Board bei ausgeschalteter Bahn geprüft. Lastmessungen stehen noch aus.

## Zuerst am Messplatz – Wireless 2.0

- [ ] CLK (Top 14,4 V, Base 0,20 V) und Bahnsignal am Original gleichzeitig aufnehmen und die Funktion von Pin 6 klären. Bis dahin CLK nicht direkt an den STM32 anschließen.
- [ ] Massebezug, DATA-Pegel und Empfängerversorgung im selben Aufbau verifizieren. [Messplan und Ergebnisse](Wireless-RJ12.md) · [GitHub #1](https://github.com/GameOfNicoYT/ControlUnit/issues/1) · [NIC-26](https://linear.app/nico-proyer/issue/NIC-26/wireless-20-rj12-pins-und-logikpegel-am-originalaufbau-verifizieren)

## Kurzschlussüberwachung

- [x] Detektor und Zähler implementieren. Nur HIGH-Proben zählen. Bei erkanntem Kurzschluss `HAL_ERROR` zurückgeben.
- [x] Stromsensor mit ADC-Kalibrierung, DMA und Umrechnung in mA implementieren.
- [ ] Shunt-Widerstände, INA180-Verstärkung, ADC-Referenz, Bahnstromgrenze und erlaubte Abschaltzeit am realen Schaltplan und den Anforderungen festlegen.
- [x] ADC-Messpfad für PA0 und PA1 mit TIM2 CH4 und DMA einbinden.
- [x] PA8 im TIM2-CH4-Interrupt lesen und den Pegel mit der Bahnprobe an die Auswertung übergeben.
- [x] TIM2-CH4-Trigger zeitversetzt zum Carrera-Signal planen.
- [ ] Am Board messen, ob PA8 vom Trigger bis zur PA1-Abtastung stabil ist und die Endstufe und der Messpfad genügend Zeit zum Einschwingen haben.
- [x] Freigabe von frischen Messpaaren abhängig machen und bei ausbleibenden Messpaaren oder HIGH-Proben abschalten.
- [ ] Die Messausfallsperre und die Stromskalierung unter kontrollierter Last mit unabhängiger Strombegrenzung verifizieren.
- [x] Stromsensor, Detektor und `RailPower::onShortCircuit()` über `ControlUnit::tick()` verbinden.
- [x] Signal-Timer mit der Bahnsperre verbinden und die Zugriffe zwischen Hauptschleife und ISR absichern.
- [x] Fehler quittieren, Detektorzähler zurücksetzen und Bahnausgang bis zur separaten Freigabe sperren.

## Danach

- [x] Zeitkritische Carrera-Signalerzeugung ohne blockierende ADC-Abfrage im Flankenpfad implementieren.
- [ ] Versorgungsshunt PA0 unabhängig vom Bahn-Kurzschluss überwachen.
- [ ] Wireless-Receiver auf PA6 WIRELESS_CLK (Ausgang) / PA7 WIRELESS_DATA (Eingang) einbinden und Protokoll auswerten.
- [x] Initialisierung und Auswertung in der App aufrufen.
- [x] Debug-Firmware mit der Bahnproben-Auswertung und dem TIM2-Interrupt bauen.
- [ ] PA8 und Bahnausgang mit dem Oszilloskop prüfen. Danach Fahrstufen, Spurwechsel, Stromskalierung und reale Abschaltzeit testen.

## USART2 und MOXA-Protokoll

- [x] USART2-Empfang per Interrupt mit Ringpuffer und MOXA-Framedecoder verbinden.
- [x] MOXA-Kommandos in `ControlUnit_Tick()` verarbeiten und Antworten sowie Debugframes über die priorisierte USART2-TX-DMA-Queue senden.
- [x] Bahnstatus, Fehlerstatus, Bahnfreigabe, Fehlerquittierung und Betriebs-Heartbeat in `ControlUnit::handleCommand()` verarbeiten.
- [x] Fahrbefehle an die Carrera-Signalerzeugung übergeben.
- [ ] Heartbeat, lokale Abschaltung und Wiederanlauf auf der SPS implementieren.
- [ ] Empfang und Neustart der Kommunikation am Board mit dem Moxa prüfen.
