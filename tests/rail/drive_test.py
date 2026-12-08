import argparse
from binascii import crc_hqx
import math
import sys
import time


ACK = 0x3000
CHANGED = 0x30FF
SOF = b"\xA5\x5A"
RESERVED = (0xA5, 0x5A, 0x7D)
MAX_PAYLOAD = 128
MAX_ENCODED_FRAME = 264
FRAME_GAP_TIMEOUT = 0.05
REPLY_TIMEOUT = 0.25
RAIL_STATUS = 0x1000
RAIL_OFF = 0x4000
RAIL_ON = 0x4001
KEEPALIVE = 0x0100
ENABLE_RAIL = 0x2001
DISABLE_RAIL = 0x2000
KEEPALIVE_INTERVAL = 0.25
START_DELAY = 5
MEASUREMENT_DELAY = 5
CAR_IDS = range(1, 7)


def encode_frame(words):
    payload = b"".join(word.to_bytes(2, "big") for word in words)
    if not 2 <= len(payload) <= MAX_PAYLOAD:
        raise ValueError("Invalid MOXA payload length")
    body = bytes((len(payload),)) + payload
    body += crc_hqx(body, 0xFFFF).to_bytes(2, "big")
    encoded = bytearray(SOF)
    for byte in body:
        if byte in RESERVED:
            encoded.extend((0x7D, byte ^ 0x20))
        else:
            encoded.append(byte)
    return bytes(encoded)


class FrameDecoder:
    def __init__(self):
        self.body = bytearray()
        self.last_byte_at = None
        self.reset()

    def reset(self):
        self.saw_high = False
        self.in_frame = False
        self.escaped = False
        self.body.clear()

    def feed(self, chunk, now):
        if self.last_byte_at is not None and now - self.last_byte_at >= FRAME_GAP_TIMEOUT:
            self.reset()
        if chunk:
            self.last_byte_at = now

        for byte in chunk:
            if byte == 0xA5:
                self.reset()
                self.saw_high = True
                continue
            if self.saw_high:
                self.saw_high = False
                self.in_frame = byte == 0x5A
                continue
            if not self.in_frame:
                continue

            if self.escaped:
                self.escaped = False
                byte ^= 0x20
                if byte not in RESERVED:
                    self.reset()
                    continue
            elif byte == 0x7D:
                self.escaped = True
                continue
            elif byte == 0x5A:
                self.reset()
                continue

            self.body.append(byte)
            length = self.body[0]
            if not 2 <= length <= MAX_PAYLOAD or length % 2:
                self.reset()
                continue
            if len(self.body) == length + 3:
                crc = int.from_bytes(self.body[-2:], "big")
                payload = bytes(self.body[1:-2]) if crc_hqx(self.body[:-2], 0xFFFF) == crc else None
                self.reset()
                if payload is not None:
                    yield payload


def exchange(port, command, expected=ACK):
    frame = encode_frame((command,))
    if port.write(frame) != len(frame):
        raise OSError(f"{command:04X}: Befehl nur teilweise gesendet.")

    decoder = FrameDecoder()
    deadline = time.monotonic() + REPLY_TIMEOUT
    while time.monotonic() < deadline:
        reply = port.read(max(1, min(port.in_waiting, MAX_ENCODED_FRAME)))
        for payload in decoder.feed(reply, time.monotonic()):
            if payload[0] >> 4 == 0xF:
                continue
            if len(payload) != 2:
                raise RuntimeError(f"{command:04X}: Unerwartete Antwortlänge {len(payload)}.")
            response = int.from_bytes(payload, "big")
            if response != expected:
                raise RuntimeError(
                    f"{command:04X}: Antwort {response:04X}, erwartet {expected:04X}."
                )
            return
    raise TimeoutError(f"{command:04X}: Keine gültige Antwort erhalten.")


def wait_with_keepalive(port, seconds):
    end_time = time.monotonic() + seconds
    while (remaining := end_time - time.monotonic()) > KEEPALIVE_INTERVAL:
        time.sleep(KEEPALIVE_INTERVAL)
        exchange(port, KEEPALIVE)
    if remaining > 0:
        time.sleep(remaining)


def drive_car(port, car, speed, seconds):
    car_command = 0xA000 | ((car - 1) << 8)
    exchange(port, KEEPALIVE)
    exchange(port, car_command | (speed << 4), CHANGED)
    print(f"Auto-ID {car}: Fahrstufe {speed} für {seconds:g} s bestätigt.", flush=True)

    wait_with_keepalive(port, seconds)
    exchange(port, car_command, CHANGED)


def drive_test(port, cars, speed, seconds):
    exchange(port, RAIL_STATUS, RAIL_OFF)
    exchange(port, KEEPALIVE)
    exchange(port, ENABLE_RAIL)
    exchange(port, RAIL_STATUS, RAIL_ON)
    print(f"Bahn ist an. {MEASUREMENT_DELAY} s fürs Oszilloskop, dann beginnt der Fahrtest.", flush=True)
    wait_with_keepalive(port, MEASUREMENT_DELAY)

    for car in cars:
        drive_car(port, car, speed, seconds)

    exchange(port, DISABLE_RAIL)
    exchange(port, RAIL_STATUS, RAIL_OFF)
    print("Bahn ist aus.")


def main():
    parser = argparse.ArgumentParser(description="Kurzer Fahrtest für die Carrera-ControlUnit.")
    parser.add_argument("--port", default="COM6", help="Serieller Port (Standard: COM6)")
    parser.add_argument("--car", type=int, choices=CAR_IDS, help="Eine Auto-ID testen (Standard: alle nacheinander)")
    parser.add_argument("--speed", type=int, choices=range(1, 16), default=10)
    parser.add_argument("--seconds", type=float, default=3.0)
    args = parser.parse_args()
    if not math.isfinite(args.seconds) or args.seconds <= 0:
        parser.error("--seconds muss eine endliche, positive Zahl sein.")

    try:
        import serial
    except ModuleNotFoundError:
        parser.exit(1, "pySerial fehlt. Installation: py -m pip install pyserial\n")

    cars = CAR_IDS if args.car is None else (args.car,)
    try:
        print(f"Start in {START_DELAY} s. Jetzt kannst du B2 drücken.", flush=True)
        time.sleep(START_DELAY)
        with serial.Serial(args.port, 115200, timeout=0.01, write_timeout=0.25) as port:
            drive_test(port, cars, args.speed, args.seconds)
    except KeyboardInterrupt:
        print("Fahrtest abgebrochen. Der Keepalive endet.", file=sys.stderr)
        return 130
    except (OSError, RuntimeError) as error:
        print(f"Fahrtest abgebrochen: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
