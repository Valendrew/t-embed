import importlib.util
import io
from contextlib import redirect_stdout
from pathlib import Path
import sys
import unittest
from unittest.mock import Mock, patch


class Diagnostics(unittest.TestCase):
    def setUp(self):
        spec = importlib.util.spec_from_file_location(
            "board_serial", Path(__file__).resolve().parents[1] / "tools/board_serial.py")
        bridge = importlib.util.module_from_spec(spec)
        with patch.dict(sys.modules, {"serial": Mock()}):
            spec.loader.exec_module(bridge)
        self.bridge = bridge

    def test_queue_check(self):
        port = Mock()
        port.readline.side_effect = [b"REMOTE Active", b"CHECK 6 10", b"CHECK 6 10"]
        with redirect_stdout(io.StringIO()):
            self.bridge.queue_check(port)
        self.assertEqual([c.args[0] for c in port.write.call_args_list],
                         [b"\nQUEUE-FRESH\n", b"\nQUEUE\n"])

    def test_queue_failure_stops_comparison(self):
        port = Mock()
        port.readline.return_value = b"CHECK 6 Queue request timed out"
        with self.assertRaisesRegex(SystemExit, "Queue read failed"):
            self.bridge.queue_check(port)
        port.write.assert_called_once_with(b"\nQUEUE-FRESH\n")

    def test_memory_check(self):
        port = Mock()
        port.readline.side_effect = [b"REMOTE private-example", b"MEMORY private-example", b"MEMORY 9 8 7 6 5 4 3",
                                     b"RELAY 200 9 8 7 9"]
        with redirect_stdout(io.StringIO()) as out:
            self.bridge.memory(port)
        self.assertIn("Relay status: 200", out.getvalue())
        self.assertNotIn("private-example", out.getvalue())
        port.readline.side_effect = [b"MEMORY 9 8 7 6 5 4 3", b"RELAY -28674 9 8 7 9"]
        with redirect_stdout(io.StringIO()), self.assertRaisesRegex(SystemExit, "Relay request failed"):
            self.bridge.memory(port)

    def test_sleep_report(self):
        port = Mock()
        port.readline.side_effect = [
            b"REMOTE private-example", b"SLEEP light private-example",
            b"SLEEP light 3 20000 19000 200 190 8 1 1 1 16 80 3900 79 3890",
            b"SLEEP deep 2 1 600 3 8 113 1 79 3890 78 3880",
            b"SLEEP lock pcnt_0_0        APB_FREQ_MAX    0      1         1              500             5  %",
            b"SLEEP lock SLEEP     80 M         19000       95 %",
            b"SLEEP lock private-example!", b"SLEEP END"]
        with redirect_stdout(io.StringIO()) as out:
            self.bridge.sleep_report(port)
        text = out.getvalue()
        self.assertIn("asleep 19.0 of 20.0 s (95.0%), ended by dial or button", text)
        self.assertIn("Deep sleeps: 2, ended unexpectedly: 1", text)
        self.assertIn("Can wake it: dial press, dial turn, button. Woke it: dial press", text)
        self.assertIn("pcnt_0_0", text)
        self.assertIn("80 M", text)
        self.assertNotIn("private-example", text)
        port.write.assert_called_once_with(b"\nSLEEP\n")

    def test_log_reader(self):
        port = Mock()
        port.readline.side_effect = [
            b"REMOTE Idle\n", b"LOG malformed\n", b"LOG 123 wifi-down 201 0 456\n",
            b"LOG 567 devices -1 5500 789\n", b"LOG END\n"]
        output = io.StringIO()
        with redirect_stdout(output):
            self.bridge.logs(port)
        port.write.assert_called_once_with(b"\nLOG\n")
        self.assertEqual(output.getvalue().splitlines()[1:],
                         ["123 wifi-down 201 0 456", "567 devices -1 5500 789"])

    def test_full_log_with_backpressure(self):
        port = Mock()
        clock = [0.0]
        lines = iter([f"LOG {i} poll 200 50 4000".encode() for i in range(768)] + [b"LOG END"])

        def read():
            clock[0] += 0.05  # Complete export takes over 38 seconds.
            return next(lines)

        port.readline.side_effect = read
        with patch.object(self.bridge.time, "monotonic", lambda: clock[0]), redirect_stdout(io.StringIO()) as out:
            self.bridge.logs(port)
        self.assertEqual(len(out.getvalue().splitlines()), 769)

    def test_stalled_and_endless_log(self):
        for progress, limit in [(False, 5), (True, 90)]:
            port = Mock()
            clock = [0]

            def read():
                clock[0] += 1
                return b"LOG 1 poll 200 50 4000" if progress or clock[0] == 1 else b""

            port.readline.side_effect = read
            with patch.object(self.bridge.time, "monotonic", lambda: clock[0]), redirect_stdout(io.StringIO()):
                with self.assertRaisesRegex(SystemExit, "Incomplete USB log"):
                    self.bridge.logs(port)
            self.assertLessEqual(clock[0], limit+1)

    def test_wifi_handshake(self):
        packet = b'{"ssid":"demo","key":"private-example"}\n'
        for reply in [b"WIFI SAVED", b"WIFI JOIN FAILED", b"WIFI SAVE FAILED", b"WIFI NO SETUP"]:
            port = Mock()
            port.readline.side_effect = ([reply] if reply == b"WIFI NO SETUP" else
                                         [b"WIFI READY", b"REMOTE private-example", reply])
            with redirect_stdout(io.StringIO()) as out:
                if reply == b"WIFI SAVED":
                    self.bridge.wifi(port, packet)
                else:
                    with self.assertRaises(SystemExit) as error:
                        self.bridge.wifi(port, packet)
                    self.assertNotIn("private-example", str(error.exception))
            self.assertNotIn("private-example", out.getvalue())
            expected = [b"\nWIFI?\n"]
            if reply != b"WIFI NO SETUP":
                expected.append(b"WIFI " + packet)
            self.assertEqual([call.args[0] for call in port.write.call_args_list], expected)

    def test_status_rejects_arbitrary_serial_text(self):
        port = Mock()
        port.readline.return_value = b"REMOTE private-example"
        with redirect_stdout(io.StringIO()) as out, self.assertRaises(SystemExit) as error:
            self.bridge.run(port, b"")
        self.assertNotIn("private-example", out.getvalue() + str(error.exception))

    def test_agents_handshake(self):
        port = Mock()
        port.readline.side_effect = [b"AGENTS READY", b"AGENTS OK", b"AGENTS ONLINE private-example",
                                     b"AGENTS ONLINE 3"]
        with redirect_stdout(io.StringIO()) as out:
            self.bridge.agents(port, b"private-example\n")
        self.assertIn("Sessions: 3", out.getvalue())
        self.assertNotIn("private-example", out.getvalue())
        port.write.assert_called_with(b"AGENTS private-example\n")
        port.readline.side_effect = [b"AGENTS READY", b"AGENTS OK"]
        self.bridge.agents(port, b"CLEAR\n")
