"""Control Unit über einen seriellen Relay-Port starten und live beobachten.

Benötigt pyserial: py -m pip install pyserial
Beispiel: py tests/rail/live_control.py --port COM6 --speed 1
"""

import argparse
from binascii import crc_hqx
from collections import deque
import sys
import time


KEEPALIVE = 0x0100
RAIL_STATUS = 0x1000
FAULT_STATUS = 0x1100
RAIL_OFF = 0x2000
RAIL_ON = 0x2001
RESET_FAULT = 0xF000
ACK = 0x3000
CHANGED = 0x30FF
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
    0x4102: "Allgemeiner Fehler (z. B. verspäteter Timer-Interrupt)",
    0x4103: "Keepalive-Timeout",
}


def hex_bytes(data):
    return " ".join(f"{byte:02X}" for byte in data)


def encode_frame(word):
    body = bytes((2, word >> 8, word & 0xFF))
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


class Link:
    def __init__(self, port):
        self.port = port
        self.decoder = FrameDecoder()
        self.last_reply_at = time.monotonic()
        self.raw_since_send = bytearray()
        self.pending_frames = deque()
        self.responsive = True

    def send(self, word, label):
        if not self.responsive:
            raise RuntimeError("Keine weitere Anfrage nach ausgebliebener Antwort")
        frame = encode_frame(word)
        self.raw_since_send.clear()
        if self.port.write(frame) != len(frame):
            raise OSError("UART-Paket wurde nur teilweise gesendet")
        print(f"TX {hex_bytes(frame)}  |  {label}", flush=True)

    def _read_into_queue(self):
        data = self.port.read(max(1, self.port.in_waiting))
        self.raw_since_send.extend(data)
        if len(self.raw_since_send) > 264:
            del self.raw_since_send[:-264]
        for raw, words, error in self.decoder.feed(data):
            if error:
                print(f"RX {hex_bytes(raw)}  |  {error}", flush=True)
                continue
            self.last_reply_at = time.monotonic()
            meaning = ", ".join(REPLIES.get(word, f"0x{word:04X}") for word in words)
            print(f"RX {hex_bytes(raw)}  |  {meaning}", flush=True)
            self.pending_frames.append(words)

    def receive(self):
        self._read_into_queue()
        frames = list(self.pending_frames)
        self.pending_frames.clear()
        return frames

    def exchange(self, word, label, expected):
        self.send(word, label)
        deadline = time.monotonic() + REPLY_TIMEOUT
        while time.monotonic() < deadline:
            self._read_into_queue()
            while self.pending_frames:
                words = self.pending_frames.popleft()
                if len(words) == 1 and words[0] in expected:
                    return words[0]
                if len(words) == 1 and words[0] in (0x3001, 0x3002, 0x3003):
                    raise RuntimeError(f"{label}: unerwartete Antwort 0x{words[0]:04X}")
        received = hex_bytes(self.raw_since_send) or "keine Bytes"
        self.responsive = False
        raise TimeoutError(f"{label}: keine gültige Antwort (RX-Rohdaten: {received})")


def run(link, speed, interval, status_interval, duration, reset_fault):
    rail_active = False
    try:
        link.exchange(KEEPALIVE, "Keepalive", {ACK})
        status = link.exchange(RAIL_STATUS, "Bahnstatus", {0x4000, 0x4001, 0x4002})
        if status == 0x4002:
            fault = link.exchange(FAULT_STATUS, "Fehlergrund", {0x4101, 0x4102, 0x4103})
            if not reset_fault:
                raise RuntimeError(
                    f"Bahn gesperrt: {REPLIES[fault]}. Nach Prüfung mit --reset-fault erneut starten."
                )
            link.exchange(RESET_FAULT, "Fehler zurücksetzen", {CHANGED})
            link.exchange(KEEPALIVE, "Keepalive", {ACK})
            status = 0x4000

        if status == 0x4000:
            # Auch bei verlorener ACK-Antwort muss der Ausgang beim Abbruch
            # wieder ausgeschaltet werden.
            rail_active = True
            link.exchange(RAIL_ON, "Bahn einschalten", {ACK})
        else:
            rail_active = True
        for car in range(6):
            # Vor jedem Autobefehl frischen Keepalive bestätigen lassen.
            link.exchange(KEEPALIVE, "Keepalive vor Autobefehl", {ACK})
            command = 0xA000 | (car << 8) | (speed << 4)
            link.exchange(command, f"Auto {car + 1}: Speed {speed}", {CHANGED})

        print("Bahn läuft. Strg+C beendet und schaltet die Bahn aus.", flush=True)
        started = time.monotonic()
        next_keepalive = started + interval
        next_status = started + status_interval
        while duration is None or time.monotonic() - started < duration:
            now = time.monotonic()
            if now >= next_keepalive:
                link.exchange(KEEPALIVE, "Keepalive", {ACK})
                next_keepalive = time.monotonic() + interval
            if now >= next_status:
                # Statusabfrage kann bis 750 ms dauern: vorher Keepalive senden.
                link.exchange(KEEPALIVE, "Keepalive vor Bahnstatus", {ACK})
                next_keepalive = time.monotonic() + interval
                state = link.exchange(RAIL_STATUS, "Bahnstatus",
                                      {0x4000, 0x4001, 0x4002})
                next_status = time.monotonic() + status_interval
                if state == 0x4002:
                    reason = link.exchange(FAULT_STATUS, "Fehlergrund",
                                           {0x4101, 0x4102, 0x4103})
                    raise RuntimeError(f"Bahn abgeschaltet: {REPLIES[reason]}")
                if state == 0x4000:
                    raise RuntimeError("Bahn ist unerwartet AUS")
            time.sleep(0.005)
    finally:
        if rail_active and link.responsive:
            try:
                link.exchange(RAIL_OFF, "Bahn ausschalten", {ACK})
            except (OSError, TimeoutError, RuntimeError) as error:
                print(f"Bahn-aus-Befehl konnte nicht bestätigt werden: {error}", file=sys.stderr)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="ST-LINK COM-Port, zum Beispiel COM6")
    parser.add_argument("--list-ports", action="store_true", help="Verfügbare COM-Ports anzeigen")
    parser.add_argument("--speed", type=int, choices=range(16), default=1)
    parser.add_argument("--keepalive-ms", type=int, default=250)
    parser.add_argument("--status-seconds", type=float, default=2.0)
    parser.add_argument("--seconds", type=float, help="Laufzeit; ohne Angabe bis Strg+C")
    parser.add_argument("--reset-fault", action="store_true",
                        help="Vorhandenen Fehler einmal zurücksetzen")
    args = parser.parse_args(argv)
    if not args.list_ports and not args.port:
        parser.error("--port ist erforderlich (oder --list-ports verwenden)")
    if not 50 <= args.keepalive_ms <= 500:
        parser.error("--keepalive-ms muss zwischen 50 und 500 liegen")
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

    try:
        with serial.Serial(args.port, 115200, timeout=0.02, write_timeout=0.2) as port:
            port.reset_input_buffer()
            run(Link(port), args.speed, args.keepalive_ms / 1000,
                args.status_seconds, args.seconds, args.reset_fault)
    except KeyboardInterrupt:
        print("Beendet.")
    except (OSError, RuntimeError, TimeoutError) as error:
        print(f"Fehler: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
