# ControlUnit

## Aufbau

| Pfad | Inhalt |
| --- | --- |
| `source/hardware/V1/` | STM32L071CZTx mit CubeMX-Projekt, HAL, Startup, Linkerskript und CMake |
| `source/hardware/V2/` | Reserviert für das CubeMX-Projekt des STM32G070RBTx |
| `source/libraries/custom/` | Eigene wiederverwendbare Bibliotheken |
| `source/app/` | Anwendungscode in C++ (`ControlUnit.cpp`) |
| `build/V1/` | V1-Builds je Preset |

CubeMX über `source/hardware/V1/ControlUnit.ioc` öffnen. Änderungen an generierten Dateien nur innerhalb der `USER CODE`-Bereiche machen. `main.c` initialisiert Hardware und ruft danach `ControlUnit_Init()` und in der Hauptschleife `ControlUnit_Tick()` auf. Eigene Logik kommt nach `source/app/`, wiederverwendbare Komponenten nach `source/libraries/custom/`.

In VS Code den Projektstamm öffnen; CMake Tools verwendet `source/hardware/V1` als Quellverzeichnis. Mit `cmake --preset Debug -S source/hardware/V1` und `cmake --build build/V1/Debug` aus dem Projektstamm bauen. Arm GNU Toolchain und Ninja müssen im PATH verfügbar sein.

## V2 in CubeMX anlegen

Für den STM32G070RBTx in CubeMX das Projekt **V2** im übergeordneten Ordner
`source/hardware` anlegen und als Toolchain **CMake** wählen. Vor dem Generieren
prüfen, dass die Projektdatei direkt unter `source/hardware/V2/V2.ioc` liegt.
Git speichert leere Ordner nicht. Bei einem frischen Checkout legt CubeMX den Ordner an.

V1 bleibt das aktive VS-Code- und CI-Ziel. Die beiden Hardwareprojekte haben eigene
Toolchains und Build-Verzeichnisse. Für V2 später `build/V2/<Preset>` verwenden.
Nach der Generierung zuerst die G0-Anbindung für Timer, ADC, DMA und Endstufe
portieren. Die Anwendung benötigt C++17 und wird wie bei V1 nach dem Anlegen des
Firmware- und des `stm32cubemx`-Targets eingebunden:

```cmake
add_subdirectory(../../app ${CMAKE_CURRENT_BINARY_DIR}/app)
```

## Automatische Builds und Tests

GitHub Actions baut die Debug-Firmware bei Pushes auf `master` und bei Pull Requests gegen `master`. Im jeweiligen Lauf unter **Actions → ControlUnit CI** enthält das Artefakt **ControlUnit-Debug** die Dateien `ControlUnit.elf` und `ControlUnit.map`. Das Build-Log zeigt die Belegung von Flash und RAM.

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

Die verbindliche CubeMX-Datei ist `source/hardware/V1/ControlUnit.ioc`. Die älteren Kopien `ControlUnit.ioc` und `cmake/` im Projektstamm sowie `build/` werden nicht versioniert. `Core/`, `Drivers/`, das Linkerskript, die CMake-Dateien und der eigene C++-Code gehören ins Repository.

Der Debug-Build funktioniert. ADC-Timing und Kurzschlussabschaltung sind ohne Hardware nicht vollständig verifiziert.
