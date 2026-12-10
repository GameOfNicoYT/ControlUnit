import contextlib
import io
from pathlib import Path
import sys
import time
import unittest

sys.path.insert(0, str(Path(__file__).parent))
import live_control as control


class FakePort:
    def __init__(self, fault=None, fault_on_car=False, drop_car_replies=0):
        self.decoder = control.FrameDecoder()
        self.pending = bytearray()
        self.sent = []
        self.fault = fault
        self.fault_on_car = fault_on_car
        self.drop_car_replies = drop_car_replies
        self.rail_on = False

    @property
    def in_waiting(self):
        return len(self.pending)

    def write(self, data):
        events = self.decoder.feed(data)
        assert len(events) == 1 and events[0][2] is None
        word, = events[0][1]
        self.sent.append(word)
        if word == control.KEEPALIVE:
            reply = control.ACK
        elif word == control.RAIL_STATUS:
            reply = 0x4002 if self.fault else (0x4001 if self.rail_on else 0x4000)
        elif word == control.FAULT_STATUS:
            reply = self.fault or 0x4100
        elif word == control.RESET_FAULT:
            self.fault = None
            reply = control.CHANGED
        elif word == control.RAIL_ON:
            self.rail_on = True
            reply = control.ACK
        elif word == control.RAIL_OFF:
            self.rail_on = False
            reply = control.ACK
        elif word >> 12 == 0xA:
            if self.fault_on_car:
                self.fault = 0x4102
                self.rail_on = False
                self.fault_on_car = False
            reply = control.CHANGED if self.rail_on else 0x3003
            if self.drop_car_replies:
                self.drop_car_replies -= 1
                return len(data)
        else:
            raise AssertionError(f"Unexpected command {word:04X}")
        self.pending.extend(control.encode_frame(reply))
        return len(data)

    def read(self, size):
        if not self.pending:
            time.sleep(0.001)
            return b""
        chunk = bytes(self.pending[:size])
        del self.pending[:size]
        return chunk


class LiveControlTest(unittest.TestCase):
    def test_exchange_keeps_second_reply_from_same_read(self):
        port = FakePort()
        link = control.Link(port)
        # Two complete replies can arrive in one USB read.
        port.pending.extend(control.encode_frame(control.ACK))
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(link.exchange(control.KEEPALIVE, "Keepalive", {control.ACK}),
                             control.ACK)
            self.assertEqual(link.receive(), [(control.ACK,)])

    def test_known_frames_and_split_reply(self):
        self.assertEqual(control.encode_frame(0x0100).hex().upper(), "A55A02010091CD")
        self.assertEqual(control.encode_frame(0xA510).hex().upper(), "A55A027D85105246")
        decoder = control.FrameDecoder()
        frame = control.encode_frame(0x4102)
        self.assertEqual(decoder.feed(frame[:3]), [])
        time.sleep(0.06)  # USB-Leseabstand ist kein UART-Interbyteabstand.
        self.assertEqual(decoder.feed(frame[3:])[0][1], (0x4102,))
        bad = bytearray(frame)
        bad[-1] ^= 1
        self.assertEqual(decoder.feed(bad)[0][2], "CRC-Fehler")

    def test_start_sequence_once_then_only_keepalive_and_status(self):
        port = FakePort()
        with contextlib.redirect_stdout(io.StringIO()):
            control.run(control.Link(port), 1, 0.02, 0.03, 0.09, False)
        self.assertEqual(port.sent[:3], [control.KEEPALIVE, control.RAIL_STATUS,
                                         control.RAIL_ON])
        for car in range(6):
            self.assertEqual(port.sent[3 + 2 * car:5 + 2 * car],
                             [control.KEEPALIVE, 0xA010 | (car << 8)])
        self.assertEqual(port.sent[-1], control.RAIL_OFF)
        self.assertGreater(port.sent.count(control.KEEPALIVE), 1)
        for car in range(6):
            self.assertEqual(port.sent.count(0xA010 | (car << 8)), 1)
        self.assertFalse(port.rail_on)

    def test_fault_requires_explicit_reset(self):
        port = FakePort(fault=0x4102)
        with contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaisesRegex(RuntimeError, "--reset-fault"):
                control.run(control.Link(port), 1, 0.25, 2.0, 0.01, False)
        self.assertEqual(port.sent, [control.KEEPALIVE, control.RAIL_STATUS,
                                     control.FAULT_STATUS])

    def test_car_error_reply_stops_sequence(self):
        port = FakePort(fault_on_car=True)
        with contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaisesRegex(RuntimeError, "0x3003"):
                control.run(control.Link(port), 1, 0.25, 2.0, 0.01, False)
        self.assertNotIn(control.FAULT_STATUS, port.sent)
        self.assertEqual(port.sent[-1], control.RAIL_OFF)

    def test_missing_car_reply_stops_all_further_transmission(self):
        port = FakePort(drop_car_replies=1)
        with contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaisesRegex(TimeoutError, "Auto 1: Speed 1"):
                control.run(control.Link(port), 1, 0.25, 2.0, 0.01, False)
        self.assertEqual(port.sent[-2:], [control.KEEPALIVE, 0xA010])
        self.assertTrue(port.rail_on)  # CU schaltet nach Keepalive-Timeout selbst ab.

    def test_monitor_waits_for_keepalive_reply_before_status(self):
        port = FakePort()
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            control.run(control.Link(port), 1, 0.25, 0.001, 0.02, False)
        self.assertIn("Keepalive vor Bahnstatus", output.getvalue())
        self.assertIn("Bahnstatus", output.getvalue())


if __name__ == "__main__":
    unittest.main()
