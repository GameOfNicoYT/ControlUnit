# ControlUnit · USART2 nach dem Einschalten der Bahn

Untersuchung und Korrektur vom 15.12.2026 · STM32L071 · Arm GCC 14.3.1

**Stand nach der Korrektur.** Der ADC-DMA-Interrupt speichert nur noch die Rohwerte und die Pegelzuordnung. Der korrigierte Debug-Build ist `build/Debug/ControlUnit.elf`. Für diesen Build gelten die [neuen Diagnoseadressen in Abschnitt 9](#9-umsetzung-und-prüfung). Die Abschnitte 1–8 dokumentieren den ursprünglichen Stand `206ec7f` mit `-O0`. Dessen Adressen und Flash-Signaturen gelten nicht für das korrigierte Image.

**Der erste verlorene Austausch ist die entscheidende Stelle.** Schon er beendet das Testskript. Der stärkste Kandidat für einen verlorenen Request ist ein USART2-Overrun während der höher priorisierten Strommessung, besonders bei gleichzeitiger Signalausgabe. Für den konkreten Lauf fehlen ein Mitschnitt an PA3 und PA2 und der Fehlerstatus des STM32. Ein dauerhaft blockierter UART ist bisher nicht nachgewiesen.

## 1. Welcher Stand ist auf dem Board?

Beide vorhandenen ELF-Dateien vom 09.12. enthalten dasselbe Flash-Abbild. Der neu gebaute Quellstand verhält sich beim ersten Keepalive nach einem Timeout anders. Der Unterschied ist im Maschinencode nachweisbar.

| Abbild | Bytes ab 0x0800606C | Flash-Binärdatei | SHA-256 der Binärdatei |
|---|---|---:|---|
| `build/ControlUnit.elf` und `build/Debug/ControlUnit.elf` | `FA F7 A4 FF 01 00 7A 68` | 35 348 B | `64E6A7175490A83309D103E27CE0BDA834300EAFE845421CD564B1EF2BAC6955` |
| Temporärer Debug-Neubau aus `206ec7f` | `7B 68 A1 33 FF 33 18 00` | 35 384 B | `E8F8EDE763AE8AC709B1819ECE726A6D010224EB31CDBC1BCE7977EFB3370E81` |

Bei gesichertem, abgeschaltetem Bahnausgang das Flash **direkt vom Target** per SWD lesen. Acht Bytes sind ein schneller Hinweis, ein vollständiger Vergleich ab `0x08000000` über die jeweilige Länge ist eindeutiger. Keine Programmierung und kein Mass Erase. Eine lokale GDB-Anzeige aus der ELF allein belegt den Geräteinhalt nicht. Bei abweichendem Build gelten die Adressen eventuell nicht. In `.vscode/launch.json` Z. 6–12 ist ein Launch mit dynamisch gewählter ELF eingerichtet. Für die Forensik ohne erneutes Flashen und ohne Reset verbinden.

- Vor Commit `91909e0` folgt im Keepalive-Zweig direkt `HAL_GetTick()`. Ab diesem Commit setzt `ControlUnit::handleCommand()` einen gespeicherten `COMMUNICATION_TIMEOUT` vor dem ACK auf OFF zurück. Andere Fehler bleiben gespeichert. Die Bahn muss explizit wieder eingeschaltet werden. Siehe `source/libraries/custom/ControlUnit.cpp` Z. 225–236 und `Rails/RailPower.cpp` Z. 73–85.
- `tests/rail/live_control.py` Z. 177–193 sendet zuerst Keepalive und nur bei `0x4002` die Fehlerabfrage und gegebenenfalls `0xF000`. Ein zügiges `ACK → 0x4002 → 0x4103` ohne erneut verstrichene Sekunde passt zum älteren Stand. Die Versionsabweichung erklärt dieses Startverhalten. Die nachfolgenden Interruptkosten sind in beiden untersuchten Builds vergleichbar.
- `source/libraries/core/ControlUnit.ioc` Z. 59 nennt STM32L071CZTx, `.vscode/launch.json` Z. 9 STM32L071C2. Bauteilaufdruck und Geräteauswahl vor dem Debuggen abgleichen. Der Linker verwendet 192 KiB Flash und 20 KiB RAM. Das ist zunächst ein Konfigurationshinweis.

## 2. Belege und Priorität

| Rang | Bewertung | Unterscheidendes Merkmal |
|---|---|---|
| 1 | **Hohe Plausibilität, hohe Auswirkung.** RX-Overrun durch lange ADC-DMA-ISR und TIM2. Eine einzelne Lücke genügt. | PA3 zeigt korrekten Request, ORE im Fehlerpfad, kein Fortschritt bei `validFrames_` und `lastHeartbeat_ms_`. |
| 2 | **Plausibel, hohe Auswirkung.** Störung an RX, TX, Masse, Versorgung, Reset oder Relay/VCP. Ohne Motor bleiben Schaltflanken und der Adapter im Spiel. | FE/NE, fehlerhafte oder fehlende Flanken, Reset oder korrektes ACK am MCU-Pin trotz leerem Python-Empfang. |
| 3 | **Möglich, hohe Auswirkung.** TX-DMA startet nicht oder Abschluss bleibt aus. | Gültige Requests und erneuerte Heartbeats, aber kein ACK an PA2 oder ein dauerhaft aktiver TX-Slot. |
| 4 | **Geringere Plausibilität für die UART-Stille.** Timerfehler, Kurzschluss oder regulärer Timeout. | Die Bahn stoppt, der Controller kann weiterhin antworten. `0x4101`, `0x4102` oder `0x4103` vor dem nächsten Keepalive erfassen. |
| 5 | **Geringere Evidenz, potenziell kritisch.** HardFault, Reset, festgehaltener PRIMASK, Stack- oder Speicherfehler. | Boot wird erneut durchlaufen, PC in einer Endlosschleife oder keine Fortschritte bei Tick und Hauptschleife. |

Der **Abbruch des Clients beim ersten fehlenden ACK ist sicher reproduzierbar** und wirkt bei allen Ursachen gleich. Ein Queue-Überlauf bei sequenziellen Einzelanfragen oder ein dauerhaft desynchronisierter Parser sind im vorliegenden Ablauf unwahrscheinlich.

## 3. Zeitverhalten und Zustandswechsel

Die nachfolgenden Kurzpfade sind relativ zu `source/libraries/custom/` (Steuerung, Rails, Communication), `source/libraries/core/Core/Src/` (Peripherie) oder `source/libraries/core/Drivers/STM32L0xx_HAL_Driver/Src/` (HAL). Die Datei unter `source/app/` ist separat bezeichnet.

**Vor dem Einschalten** laufen TIM2 CH4 und ADC bereits. `main.c` Z. 79–110 und 132–156 initialisiert HSI16, PCLK1, DMA, ADC, USART2 und TIM2. `tim.c` Z. 44–49, 69–73 und `ControlUnit.cpp` Z. 47–72 starten bei 1 MHz Timerfrequenz CH4 im Abstand von 400 µs. `adc.c` Z. 46–62, 70–80, 114–128 legt zwei ADC-Kanäle mit zyklischem Halbwort-DMA fest. Durch `stm32l0xx_hal_adc.c` Z. 1523–1541 und `stm32l0xx_hal_dma.c` Z. 362–374, 580–629 entsteht auch ein Half-Transfer-IRQ. Das bedeutet nominell 2 500 HT- und 2 500 TC-Ereignisse pro Sekunde.

**Nach 0x2001** verlangt `ControlUnit.cpp` Z. 261–267 einen aktiven Heartbeat. `startRailSignal()` Z. 126–149 setzt den Detektor und die Fahrdaten zurück, erlaubt die Ausgabe und aktiviert CC1. `onRailTimerInterrupt()` Z. 75–101 setzt PA8 und bereitet jeweils den nächsten Schritt vor. `Rails/SignalGenerator.h` Z. 11–13 und `.cpp` Z. 64–113 erzeugen 50-µs-Halbbits in 7500-µs-Paketrastern mit längeren HIGH-Pausen. Das sind kurzzeitig 20 kHz und im Mittel 208 CC1-Ereignisse in 75 ms. Der Fahrbefehl verändert Daten, die Interruptfrequenz ist vom Motor unabhängig.

| Effektive Priorität | Quelle | Stelle |
|---|---|---|
| 0, höchste | TIM2, CC1 und CC4 | `ControlUnit.cpp` Z. 64–66 |
| 1 | DMA1 Kanal 1, ADC | `ControlUnit.cpp` Z. 57 überschreibt `dma.c` Z. 47 |
| 2 | USART2 und DMA1 Kanal 4–7 | `source/app/ControlUnit.cpp` Z. 55 überschreibt `usart.c` Z. 87. TX-DMA in `usart.c` Z. 105–106 |
| 3 | SysTick | `Core/Inc/stm32l0xx_hal_conf.h` Z. 140, `stm32l0xx_hal.c` Z. 238–251 |

**Zeitbudget.** 115200 Baud, 8N1 ergeben nominal 86,81 µs oder rund 1 389 CPU-Takte pro Byte bei 16 MHz. Bei einem lückenlosen 7-Byte-Frame liegen etwa 608 µs auf der Leitung. Das entscheidende Zeitfenster läuft von RXNE bis zum nächsten vollständig empfangenen Zeichen. ORE kann schon vor dem Software-Ring auftreten. Siehe [ST RM0377, USART](https://www.st.com/resource/en/reference_manual/rm0377-ultralowpower-stm32l0x1-advanced-armbased-32bit-mcus-stmicroelectronics.pdf#page=710).

**Auswertung des Debug-Maschinencodes.** Ich habe die relevanten Thumb-Pfade beider Images mit einem temporären Instruktionsmodell und vorgegebenen Register- und Speicherwerten durchlaufen. Die Zyklusabschätzungen verwenden die [Arm Cortex-M0+ Instruktionstabelle](https://support.arm.com/documentation/ddi0484/c/Programmers-Model/Instruction-set-summary), einfache Multiplikation in einem Takt und Speicherzugriffe ohne zusätzliche Wartezyklen. Keine Messung am Board, kein vollständiger Peripheriesimulator, keine Garantie der maximalen Laufzeit. Exception-Eintritt, Rückkehr, Buskonflikte und weitere Unterbrechungen kommen gegebenenfalls hinzu.

| Isolierter Pfad | Modellierte Instruktionen | Grobe Dauer |
|---|---:|---:|
| DMA1 CH1 HT | 87 | 9,5 µs |
| DMA1 CH1 TC, gültige Pegelzuordnung, Rohwerte Versorgung/Bahn 0/0 | 754 | 76 µs |
| TC bei 20/0 | 955 | 92 µs |
| TC bei 20/20 | 1 156 | 108 µs |
| TC bei 100/100 | 1 212 | 111 µs |
| TIM2 CC1, typisches Halbbit | 266–267 | 26 µs |
| USART2 RXNE mit HAL-Neustart, Beispielbyte | 531 | 56 µs, davon etwa 8 µs bis RDR |

Die Rohwerte sind Beispiele. Für 4 096 Paarungen `i / (4095−i)` stimmten die modellierten Stromwerte im Neubau mit der ganzzahligen Sollrechnung überein. Die Prüfung betrifft die Arithmetik im Modell. Das reale Timing bleibt zu messen. Die Rechenlast hängt von den ADC-Werten ab. `Rails/CurrentSensors.cpp` Z. 62–100 und 143–173 berechnet im TC-Interrupt beide Ströme bei gültigem Pegel. Im Neubau finden sich sechs Aufrufe von `__aeabi_lmul` und zwei von `__aeabi_uldivmod`, die Divisionen bei `0x0800814E` und `0x0800825C`. Die Schleifen der Softwaredivision hängen von den Operanden ab.

Selbst bei 0/0 können ein TC und ein dazwischenliegendes CC1 zusammen etwa 102 µs beanspruchen. Beginnt diese Folge bei gesetztem RXNE vor dem RDR-Lesen, ist das nächste Byte bei lückenloser Übertragung zu früh. Bei 20/20 kann der TC-Pfad allein ausreichen. Für den tatsächlichen Fehler sind die Phasenlage, die realen ADC-Werte und die Byteabstände entscheidend. Eine dauerhafte Interrupt-Blockade ist dafür nicht nötig.

**Weitere Zeitrisiken.** `startRailSignal()` maskiert Interrupts über Reset, erste Signalberechnung und Freigabe. Im Modell liegt die Maskierung in der Größenordnung von 57 µs. Das kann beim Einschalten die Messung stören, wiederholt sich aber nicht bei jedem Keepalive. Die Fahrdaten werden unter einer kürzeren Sperre aktualisiert (`ControlUnit.cpp` Z. 286–292). `Rails/RailPower.cpp` Z. 27–39, 49–62, 73–85, 136–146 und `Rails/RailPowerLowLevel.cpp` Z. 27–43, 70–86 enthalten begrenzte GPIO-Operationen mit Wiederherstellung von PRIMASK. Keine Warteschleife und kein HAL_Delay im Bahn-Laufzeitpfad.

## 4. Vom Byte zur Antwort

1. **RX einschalten.** `usart.c` Z. 42–52 und 75–106 konfigurieren USART2 an PA2 TX und PA3 RX, 115200 8N1, kein Flow Control. `source/app/ControlUnit.cpp` Z. 50–57 und `Communication/UartTransport.cpp` Z. 9–20 starten `HAL_UART_Receive_IT(..., 1)`. Die HAL setzt RXNEIE und EIE und hinterlegt den 8-Bit-Empfänger (`stm32l0xx_hal_uart.c` Z. 1354–1399, 3445–3480).
2. **Byte lesen.** `stm32l0xx_it.c` Z. 162–168 → `HAL_UART_IRQHandler` Z. 2223–2245 → `UART_RxISR_8BIT` Z. 4076–4149. Die HAL liest RDR, deaktiviert am Ende dieses Ein-Byte-Transfers RXNEIE und EIE, setzt RxState auf READY und ruft `HAL_UART_RxCpltCallback` auf. `source/app/ControlUnit.cpp` Z. 74–78 übergibt an `UartTransport::onReceiveComplete()` Z. 22–50. Es folgt ein neuer HAL-Start pro Byte.
3. **Fehler.** Die HAL erfasst ISR, CR1 und CR3 vorab, quittiert FE, NE und ORE über ICR und kann bei gleichzeitigem RXNE zunächst den RX-Callback aufrufen. Dieser veröffentlicht bei RX-Fehlern kein Byte. Bei ORE beendet die HAL RX, FE und NE ohne ORE laufen über den nicht blockierenden Fehlerzweig. Beide erreichen `HAL_UART_ErrorCallback` (`stm32l0xx_hal_uart.c` Z. 2249–2382, 3566–3584). `source/app/ControlUnit.cpp` Z. 92–96 und `UartTransport.cpp` Z. 52–67 markieren die Lücke und starten RX bei READY neu. Bei weiter aktivem RX bleibt der Empfang bestehen. Ein später ausgelesenes `ErrorCode == 0` schließt frühere Fehler nicht aus. `HAL_BUSY` beim Scharfschalten wird als laufender Empfang behandelt. Ein dauerhaftes BUSY_RX mit fehlendem RxISR oder RXNEIE würde dadurch unentdeckt bleiben. Dafür gibt es keinen beobachteten Auslöser.
4. **Ring und Parser.** `Communication/UartTransport.h` Z. 31–50, `.cpp` Z. 28–49 und 69–96. Ein ISR-Produzent und ein Verbraucher in der Hauptschleife verwenden volatile Indizes und Speicherbarrieren. 511 von 512 Einträgen sind nutzbar. Bis zu 16 Bytes je Aufruf. Überlauf markiert die nächste erfolgreiche Ablage als Datenverlust. Nach 50 ms Lücke verfällt ein Teilframe. `MoxaFrame.h` Z. 5–17, `MoxaFrame.cpp` Z. 60–158 prüfen SOF, Escape, gerade Länge 2–128 und CRC vor Veröffentlichung. Rohes A5 synchronisiert auch nach abgebrochenem Escape neu. Ein einzelner Defekt kann ohne CRC-Fehlerzähler bleiben, etwa bei verlorenem SOF oder vorzeitigem Reset. Bei ungültigem Request wird keine Antwort eingereiht.
5. **Befehle.** `main.c` Z. 105–110 → `source/app/ControlUnit.cpp` Z. 26–46 und 59–67. Erst Sicherheitsprüfung, dann ein Befehlswort pro Durchlauf, bei Leerlauf Debug und schließlich Transport-Tick. `ControlUnit.cpp` Z. 215–312 setzt beim Keepalive den Zeitstempel vor dem Versand. Ein ACK-Verlust kann also mit einem gültigen neuen Heartbeat einhergehen. Der Encoder erzeugt den Antwortframe (`MoxaFrame.cpp` Z. 17–58, `Crypto/Crypto.cpp` Z. 3–18).
6. **TX einreihen.** `UartTransport.cpp` Z. 98–101 → `Communication/TxQueue.cpp` Z. 58–89. Private Kopie, maximal 264 Bytes. 12 Plätze, einer für kritische Antworten reserviert, zwei vor Debug geschützt. Nur die Hauptschleife ändert Slots, Reihenfolge und aktiven Index. Die Callbacks setzen volatile Flags (`TxQueue.h` Z. 38–55 und `.cpp` Z. 155–168). Keine belegte konkurrierende Manipulation der Liste. Normaler Keepalive verwendet NORMAL. Debug startet ausgeschaltet (`DevMode.h` Z. 116).
7. **DMA starten.** `TXQueue::tick()` Z. 98–153 → `HAL_UART_Transmit_DMA` Z. 1411–1477. Flags und aktiver Index werden vor dem Start gesetzt. HAL_BUSY lässt das Paket wartend, ein harter Startfehler verwirft es. DMA1 Kanal 4 schreibt nach TDR. `TXEIE=0` ist hier normal. Der Sender braucht keinen TXE-Interrupt pro Byte.
8. **Abschluss in zwei Schritten.** `stm32l0xx_it.c` Z. 174–177 → `stm32l0xx_hal_dma.c` Z. 580–655 → `UART_DMATransmitCplt` Z. 3592–3607 löscht DMAT und aktiviert TCIE. Erst USART-TC führt über `stm32l0xx_hal_uart.c` Z. 2523–2538, 4051–4069 zu `source/app/ControlUnit.cpp` Z. 80–84. Danach gibt der nächste Queue-Tick den Slot frei. RXNE hat im HAL-Handler Vorrang. Ein noch gesetztes TC bei aktivem TCIE kann erneut bedient werden. Ein einzelnes frühes return belegt keinen verlorenen Interrupt.

**Belegte Schwachstellen.** Der Rückgabewert von `sendFrame()` in `source/app/ControlUnit.cpp` Z. 44–45 bleibt ungenutzt. `TXQueue::drop()` Z. 42–46 zählt nur Debug-Verluste. Ein abgelehnter ACK kann damit ungezählt bleiben. Falls TC oder die Abort-Rückmeldung dauerhaft fehlt, wartet Z. 100–112 ohne eigene Fortschrittsprüfung. Der DMA-Fehlerpfad prüft zusätzlich TE (`UartTransport.cpp` Z. 54–58, HAL UART Z. 3765–3796). Im Test wird stets nur eine Antwort erwartet. Ein voller Puffer ohne vorausgehenden Defekt ist deshalb wenig plausibel.

## 5. Bahnabschaltung, Zeitbasis und Speicher

- `ControlUnitController.h` Z. 70, 82–83 und `ControlUnit.cpp` Z. 156–175. Die unsigned Differenz aus HAL-Tick und letztem Heartbeat ist für 1000 ms auch über den 32-Bit-Überlauf korrekt. Gleiches gilt für die kurze Interbyte-Differenz. SysTick erhöht die Zeitbasis in `stm32l0xx_it.c` Z. 127–133 und `stm32l0xx_hal.c` Z. 294–308. Ein dauernd verdrängter SysTick oder eine stehende Hauptschleife kann die Abschaltung verzögern. Das ist ein Software-Watchdog.
- `stopRailSignal()` Z. 151–154 entfernt nur CC1IE. Timeout, Kurzschluss und Signalfehler sperren PA8 über `RailPower::latchFault()` Z. 136–146. Der erste gespeicherte Fehler bleibt erhalten. UART, CC4 und ADC bleiben grundsätzlich aktiv. Auch OFF kann nach einem früheren Keepalive später in COMMUNICATION_TIMEOUT wechseln. Eine spätere `0x4103` beweist daher keinen Ausfall des UART.
- Über 15 µs CC1-Verspätung führt zum Bahnfehler. Bei über 15 µs CC4-Verspätung werden Messwerte als ungültig markiert (`ControlUnit.cpp` Z. 75–124). Der modulo-16-Bit-Abstand ist für normale Überläufe richtig. Ein kompletter verpasster Timerumlauf von 65,536 ms wäre mehrdeutig. `Rails/RailShortCircuitDetector.cpp` Z. 10–24 zählt HIGH-Proben über 1500 mA, bei der 20. greift die Abschaltung. Eine gültige HIGH-Probe unter oder gleich der Grenze setzt den Zähler zurück. LOW wird ausgelassen.
- **Gesonderter Sicherheitsbefund.** `CurrentSensors.cpp` Z. 161–179 invalidiert bei ADC-Fehlern die Proben. `ControlUnit.cpp` Z. 166–169 überspringt bei fehlender Probe die Auswertung. Die 50-ms-Frischeprüfung Z. 198–199 dient nur der Telemetrie. Die HAL setzt ADC-OVRIE in `stm32l0xx_hal_adc.c` Z. 1541. Im Projekt fehlt eine Aktivierung von ADC1_COMP im NVIC samt eigenem Handler, der Vektor hat den schwachen Default-Alias in `startup_stm32l071xx.s` Z. 153, 230–231. Ein ADC-Overrun ist damit nicht automatisch als Callback beobachtbar. Kein Nachweis eines realen ADC-Ausfalls. Vor einer späteren Optimierung Ausfall der Messung und maximale Abschaltzeit gesondert absichern.
- Die beiden ADC-Kanäle sind Shunt-Strommessungen. Im untersuchten Code gibt es keine direkte Schwelle für fehlende Bahnspannung. PA8 wird als GPIO-Pegel gelesen. Ohne Bahnversorgung auftretende Fehler deshalb mit dem tatsächlichen Fehlerwort erfassen. Keine Schutzfunktion für Vergleichstests umgehen.
- **Speicher.** `STM32L071XX_FLASH.ld` Z. 56–65, 184–193 reserviert mindestens 512 B Heap und 1024 B Stack. Im Neubau sind 7440 von 20480 B einschließlich Reserven belegt. `_ebss=0x2000170C`, `_estack=0x20005000`. Die 1024 B sind keine feste Stackgrenze. Große Puffer liegen statisch. GCC `-fstack-usage` meldet u. a. 184 B für den HAL-UART-Handler und 304 B für `sendWords()` im Debug-Pfad. Verschachtelte Interrupts, Bibliotheksaufrufe und Exception-Frames hinzurechnen. Kein auffälliger Indexüberlauf bei 64 Wörtern, 128 Nutzbytes, maximal 264 kodierten Bytes und sechs Fahrzeugadressen. Signal- und Paketindizes bleiben im regulären Ablauf begrenzt. Kein Laufzeitbeweis gegen Stackfehler.
- Der DMA-Puffer in `CurrentSensors.h` Z. 66 ist ein nicht-volatile Halbwortarray, das an `HAL_ADC_Start_DMA` als `uint32_t*` geht (Z. 39 der CPP-Datei). Im Debug-Layout liegt er bei `currentSensor_ + 42`, also nur halbwortausgerichtet. Die DMA-Konfiguration verwendet Halbwortzugriffe und die HAL reicht die Adresse weiter. Kein belegter fehlerhafter Wortzugriff. Bei späterer Optimierung Ausrichtung und Sichtbarkeit des DMA-Speichers explizit prüfen.

## 6. Was Python belegt und was die Tests zeigen

`tests/rail/live_control.py` Z. 23, 129–150, 158–171, 174–230, 238–239 und 262–265.

- Der Port wird einmal geleert. Ein Read wartet bis 20 ms, das Schreiben bis 200 ms. Die Antwortfrist von 750 ms beginnt nach dem Schreiben und der TX-Ausgabe. `time.monotonic()` ist geeignet. Der letzte Read und das Betriebssystem können die tatsächliche Dauer verlängern.
- `raw_since_send` bekommt die Daten **vor** der Dekodierung. Ein reiner CRC- oder Escape-Fehler einer empfangenen Antwort würde Rohbytes hinterlassen. „Keine Bytes“ bedeutet, dass in diesem Austausch kein nichtleerer Read registriert wurde. Ein erfolgreiches write beweist nicht die Ankunft auf PA3.
- Der Client sendet vor jedem Fahrzeugbefehl einen Keepalive und danach standardmäßig 250 ms nach der letzten Antwort den nächsten. Status folgt etwa alle zwei Sekunden, mit eigenem vorgeschaltetem Keepalive. Bei gleichzeitig fälligen Terminen sind zwei Keepalives möglich. Einzelaustauschzeiten können sich auf über 1 s addieren. Das ist bei langsamen Antworten relevant und erklärt allein keine leeren Reads. `pending_frames` kann eine bereits gelesene zweite Antwort für den nächsten Austausch aufbewahren. Ohne Transaktionsnummer ist ein altes passendes ACK dann mehrdeutig.
- Beim ersten Antworttimeout setzt der Client `responsive=False`. Es folgt kein weiterer Request und auch kein `0x2000` aus finally. Die Firmware muss dann selbst abschalten. Geht die Anfrage verloren, endet der 1-s-Watchdog bei typischem Verlauf etwa gleichzeitig mit der Fehlermeldung. Geht nur das ACK verloren, liegt die Abschaltung eher 250 ms danach. Diese Zeiten sind Anhaltspunkte ab dem letzten **verarbeiteten** Keepalive.
- **Reproduktion im FakePort.** Nach der Startsequenz habe ich ausschließlich das ACK des dritten periodischen Keepalives verworfen. Zwei ACKs, dann exakt die gemeldete Ausnahme nach etwa 1,51 s Gesamtlaufzeit. Der Client sendete keinen weiteren Befehl. Der FakePort konnte mit einem neuen Link direkt antworten. Er simuliert den Firmware-Watchdog nicht.
- **Firmwaremodell.** Mit gesetztem RXNE und injiziertem ORE im vierten Byte eines Keepalives stieg `rxErrors_` um eins, `validFrames_` und der Heartbeat blieben unverändert, TX blieb frei. Nach 1000 ms ohne gültigen neuen Keepalive war CC1IE aus und der Zustand 0xF1. Der nächste gültige `0x1100` erzeugte `0x4103` im TX-DMA-Puffer. Ein anschließendes `0x0100` ergab ACK in beiden Images, im neuen Stand zusätzlich OFF. FE und NE im Neubau führten ebenfalls zur Erholung beim nächsten gültigen Frame. Die IRQ-Ereignisse einschließlich DMA- und USART-Abschluss waren vorgegeben. Der Versuch zeigt die Softwarefolge eines Fehlers. Für COM8 fehlt noch der Nachweis.
- **Tests.** Die drei neu gebauten C++-Tests `uart-transport`, `uart-rail-integration` und `signal-generator` sowie sieben Python-Tests bestanden. `tests/uart/UartTransportTest.cpp` Z. 117–185, 190–278 deckt ungültige Frames, Ringüberlauf, ORE, Queue und Fehlerpfade ab. `tests/uart/UartRailIntegrationTest.cpp` Z. 76–151, 231–339 simuliert Empfang und Timer mit vorgegebenen Ereignissen ohne reale ISR-Kosten. `tests/rail/test_live_control.py` Z. 70–141 testet u. a. den Abbruch ohne weitere Übertragung. Der Firmware-CMake-Probelauf blieb in Ninja hängen. Der unabhängige Neubau erfolgte direkt mit Arm GCC anhand der Debug-Compile-Datenbank, den Linkeroptionen und zusätzlicher Stackauswertung. Keine Änderung am Projekt, kein Flashen, kein Zugriff auf den seriellen Port.

## 7. Diagnose am Board in Reihenfolge

**Zuerst passiv beobachten.** An einer aktiven Leistungsstufe den Kern nicht anhalten. Ein Halt kann PA8 auf dem letzten Pegel belassen und sowohl die softwarebasierte Stromüberwachung als auch den Timeout stillsetzen. Außerdem erzeugen Breakpoints selbst ORE und verspätete Timerereignisse. Haltepunkte nur bei unabhängig gesichertem Ausgang einsetzen. Die Schutzlogik eingeschaltet lassen. Den ersten Fehler vor einem Reset sichern.

1. Tatsächlich ausgeführtes Image prüfen. Dann PA3 (MCU-RX), PA2 (MCU-TX) und PA8 zeitgleich ab vor `0x2001` bis über die Fehlermeldung hinaus erfassen. Bei Bedarf VDD und NRST am MCU ergänzen. 115200 8N1 dekodieren. Letzter erwarteter Keepalive `A5 5A 02 01 00 91 CD`, ACK `A5 5A 02 30 00 A7 69`. Byteabstände innerhalb des Frames und Zeitpunkt der letzten PA8-Flanke festhalten.
2. **Nach sicher bestätigter Abschaltung**, ohne MCU-Reset, zuerst ausschließlich lesend `0x1000` und `0x1100` senden. Dazu die Frames `A5 5A 02 10 00 A1 8F` und `A5 5A 02 11 00 92 BE` jeweils einzeln verwenden. Keinen Keepalive, kein RESET_FAULT und kein erneutes Einschalten davor. Ein Neustart von `live_control.py` würde den Timeout im aktuellen Stand löschen. Reagiert die CU, ist ein bis zum Reset festhängender UART für diesen Lauf widerlegt. Diese zwei Anfragen bei der Auswertung der Zähler berücksichtigen.
3. Bei gesichertem Ausgang Kontrolllauf nur mit Statusabfragen bei OFF, ohne `0x2001`. Das trennt die ständig aktive ADC-Last von CC1 und Schaltstufe. Danach mit bereits vorliegenden ON-Mitschnitten vergleichen. Das Entfernen des Autos lässt CC1 aktiv.
4. Vor und nach dem fehlenden Austausch nach Möglichkeit per laufendem SWD-Speicherzugriff die untenstehenden RAM-Werte vergleichen. Keine kontinuierliche Registeransicht auf RDR verwenden. Ein Lesen kann RXNE löschen und damit die Messung verändern. Keine Flags vor der Sicherung quittieren.

| Beobachtung | Schluss und nächste Prüfung |
|---|---|
| PA3 fehlt oder Daten unvollständig | Host, USB, VCP/Relay und RX-Leitung vor dem Parser untersuchen. |
| PA3 korrekt, PA2 korrekt | STM32 hat geantwortet. Verbindung vom TX-Pin bis zum Python-Read einschließlich Pegel und Port beobachten. |
| PA3 korrekt, PA2 still, RX-Fehler steigen | HAL-Fehlermaske sichern. ORE spricht für zu späte Entnahme, FE/NE für Signalqualität oder Baudrate. Der Sammelzähler enthält auch Ringüberläufe. |
| RX-Index wächst, gültige Frames bleiben stehen | CRC-, Framing-, Timeoutzähler, Ringabstand, `dataLost_` und Parserzustand prüfen. |
| Heartbeat erneuert, PA2 still | TX-Queue, DMA-Kanal 4 und TC-Kette verfolgen. Ein bereits ausgeführtes Kommando kann ohne Rückmeldung bleiben. |
| Tick fällt zurück oder RAM-Zähler starten neu | Reset, NRST und Versorgung erfassen. RCC-Resetflags können seit dem Boot stehen. Vorher-Nachher-Vergleich verwenden. |
| Viele unabhängige Werte stehen | PC, xPSR/IPSR, PRIMASK, MSP, SCB->ICSR und NVIC-Freigaben/Pendings prüfen. |

### RAM und Register

Für beide verglichenen Images per Symbolen und Typ-Offsets bestimmt. Für andere Builds zuerst über deren ELF auflösen. In GDB z. B. `p/x &'(anonymous namespace)::uartTransport'.rxErrors_`.

| RAM-Adresse | Typ und Zustand |
|---|---|
| `0x20000028` | u32 `uwTick` |
| `0x20000E98`, `0x20000EA0` | u8 `pendingCount_`, u32 `completedFrames_` |
| `0x20000EA8`, `0x20000EAC` | u32 TX `errors_`, i8 `activeIndex_` (−1 ist frei), danach vier Byte-Flags `txComplete_`, `txError_`, `aborting_`, `abortComplete_` |
| `0x20000F3C` bis `0x20000F48` | vier u32 `crcErrors_`, `framingErrors_`, `timeouts_`, `validFrames_` |
| `0x2000134C`, `0x2000134E`, `0x20001358` | u16 Leseindex, u16 Schreibindex, u32 `rxErrors_` |
| `0x20001500`, `0x20001564` | Zustand der Bahn, u32 `lastHeartbeat_ms_` |

- **RX bereit zum Empfang** zwischen Bytes typischerweise `huart2.RxState=0x22`, `RxXferCount=1`, `RxISR=UART_RxISR_8BIT`, `CR1.UE/RE/TE/RXNEIE=1`, `CR3.EIE=1`, `OVRDIS=0`, `DMAR=0`. ISR auf RXNE, ORE, FE, NE, TC und TXE prüfen. `BRR` bei 16 MHz und Oversampling 16 typischerweise 139. Eine Momentaufnahme im HAL-Callback kann zulässig anders aussehen.
- **TX** vor dem Start `huart2.gState=READY`. Während DMA `BUSY_TX`, `CR3.DMAT=1`, `DMA1_Channel4->CNDTR` sollte abnehmen. Bei Stillstand `CCR`, `CPAR` (TDR), `CMAR`, `DMA1->ISR` mit HTIF4/TCIF4/TEIF4 und `hdma_usart2_tx.State/ErrorCode` erfassen. Nach dem DMA-Callback `DMAT=0`, `TCIE=1` bis USART-TC. Dauerhaft TC und TCIE bei fehlendem Callback führt zur Prüfung von NVIC und PRIMASK. Ein einzelnes gesetztes TC bei inaktivem Sender ist normal.
- **NVIC und Timer** über `NVIC->ISER[0]` und `ISPR[0]` für IRQ 9 (ADC-DMA), 11 (TX-DMA), 15 (TIM2), 28 (USART2) prüfen. Prioritäten aus der Tabelle vergleichen. TIM2 CNT, SR, DIER, CCR1, CCR4 und ADC1 ISR.OVR mit `hadc.ErrorCode` vergleichen. `elapsedSince()` am Ereignis bewerten, nicht aus einem verzögerten Debugger-Read rekonstruieren.
- **Reset und Fehler** über `RCC->CSR` mit PORRSTF, PINRSTF, SFTRSTF, IWDGRSTF und WWDGRSTF. Am Eintritt in den HardFault LR/EXC_RETURN sichern. Bit 2 wählt MSP oder PSP. Im gestapelten Basisframe liegen LR an SP+20, PC an SP+24 und xPSR an SP+28, vor dem Handler-Prolog. PC über die passende ELF auflösen. Siehe [ST PM0223 zum Cortex-M0+](https://www.st.com/resource/en/programming_manual/pm0223-stm32-cortexm0-mcus-programming-manual-stmicroelectronics.pdf).

### Gezielte Haltepunkte bei unabhängig gesichertem Ausgang

| Ziel | Stelle | Was sichern |
|---|---|---|
| Fehlerursache vor HAL-Neustart | `source/app/ControlUnit.cpp` Z. 92–95, `HAL_UART_ErrorCallback` bei beiden Images `0x08005810` | `huart2.ErrorCode` vor `armReceive()`. HAL-Masken ORE 0x08, FE 0x04, NE 0x02. Im aufrufenden HAL-Handler `isrflags` ansehen. Die Hardwareflags können bereits gelöscht sein. |
| Nur tatsächliche UART-Fehler | `stm32l0xx_hal_uart.c` Z. 2264, 2272, 2282 | FE, NE oder ORE vor dem ICR-Schreiben. Nicht auf jedes Byte anhalten. |
| Abgelehnte oder wartende Antwort | `TxQueue.cpp` Z. 70–71, 139–151 und 155–168 | Ablehnungsgrund, status, aktiver Slot und Abschlussflags. |
| Erste Abschaltung | `RailPower.cpp` Z. 136–145, `ControlUnit.cpp` Z. 91–92, 115, 160–162, 173–174 | Erster Aufrufer, Fehlerzustand, Zeitdifferenz, Stromprobe, CC1/CC4-Verspätung. |
| CPU-Stillstand oder Neustart | `stm32l0xx_it.c` Z. 71–95, `main.c` Z. 170–177, `startup_stm32l071xx.s` Z. 50, 108–110 | NMI, HardFault, Error_Handler, Reset_Handler und Default_Handler. Diese Endlosschleifen erzwingen keinen sicheren PA8-Pegel. |

## 8. Minimale Korrekturen nach Bestätigung

1. **Diagnose zuerst.** Getrennte ORE-, FE-, NE-, Ringverlust-, TX-Ablehnungs- und DMA-Fehlerzähler und einen ersten Fehlerschnappschuss im RAM vor dem HAL-Neustart vorsehen. Keine UART-Ausgaben im IRQ. Maximaldauer von ADC-TC und TIM2 sowie den Abstand zum RDR-Lesen mit freiem GPIO und Logikanalysator bestimmen. Kein Halt im zeitkritischen Betrieb.
2. **Bei ORE zuerst die übergeordnete ISR verkürzen.** Für die fest eingestellten 20 mΩ und Verstärkung 50 ist die bisherige Rechnung exakt `(uint32_t(raw) * 3300U) / 4095U`. Das größte Produkt ist 13 513 500 und passt in 32 Bit. Nur für geprüfte Konfiguration und gültigen Rohwert einsetzen, allgemeine Konfiguration weiter unterstützen. Alternativ Versorgungstelemetrie außerhalb der ISR berechnen. Die zeitkritische Bahnprüfung, Pegelzuordnung und alle Proben erhalten. HT-IRQ des ADC nur dann weglassen, wenn die ungenutzte Halbtransfer-Rückmeldung nachweislich entbehrlich ist.
3. **Bei weiterhin knapper RX-Zeit** schlanken RX-Pfad oder zirkuläres RX-DMA mit expliziter Fehler- und Lückenbehandlung prüfen. Ein pauschaler Prioritätstausch gefährdet die Mess- und Signaltoleranzen. Bei TX-Befund zunächst den fehlenden Übergang lokalisieren. Einen DMA-Slot erst nach bestätigtem Abschluss oder Abbruch freigeben. Ablehnungen auch für NORMAL und CRITICAL zählen.
4. **Diagnose am PC** mit monotonen Zeitstempeln pro write und erstem/letztem Read ergänzen. Keine automatische Wiederfreigabe nach ACK-Verlust. Für spätere Tests Status vor dem ersten Keepalive lesen, damit ein alter Timeout sichtbar bleibt.
5. **Abnahme** mit OFF und ON, leerer Bahn und Fahrzeug, bewusst ausgelassenem Keepalive, beschädigtem Frame mit anschließend gültiger Statusabfrage und nachgewiesenen Reaktionszeiten der Stromüberwachung. Alle 4 096 Rohwerte vor und nach Rechenoptimierung vergleichen. Grenzen, 20-Proben-Regel, 15-µs-Prüfung, Watchdog und Ausgangssperre beibehalten.

## 9. Umsetzung und Prüfung

### Geänderter Ablauf

- [CurrentSensors.cpp](../../source/libraries/custom/Rails/CurrentSensors.cpp) Z. 43, 62–79 und 130–165. Der ADC liefert weiterhin beide Kanäle im 400-µs-Raster. Nur der ungenutzte Halbtransfer-Interrupt des ADC ist abgeschaltet. DMA-Abschluss und DMA-Fehler bleiben aktiv. Der Abschluss übernimmt die Rohwerte aus dem ausgerichteten DMA-Puffer. Der Hauptschleife stehen Bahnwert und Pegel als zusammengehörige Probe zur Verfügung. Die Division erfolgt nach Wiederherstellung von PRIMASK. Der Versorgungsstrom wird nur bei Bedarf für die Telemetrie berechnet.
- Bei Verstärkung × Shunt in mΩ von 500 oder 1000 und hinreichend kleiner Referenzspannung genügt eine exakte 32-Bit-Rechnung. Für abweichende Konfigurationen bleibt die allgemeine 64-Bit-Formel außerhalb des IRQ erhalten.
- [ControlUnit.cpp](../../source/libraries/custom/ControlUnit.cpp) Z. 126–154 und 161–211. Bei ausgeschaltetem CC1 wird das erste Telegramm vor der Interruptsperre vorbereitet. Freigabe und Planung des ersten Compare bleiben geschützt. Die NVIC-Reihenfolge, der Grenzwert von 1500 mA, die 20 HIGH-Proben, die 15-µs-Prüfung und das 1000-ms-Timeout bleiben erhalten.
- [GCC-Toolchain](../../source/libraries/core/cmake/gcc-arm-none-eabi.cmake) Z. 31–35. Debug verwendet für C und C++ `-Og -g3`, damit auch der Ein-Byte-Empfang der HAL und TIM2 weniger CPU-Zeit belegen. Im Debugger können einzelne lokale Variablen wegoptimiert sein. Release bleibt bei `-Os`.
- [UartTransport.cpp](../../source/libraries/custom/Communication/UartTransport.cpp) und [TxQueue.cpp](../../source/libraries/custom/Communication/TxQueue.cpp) zählen UART-Fehlerarten, Ringüberläufe und verworfene Antworten getrennt. Die Zähler sind per SWD lesbar. Das Protokoll und das Verhalten von `live_control.py` bei fehlendem ACK bleiben unverändert.

### Vergleich mit dem ursprünglichen Debug-Build

Modellierte Ausführungszeit bei 16 MHz mit derselben Methode wie in Abschnitt 3, ohne Hardwaremessung. ADC mit verfügbarer Pegelzuordnung, reguläres CC1-Halbbit und fehlerfreies RXNE als getrennte Pfade.

| Pfad | Vorher | Nachher |
|---|---:|---:|
| ADC-DMA HT | 9,5 µs | entfällt |
| ADC-DMA TC bei 0/0, 20/20 und 100/100 | 76–111 µs | jeweils ca. 13 µs |
| TIM2 CC1 | 26 µs | ca. 13 µs |
| USART2 RXNE mit HAL-Neustart | 56 µs | ca. 27 µs |

Der Vergleich umfasst die Quellcodeänderungen und den Wechsel auf `-Og`. Er ist keine Worst-Case-Garantie. Die Disassemblierung bestätigt die Wiederherstellung von PRIMASK vor `CurrentSensor::convert()` und das Fehlen der Stromumrechnung im DMA-Abschluss.

### Verifikation

| Prüfung | Ergebnis |
|---|---|
| CMake/Ninja Debug | Erfolgreich, 21 984 B Flash und 7 512 B RAM einschließlich Reserven |
| CMake/Ninja Release | Erfolgreich, 19 416 B Flash und 7 504 B RAM einschließlich Reserven |
| C++-Hosttests | 5 von 5 bestanden, einschließlich `uart-rail-current-loss` |
| Python-Unittests | 19 von 19 bestanden |
| Boardtest an COM8 | ADC-Trigger 30 s geprüft. Anschließend Firmware mit gepaarten Rohwerten geflasht, verifiziert und bei ausgeschalteter Bahn getestet. |

[UartRailIntegrationTest.cpp](../../tests/uart/UartRailIntegrationTest.cpp) vergleicht alle 4096 ADC-Codes für beide R010-Kanäle mit der allgemeinen Rechnung und prüft weitere Sensorkonfigurationen. Bei 1500 mA bleibt die Bahn im simulierten Dauerlauf aktiv. Bei 1502 mA löst der Detektor mit der 20. HIGH-Probe aus. Ein künstlicher ORE im Keepalive erzeugt kein ACK, erneuert den Watchdog nicht und lässt die nächste Statusabfrage zu.

Der neue Dauerlauf simuliert sechs Fahrzeugbefehle mit Fahrstufe 1, 240 reguläre Keepalives, 30 Statusabfragen mit zusätzlichem Keepalive und das Abschalten. Die simulierten Bytes liegen 87 µs auseinander. Über mehr als 60 Sekunden Modellzeit werden Timer- und ADC-Ereignisse zwischen den Bytes verarbeitet. Der Hosttest prüft die logische Reihenfolge mit nachgebildeter HAL. Er misst keine realen Interruptlatenzen.

### Nachtrag zum regelmäßigen Flackern der Scheinwerfer

Der bisherige PG-Wert `0x3E0` sperrte Ghostcars und enthielt kein wechselndes Taktbit. Der [Signalgenerator](../../source/libraries/custom/Rails/SignalGenerator.cpp) sendet jetzt gemäß [OpenSlot](https://openslot.de/docs/datenprotokoll) abwechselnd `0x3C8` und `0x3D8`. Ob diese Abweichung die Scheinwerfer oder den Stillstand des konkreten Fahrzeugs erklärt, ist am Gleis zu prüfen. Für Lasttests alle Fahrzeuge entfernen, da Ghostcars nun freigegeben sind.

Der Signaltest prüft die zehn Telegramme je Zyklus, die Manchester-Halbbitdauer und den Neustart. Im simulierten Dauerlauf wurden mindestens 800 wechselnde PG-Wörter geprüft. Am Fahrzeug blieb das Blinken nach der PG-Änderung bestehen.

### Stillstand unter Last und R010-Korrektur

Im COM8-Mitschnitt mit Fahrstufe 3 sind alle 52 Anfragen und Antworten einschließlich CRC gültig. 25 Keepalives, 60 einzelne Fahrstufenbestätigungen und neun Statusmeldungen `0x4001` nach dem Einschalten sind belegt. Am Ende sendet der PC `0x2000`. Der Mitschnitt enthält weder Zeitmarken zum Stillstand noch Full-Debug-Daten. Er bestätigt keine Übermittlung zum Fahrzeug. Das Auto läuft mit frei drehenden Rädern weiter. Auf der Bahn tritt der Ausfall laut Beobachtung auch bei Stufe 12 auf.

R27 ist am Board als R010 bestätigt. Die V1-Stückliste führt R24 ebenfalls als [10 mΩ](https://www.digikey.com/en/products/detail/bourns-inc/CRA2512-FZ-R010ELF/1775029). IC5 und IC6 messen laut Schaltplan jeweils einen Shunt mit [Verstärkung 50](https://www.ti.com/lit/ds/symlink/ina180.pdf#page=4). Die alte 20-mΩ-Konfiguration unterschätzte den Strom um den Faktor zwei. Bei idealer Skalierung lag die reale Schwelle damit bei rund 3 A. Der Fehler erklärt keine vorzeitige Überstromabschaltung.

Mit 3,3 V Referenz rechnet die korrigierte Firmware `floor(raw × 6600 / 4095)` in mA. Code 931 ergibt 1500 mA, 932 ergibt 1502 mA. Der Test mit 932 scheiterte vor der Änderung. Danach schalten PA8 und TIM2 CC1 bei anhaltender Überschreitung ab, der Status wird `0x4002`, der Grund `0x4101` und das Wiedereinschalten bleibt gesperrt. Die [Schutzlogik](ARCHITECTURE.md) bleibt erhalten. Kalibrierung und Abschaltzeit am Board sind offen. Kein direkter Kurzschlussversuch.

Mit `--full-debug` erfasst das [Testskript](../../tests/rail/live_control.py) die [Full-Debug-Felder](MOXA.md#full-debug) in einer CSV. Der Hosttest prüft einen dreimillisekündigen Ausschlag zwischen zwei Ausgaben und die folgende Abschaltung in einem neuen Messfenster. Für die Fehlersuche den Zeitpunkt des Stillstands mit Bahnstatus, Stromwerten, Probenzahl und Änderungen der Fehlerzähler vergleichen. Wenn die Bahn eingeschaltet bleibt, TP4 (PA8) und TP5 (Bahn) mit geeigneter Messtechnik unter Last vergleichen. Die Höhe des HIGH-Pegels allein belegt keine gültigen LOW-Impulse. Der V1-Plan nennt einen anderen STM32, daher Messpunkte am konkreten Board bestätigen.

### Hardwarebefund vom 15.12.2026 zur fehlenden Strommessung

Im Lauf `full_debug_20261215_131412_939058.csv` fehlen in allen acht eingeschalteten Messfenstern zwischen 115 und 813 ms die beiden Stromwerte. `high_count` bleibt null. Das ist keine Messung von 0 mA. Bei 917 ms ist die Bahn nach dem Ausschaltbefehl aus. Der frühere Code übersprang die Schutzprüfung bei fehlenden Proben und erlaubte trotzdem die Freigabe. Der Hosttest hatte zu jedem Timerereignis selbst einen DMA-Abschluss simuliert und konnte diesen Hardwarefehler nicht erkennen.

SWD im [Hot-Plug-Modus](https://www.st.com/resource/en/user_manual/dm00403500-stm32cubeprogrammer-software-description-stmicroelectronics.pdf#page=107) zeigte laufendes TIM2 mit wechselndem CCR4, aber `CCMR2=0`, `ADC_CR=0x10000005`, `ADC_ISR=0x801`, `ADC_CFGR1=0x14C3` und ungültige Rohwerte `0xFFFF` beider Kanäle. Erst nach Freigabe und Trennung der Bahnversorgung wurde ausschließlich `TIM2_CCMR2` auf `0x3000` gesetzt. Sofort erschien `ADC_ISR=0x80B`, der DMA-Puffer enthielt Messwerte. Für den Test wurde das Register anschließend zurückgesetzt. Der vorherige Timing-Modus lieferte dem flankengetriggerten ADC auf diesem Board keine nutzbare Flanke.

Die korrigierte [TIM2-Konfiguration](../../source/libraries/core/Core/Src/tim.c) verwendet Toggle für CH4. Der [ADC](../../source/libraries/core/Core/Src/adc.c) erfasst steigende und fallende Flanken (`CFGR1=0x1CC3`). So löst jeder Compare aus. Die [CubeMX-Datei](../../source/libraries/core/ControlUnit.ioc) enthält dieselben Einstellungen. Die Hauptschleife überwacht den [Ausfall der Messung](ARCHITECTURE.md). Die gewählten Grenzen von zwei HAL-Ticks für Messpaare und vier für HIGH-Proben sind unter Last zu überprüfen.

Nach dem Flashen an `0x08000000`, erfolgreichem Verify und Reset blieben PA8-Ansteuerung und Bahnfreigabe aus. `py tests/rail/live_control.py --port COM8 --debug-only --seconds 30` ergab in `full_debug_20261215_131953_597280.csv` 299 Datensätze mit 298 Differenzen von genau 250 Messpaaren, einschließlich eines 16-Bit-Überlaufs. Keine ADC-Sperre, UART-, Frame-, CRC- oder Timeoutfehler und keine verworfenen Debugframes. Bei ausgeschalteter Bahn ist `high_count=0` korrekt. Die ausgewiesenen 9–19 mA Versorgung bei getrennter Bahnversorgung sind ohne Referenzmessung kein Kalibriernachweis. Offen bleiben die Signalform unter Last, die Stromgenauigkeit, das Abschaltverhalten am Board und die Ursache des Fahrzeugstillstands.

### Zwei Überstromabschaltungen nach der ADC-Korrektur am 15.12.2026

Beide Läufe mit Fahrstufe 3 zeigen eine Verriegelung mit `state=255`, `fault=1` und `adc_fault=0`. Bei allen aufeinanderfolgenden Datensätzen stieg `adc_pairs` um 250. Die UART-, CRC-, Empfangs- und Debug-Verlustzähler blieben null. Die Zeiten geben den Empfang der jeweiligen Meldung am PC an.

| Lokale CSV | Erste Fehlermeldung | HIGH-Proben im Fehlerfenster | Minimum / Mittel / Maximum |
|---|---:|---:|---:|
| `full_debug_20261215_132537_054405.csv` | 4024 ms | 167 | 9 / 322 / 2983 mA |
| `full_debug_20261215_132603_685373.csv` | 121 ms | 100 | 16 / 513 / 2694 mA |

Im ersten Lauf lagen die Mittelwerte von Fenster 2 bis 39 bei 16 mA, mit höchstens 25 mA Spitzenwert. Das erste Fenster hatte eine einzelne erfasste Maximalangabe von 1247 mA. Im zweiten Lauf wurde die vorherige Sperre quittiert. Nach erfolgreicher Freigabe wurde bereits im ersten Debugfenster erneut abgeschaltet. Der anschließende lesende SWD-Zugriff ergab `rail_.state_=0xFF`, gesperrten Ausgang, ausgeschalteten CC1 und `lastHighTrackCurrent_mA_=2296` bei 384390 ms MCU-Laufzeit. Die Fahrstufe aller sechs Adressen war weiter 3.

Der [Detektor](../../source/libraries/custom/Rails/RailShortCircuitDetector.cpp#L10) benötigt 20 gültige HIGH-Messungen über 1500 mA ohne dazwischenliegenden HIGH-Wert bis einschließlich 1500 mA. Beim 400-µs-Raster liegen nominal mindestens 7,6 ms zwischen erster und letzter dieser Proben. LOW-Abschnitte zählen nicht. Der Fenstermittelwert steuert die Abschaltung nicht. [ControlUnit::tickDebug](../../source/libraries/custom/ControlUnit.cpp#L234) liest den Versorgungsstrom beim Erstellen des Datensatzes nach der Abschaltung. Die dort gemeldeten 12 mA sind kein zeitgleiches Vergleichssignal zur Bahnspitze.

Das Fahrzeug blieb laut Beobachtung auf der Bahn. Der Stromanstieg nach knapp vier Sekunden fällt daher nicht mit einem Aufsetzen zusammen. In den 38 Messfenstern zwischen dem ersten Fenster und der Abschaltung wurden 8842 HIGH-Proben erfasst. Der Höchstwert betrug 25 mA. Ein durchgehend hoher Blockierstrom während dieser Zeit ist damit unwahrscheinlich. Ein späterer Anlaufversuch ist möglich, aber nicht belegt.

Die angeforderte Fahrstufe blieb 3. Der RX-Zähler stieg zwischen 3920 und 4024 ms von 80 auf 82. Die CSV enthält weder die beiden Befehlswörter noch ihre zeitliche Reihenfolge gegenüber dem Stromanstieg. Das [Skript](../../tests/rail/live_control.py#L316) wiederholt dieselben Fahrstufen. Ob der Decoder sie umgesetzt hat, ist unbekannt.

Für den nächsten Diagnosevergleich die gepaarten PA0/PA1-Rohwerte unmittelbar vor der Abschaltung zusammen mit dem PA8-Pegel sichern. So lässt sich prüfen, ob der Anstieg am Bahn-Shunt auch im Versorgungspfad sichtbar ist. Die reale Stromhöhe, die Ursache der Grenzüberschreitung und ein Zusammenhang mit dem früheren Blinken bei inaktiver ADC-Messung bleiben offen. Stromgrenze, Probenzahl und Fehlerverriegelung unverändert lassen.

### Gepaarte ADC-Ausgabe

`py tests/rail/live_control.py --port COM8 --adc-only` gibt ohne Freigabe der Bahn die echten ADC-Codes und beide in der Firmware umgerechneten Ströme aus. Die vier Werte stammen aus derselben ADC-Sequenz. Die Zusatzfelder stehen auch in der Full-Debug-CSV als `pa0_raw`, `pa1_raw`, `pa0_mA` und `pa1_mA`. Es erscheint ein Messpaar pro 100-ms-Fenster. Das letzte HIGH-Paar hat Vorrang, damit die Probe am Abschaltpunkt im nächsten Datensatz erhalten bleibt.

Der Reset beim Flashen löschte die alte Überstromverriegelung. Der Test mit getrennter Bahnversorgung erfasste in sechs Sekunden 59 Messpaare auf COM8. Für beide Kanäle stimmten alle Werte mit `floor(raw × 6600 / 4095)` überein. Der Ausgang blieb aus. Das Verhalten bei Überstrom wurde für diese Version im Hosttest geprüft. Eine Kalibrierung und ein erneuter Lasttest am Board stehen aus.

### Manchester-Prüfung und lastabhängiger Stillstand am 15.12.2026

Laut Beobachtung lief das Auto mit frei drehenden Rädern im vorherigen Test durch. Beim Aufsetzen trat der Stillstand auf. Die CSV-Dateien enthalten keine Markierung für das Aufsetzen oder den Motorstillstand. Zwei Verläufe sind zu unterscheiden.

| Lauf mit Fahrstufe 3 | Befund |
|---|---|
| `full_debug_20261215_140317_754552.csv` | Alle 100 EIN-Fenster ohne Fehler. Die HIGH-Mittelwerte fielen von 1026 über 754 auf 72 mA. Von 422 bis 10032 ms lagen sie bei 65–66 mA. Erst bei 10130 ms meldete der Controller AUS. |
| `full_debug_20261215_140534_191503.csv` | Schon bei 122 ms Überstromsperre, `state=255`, `fault=1`, Spitzenwert 2922 mA. |

Der erste Verlauf passt zu einem Ende des Motorantriebs bei weiter freigegebener Bahn. Die Strommessung allein belegt weder die Drehzahl noch den Empfang der Daten im Decoder. Die HIGH-Klassifizierung liest [PA8](../../source/libraries/custom/ControlUnit.cpp#L123). Sie erfasst die Spannung am Gleis während LOW nicht.

**Prüfung der Sollwerte.** Der [Flankentest](../../tests/rail/SignalGeneratorTest.cpp#L53) liest nur Pegelwechsel aus dem [Generator](../../source/libraries/custom/Rails/SignalGenerator.cpp#L66). Die erste fallende Flanke markiert die Mitte des Startbits. Alle 100 µs folgt die nächste Bitmitte, fallend für 1 und steigend für 0. Zwischenflanken nach 50 µs tragen kein neues Bit. Die [Manchester-Beschreibung](https://www.andreas-wahl.de/dateien/startampel/startampel-baerenkeller-software-dokumentation.pdf#page=10) und die [Paketfolge bei OpenSlot](https://openslot.de/docs/datenprotokoll) dienen als Referenz. Der Test bestand für 16 Fahrstufen mit jeweils zwei vollständigen Zyklen, also 320 Paketen. Er prüft das Modell ohne IRQ-Latenzen und Leistungsteil.

Alle 7,5 ms startet ein Paket. Jede der sechs Adressen erhält ihre Fahrstufe alle 75 ms, unabhängig vom Wiederholintervall in Python. Beispiel für Auto 1 bei Stufe 3 ohne Spurwechsel und Tankfunktion ist `1 000 1 0011 0` (`0x226`). Die [CAR-Bildung](../../source/libraries/custom/Rails/SignalGenerator.cpp#L119) erzeugt dabei keinen wechselnden Tastendruck. Das feste PRG-Wort entspricht [einem Beispiel](https://openslot.de/docs-files/packet_PRG.png). Ob eine Original-CU im Dauerbetrieb dieselbe PRG-Folge sendet, ist offen.

**Spätere SWD-Stichproben nach den Läufen.** Bei zwei lesenden Abfragen stand die Bahn auf `0xF1`. Die letzte HIGH-Probe folgte jeweils nur 25 bzw. 139 ms nach dem letzten Keepalive. Das [Skript](../../tests/rail/live_control.py#L388) sendet beim Ende normalerweise AUS. [AUS](../../source/libraries/custom/ControlUnit.cpp#L318) lässt die Keepalive-Überwachung aktiv. Nach 1000 ms kann [tick()](../../source/libraries/custom/ControlUnit.cpp#L174) daher auch nach regulärem AUS eine [Timeoutsperre](../../source/libraries/custom/Rails/RailPower.cpp#L136) setzen. Eine bestehende Überstromsperre bleibt erhalten. Der spätere Timeout belegt keinen Ausfall während der Fahrt. Maßgeblich ist der Status beim Stillstand vor Skriptende.

Die aktuelle [Konfiguration](../../source/app/ControlUnit.cpp#L15) und die ausgelesenen Flash- und RAM-Werte zeigen 2500 mA und 20 Proben. Die ältere Datei `build/Debug/ControlUnit.bin` enthält am Offset `0x5548` noch 1500 mA. Die beiden Stände getrennt bewerten. Die Eignung der höheren Grenze ist ungeprüft. Für diese Analyse wurden weder Firmware noch Schutzparameter geändert.

**Messung zur Eingrenzung.** Der V1-Plan im Nachbarprojekt `CarerraController_V1` nennt einen anderen STM32. Messpunkte vorab am konkreten Board prüfen. Q9 trennt bei LOW die Versorgung. Der Plan sieht am Ausgang TP5 die Diode D2 mit Kathode an der Bahn und C13 (10 nF) vor. **C13 ist auf dem untersuchten Board laut Bestückungsangabe unbestückt.** Im V1-Layout gibt es dort keinen aktiven Schalter nach Masse. Wie schnell die Gleisspannung bei LOW fällt, hängt auch von der angeschlossenen Last ab. Ein stabiler HIGH-Wert von 15,2 V allein reicht für die Bewertung nicht aus.

1. PA8/TP4 und Bahn/TP5 gleichzeitig vor und nach dem Stillstand vergleichen. Bei unklarer Masseverbindung [geeignete Differenztastköpfe](https://www.tek.com/en/documents/technical-brief/floating-oscilloscope-measurements-and-operator-protection) verwenden. Mindestens 150 ms mit möglichst 5 MS/s oder mehr erfassen. Auf die erste fallende Flanke nach einer HIGH-Pause über 5 ms triggern und auf 100–200 µs pro Teilung zoomen.
2. Bei Bahn EIN und sauberem PA8 auf fehlende, verkürzte oder zusätzliche Flanken und die LOW-Spannung an TP5 achten. Bei Abweichungen TP6 (Gate von Q9) hinzunehmen. Bei bereits fehlerhaftem PA8 die [TIM2-Ausgabe](../../source/libraries/custom/ControlUnit.cpp#L79) prüfen. Haltepunkte am laufenden Leistungsausgang vermeiden.
3. Bei gültigen CAR-Wörtern am Gleis und weiterem Stillstand ein zweites Fahrzeug oder dieselbe Kombination an einer Original-CU vergleichen. Bei `0x4002` zuerst den Fehlergrund sichern. Die Überstromsperre für diesen Vergleich weder umgehen noch die Grenze weiter erhöhen.

### Direkter Vergleich mit und ohne Radlast am 15.12.2026

Beide Läufe erfolgten mit Fahrstufe 3. Im ersten Versuch stand das Auto vollständig auf der Bahn und stoppte nach kurzem Anfahren. Im zweiten Versuch drehten die angehobenen Hinterräder weiter. Beide Versuche wurden manuell mit Strg+C beendet. Verglichen werden die Mittelwerte der HIGH-Proben je 100-ms-Fenster. Die Zeiten sind gerundete Empfangszeiten am PC.

| Versuch | ca. 120 ms | ca. 220 ms | ca. 320 ms | ca. 420 ms | Höchste erfasste Probe |
|---|---:|---:|---:|---:|---:|
| Auf der Bahn, `full_debug_20261215_144651_811403.csv` | 1022 mA | 721 mA | 72 mA | 65 mA | 2717 mA |
| Räder frei, `full_debug_20261215_144749_559286.csv` | 817 mA | 371 mA | 241 mA | 236 mA | 2478 mA |

Im ersten Lauf fällt der PA1-Einzelwert schon bei 219 ms auf 116 mA, vor der ersten Wiederholung der Fahrstufen durch Python. Bei 420 ms liegt selbst das Maximum der 232 HIGH-Proben bei nur 77 mA. Im zweiten Lauf beträgt der Mittelwert der 20 Fenstermittel von 321 bis 2219 ms 224 mA. Ein einzelner PA1-Wert von 64 mA bei 2022 ms fällt dort in ein Fenster mit 219 mA Mittel und 383 mA Maximum. Daher für den Stillstand mehrere Messfenster betrachten. Ein weiterer Lauf mit unbekannter Radlast (`full_debug_20261215_144642_445476.csv`) zeigt ab 420 ms bis 4525 ms ebenfalls 65–66 mA bei Bahn EIN.

Alle 23 bzw. 51 protokollierten Anfrage-Antwort-Paare haben gültige CRCs. `0x4103` erscheint jeweils nur in der ersten Antwort vor dem Einschalten. Die Bahn bleibt bis zum manuellen AUS freigegeben, die anschließende Fehlerabfrage liefert beide Male `0x4100`. Die Software-Überstromverriegelung der ControlUnit hat in diesen beiden Versuchen nicht ausgelöst.

Offen bleibt, warum der Motorstrom unter Last wegfällt. Anheben ändert auch die Bewegung des Fahrzeugs über die Schiene. Zum Eingrenzen dasselbe Fahrzeug an einer Original-CU oder ein zweites Fahrzeug auf derselben Bahn vergleichen. Bei einer Messung mit PA8 und Bahnspannung möglichst auch das Signal am Fahrzeugeingang im Zeitfenster der ersten 300 ms erfassen. Der Stromverlauf allein belegt weder eine interne Decoderabschaltung noch einen Manchester-Fehler.

### Oszillogramm direkt am Gleis mit angehobenen Hinterrädern

Bei drehendem Motor zeigt CH1 (100 µs/div, 5 V/div) steile steigende Flanken und deutlich abgerundete fallende Flanken. Die kurzen LOW-Impulse erreichen gegen Ende grob 1–2 V, die längeren annähernd 0 V. Die angezeigten 10,5 V gehören zum Trigger des Oszilloskops. Die Schaltschwelle des Decoders ist unbekannt. Das sichtbare Ende der Bitfolge passt zum PRG-Wort `0x1826`. Der Paketanfang fehlt. Das Bild belegt weder ein gültiges Fahrzeugtelegramm noch den Signalverlauf beim Stillstand.

Die ursprüngliche Rechnung mit 10 nF entfällt wegen des unbestückten C13. Die serienmäßigen Kapazitäten von Bahn und Fahrzeug bleiben unverändert. Welche Kapazitäten des Decoders beim Absinken der Gleisspannung wirksam sind, hängt von seiner Eingangsschaltung ab. Ein Puffer hinter einer sperrenden Diode kann den Ausgang nicht über diesen Pfad nachladen. Auch die [Ausgangskapazität von Q9](https://www.infineon.com/assets/row/public/documents/24/49/infineon-irf4905-datasheet-en.pdf#page=2) hängt von der Spannung ab. Die effektive Gesamtkapazität ist unbekannt.

Zuerst ohne Zusatzwiderstand PA8, die Gate-Source-Spannung von Q9 und die Gleisspannung vor dem Stillstand zeitgleich vergleichen. Für die Gate-Source-Spannung einen geeigneten Differenztastkopf verwenden. Wenn das Gate beim Abschalten erst langsam das Source-Potential erreicht, die Gate-Ansteuerung über R3 prüfen. Liegt die Gate-Source-Spannung bereits nahe null, während die Gleisspannung noch langsam sinkt, den Entladepfad am Ausgang untersuchen. Bei verfügbarer Original-CU die gleichen Messungen am Gleis mit identischer Bahn und demselben Fahrzeug wiederholen. Die Steuergeräte dafür einzeln anschließen. Für einen späteren Vergleich mit 470 Ω parallel zum Gleis sind bei 15,2 V HIGH rund 32 mA Zusatzstrom und 0,49 W Verlustleistung zu berücksichtigen. Eine Fallzeit lässt sich daraus allein nicht vorhersagen.

### Diagnoseadressen für das frühere Image mit 1500 mA

Die folgenden Werte stammen aus den Debug-Symbolen des Builds mit gepaarten ADC-Werten. SHA-256 der geflashten `build/Debug/ControlUnit.bin` mit 21 984 Bytes ist `F757565D2611E14422762B078878E63702838F93A5B0EA429513C8AC395D1328`. Bei einem anderen Build die Adressen aus der passenden ELF ermitteln. Die ältere Datei `build/ControlUnit.elf` außerhalb des Debug-Unterordners enthält die Korrektur nicht.

| Variable | Adresse |
|---|---|
| `uartTransport.overruns_` | `0x20001740` |
| `uartTransport.framingErrorsUart_` | `0x20001744` |
| `uartTransport.noiseErrors_` | `0x20001748` |
| `uartTransport.ringOverflows_` | `0x2000174C` |
| `uartTransport.txQueue_.droppedReplies_` | `0x20001288` |
| `uartTransport.txQueue_.completedFrames_` | `0x20001280` |
| `uartTransport.decoder_.validFrames_` | `0x2000132C` |
| `controlUnit.processedPairs_` | `0x200005AC` (16 Bit) |
| `controlUnit.lastHighTrackSampleAt_ms_` | `0x200005A0` |
| `controlUnit.lastHighTrackCurrent_mA_` | `0x200005A4` |
| `controlUnit.lastHeartbeat_ms_` | `0x20000598` |
| `controlUnit.rail_.state_` | `0x20000530` |

Für den Hardwarevergleich die Fehlerzähler vor und nach dem Lauf ohne CPU-Halt ablesen. Bei erneutem Abbruch zuerst die Messung an PA3, PA2 und PA8 aus Abschnitt 7 auswerten. Steigt ORE weiterhin, die reale IRQ-Latenz prüfen. Bei FE oder NE die Signalqualität prüfen. Bei vollständigem ACK auf PA2 den Weg zum Host untersuchen. Für eine belastbare Abnahme auch Abschaltzeiten und die Überwachung der Strommessung am gesicherten Prüfstand bestätigen.
