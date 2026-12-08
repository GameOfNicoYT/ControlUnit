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

## Firmware für v1 und v2

| CMake-Preset | USART2 (PA2/PA3) | USART1 (PA9) |
| --- | --- | --- |
| `Debug` | MOXA und Debug | |
| `Debug-v2` | MOXA | Debug, TX-only |

Für v2 im Projektstamm bauen.

```sh
cmake --preset Debug-v2 -S source/libraries/core
cmake --build build/Debug-v2
```

Die v2-Firmware liegt unter `build/Debug-v2/ControlUnit.elf`. Für eigene CMake-Builds schaltet `-DCONTROLUNIT_DEBUG_USART1=ON` den Debug-Ausgang auf USART1. Für den Anschluss kommt PA9 an RX eines 3,3-V-UART-Adapters, mit gemeinsamer Masse und 115200 Baud, 8N1. Der Debugmodus wird weiterhin per MOXA-Befehl aktiviert. Das Binärformat steht in [MOXA.md](docs/controlunit/MOXA.md).

## Automatische Builds und Tests

GitHub Actions baut die Debug-Firmware bei Pushes auf `master` und bei Pull Requests gegen `master`. Im jeweiligen Lauf unter **Actions → ControlUnit CI** enthält das Artefakt **ControlUnit-Debug** die Dateien `ControlUnit.elf` und `ControlUnit.map`. Das Build-Log zeigt die Belegung von Flash und RAM.

Der UART-Test verwendet einen simulierten HAL und lässt sich mit einem C++-Compiler lokal ausführen.

```sh
cmake -S tests/uart -B build/uart-host -DCMAKE_BUILD_TYPE=Debug
cmake --build build/uart-host --config Debug
ctest --test-dir build/uart-host -C Debug --output-on-failure
```

## Git

Das Repository hat noch keinen Commit. `origin` ist bereits eingerichtet; das Remote enthält noch keinen Branch. Für den ersten Push:

```sh
git add .
git status --short
git commit -m "Initialer ControlUnit-Stand"
git branch -M main
git push -u origin main
```

Die verbindliche CubeMX-Datei ist `source/libraries/core/ControlUnit.ioc`. Die älteren Kopien `ControlUnit.ioc` und `cmake/` im Projektstamm sowie `build/` werden nicht versioniert. `Core/`, `Drivers/`, das Linkerskript, die CMake-Dateien und der eigene C++-Code gehören ins Repository.

Stand vor dem ersten Push: Der Debug-Build funktioniert. `RailShortCircuitDetector::check()` und `reset()` sind noch nicht implementiert; ADC-Timing und Kurzschlussabschaltung sind ohne Hardware nicht verifiziert.
