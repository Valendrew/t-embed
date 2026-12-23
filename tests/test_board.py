import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import board
import spotify_auth


class Setup(unittest.TestCase):
    def test_pins(self):
        default = board.favorites(None)
        self.assertEqual(default, [])
        link = "https://open.spotify.com/playlist/0123456789abcdefghijAB?si=test"
        self.assertEqual(board.favorites([("Quiet Keys", link)])[0]["uri"], "spotify:playlist:0123456789abcdefghijAB")
        for bad in ("spotify:track:0123456789abcdefghijAB", "https://example.com/"):
            with self.assertRaises(board.CheckError):
                board.favorites([("bad", bad)])

    def test_isolated_staging(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            staging = root / "board.json"
            response = {"scope": board.BOARD_SCOPES, "refresh_token": "demo", "access_token": "tmp"}
            with patch("builtins.input", return_value="test"), patch.object(board, "STAGED", staging), \
                 patch.object(spotify_auth, "STATE", root), patch.object(board, "authorize", return_value=response), \
                 patch.object(board, "send", return_value=(200, {"items": []}, {})) as send, \
                 patch("builtins.print"):
                board.board_login()
                self.assertEqual(staging.stat().st_mode & 0o777, 0o600)
                self.assertEqual(set(json.loads(staging.read_text())), {"authorized", "client", "refresh"})
                self.assertEqual([c.args[0].get_method()
                                  for c in send.call_args_list], ["GET"] * 3)
                with patch.object(board.subprocess, "check_output",
                                  side_effect=["id:802-11-wireless", "demo", "dummy"]):
                    packet = json.loads(board.credentials())
                    self.assertNotIn("access_token", packet)
                    self.assertEqual(packet["refresh"], "demo")
