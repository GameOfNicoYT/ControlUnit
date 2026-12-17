# ControlUnit Protocol over Moxa

This document defines the binary protocol between the PLC and the STM32 ControlUnit. The Moxa device transports the bytes between them.

## Transport frame

Commands and replies use USART2 on V1 and USART1 on V2 at 115200 baud, 8N1, without flow control. V1 shares the MOXA link by default. V2 sends debug frames over USART2 by default. See the [build presets](../../README.md#moxa-und-debug-ausgabe) for alternatives.

| Field | Size | Description |
| --- | ---: | --- |
| SOF | 2 bytes | Raw bytes `A5 5A`. |
| LEN | 1 byte | Number of original payload bytes. Must be even and between 2 and 128. |
| PAYLOAD | 2–128 bytes | One to 64 words, high byte first within each word. |
| CRC | 2 bytes | CRC-16/CCITT-FALSE of the original LEN and PAYLOAD, high byte first. |

The unescaped frame is at most 133 bytes. Allocate up to 264 bytes for the encoded frame. The CRC uses polynomial `0x1021`, initial value `0xFFFF`, no reflection, and final XOR `0x0000`. The CRC of ASCII `123456789` is `0x29B1`. Calculate it before stuffing. SOF and the CRC field are excluded from the calculation.

Leave SOF raw. In LEN, PAYLOAD, and CRC, replace each reserved byte with `0x7D` followed by the original byte XOR `0x20`.

| Original | Encoded |
| --- | --- |
| `A5` | `7D 85` |
| `5A` | `7D 7A` |
| `7D` | `7D 5D` |

The receiver validates length, escape sequences, and CRC before accepting a frame. It discards malformed frames and waits for the next raw SOF. The firmware abandons a partial frame after a 50 ms gap between UART bytes. Read the UART or TCP connection as a byte stream because reads can split or combine frames.

Send one request frame at a time and wait for its response frame. A request can contain multiple commands. The ControlUnit executes validated commands in payload order and returns one response word per command in the same order, all in one response frame. Each command takes effect individually. Earlier commands retain their effect if a later command returns an error. Fields shown as `0` are reserved and must be zero.

## Commands

| Word     | Command            | Description                                                                             |
| -------- | ------------------ | --------------------------------------------------------------------------------------- |
| `0x0000` | `INIT`             | Starts communication. Leaves rail power and stored faults as they are.                  |
| `0x0100` | `RUN_KEEPALIVE`    | Refreshes the operating watchdog and returns ACK.                                       |
| `0x1I00` | `GET_STATUS`       | Reads the value of status ID `I`.                                                       |
| `0x2IVV` | `SET_STATUS`       | Writes value `VV` to writable status ID `I`.                                            |
| `0xACSL` | `SEND_CAR_COMMAND` | Sets the speed of car `C` and optionally requests a lane change.                        |
| `0xF000` | `RESET_ERROR`      | Acknowledges the stored fault and leaves the rail output OFF.                           |
| `0xFFFF` | `ENTER_ERROR_MODE` | Switches the rail output OFF and enters error mode. Preserves any fault already stored. |

`I`, `C`, `S`, and `L` are each 4 bits wide. `VV` is 8 bits wide.

## Status IDs

| ID    | Status         | Access       | Values                                                                                                                                                    |
| ----- | -------------- | ------------ | --------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `0x0` | Rail power     | Read / write | Read `0x00` = OFF, `0x01` = ON, `0x02` = error mode. Write `0x00` to switch OFF or `0x01` to request enable.                                              |
| `0x1` | Stored fault   | Read only    | `0x00` = no fault, `0x01` = rail short circuit, `0x02` = shutdown requested by the PLC or rail signal timing fault, `0x03` = operating heartbeat expired. |
| `0xA` | Developer Mode | Write        | `0x00` = partial debug, `0xFA` = full debug, `0xFF` = off. Default is off. |

An enable request is rejected while a fault is stored. To restart after a fault, the PLC sends `RESET_ERROR`, waits for `CHANGED` (`0x30FF`), then sends `SET_STATUS` with rail power set to `0x01`.

## Car command fields

Car commands are accepted while rail power is ON. The STM32 keeps the last accepted speed for each car in RAM and includes it in every CAR packet for that address. A new car command changes only the addressed car. The PLC sends a car command when the setting changes and keeps sending the operating heartbeat. Enabling the rail starts all cars at speed zero with their lane-change requests cleared.

| Field | Description                                                                                     |
| ----- | ----------------------------------------------------------------------------------------------- |
| `C`   | OpenSlot address `0x0` through `0x5` for Carrera cars 1 through 6. Other addresses are invalid. |
| `S`   | Speed step from `0x0` to `0xF`. `0x0` means stop.                                               |
| `L`   | `0x0` = no lane change, `0x1` = request a lane change. Other values are invalid.                |

A lane change is requested when `L` changes from `0` to `1` for that car. The initial value is `0`. Repeated commands with `L = 1` do not request another lane change. Send `L = 0` before requesting the next one. Each request presses the lane-change bit in one CAR packet and releases it in the next. Each car can hold one pending request. A new rising edge while that request is pending returns `INVALID_STATE` and can be retried.

Example `0xA351` sets Carrera car 4 (address `3`) to speed step `5` and requests a lane change if its previous `L` was `0`.

## Responses

| Word     | Response           | Description                                                          |
| -------- | ------------------ | -------------------------------------------------------------------- |
| `0x3000` | `ACK`              | The command was accepted.                                            |
| `0x30FF` | `CHANGED`          | Accepted car command, developer mode change, fault reset, or entry into error mode. |
| `0x3001` | `UNKNOWN_COMMAND`  | The command is unsupported.                                          |
| `0x3002` | `INVALID_ARGUMENT` | A field, status ID, or value is invalid, or the status is read only. |
| `0x3003` | `INVALID_STATE`    | The command is unavailable in the current state.                     |
| `0x4IVV` | `STATUS_VALUE`     | Response to `GET_STATUS` with status ID `I` and value `VV`.          |

Example `GET_STATUS` with word `0x1000` returns `0x4002` when the rail is in error mode.

## UART examples

Each row shows the full encoded bytes on the wire.

| Request (hex) | Response (hex) | Action |
| --- | --- | --- |
| `A5 5A 02 00 00 A2 FC` | `A5 5A 02 30 00 A7 69` | Check communication with INIT. |
| `A5 5A 02 01 00 91 CD` | `A5 5A 02 30 00 A7 69` | Start or refresh the operating heartbeat. |
| `A5 5A 02 20 01 B4 3B` | `A5 5A 02 30 00 A7 69` | Enable the rail. |
| `A5 5A 02 A3 50 B0 24` | `A5 5A 02 30 FF B9 99` | Set Carrera car 4 to speed step 5. |
| `A5 5A 02 A3 00 EA D1` | `A5 5A 02 30 FF B9 99` | Set Carrera car 4 to speed step 0. |
| `A5 5A 02 20 00 A4 1A` | `A5 5A 02 30 00 A7 69` | Switch off the rail. |

Encoder test vectors include `0xA55A` → `A5 5A 02 7D 85 7D 7A BB C8` for stuffing in the payload and `0x0BD1` → `A5 5A 02 0B D1 7D 85 7D 7A` for stuffing in the CRC.

## Debug responses

A validated ControlUnit output frame with first word in `0xF000–0xFFFF` contains asynchronous debug data. On the shared MOXA port, handle or skip it while waiting for a reply. With the dedicated debug port, send the same Developer Mode commands and read their acknowledgments on MOXA. In the PLC-to-ControlUnit direction, `0xF000` and `0xFFFF` remain ordinary command words.

### Partial debug

The ControlUnit emits one frame per reported value, approximately every 250 ms per value when partial debug is enabled.

| Format | Meaning |
| --- | --- |
| `0xFZHH` | Standard ID `Z`, 8-bit value. |
| `0xFFZH 0xHHHH` | Standard ID `Z`, 20-bit value. |
| `0xFEZZ 0xHHHH` | Extended ID `ZZ`, 16-bit value. |

### Full debug

The host enables full snapshots with `0x2AFA` and disables them with `0x2AFF`. Each command returns `0x30FF`. At each snapshot (nominally every 100 ms), the R010 firmware includes the following extended fields covering processed HIGH samples since full debug was enabled or the preceding snapshot was built. A snapshot can cover a shutdown. Only enabled rail samples contribute, including the sample that triggered the trip.

| Word | Following unsigned 16-bit value |
|---|---|
| `0xFE11` | PA0 supply ADC code (0–4095) |
| `0xFE20` | PA1 track ADC code (0–4095) |
| `0xFE23` | Number of processed HIGH samples |
| `0xFE24` | Minimum rail current in mA |
| `0xFE25` | Arithmetic mean of HIGH samples in mA, rounded down |
| `0xFE26` | Maximum rail current in mA |
| `0xFE27` | Cumulative processed ADC pairs, modulo 65536, including both LOW and HIGH while disabled or enabled |
| `0xFE28` | Latched measurement fault, 1 if rail enable was denied or operation stopped for missing samples |
| `0xFE29` | Supply current in mA calculated from the paired PA0 code |
| `0xFE2A` | Rail current in mA calculated from the paired PA1 code |

The four ADC fields (FE11, FE20, FE29, FE2A) refer to the same ADC sequence. Each snapshot selects the last active HIGH sequence in the window, including the trip sample. Without a HIGH sequence it uses the most recent valid pair, even while OFF. Missing or stale pairs are omitted. The standard supply current field still reflects the reading at snapshot creation and can differ from FE29 after shutdown.

With zero HIGH samples the three current statistics are omitted. Older firmware may omit the counters. The mean is conditional on HIGH and excludes LOW phases. The maximum can miss spikes between samples. These fields do not measure track voltage or confirm reception by a car.

Rail enable also requires two recent, valid ADC pairs. Missing samples cause a general fault (`0x4102`, extended field `0xFE28=1`). A denied enable returns `0x3003`. Check the cause before acknowledging the fault. The host can inspect the disabled rail with `--debug-only` without acknowledging any error.

Approximately every 100 ms, the ControlUnit sends a snapshot in a single frame of at most 64 words, including the start and end. Parse markers only at entry boundaries.

| Format | Meaning |
| --- | --- |
| `0xFFFZ 0xHHHH` | Start with standard ID `Z` and a 16-bit value. |
| `0xZHHH` | Standard ID `Z`, 12-bit value. |
| `0xFZHH 0xHHHH` | Standard ID `Z`, 24-bit value. |
| `0xFEZZ 0xHHHH` | Extended ID `ZZ`, 16-bit value. |
| `0xFFFF` | End of snapshot. |

Standard IDs are `0x0–0xD`. `0xE` and `0xF` are reserved. Extended IDs are `0x00–0xFE`. `0xFEFF` is reserved. The ID definitions are in `Communication/DevMode.h`. The UART frame and error counters describe the MOXA link. `DEBUG_DROP_COUNT` describes the queue used to send debug frames.

Both modes report rail power state, stored fault code, current when available, uptime in seconds derived from the HAL tick, and the low 16 bits of the CRC error count. Rail power state uses the firmware enum (`00` OFF, `01` ON, `F0` fault, `F1` heartbeat timeout, `FF` short circuit). Current values are in mA. The rail reading uses a recent HIGH sample. Full debug also reports RX/TX frame counts, UART errors and debug drops, plus the low 16 bits of framing and receive timeout counters.

A started DMA frame finishes before another frame can use the UART. Pending frames are sent in priority order (critical, normal, partial debug, full debug), with FIFO order within each priority. The queue reserves two slots against debug traffic, one of which is reserved for critical replies. Replies to rail-off, fault reset and error mode requests use critical priority. If the respective queue capacity is exhausted, a complete frame is dropped. A PLC that sends one request at a time avoids accumulating normal replies. Switching off debug stops new snapshots. Previously queued debug can still arrive.

## Timeout and synchronization

The PLC sends `RUN_KEEPALIVE` every 250 ms during operation, provided it has received valid responses. The ControlUnit accepts a rail-enable request only after receiving a heartbeat. Its watchdog starts on the first heartbeat. If no further heartbeat arrives within 1000 ms, the ControlUnit locks the rail output and stores fault `0x03` if no fault is already stored.

If the PLC stops receiving valid responses, it switches its local outputs off and stops sending heartbeats and control commands. It polls `GET_STATUS` (`0x1000`) to detect recovery. Status requests do not refresh the ControlUnit watchdog. After detection, the PLC can resume heartbeats. To restart the rail, it sends `RESET_ERROR`, waits for `CHANGED` (`0x30FF`), then sends a separate enable request.

Recover from a lost byte or failed CRC by scanning to the next valid frame. After a response timeout, follow the heartbeat and status recovery procedure above because the command may already have taken effect.

## Compatibility and STM32 configuration

The PLC and test scripts must wrap each request in the new frame format and validate and unstuff each response before inspecting its words. Legacy raw 2-byte messages are incompatible. Clients written against earlier firmware should also accept `0x30FF` for successful car commands, fault reset, and entry into error mode. `tests/rail/drive_test.py` already implements the new framing and skips debug while waiting for command replies.

On V1, USART2 uses PA2/PA3 and the existing interrupt for byte-wise RX and final TX completion. TX uses DMA1 Channel 4, request 4, normal mode, byte transfers, memory increment, fixed peripheral address, and low DMA priority. USART2 and the DMA1 Channel 4/5/6/7 interrupt use NVIC priority 2. The firmware installs TX DMA in the HAL user-code sections of `usart.c` and `stm32l0xx_it.c`, so the checked-in CubeMX project can be regenerated with its existing USART2 and DMA clock configuration. To migrate TX DMA into the CubeMX generator later, configure the same channel and IRQ there and remove the matching user-code definitions in the same change.

On V2, MOXA uses USART1 on PC4/PC5 with DMA1 channel 2 for TX. Dedicated debug uses USART2 TX on PA2 with DMA1 channel 4. CubeMX configures both channels.
