# ControlUnit

## Aufbau

| Pfad | Inhalt |
| --- | --- |
| `source/libraries/core/` | STM32CubeMX-Projekt (`ControlUnit.ioc`), generierte `Core/`- und `Drivers/`-Dateien, Startup, Linkerskript und CMake |
| `source/libraries/custom/` | Eigene wiederverwendbare Bibliotheken |
| `source/app/` | Anwendungscode in C++ (`ControlUnit.cpp`) |
| `build/` | Build-Ausgaben |

CubeMX über `source/libraries/core/ControlUnit.ioc` öffnen. Änderungen an generierten Dateien nur innerhalb der `USER CODE`-Bereiche machen. `main.c` initialisiert Hardware und ruft danach `ControlUnit_Init()` und in der Hauptschleife `ControlUnit_Tick()` auf. Eigene Logik kommt nach `source/app/`, wiederverwendbare Komponenten nach `source/libraries/custom/`.

In VS Code den Projektstamm öffnen; CMake Tools verwendet `source/libraries/core` als Quellverzeichnis. Mit `cmake --preset Debug -S source/libraries/core` und `cmake --build build/Debug` aus dem Projektstamm bauen. Arm GNU Toolchain und Ninja müssen im PATH verfügbar sein.

## Automatische Builds und Tests

GitHub Actions baut die Debug-Firmware bei Pushes auf `master` und bei Pull Requests gegen `master`. Im jeweiligen Lauf unter **Actions → ControlUnit CI** enthält das Artefakt **ControlUnit-Debug** die Dateien `ControlUnit.elf` und `ControlUnit.map`. Das Build-Log zeigt die Belegung von Flash und RAM.

Der UART-Test verwendet einen simulierten HAL und lässt sich mit einem C++-Compiler lokal ausführen.

```sh
cmake -S tests/uart -B build/uart-host -DCMAKE_BUILD_TYPE=Debug
cmake --build build/uart-host --config Debug
ctest --test-dir build/uart-host -C Debug --output-on-failure
```

## Live-Steuerung über den NUCLEO-Relay-Port

HTerm schließen, damit Python den ST-LINK-COM-Port öffnen kann. Danach:

```sh
py -m pip install pyserial
py tests/rail/live_control.py --list-ports
py tests/rail/live_control.py --port COM6 --speed 1
```

`COM6` durch den angezeigten ST-LINK-Port ersetzen. Das Skript sendet Keepalive,
schaltet die Bahn ein und setzt die sechs Autos genau einmal auf die gewählte
Fahrstufe. Danach sendet es nur periodische Keepalives und Statusabfragen und
zeigt alle UART-Antworten als Hex und Klartext. `Strg+C` sendet "Bahn aus". Falls
die Control Unit bereits einen Fehler gespeichert hat, gibt das Skript den
Fehlergrund aus. Nach Behebung der Ursache kann `--reset-fault` den Fehler beim
Start einmal zurücksetzen.

Die verbindliche CubeMX-Datei ist `source/libraries/core/ControlUnit.ioc`. Die älteren Kopien `ControlUnit.ioc` und `cmake/` im Projektstamm sowie `build/` werden nicht versioniert. `Core/`, `Drivers/`, das Linkerskript, die CMake-Dateien und der eigene C++-Code gehören ins Repository.

Der Debug-Build funktioniert. ADC-Timing und Kurzschlussabschaltung sind ohne Hardware nicht vollständig verifiziert.
