# Wireless 2.0 – RJ12 am Original

[GitHub #1](https://github.com/GameOfNicoYT/ControlUnit/issues/1) · [Linear NIC-26](https://linear.app/nico-proyer/issue/NIC-26/wireless-20-rj12-pins-und-logikpegel-am-originalaufbau-verifizieren)

## Erste Aufgabe beim nächsten Labortermin

- [ ] Am Original mit angeschlossenem Empfänger Tastkopffaktoren und Kanalmenüs abgleichen, DC-Kopplung und Invertierung aus prüfen. Bezugspunkt dokumentieren und mit GND, 5 V vor D3 und Spannung hinter D3 gegenprüfen.
- [ ] CH1 auf den vermuteten CLK-Kontakt, CH2 auf das Bahnsignal. Nur bei bestätigtem gemeinsamem, erdverträglichem Bezug messen. Keine Masseklemme an eine geschaltete Schiene legen. Bei ungeklärtem Bezug geeigneten Differenztastkopf verwenden.
- [ ] Beide Kurven gleichzeitig aufnehmen. Mit 10 ms/div beginnen, einzelne Impulse bei 100 µs/div prüfen. Ruhelage, Top/Base, Pulsbreiten, Wiederholung und Flankenversatz über mehrere Frames vergleichen. Screenshots mit Kanalbelegung sichern.
- [ ] RJ12-Blickrichtung und Pinzuordnung prüfen. Bei ähnlichen Kurven zusätzlich Leiterbahn verfolgen und CLK mit DATA vergleichen. Festhalten, ob ein eigenes SYNC-Signal, ein Abgriff des Bahnsignals oder eine andere Funktion belegt ist.

**Bis zur Klärung CLK nicht direkt an den STM32 anschließen.**

## Messstand vom 15.12.2026

- Originalplatine BB086C. Laut Leiterbahnprüfung führt der 5-V-Zweig über D3 zur Empfängerversorgung. Rund 4,34 V sind ein Messhinweis. Diodentyp, Spannungsabfall unter Last, Einschalt- und Dauerstrom bleiben offen.
- DATA an Pin 1 laut Aufbau, aktiv LOW. Vom Versorgungsknoten führt ein 100-kΩ-Widerstand (104) zu DATA, von dort ein Kondensator nach GND. Kapazität und Ausgangstyp offen.
- DATA gegen STM-GND laut Messbericht mit Top 3,30 V, Base 0,36 V und Maximum 3,80 V. Das frühere Minimum von 0,38 V liegt über Base. Werte gemeinsam neu erfassen. Frühere negative Anzeige gegen Wireless-GND (−3,5 bis −0,64 V) durch Prüfung beider Massepunkte klären.
- Vermutetes CLK an Pin 6 mit Top 14,4 V und Base 0,20 V. Das belegt weder eine 15-V-Versorgung des Empfängers noch den benötigten CLK-Pegel.

## Konsequenzen für die V2

Beim vorgeschlagenen PA1 des STM32G0B1 (FT_ea, TIM2_CH2) liegen die DATA-Plateaus bei 3,3 V MCU-Versorgung innerhalb der garantierten Logikbereiche (LOW bis 0,99 V, HIGH ab 2,31 V). Vor direkter Anbindung Spitzen, Massebezug, Pull-up und Verhalten bei ausgeschalteter MCU prüfen. Die Pinplanung der V2 ist unabhängig von der V1. Quelle ist das [STM32G0B1-Datenblatt, S. 48 und 93](https://www.st.com/resource/en/datasheet/stm32g0b1cb.pdf).
