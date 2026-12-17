# ControlUnit

## Aufbau

| Pfad | Inhalt |
| --- | --- |
| `source/hardware/V1/` | STM32L071CZTx mit CubeMX-Projekt, HAL, Startup, Linkerskript und CMake |
| `source/hardware/V2/` | STM32G070RBT6 mit [V2.ioc](source/hardware/V2/V2.ioc), HAL, Startup, Linkerskript und CMake |
| `source/libraries/custom/` | Gemeinsame C++-Bibliotheken und [Hardwarezuordnung](source/libraries/custom/Board.h) |
| `source/app/` | Anwendungscode, MOXA und Interrupts |
| `build/V1/`, `build/V2/` | Getrennte Build-Verzeichnisse je Preset |

## Firmware bauen

VS Code verwendet V2. Arm GNU Toolchain, CMake und Ninja müssen im PATH liegen.
Für Release jeweils `Debug` durch `Release` ersetzen.

```sh
cmake --preset Debug -S source/hardware/V2
cmake --build build/V2/Debug
cmake --preset Debug -S source/hardware/V1
cmake --build build/V1/Debug
```

Änderungen in generierten Dateien nur innerhalb der `USER CODE`-Bereiche vornehmen.
Die V2-Handles liegen in `main.c`. Die Anwendung übernimmt den TIM3-Handler und
aktiviert den Interrupt selbst. Keinen weiteren TIM3-Handler generieren.

## V2 und Endstufe

Der [PCB-Entwurf vom 16.12.2026](output/pdf/ControlUnit-V2-Aenderungsliste.pdf)
beschreibt die frühere Planung mit PA8 und TRACK_EN. Für die aktuelle Pinbelegung
gelten die [V2.ioc](source/hardware/V2/V2.ioc) und die folgende Tabelle.

**PB13 ist ein einzelner Push-Pull-Ausgang. HIGH speist die Bahn. LOW zieht sie
aktiv auf Masse, auch nach der GPIO-Initialisierung, bei Stopp und bei Fehler.**
Der Status OFF bedeutet bei V2, dass die Firmware keine HIGH-Impulse mehr sendet.
Es gibt keine separate Freigabe und keinen Zustand mit zwei gesperrten Schaltern.
Das Verhalten während Reset, die Verriegelung, Totzeit und der Schutz des
Entladezweigs müssen an der Hardware geprüft werden. PD8 ist nur eine Anzeige.
Die aktuelle Pinbelegung weicht damit vom früheren PCB-Entwurf ab.

| Funktion | Konfiguration |
| --- | --- |
| Takt und Bahn | HSI mit PLL auf 64 MHz, TIM3 mit 1 MHz, CC1 für die 50-µs-Halbbits |
| Strommessung | CC4 über TRGO, beide Flanken, alle 400 µs mit 20 µs Versatz. ADC1 mit DMA1 Kanal 1, zuerst PB2 (Versorgung), dann PB10 (Bahn) |
| Messwerte | V1-Werte übernommen. Je 10 mΩ und Verstärkung 50, 3,3 V Referenz, 20 HIGH-Proben über 3000 mA. Vor Betrieb am Aufbau bestätigen |
| MOXA | USART1 an PC4/PC5, 115200 8N1, RX per Interrupt und TX per DMA1 Kanal 2 |
| Anzeigen | PWR an PA11, STATUS an PA10 mit 1 Hz, RAIL an PD9 und FAULT an PD8. LEDs als aktiv HIGH angenommen |
| IR | PC9 und PD0–PD6 als Eingänge ohne Pull, PB3/PB4 als getrennte Reserveausgänge |
| SPI | Display SPI1 mit PA4 als CS, SD SPI2 mit PB12 als CS. Beide CS starten HIGH. Display 8 MHz, SD zunächst 250 kHz |
| Weitere Anschlüsse | USART2 an PA2/PA3 für Debug, Wireless an PB14/PB15, Lüfterfreigabe an PC10 |

IR-Decodierung, Wireless-Protokoll, Display, SD-Dateisystem
und Lüfterregelung sind noch nicht implementiert. Die Peripherie ist vorbereitet.

## MOXA und Debug-Ausgabe

| Board | Preset | MOXA | Debug |
| --- | --- | --- | --- |
| V1 | Debug, Release | USART2 (PA2/PA3) | zusammen mit MOXA |
| V1 | Debug-SeparateUART | USART2 (PA2/PA3) | USART1 TX (PA9) |
| V2 | Debug, Release | USART1 (PC4/PC5) | USART2 TX (PA2) |
| V2 | Debug-SharedUART | USART1 (PC4/PC5) | zusammen mit MOXA |

Alle Ausgaben verwenden 115200 Baud, 8N1. Der Debugmodus wird per MOXA-Befehl aktiviert.
Die Antwort geht immer an MOXA. Bei getrennter Ausgabe gehen nur die asynchronen
[Debugframes](docs/controlunit/MOXA.md) an den zweiten Anschluss.

Für das Ein-Port-Skript `live_control.py` auf V2 die gemeinsame Variante bauen.

```sh
cmake --preset Debug-SharedUART -S source/hardware/V2
cmake --build build/V2/Debug-SharedUART
```

## Automatische Builds und Tests

GitHub Actions baut V1 und V2 bei Pushes auf `master` und bei Pull Requests gegen
`master`. Die Artefakte **ControlUnit-Debug** und **V2-Debug** enthalten ELF und Map.
Das Build-Log zeigt die Belegung von Flash und RAM.

Der UART-Test verwendet einen simulierten HAL und lässt sich mit einem C++-Compiler lokal ausführen.

```sh
cmake -S tests/uart -B build/uart-host -DCMAKE_BUILD_TYPE=Debug
cmake --build build/uart-host --config Debug
ctest --test-dir build/uart-host -C Debug --output-on-failure
```

## Live-Steuerung über den NUCLEO-Relay-Port

Die [UART-Fehleranalyse mit Korrektur und Prüfprotokoll](docs/controlunit/UART-Fehleranalyse.md) beschreibt die Interruptlaufzeiten, die Diagnosezähler und den Hardwaretest.

HTerm schließen, damit Python den ST-LINK-COM-Port öffnen kann. Danach:

```sh
py -m pip install pyserial
py tests/rail/live_control.py --list-ports
py tests/rail/live_control.py --port COM6 --speed 1
```

`COM6` durch den angezeigten ST-LINK-Port ersetzen. Das Skript sendet Keepalive,
schaltet die Bahn ein und setzt die sechs Autos auf die gewählte Fahrstufe.
Im Dauerbetrieb wiederholt es die sechs Fahrbefehle standardmäßig alle 250 ms
in einem gemeinsamen Frame und prüft alle sechs Bestätigungen. Mit
`--speed-ms 100` wird die Wiederholung auf 100 ms eingestellt. Mit `--speed-ms 0`
wird die Fahrstufe nur beim Start gesetzt. Die Firmware wiederholt das Telegramm
jedes Autos bei aktiver Bahn selbst alle 75 ms. Beide Modi behalten die
Keepalives und Statusabfragen bei. `Strg+C` sendet "Bahn aus". Falls
die Control Unit bereits einen Fehler gespeichert hat, gibt das Skript den
Fehlergrund aus. Nach Behebung der Ursache kann `--reset-fault` den Fehler beim
Start einmal zurücksetzen.

Mit `--adc-only` erscheinen nur die ADC-Rohwerte und die zugehörigen Ströme in mA auf der Konsole. Der folgende Aufruf lässt die Bahn aus und erstellt keine CSV.

```sh
py tests/rail/live_control.py --port COM8 --adc-only
```

PA0 misst die Versorgung und PA1 die Bahn. Alle 100 ms erscheint ein Messpaar. Bei aktiver Bahn hat die letzte HIGH-Probe des Intervalls Vorrang, auch bei einer Abschaltung. Ohne HIGH erscheint die letzte gültige Probe. **Mit explizitem `--speed` schaltet `--adc-only` die Bahn ein**, auch bei Fahrstufe 0. `--debug-only` erzwingt immer den passiven Betrieb.

`--adc-only` blendet die Fehlercodes der Control Unit und den UART-Verkehr aus. Bei einer erkannten Abschaltung endet die Messfahrt mit Exitcode 1. Kommunikationsprobleme oder fehlende Messdaten meldet das Skript weiterhin auf stderr. Für die vollständige Diagnose stattdessen `--full-debug` verwenden. Strg+C beendet die Ausgabe.

Für eine vollständige CSV bei ausgeschalteter Bahn sendet `--debug-only` weder Keepalive noch Reset oder Fahrbefehle und lehnt eine aktive Bahn ab.

```sh
py tests/rail/live_control.py --port COM8 --debug-only --seconds 5
```

In der CSV steigt `adc_pairs` bei 400 µs Raster um etwa 250 pro 100 ms (16-Bit-Zähler). Bei ausgeschalteter Bahn ist `high_count=0` normal. Bei aktiver Bahn müssen HIGH-Proben vorliegen. `adc_fault=1` zeigt eine Sperre wegen fehlender Messungen an. Vor der Wiederfreigabe die Ursache klären.

Für eine kurze Messfahrt mit der R010-Firmware auf einer freien, geschlossenen Bahn genügt folgender Aufruf.

```sh
py tests/rail/live_control.py --port COM8 --speed 3 --status-seconds 0.25 --full-debug --seconds 10
```

Im Terminal erscheinen TX/RX, ADC-Rohwerte und Ströme, Bahndaten und Fehlerzähler. Neue Fehler meldet das Skript mit PC-Zeitstempel, Hexcode und Bedeutung auf stderr. `0x4101` meldet Kurzschluss oder Überstrom, `0x4102` einen allgemeinen Fehler und `0x4103` einen Keepalive-Timeout. Die Meldung `0x3003` bedeutet, dass ein Befehl im aktuellen Zustand unzulässig war. Der Abschaltgrund kann zusätzlich vorliegen.

Das Skript liest den Fehlergrund im selben Frame unmittelbar vor jedem Keepalive und nach bestätigtem AUS. Dadurch wird auch ein gespeicherter Timeout sichtbar, den der erste Keepalive quittiert. Ein beim Start gemeldeter Timeout kann vom Ende des vorherigen Laufs stammen. Eine reine Stromspitze im Messfenster ist kein Abschaltcode.

Das Skript schaltet die Bahn ein und adressiert alle sechs Autos. Nur das Testfahrzeug einsetzen. Bei Stillstand sofort mit Strg+C beenden. Im Arbeitsverzeichnis entsteht `full_debug_<Zeitstempel>.csv`. Die Zeit `host_ms` bezeichnet den Empfang am PC, `requested_speed` die angeforderte Fahrstufe. Leere Felder bedeuten fehlende Messwerte. Die [Full-Debug-Felder](docs/controlunit/MOXA.md#full-debug) liefern etwa alle 100 ms Stromwerte, Bahnzustand und Fehlerzähler. Nach bestätigtem Bahn-Aus liest das Skript noch das letzte Messfenster und beendet Debug. Bei ausbleibender Antwort stoppt es alle weiteren Befehle. In diesem Fall bleibt der Keepalive-Schutz zuständig.

Für V1 gilt `source/hardware/V1/ControlUnit.ioc`. Die älteren Kopien `ControlUnit.ioc` und `cmake/` im Projektstamm sowie `build/` werden nicht versioniert. `Core/`, `Drivers/`, das Linkerskript, die CMake-Dateien und der eigene C++-Code gehören ins Repository.

Der Debug-Build funktioniert. ADC-Timing und Kurzschlussabschaltung sind ohne Hardware nicht vollständig verifiziert.
