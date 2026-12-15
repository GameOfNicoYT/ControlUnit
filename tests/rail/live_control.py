"""Control Unit über einen seriellen Relay-Port starten und live beobachten.

Benötigt pyserial: py -m pip install pyserial
Beispiel: py tests/rail/live_control.py --port COM6 --speed 1
"""

import argparse
from binascii import crc_hqx
from collections import deque
from contextlib import ExitStack
import csv
from datetime import datetime
from pathlib import Path
import sys
import time


KEEPALIVE = 0x0100
RAIL_STATUS = 0x1000
FAULT_STATUS = 0x1100
RAIL_OFF = 0x2000
RAIL_ON = 0x2001
FULL_DEBUG = 0x2AFA
DEBUG_OFF = 0x2AFF
RESET_FAULT = 0xF000
ACK = 0x3000
CHANGED = 0x30FF
FAULT_REPLIES = range(0x4100, 0x4200)
COMMAND_ERRORS = {0x3001, 0x3002, 0x3003}
RESERVED = {0xA5, 0x5A, 0x7D}
REPLY_TIMEOUT = 0.75  # Unter dem 1-s-Keepalive-Timeout der Control Unit bleiben.

REPLIES = {
    0x3000: "ACK",
    0x30FF: "Änderung übernommen",
    0x3001: "Unbekannter Befehl",
    0x3002: "Ungültiges Argument",
    0x3003: "Ungültiger Zustand",
    0x4000: "Bahn AUS",
    0x4001: "Bahn EIN",
    0x4002: "Bahn GESPERRT (Fehler abfragen)",
    0x4100: "Kein Fehler",
    0x4101: "Kurzschluss / Überstrom",
    0x4102: "Allgemeiner Fehler (Strommessung, Timer oder externe Abschaltung prüfen)",
    0x4103: "Keepalive-Timeout",
}


def hex_bytes(data):
    return " ".join(f"{byte:02X}" for byte in data)


def encode_frame(word):
    words = (word,) if isinstance(word, int) else word
    if not 1 <= len(words) <= 64:
        raise ValueError("Ein Frame benötigt 1 bis 64 Befehle")
    payload = b"".join(value.to_bytes(2, "big") for value in words)
    body = bytes((len(payload),)) + payload
    body += crc_hqx(body, 0xFFFF).to_bytes(2, "big")
    frame = bytearray((0xA5, 0x5A))
    for byte in body:
        if byte in RESERVED:
            frame.extend((0x7D, byte ^ 0x20))
        else:
            frame.append(byte)
    return bytes(frame)


class FrameDecoder:
    def __init__(self):
        self.reset()

    def reset(self):
        self.state = 0  # 0: A5 suchen, 1: 5A suchen, 2: Body lesen
        self.escaped = False
        self.raw = bytearray()
        self.body = bytearray()

    def feed(self, data):
        events = []
        for byte in data:
            if byte == 0xA5:
                self.reset()
                self.state = 1
                self.raw.append(byte)
                continue
            if self.state == 1:
                if byte == 0x5A:
                    self.raw.append(byte)
                    self.state = 2
                else:
                    self.reset()
                continue
            if self.state != 2:
                continue

            self.raw.append(byte)
            if self.escaped:
                self.escaped = False
                byte ^= 0x20
                if byte not in RESERVED:
                    events.append((bytes(self.raw), None, "Ungültiges Escape"))
                    self.reset()
                    continue
            elif byte == 0x7D:
                self.escaped = True
                continue
            elif byte == 0x5A:
                events.append((bytes(self.raw), None, "Ungültiges Startbyte im Body"))
                self.reset()
                continue

            self.body.append(byte)
            length = self.body[0]
            if length < 2 or length > 128 or length & 1:
                events.append((bytes(self.raw), None, "Ungültige Länge"))
                self.reset()
            elif len(self.body) == length + 3:
                raw = bytes(self.raw)
                body = bytes(self.body)
                self.reset()
                if crc_hqx(body[:-2], 0xFFFF) != int.from_bytes(body[-2:], "big"):
                    events.append((raw, None, "CRC-Fehler"))
                else:
                    payload = body[1:-2]
                    words = tuple(int.from_bytes(payload[i:i + 2], "big")
                                  for i in range(0, len(payload), 2))
                    events.append((raw, words, None))
        return events


STANDARD_IDS = {
    1: "fault", 2: "state", 4: "supply_mA", 5: "rail_mA", 7: "uptime_s",
    10: "rx", 11: "tx", 12: "uart_errors", 13: "debug_drops",
}
EXTENDED_IDS = {
    0x11: "pa0_raw", 0x20: "pa1_raw",
    0x23: "high_count", 0x24: "min_mA", 0x25: "mean_mA", 0x26: "max_mA",
    0x27: "adc_pairs", 0x28: "adc_fault",
    0x29: "pa0_mA", 0x2A: "pa1_mA",
    0x60: "crc_errors", 0x61: "frame_errors", 0x62: "rx_timeouts",
}
STATES = {0: "AUS", 1: "EIN", 0xF0: "FEHLER", 0xF1: "TIMEOUT", 0xFF: "ÜBERSTROM"}
STATE_FAULTS = {0xF0: 2, 0xF1: 3, 0xFF: 1}


def report_error(message):
    timestamp = datetime.now().strftime("%H:%M:%S.%f")[:-3]
    print(f"[{timestamp}] FEHLER | {message}", file=sys.stderr, flush=True)


def describe_fault(code):
    return f"0x{code:04X} {REPLIES.get(code, 'Unbekannter Fehlergrund')}"


class DeviceError(RuntimeError):
    """The controller reported a fault or rejected a command."""


class FaultMonitor:
    """Report each transition once and retain trips through the final OFF reply."""
    def __init__(self, verbose=True):
        self.verbose = verbose
        self.last = None
        self.trip = None
        self.counters = {}

    def observe(self, code, source, details=""):
        if code != 0x4100:
            self.trip = code
            if self.verbose and code != self.last:
                report_error(f"{describe_fault(code)} | {source}{details}")
        self.last = code

    def check(self):
        if self.trip is not None:
            raise DeviceError(f"Bahn abgeschaltet. {describe_fault(self.trip)}")

    def debug(self, row):
        fault = row.get("fault") or STATE_FAULTS.get(row.get("state"), 0)
        details = ""
        if "pa1_mA" in row:
            details += f" | PA1 {row['pa1_mA']} mA"
        if "max_mA" in row:
            details += f" | Maximum {row['max_mA']} mA"
        self.observe(0x4100 | fault, "Full Debug", details)
        if not self.verbose:
            return
        for key, label in (("adc_fault", "0xFE28 ADC-Messfehler"),
                           ("uart_errors", "UART-Fehler"), ("crc_errors", "CRC-Fehler"),
                           ("frame_errors", "Frame-Fehler"), ("rx_timeouts", "RX-Timeouts"),
                           ("debug_drops", "Verworfene Debugframes")):
            if key not in row:
                continue
            value = row[key]
            old = self.counters.get(key)
            if value != old and (value or old):
                if old is None:
                    report_error(f"{label} | Anfangsstand {value}")
                elif key != "adc_fault" or value:
                    report_error(f"{label} | {old} -> {value}")
            self.counters[key] = value


def decode_full_debug(words):
    """FullDebugSequence in DevMode.cpp. Values can themselves equal 0xFFFF."""
    if len(words) < 3 or words[0] != 0xFFF2 or words[-1] != 0xFFFF:
        raise ValueError("Start oder Ende fehlt")
    values = {"state": words[1]}
    i = 2
    while i < len(words) - 1:
        word = words[i]
        i += 1
        if word < 0xE000:
            name, value = STANDARD_IDS.get(word >> 12), word & 0xFFF
        elif 0xF000 <= word < 0xFEFF and i < len(words) - 1:
            if word >= 0xFE00:
                name, value = EXTENDED_IDS.get(word & 0xFF), words[i]
            else:
                name = STANDARD_IDS.get((word >> 8) & 0xF)
                value = ((word & 0xFF) << 16) | words[i]
            i += 1
        else:
            raise ValueError(f"Ungültiger Eintrag 0x{word:04X}")
        if name is not None:
            if name in values:
                raise ValueError(f"Doppeltes Feld {name}")
            values[name] = value
    return values


class AdcOutput:
    """Only print complete pairs sent by the MCU, never infer ADC codes from mA."""
    def __init__(self):
        self.missing = False

    def record(self, row):
        if (not all(key in row for key in ("pa0_raw", "pa0_mA", "pa1_raw", "pa1_mA"))
                or row["pa0_raw"] > 4095 or row["pa1_raw"] > 4095):
            if not self.missing:
                print("Kein gültiges ADC-Paar. Messung und Firmwareversion prüfen.", file=sys.stderr)
            self.missing = True
            return
        self.missing = False
        print(f"PA0 Versorgung: raw={row['pa0_raw']:4d}  {row['pa0_mA']:4d} mA | "
              f"PA1 Bahn: raw={row['pa1_raw']:4d}  {row['pa1_mA']:4d} mA", flush=True)


class DebugLog:
    def __init__(self, stream, speed):
        self.stream = stream
        self.speed = speed
        self.started = time.monotonic()
        self.writer = csv.DictWriter(stream, fieldnames=[
            "host_ms", "requested_speed", *STANDARD_IDS.values(), *EXTENDED_IDS.values()
        ])
        self.writer.writeheader()
        self.stream.flush()

    def record(self, row):
        elapsed = round((time.monotonic() - self.started) * 1000)
        self.writer.writerow(dict(host_ms=elapsed, requested_speed=self.speed, **row))
        self.stream.flush()
        state = STATES.get(row["state"], f"0x{row['state']:04X}")
        print(f"DBG {elapsed:6d} ms | Bahn {state} | Fehler {row.get('fault', '-')} | "
              f"PA0 raw={row.get('pa0_raw', '-')} {row.get('pa0_mA', '-')} mA | "
              f"PA1 raw={row.get('pa1_raw', '-')} {row.get('pa1_mA', '-')} mA | "
              f"ADC Paare/Fehler {row.get('adc_pairs', '-')}/{row.get('adc_fault', '-')} | "
              f"Bahn {row.get('rail_mA', '-')} mA | Min/Mittel/Max "
              f"{row.get('min_mA', '-')}/{row.get('mean_mA', '-')}/{row.get('max_mA', '-')} mA "
              f"({row.get('high_count', '-')} Proben) | Versorgung {row.get('supply_mA', '-')} mA | "
              f"Laufzeit {row.get('uptime_s', '-')} s | RX/TX {row.get('rx', '-')}/{row.get('tx', '-')} | "
              f"UART/CRC/Frame/Timeout/Drops {row.get('uart_errors', '-')}/{row.get('crc_errors', '-')}/"
              f"{row.get('frame_errors', '-')}/{row.get('rx_timeouts', '-')}/{row.get('debug_drops', '-')}",
              flush=True)


class Link:
    def __init__(self, port, debug_log=None):
        self.port = port
        self.debug_log = debug_log
        self.faults = FaultMonitor(verbose=not isinstance(debug_log, AdcOutput))
        self.decoder = FrameDecoder()
        self.last_reply_at = time.monotonic()
        self.raw_since_send = bytearray()
        self.pending_frames = deque()
        self.responsive = True

    def info(self, message):
        if not isinstance(self.debug_log, AdcOutput):
            print(message, flush=True)

    def send(self, commands, label):
        if not self.responsive:
            raise RuntimeError("Keine weitere Anfrage nach ausgebliebener Antwort")
        frame = encode_frame(commands)
        self.raw_since_send.clear()
        if self.port.write(frame) != len(frame):
            raise OSError("UART-Paket wurde nur teilweise gesendet")
        self.info(f"TX {hex_bytes(frame)}  |  {label}")

    def _read_into_queue(self):
        data = self.port.read(max(1, self.port.in_waiting))
        self.raw_since_send.extend(data)
        if len(self.raw_since_send) > 264:
            del self.raw_since_send[:-264]
        for raw, words, error in self.decoder.feed(data):
            if error:
                report_error(f"RX {hex_bytes(raw)} | {error}")
                continue
            if words[0] == 0xFFF2:
                try:
                    row = decode_full_debug(words)
                except ValueError as exc:
                    report_error(f"Ungültiger Full-Debug-Frame: {exc}")
                    continue
                self.faults.debug(row)
                if self.debug_log is not None:
                    self.debug_log.record(row)
                continue
            if words[0] >> 12 == 0xF:
                if words[0] >> 8 == 0xF1:
                    self.faults.observe(0x4100 | (words[0] & 0xFF), "Partial Debug")
                self.info(f"RX {hex_bytes(raw)}  |  Debug")
                continue
            for index, word in enumerate(words, 1):
                if word in FAULT_REPLIES:
                    self.faults.observe(word, "Fehlerabfrage")
                elif self.faults.verbose and (word in COMMAND_ERRORS or word == 0x4002):
                    report_error(f"0x{word:04X} {REPLIES[word]} | Antwort {index}/{len(words)}")
            self.last_reply_at = time.monotonic()
            meaning = ", ".join(REPLIES.get(word, f"0x{word:04X}") for word in words)
            self.info(f"RX {hex_bytes(raw)}  |  {meaning}")
            self.pending_frames.append(words)

    def receive(self):
        self._read_into_queue()
        frames = list(self.pending_frames)
        self.pending_frames.clear()
        return frames

    def poll_debug(self):
        if self.port.in_waiting:
            self._read_into_queue()

    def exchange(self, word, label, expected):
        return self.exchange_words((word,), label, expected)[0]

    def heartbeat(self, label, startup=False):
        if not startup:
            self.faults.check()
        # A heartbeat can clear a stored timeout. Read the cause first in the same frame.
        fault, _ = self.exchange_words((FAULT_STATUS, KEEPALIVE), label, (FAULT_REPLIES, {ACK}))
        if startup and fault == 0x4103 and self.faults.trip == fault:
            self.faults.trip = None  # The MCU acknowledges a new session automatically.
        if not startup:
            self.faults.check()

    def exchange_words(self, commands, label, expected):
        allowed = expected if isinstance(expected, tuple) else (expected,) * len(commands)
        self.send(commands, label)
        deadline = time.monotonic() + REPLY_TIMEOUT
        while time.monotonic() < deadline:
            self._read_into_queue()
            while self.pending_frames:
                words = self.pending_frames.popleft()
                if len(words) != len(commands) or words[0] >> 12 == 0xF:
                    continue
                errors = [f"0x{command:04X} {REPLIES[reply]} (0x{reply:04X})"
                          for command, reply in zip(commands, words) if reply in COMMAND_ERRORS]
                if errors:
                    raise DeviceError(f"{label} | " + ", ".join(errors))
                if all(reply in choices for reply, choices in zip(words, allowed)):
                    return words
        received = hex_bytes(self.raw_since_send) or "keine Bytes"
        self.responsive = False
        raise TimeoutError(f"{label}: keine gültige Antwort (RX-Rohdaten: {received})")


def debug_only(link, duration):
    """Observe a disabled rail without sending keepalive, reset or rail commands."""
    state = link.exchange(RAIL_STATUS, "Bahnstatus", {0x4000, 0x4001, 0x4002})
    if state == 0x4001:
        raise RuntimeError("Für --debug-only muss die Bahn ausgeschaltet sein.")
    if state == 0x4002:
        link.exchange(FAULT_STATUS, "Fehlergrund", FAULT_REPLIES)
    link.exchange(FULL_DEBUG, "Full Debug einschalten", {CHANGED})
    try:
        start = time.monotonic()
        while duration is None or time.monotonic() - start < duration:
            link.poll_debug()
            time.sleep(0.005)
    finally:
        if link.responsive:
            link.exchange(DEBUG_OFF, "Full Debug ausschalten", {CHANGED})


def run(link, speed, interval, status_interval, duration, reset_fault, speed_interval=0.25):
    rail_active = False
    debug_enabled = False
    shutdown_error = None
    try:
        link.heartbeat("Keepalive", startup=True)
        status = link.exchange(RAIL_STATUS, "Bahnstatus", {0x4000, 0x4001, 0x4002})
        if status == 0x4002:
            fault = link.exchange(FAULT_STATUS, "Fehlergrund", FAULT_REPLIES)
            if not reset_fault:
                raise DeviceError(
                    f"Bahn gesperrt: {describe_fault(fault)}. Nach Prüfung mit --reset-fault erneut starten."
                )
            link.exchange(RESET_FAULT, "Fehler zurücksetzen", {CHANGED})
            link.faults.trip = None
            link.heartbeat("Keepalive")
            status = 0x4000

        if link.debug_log is not None:
            link.exchange(FULL_DEBUG, "Full Debug einschalten", {CHANGED})
            debug_enabled = True
        link.faults.check()
        if status == 0x4000:
            # Auch bei verlorener ACK-Antwort muss der Ausgang beim Abbruch
            # wieder ausgeschaltet werden.
            rail_active = True
            link.exchange(RAIL_ON, "Bahn einschalten", {ACK})
        else:
            rail_active = True
        commands = tuple(0xA000 | (car << 8) | (speed << 4) for car in range(6))
        for car, command in enumerate(commands):
            # Vor jedem Autobefehl frischen Keepalive bestätigen lassen.
            link.heartbeat("Keepalive vor Autobefehl")
            link.exchange(command, f"Auto {car + 1}: Speed {speed}", {CHANGED})
            link.faults.check()

        if speed_interval:
            link.info(f"Fahrstufe {speed} für alle Autos alle {speed_interval * 1000:g} ms.")
        else:
            link.info("Fahrstufe einmalig gesetzt.")
        link.info("Bahn läuft. Strg+C beendet und schaltet die Bahn aus.")
        started = time.monotonic()
        next_keepalive = started + interval
        next_status = started + status_interval
        next_speed = started + speed_interval if speed_interval else float("inf")
        while duration is None or time.monotonic() - started < duration:
            if debug_enabled:
                link.poll_debug()
                link.faults.check()
            now = time.monotonic()
            if now >= next_status:
                # Statusabfrage kann bis 750 ms dauern: vorher Keepalive senden.
                link.heartbeat("Keepalive vor Bahnstatus")
                next_keepalive = time.monotonic() + interval
                state = link.exchange(RAIL_STATUS, "Bahnstatus",
                                      {0x4000, 0x4001, 0x4002})
                next_status = time.monotonic() + status_interval
                if state == 0x4002:
                    reason = link.exchange(FAULT_STATUS, "Fehlergrund", FAULT_REPLIES)
                    raise DeviceError(f"Bahn gesperrt (0x4002). {describe_fault(reason)}")
                if state == 0x4000:
                    raise RuntimeError("Bahn ist unerwartet AUS")
            elif now >= next_speed:
                # Alle sechs Fahrbefehle in einem Frame, jeder muss bestätigt werden.
                link.heartbeat("Keepalive vor Fahrstufen")
                next_keepalive = time.monotonic() + interval
                link.exchange_words(commands, f"Autos 1–6, Fahrstufe {speed}", {CHANGED})
                next_speed = time.monotonic() + speed_interval
            elif now >= next_keepalive:
                link.heartbeat("Keepalive")
                next_keepalive = time.monotonic() + interval
            time.sleep(0.005)
    finally:
        if rail_active and link.responsive:
            try:
                link.exchange(RAIL_OFF, "Bahn ausschalten", {ACK})
            except (OSError, RuntimeError) as error:
                shutdown_error = error
                report_error(f"Bahn-aus-Befehl konnte nicht bestätigt werden: {error}")
            else:
                # OFF preserves the latch, even on a rejected car command or Ctrl+C.
                try:
                    link.exchange(FAULT_STATUS, "Abschaltgrund", FAULT_REPLIES)
                except (OSError, RuntimeError) as error:
                    shutdown_error = error
                    report_error(f"Abschaltgrund konnte nicht gelesen werden: {error}")
                if debug_enabled and link.responsive:
                    # Nach bestätigtem AUS das letzte Messfenster mitnehmen.
                    until = time.monotonic() + 0.12
                    while time.monotonic() < until:
                        link.poll_debug()
                        time.sleep(0.005)
        if debug_enabled and link.responsive:
            try:
                link.exchange(DEBUG_OFF, "Full Debug ausschalten", {CHANGED})
            except (OSError, RuntimeError) as error:
                shutdown_error = error
                report_error(f"Debug-Aus konnte nicht bestätigt werden: {error}")
    link.faults.check()
    if shutdown_error:
        raise shutdown_error


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="ST-LINK COM-Port, zum Beispiel COM6")
    parser.add_argument("--list-ports", action="store_true", help="Verfügbare COM-Ports anzeigen")
    parser.add_argument("--speed", type=int, choices=range(16),
                        help="Fahrstufe (normal 1). Bei --adc-only aktiviert erst --speed die Bahn.")
    parser.add_argument("--speed-ms", type=int, default=250,
                        help="Fahrstufe nach dieser Zeit erneut senden (Standard 250 ms, 0 für einmalig)")
    parser.add_argument("--keepalive-ms", type=int, default=250)
    parser.add_argument("--status-seconds", type=float, default=2.0)
    parser.add_argument("--seconds", type=float, help="Laufzeit; ohne Angabe bis Strg+C")
    parser.add_argument("--reset-fault", action="store_true",
                        help="Vorhandenen Fehler einmal zurücksetzen")
    output = parser.add_mutually_exclusive_group()
    output.add_argument("--full-debug", action="store_true",
                        help="UART, ADC-Rohwerte, Ströme und Fehlercodes anzeigen und Messwerte als CSV speichern")
    parser.add_argument("--debug-only", action="store_true",
                        help="Full Debug bei ausgeschalteter Bahn, ohne Keepalive und Fahrbefehle")
    output.add_argument("--adc-only", action="store_true",
                        help="Nur PA0/PA1 als Rohwert und mA, ohne CSV. Ohne --speed bleibt die Bahn aus.")
    args = parser.parse_args(argv)
    if not args.list_ports and not args.port:
        parser.error("--port ist erforderlich (oder --list-ports verwenden)")
    passive = args.debug_only or (args.adc_only and args.speed is None)
    if passive and args.reset_fault:
        parser.error("Die passive Messung quittiert keine Fehler")
    if args.speed is None:
        args.speed = 1
    if not 50 <= args.keepalive_ms <= 500:
        parser.error("--keepalive-ms muss zwischen 50 und 500 liegen")
    if args.speed_ms != 0 and args.speed_ms < 50:
        parser.error("--speed-ms muss 0 oder mindestens 50 sein")
    if args.status_seconds <= 0 or (args.seconds is not None and args.seconds <= 0):
        parser.error("Zeitangaben müssen positiv sein")
    try:
        import serial
        from serial.tools import list_ports
    except ModuleNotFoundError:
        parser.error("pySerial fehlt: py -m pip install pyserial")

    if args.list_ports:
        for port in list_ports.comports():
            print(f"{port.device}: {port.description}")
        return 0

    link = None
    try:
        with ExitStack() as stack:
            log = None
            if args.adc_only:
                log = AdcOutput()
            elif args.full_debug or args.debug_only:
                path = Path(datetime.now().strftime("full_debug_%Y%m%d_%H%M%S_%f.csv"))
                stream = stack.enter_context(path.open("x", encoding="utf-8", newline=""))
                log = DebugLog(stream, None if args.debug_only else args.speed)
                print(f"Full-Debug-CSV: {path.resolve()}", flush=True)
            port = stack.enter_context(serial.Serial(args.port, 115200, timeout=0.02, write_timeout=0.2))
            port.reset_input_buffer()
            link = Link(port, log)
            if passive:
                debug_only(link, args.seconds)
            else:
                run(link, args.speed, args.keepalive_ms / 1000,
                    args.status_seconds, args.seconds, args.reset_fault, args.speed_ms / 1000)
    except KeyboardInterrupt:
        if link is not None and link.faults.trip is not None and not passive:
            return 1
        if not args.adc_only:
            print("Beendet.")
    except (OSError, RuntimeError) as error:
        if not (args.adc_only and isinstance(error, DeviceError)):
            report_error(str(error))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
