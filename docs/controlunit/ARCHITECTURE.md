# ControlUnit – Gesamtidee

## Zweck

Die STM32L071-ControlUnit sendet das digitale Carrera-Signal an die Bahn, überwacht parallel den Bahn- und Versorgungsstrom und liest Daten eines Wireless-Receivers. Ein erkannter Bahn-Kurzschluss soll den Ausgang unmittelbar sperren und den Fehler bis zur bewussten Quittierung speichern. Eigene Anwendungsklassen werden in C++ geschrieben; CubeMX/HAL initialisiert die STM32-Peripherie.

## Hardware-Signale der V1

| Signal | Pin | Aufgabe |
| --- | --- | --- |
| CARERRA_DATA | PA8 | Digitaler Ausgang zur Bahn-Endstufe; HIGH fordert den leitenden Zustand an, LOW sperrt. Schreibweise entspricht dem Projekt. |
| TRACK_SHUNT | PA1 / ADC_IN1 | Strommessung der Bahn. |
| SUPPLY_SHUNT | PA0 / ADC_IN0 | Strommessung der Versorgung. |
| WIRELESS_CLK | PA6 / Ausgang | Takt zum Wireless-Receiver. |
| WIRELESS_DATA | PA7 / Eingang | Daten vom Wireless-Receiver. |
| MOXA_TX / MOXA_RX | PA2 / PA3 | Serielle externe Verbindung. |
| DEBUG_TX (V1 optional) | PA9 / USART1_TX (AF4) | Binärer Debug-Ausgang. |

Die [Konfiguration](../../source/app/ControlUnit.cpp) rechnet mit je 10 mΩ (R010), Verstärkung 50 und 3,3 V ADC-Referenz. IC5 misst R27 und IC6 misst R24 jeweils einzeln. R010 wurde für die Bahn bestätigt. Die Bestückung des Versorgungskanals und beider INA180A2 folgt der V1-Stückliste. Stromkalibrierung und zulässige Abschaltzeit der Endstufe am Board prüfen.

## Projektstruktur und Klassen

| Baustein | Zuständigkeit | Iststand |
| --- | --- | --- |
| source/hardware/V1 | CubeMX, HAL, Startup, CMake und generierte Peripherie. | Vorhanden. |
| RailPowerLowLevel | PA8 schreiben, Ausgang freigeben und bei Sperre LOW erzwingen. | Implementiert. |
| RailPower | OFF, ON, SHORT_CIRCUIT, FAULT und COMMUNICATION_TIMEOUT. Verwendet RailPowerLowLevel. Freigabe, Sperre, Fehlerquittierung. | Implementiert. |
| CurrentSensor in CurrentSensors.h/.cpp | ADC-Rohwerte in mA umrechnen; Bahnprobe und Pegel zum Messzeitpunkt zusammenhalten. Keine Fehlerentscheidung. | ADC- und DMA-Verarbeitung implementiert. |
| SignalGenerator | PRG-, PG-, ACT- und CAR-Telegramme bilden und Manchester-Pegel mit Dauer liefern. | Ausgabestufe für sechs Fahrzeuge implementiert. |
| RailShortCircuitDetector | Mehrere gültige HIGH-Stromproben auf Grenzwert prüfen. Keine GPIO-Ansteuerung. | Implementiert. `check()` meldet einen erkannten Kurzschluss als `HAL_ERROR`. |
| source/app/ControlUnit.cpp | Klassen verbinden, Init/Ereignisse und Wireless-Nachrichten koordinieren. | Ruft die Initialisierung und Auswertung auf und leitet den TIM2-Interrupt weiter. |

Das generierte main.c initialisiert GPIO, ADC, USART2 und TIM2, ruft danach ControlUnit_Init() und fortlaufend ControlUnit_Tick() auf.

`source/app/ControlUnit.h` deklariert diese C-Einstiegspunkte. Die C++-Klasse `ControlUnit` steht in `source/libraries/custom/ControlUnitController.h`.

`CurrentSensor::init()` und `ControlUnit::init()` liefern `HAL_StatusTypeDef`. `HAL_OK` bedeutet, dass alle Schritte der jeweiligen Initialisierung erfolgreich waren. Jeder gemeldete Start- oder Konfigurationsfehler wird als `HAL_ERROR` zurückgegeben.

## Ablauf

1. Die Signalerzeugung übergibt einen gewünschten LOW/HIGH-Pegel an RailPower. RailPowerLowLevel schreibt PA8 nur HIGH, solange die Ausgabe freigegeben ist; sonst LOW.
2. Der ADC liest TRACK_SHUNT an PA1. Jede Bahnprobe wird dem PA8-Zustand **zum Messzeitpunkt** zugeordnet, nicht dem Zustand zum späteren Zeitpunkt einer DMA- oder Callback-Auswertung. Nach der Schaltflanke muss das Messsignal ausreichend eingeschwungen sein.
3. CurrentSensor rechnet den Rohwert in mA um. PA0 wird getrennt für die Versorgung überwacht.
4. RailShortCircuitDetector bewertet gültige Bahnproben während HIGH: über Grenzwert erhöht den Zähler; eine gültige HIGH-Probe darunter setzt ihn zurück. Eine Signal-LOW-Phase ist kein gutartiger Messwert.
5. Bei der festgelegten Anzahl Überschreitungen ruft die Anwendung RailPower::onShortCircuit() auf. Das verriegelt die Ausgabe, schreibt PA8 LOW und speichert SHORT_CIRCUIT. HIGH-Anforderungen werden anschließend blockiert.
6. RailPower::resetFault() setzt den gespeicherten Fehler zurück auf OFF und schaltet nicht selbst ein. Wiederanlauf umfasst auch Detector-Reset und eine bewusste erneute Freigabe.
7. Wireless-Daten steuern später die Anwendung; Protokoll und Zuordnung zur Signalerzeugung müssen noch beschrieben werden.

## UART-Kommunikation über den Moxa

Der Moxa überträgt Bytes zwischen Ethernet und der seriellen Schnittstelle. Die Verbindung arbeitet mit 115200 Baud und 8N1. Befehle, Antworten und Debugdaten verwenden denselben Frame aus SOF, Länge, Nutzdaten und CRC. Byte-Stuffing hält die Startmarkierung im Datenstrom eindeutig. Das Wire-Format steht in [MOXA.md](MOXA.md).

Auf V1 verwendet MOXA USART2. Debug teilt diesen Port, außer beim Preset `Debug-SeparateUART`.
Auf V2 verwendet MOXA USART1 mit DMA1 Kanal 2. Debug verwendet USART2 mit DMA1 Kanal 4 und eigener TXQueue, außer beim Preset `Debug-SharedUART`. Die Debug-Interrupts laufen auf Priorität 3. Die [Presets](../../README.md#moxa-und-debug-ausgabe) bestimmen den Ausgabekanal.

Der MOXA-Interrupt legt RX-Bytes in einen Ringpuffer und aktiviert den nächsten Empfang. Ein markierter Datenverlust oder eine Bytepause verhindert, dass der Decoder Daten über diese Lücke hinweg zusammensetzt.

`ControlUnit_Tick()` prüft zuerst den Betriebs-Heartbeat und die Bahnprobe. Die Hauptschleife verarbeitet je Durchlauf höchstens 16 RX-Bytes und ein Befehlswort. Sie reicht nur Wörter aus einem vollständigen, CRC-geprüften Frame an `ControlUnit::handleCommand()` weiter. Die Antwort entsteht schrittweise und wird als ganzer Frame in die TXQueue kopiert. DevMode sendet über die beim Build ausgewählte Queue.

Auf V1 verwendet USART2-TX DMA1 Channel 4 im Normalmodus. Die Anwendung gibt einen TX-Puffer erst nach dem UART-Abschluss oder dem bestätigten TX-Abbruch frei. USART2 und TX-DMA laufen mit NVIC-Priorität 2. TIM2 und ADC-DMA behalten ihre höheren Prioritäten. Die Bahnüberwachung und Abschaltung laufen auch weiter, wenn UART-Empfang oder Versand ausfallen.

Für V1 mit getrennter Ausgabe initialisiert `source/app/DebugUart.c` USART1 als reinen TX-Ausgang mit 115200 Baud und 8N1. USART1-TX nutzt DMA1 Channel 2, Request 3. Der USART1- und der zugehörige DMA-Interrupt haben NVIC-Priorität 3.

Der Betriebs-Heartbeat der SPS wird alle 250 ms erwartet. Nach dem ersten Heartbeat sperrt der STM32 den Bahnausgang, wenn 1000 ms ohne weiteren Heartbeat vergehen. Statusabfragen aktualisieren den Watchdog nicht.

## Carrera-Signal, Timing und Schutz

Der [OpenSlot-Zyklus](https://openslot.de/docs/datenprotokoll) besteht aus zehn Telegrammen im Abstand von 7,5 ms. Die Klasse SignalGenerator erzeugt den PRG-Wert für Normalbetrieb aus dem OpenSlot-Beispiel. PG signalisiert Normalbetrieb mit KFR=0 und FR=1. Das Taktbit TK wechselt mit jedem PG-Telegramm, beginnend mit 0 nach dem Einschalten. Die 10-Bit-Wörter sind abwechselnd `0x3C8` und `0x3D8`. NH, PC und TA bleiben 0. Die bisherige Sperre für Ghostcars entfällt. ACT meldet die Fahrzeuge mit Fahrstufe über null. Die sechs CAR-Telegramme enthalten Fahrstufe und das aktive LOW-Spurwechselbit. Tankfunktion und Fernprogrammierung sind nicht vorgesehen.

HSI16 taktet TIM2 nach dem Vorteiler mit 1 MHz. Compare 1 gibt die Pegel über RailPower aus. Ein Manchester-Halbbit dauert 50 µs. Der Interrupt schaltet zuerst den vorbereiteten Pegel und berechnet dann den folgenden Pegel. Der nächste Compare wird relativ zum vorherigen geplant, auch beim Zählerüberlauf. Ist der Pegelwechsel erheblich verspätet, verriegelt die ControlUnit den Ausgang und speichert FAULT.

TIM2 CH4 wechselt bei jedem Compare im Toggle-Modus den internen Pegel. Der ADC reagiert auf beide Flanken. So startet alle 400 µs eine ADC-Sequenz 20 µs nach Beginn eines möglichen Manchester-Halbbits. Der ADC läuft mit 8 MHz und erfasst zuerst PA0 und danach PA1 mit je 79,5 ADC-Takten Abtastzeit. Der Compare-Interrupt erfasst PA8 und der DMA-Callback mit niedrigerer Priorität speichert diesen Pegel mit der Bahnprobe. Einschwingzeit der Endstufe und des Strommesspfads sowie Interrupt-Latenz am Board messen.

Vor der Freigabe müssen zwei gültige Messpaare in der Hauptschleife verarbeitet worden sein. Eine Lücke von mindestens zwei HAL-Millisekundenticks setzt die Freigabebedingung zurück. Bei eingeschalteter Bahn führt diese Lücke oder das Ausbleiben von HIGH-Proben über vier Ticks zur Sperre mit `0x4102` und `adc_fault=1`. Das längere HIGH-Fenster berücksichtigt den verzögerten Signalstart und die LOW-Phasen. Die Grenzen sind Softwareentscheidungen und setzen eine laufende Hauptschleife und Zeitbasis voraus.

Der [Kurzschlussdetektor](../../source/libraries/custom/Rails/RailShortCircuitDetector.cpp) löst bei der 20. gültigen HIGH-Probe mit mehr als 1500 mA aus. Ein HIGH-Wert bis einschließlich 1500 mA setzt den Zähler zurück. LOW-Proben werden übersprungen. Bei R010 ist der erste auslösende ADC-Code 932 (1502 mA). Bei durchgehend gültigen HIGH-Proben entsprechen 20 Abtastperioden 8 ms. Ausgelassene Proben und Verarbeitungslatenzen können die Abschaltung verzögern. Die Firmware verriegelt die Bahn mit Status `0x4002` und Grund `0x4101`.

RailPower hält PA8 bei OFF oder Fehler auf LOW. Beim Wiedereinschalten setzt SignalGenerator alle Fahrstufen und Spurwechselanforderungen zurück und startet bei PRG. Die Firmware sperrt kurze konkurrierende Zugriffe auf den SignalGenerator und auf die Zuordnung zwischen TIM2 und ADC-DMA.

## Tatsächlicher Stand

Signalerzeugung, SPS-Fahrbefehle, Strommessung und Abschaltlogik sind verbunden. Signalform, Abtastung, Stromskalierung und Abschaltzeit müssen am Board geprüft werden.

Die nächsten Schritte stehen in [TODO.md](TODO.md).
