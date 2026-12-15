import contextlib
import csv
import io
from pathlib import Path
import sys
import time
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).parent))
import live_control as control


class FakePort:
    def __init__(self, fault=None, fault_on_car=False, drop_car_replies=0):
        self.decoder = control.FrameDecoder()
        self.pending = bytearray()
        self.sent = []
        self.frames = []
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
        words = events[0][1]
        self.frames.append(words)
        replies = tuple(self.handle(word) for word in words)
        if None not in replies:
            self.pending.extend(control.encode_frame(replies))
        return len(data)

    def handle(self, word):
        self.sent.append(word)
        if word == control.KEEPALIVE:
            if self.fault == 0x4103:
                self.fault = None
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
        elif word in (control.FULL_DEBUG, control.DEBUG_OFF):
            reply = control.CHANGED
        elif word >> 12 == 0xA:
            if self.fault_on_car:
                self.fault = 0x4102
                self.rail_on = False
                self.fault_on_car = False
            reply = control.CHANGED if self.rail_on else 0x3003
            if self.drop_car_replies:
                self.drop_car_replies -= 1
                return None
        else:
            raise AssertionError(f"Unexpected command {word:04X}")
        return reply

    def read(self, size):
        if not self.pending:
            time.sleep(0.001)
            return b""
        chunk = bytes(self.pending[:size])
        del self.pending[:size]
        return chunk


class LiveControlTest(unittest.TestCase):
    def setUp(self):
        self.errors = io.StringIO()
        redirect = contextlib.redirect_stderr(self.errors)
        redirect.__enter__()
        self.addCleanup(redirect.__exit__, None, None, None)

    def test_full_debug_trip_before_first_poll_includes_current_and_csv(self):
        port = FakePort()
        original = port.write
        stream, output = io.StringIO(), io.StringIO()
        link = control.Link(port, control.DebugLog(stream, 3))

        def inject(data):
            size = original(data)
            if data == control.encode_frame(0xA030):
                port.fault = 0x4101
                port.rail_on = False
                snapshot = (0xFFF2, 0xFF, 0x1001, 0xFE11, 12, 0xFE20, 1425,
                            0xFE29, 19, 0xFE2A, 2296, 0xFE26, 2694, 0xFFFF)
                port.pending.extend(control.encode_frame(snapshot) * 2)
            return size

        port.write = inject
        with contextlib.redirect_stdout(output), self.assertRaisesRegex(control.DeviceError, "0x4101"):
            control.run(link, 3, 0.25, 2, 0.01, True)
        self.assertRegex(self.errors.getvalue(), r"0x4101 Kurzschluss / Überstrom.*2296 mA.*2694 mA")
        self.assertEqual(self.errors.getvalue().count("0x4101"), 1)
        self.assertIn("PA0 raw=12 19 mA", output.getvalue())
        self.assertIn("PA1 raw=1425 2296 mA", output.getvalue())
        self.assertEqual([r["fault"] for r in csv.DictReader(io.StringIO(stream.getvalue()))], ["1", "1"])
        self.assertNotIn(control.RESET_FAULT, port.sent)
        self.assertNotIn(0xA130, port.sent)
        self.assertEqual(port.sent[-3:], [control.RAIL_OFF, control.FAULT_STATUS, control.DEBUG_OFF])

    def test_interrupt_after_overcurrent_reads_latched_cause_after_off(self):
        port = FakePort()

        def interrupt(_):
            port.fault = 0x4101
            port.rail_on = False
            raise KeyboardInterrupt

        with contextlib.redirect_stdout(io.StringIO()), patch.object(control.time, "sleep", interrupt):
            with self.assertRaises(KeyboardInterrupt):
                control.run(control.Link(port), 3, 0.25, 2, None, False)
        self.assertEqual(port.sent[-2:], [control.RAIL_OFF, control.FAULT_STATUS])
        self.assertIn("0x4101 Kurzschluss / Überstrom", self.errors.getvalue())
        self.assertEqual(port.fault, 0x4101)

    def test_timeout_visible_before_first_heartbeat_clears_it(self):
        port = FakePort(fault=0x4103)
        with contextlib.redirect_stdout(io.StringIO()):
            control.run(control.Link(port), 3, 0.25, 2, 0.01, False)
        self.assertIn("0x4103 Keepalive-Timeout", self.errors.getvalue())
        self.assertEqual(port.frames[0], (control.FAULT_STATUS, control.KEEPALIVE))
        self.assertNotIn(control.RESET_FAULT, port.sent)

    def test_debug_counter_changes_and_fault_recurrence(self):
        port = FakePort()
        link = control.Link(port, control.DebugLog(io.StringIO(), 1))
        trip = (0xFFF2, 0xF0, 0x1002, 0xFE28, 1, 0xC001, 0xD002,
                0xFE60, 3, 0xFE61, 4, 0xFE62, 5, 0xFFFF)
        clear = (0xFFF2, 0, 0x1000, 0xFE28, 0, 0xFE60, 4, 0xFFFF)
        for frame in (trip, trip, clear, trip):
            port.pending.extend(control.encode_frame(frame))
        with contextlib.redirect_stdout(io.StringIO()):
            link.poll_debug()
        errors = self.errors.getvalue()
        self.assertEqual(errors.count("0x4102"), 2)
        self.assertEqual(errors.count("0xFE28"), 2)
        self.assertIn("CRC-Fehler | 3 -> 4", errors)
        for label in ("UART-Fehler", "Verworfene Debugframes", "Frame-Fehler", "RX-Timeouts"):
            self.assertEqual(errors.count(label), 1)

    def test_adc_only_cli_trip_stops_with_only_measurements(self):
        port = FakePort()
        original = port.write

        def inject(data):
            size = original(data)
            if data == control.encode_frame(control.RAIL_ON):
                port.fault = 0x4101
                port.rail_on = False
                port.pending.extend(control.encode_frame((
                    0xFFF2, 0xFF, 0x1001, 0xC001, 0xFE11, 8, 0xFE20, 2000,
                    0xFE29, 12, 0xFE2A, 3223, 0xFFFF)))
            return size

        port.write = inject
        port.reset_input_buffer = port.pending.clear
        output = io.StringIO()
        serial_module = Mock()
        serial_module.Serial.return_value = contextlib.nullcontext(port)
        with patch.dict(sys.modules, {"serial": serial_module, "serial.tools": Mock()}), \
                contextlib.redirect_stdout(output):
            result = control.main(["--port", "COM8", "--adc-only", "--speed", "3", "--seconds", "0.01"])
        self.assertEqual(result, 1)
        self.assertEqual(output.getvalue().split(),
                         "PA0 Versorgung: raw= 8 12 mA | PA1 Bahn: raw=2000 3223 mA".split())
        self.assertEqual(self.errors.getvalue(), "")
        self.assertEqual(port.sent[-3:], [control.RAIL_OFF, control.FAULT_STATUS, control.DEBUG_OFF])

    def test_adc_only_cli_defaults_to_passive_measurement(self):
        port = FakePort()
        original = port.write
        snapshot = (0xFFF2, 0, 0x1000, 0xFE11, 8, 0xFE20, 0, 0xFE29, 12, 0xFE2A, 0, 0xFFFF)

        def inject(data):
            n = original(data)
            if data == control.encode_frame(control.FULL_DEBUG):
                port.pending.extend(control.encode_frame(snapshot))
            return n

        port.write = inject
        port.reset_input_buffer = port.pending.clear
        output = io.StringIO()
        serial_module = Mock()
        serial_module.Serial.return_value = contextlib.nullcontext(port)
        with patch.dict(sys.modules, {"serial": serial_module, "serial.tools": Mock()}), \
                contextlib.redirect_stdout(output):
            self.assertEqual(control.main(["--port", "COM8", "--adc-only", "--seconds", "0.02"]), 0)
        self.assertEqual(port.sent, [control.RAIL_STATUS, control.FULL_DEBUG, control.DEBUG_OFF])
        self.assertEqual(output.getvalue().split(),
                         "PA0 Versorgung: raw= 8 12 mA | PA1 Bahn: raw= 0 0 mA".split())

    def test_adc_only_active_keeps_safety_commands_and_filters_tx_rx(self):
        port = FakePort()
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            control.run(control.Link(port, control.AdcOutput()), 3, 0.02, 0.03, 0.07, False)
        self.assertIn(control.RAIL_ON, port.sent)
        self.assertGreater(port.sent.count(control.KEEPALIVE), 7)
        self.assertEqual(port.sent[-3:], [control.RAIL_OFF, control.FAULT_STATUS, control.DEBUG_OFF])
        self.assertEqual(output.getvalue(), "")

    def test_adc_only_does_not_invent_missing_raw_values(self):
        output, errors = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(errors):
            adc = control.AdcOutput()
            adc.record({"rail_mA": 12, "supply_mA": 8})
            adc.record(dict(pa0_raw=4096, pa1_raw=0, pa0_mA=0, pa1_mA=0))
            self.assertEqual(output.getvalue(), "")
            adc.record(dict(pa0_raw=4095, pa1_raw=932, pa0_mA=6600, pa1_mA=1502))
        self.assertIn("Kein gültiges ADC-Paar", errors.getvalue())
        self.assertIn("6600 mA", output.getvalue())
        self.assertIn("1502 mA", output.getvalue())

    def test_debug_only_never_enables_rail_or_resets_error(self):
        for fault in (None, 0x4102, 0x4103):
            port = FakePort(fault=fault)
            with contextlib.redirect_stdout(io.StringIO()):
                control.debug_only(control.Link(port), 0.01)
            expected = [control.RAIL_STATUS] + ([control.FAULT_STATUS] if fault else [])
            self.assertEqual(port.sent, expected + [control.FULL_DEBUG, control.DEBUG_OFF])
            self.assertEqual(port.fault, fault)
        port = FakePort()
        port.rail_on = True
        with contextlib.redirect_stdout(io.StringIO()), self.assertRaises(RuntimeError):
            control.debug_only(control.Link(port), 0.01)
        self.assertEqual(port.sent, [control.RAIL_STATUS])

    def test_adc_diagnostics_can_distinguish_missing_high_samples_from_off(self):
        values = control.decode_full_debug((0xFFF2, 0, 0x1000, 0xFE27, 0xFFFF,
                                            0xFE28, 0, 0xFE23, 0, 0xFFFF))
        self.assertEqual(values, dict(state=0, fault=0, adc_pairs=65535, adc_fault=0, high_count=0))

    def test_full_debug_formats(self):
        values = control.decode_full_debug((
            0xFFF2, 1, 0x1000, 0x5000, 0xF400, 5000, 0xFA01, 0xFFFF,
            0xFE60, 0xFFFF, 0xFEA0, 77, 0xFE23, 228, 0xFE24, 0, 0xFE25, 82,
            0xFE26, 1502, 0xFFFF))
        self.assertEqual(values, dict(state=1, fault=0, rail_mA=0, supply_mA=5000,
                                      rx=131071, crc_errors=65535, high_count=228,
                                      min_mA=0, mean_mA=82, max_mA=1502))
        for bad in [(0xFFF2, 1), (0xFFF2, 1, 0xFE60, 0xFFFF),
                    (0xFFF2, 1, 0xE000, 0xFFFF), (0xFFF2, 1, 0x2001, 0xFFFF)]:
            with self.assertRaises(ValueError):
                control.decode_full_debug(bad)

    def test_debug_frames_between_replies_and_at_shutdown(self):
        port = FakePort()
        stream = io.StringIO()
        log = control.DebugLog(stream, 3)
        link = control.Link(port, log)
        original = port.write
        snapshot = control.encode_frame((0xFFF2, 1, 0x1000, 0x50A5, 0xFE60, 2, 0xFFFF))

        def inject(data):
            if data == control.encode_frame(control.FULL_DEBUG):
                port.pending.extend(snapshot)
            n = original(data)
            if data == control.encode_frame(control.RAIL_OFF):
                port.pending.extend(control.encode_frame((0xFFF2, 0, 0x1000, 0xFE23, 0, 0xFFFF)))
            return n

        port.write = inject
        with contextlib.redirect_stdout(io.StringIO()):
            control.run(link, 3, 0.02, 0.03, 0.06, False)
        self.assertLess(port.sent.index(control.FULL_DEBUG), port.sent.index(control.RAIL_ON))
        self.assertEqual(port.sent[-3:], [control.RAIL_OFF, control.FAULT_STATUS, control.DEBUG_OFF])
        self.assertFalse(link.pending_frames)
        rows = list(csv.DictReader(io.StringIO(stream.getvalue())))
        self.assertEqual([r["state"] for r in rows], ["1", "0"])
        self.assertEqual(rows[0]["rail_mA"], "165")
        self.assertEqual(rows[0]["requested_speed"], "3")
        self.assertEqual(rows[1]["rail_mA"], "")
        self.assertEqual(rows[1]["high_count"], "0")

    def test_debug_only_does_not_replace_missing_reply(self):
        port = FakePort(drop_car_replies=1)
        stream = io.StringIO()
        link = control.Link(port, control.DebugLog(stream, 1))
        port.pending.extend(control.encode_frame((0xFFF2, 0xFF, 0x1001, 0xFFFF)))
        with contextlib.redirect_stdout(io.StringIO()), patch.object(control, "REPLY_TIMEOUT", 0.02):
            with self.assertRaises(TimeoutError):
                link.exchange(0xA010, "Auto 1", {control.CHANGED})
        self.assertFalse(link.responsive)
        self.assertEqual(next(csv.DictReader(io.StringIO(stream.getvalue())))["fault"], "1")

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
            control.run(control.Link(port), 1, 0.02, 0.03, 0.09, False, speed_interval=0)
        self.assertEqual(port.frames[:3], [(control.FAULT_STATUS, control.KEEPALIVE),
                                           (control.RAIL_STATUS,), (control.RAIL_ON,)])
        for car in range(6):
            self.assertEqual(port.frames[3 + 2 * car:5 + 2 * car],
                             [(control.FAULT_STATUS, control.KEEPALIVE), (0xA010 | (car << 8),)])
        self.assertEqual(port.sent[-2:], [control.RAIL_OFF, control.FAULT_STATUS])
        self.assertGreater(port.sent.count(control.KEEPALIVE), 1)
        for car in range(6):
            self.assertEqual(port.sent.count(0xA010 | (car << 8)), 1)
        self.assertFalse(port.rail_on)

    def test_periodic_speed_batch_and_status(self):
        port = FakePort()
        commands = tuple(0xA010 | (car << 8) for car in range(6))
        with patch.object(control, "time") as clock, contextlib.redirect_stdout(io.StringIO()):
            now = 0.0

            def advance(seconds):
                nonlocal now
                now += seconds

            clock.monotonic.side_effect = lambda: now
            clock.sleep.side_effect = advance
            control.run(control.Link(port), 1, 0.25, 0.5, 0.85, False)
        self.assertEqual(port.frames.count(commands), 3)
        self.assertEqual(port.sent.count(control.RAIL_STATUS), 2)
        for i, frame in enumerate(port.frames):
            if frame == commands:
                self.assertEqual(port.frames[i - 1], (control.FAULT_STATUS, control.KEEPALIVE))
        self.assertEqual(port.sent[-2:], [control.RAIL_OFF, control.FAULT_STATUS])
        self.assertFalse(port.rail_on)

    def test_periodic_speed_rejection_stops_without_restart(self):
        port = FakePort()
        original = port.handle

        def reject_car_four(word):
            if word == 0xA310 and word in port.sent:
                port.fault_on_car = True
            return original(word)

        port.handle = reject_car_four
        with contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaisesRegex(RuntimeError, "0xA310.*0x3003"):
                control.run(control.Link(port), 1, 0.25, 2.0, 0.2, True, speed_interval=0.05)
        self.assertEqual(port.sent.count(control.RAIL_ON), 1)
        self.assertNotIn(control.RESET_FAULT, port.sent)
        self.assertEqual(port.sent[-2:], [control.RAIL_OFF, control.FAULT_STATUS])
        self.assertEqual(self.errors.getvalue().count("0x3003"), 3)
        self.assertIn("0x4102", self.errors.getvalue())

    def test_speed_batch_requires_all_six_confirmations(self):
        port = FakePort()
        port.rail_on = True
        port.pending.extend(control.encode_frame(control.CHANGED))
        commands = tuple(0xA000 | (car << 8) for car in range(6))
        link = control.Link(port)
        with contextlib.redirect_stdout(io.StringIO()):
            reply = link.exchange_words(commands, "Speed 0", {control.CHANGED})
        self.assertEqual(reply, (control.CHANGED,) * 6)
        self.assertFalse(link.pending_frames)

    def test_missing_speed_batch_reply_stops_transmission(self):
        port = FakePort(drop_car_replies=1)
        port.rail_on = True
        link = control.Link(port)
        commands = tuple(0xA010 | (car << 8) for car in range(6))
        with contextlib.redirect_stdout(io.StringIO()), patch.object(control, "REPLY_TIMEOUT", 0.02):
            with self.assertRaisesRegex(TimeoutError, "keine Bytes"):
                link.exchange_words(commands, "Speed 1", {control.CHANGED})
            with self.assertRaises(RuntimeError):
                link.exchange(control.KEEPALIVE, "Keepalive", {control.ACK})
        self.assertEqual(port.frames, [commands])

    def test_fault_requires_explicit_reset(self):
        port = FakePort(fault=0x4102)
        with contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaisesRegex(RuntimeError, "--reset-fault"):
                control.run(control.Link(port), 1, 0.25, 2.0, 0.01, False)
        self.assertEqual(port.sent, [control.FAULT_STATUS, control.KEEPALIVE,
                                     control.RAIL_STATUS, control.FAULT_STATUS])

    def test_car_error_reply_stops_sequence(self):
        port = FakePort(fault_on_car=True)
        with contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaisesRegex(RuntimeError, "0x3003"):
                control.run(control.Link(port), 1, 0.25, 2.0, 0.01, False)
        self.assertEqual(port.sent[-2:], [control.RAIL_OFF, control.FAULT_STATUS])
        self.assertIn("0x3003", self.errors.getvalue())
        self.assertIn("0x4102", self.errors.getvalue())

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
