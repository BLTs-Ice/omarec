"""Exercise headless commands via an isolated daemon and temporary HOME."""
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import time
import unittest

EXE, SOURCE = map(Path, sys.argv[1:3])
ROOT = Path.home()


def cli(*args, success=True):
    result = subprocess.run([EXE, *args, "--json"], text=True, capture_output=True, timeout=10)
    if success:
        if result.returncode or result.stderr:
            raise AssertionError(f"{args} unexpectedly failed\n{result.stderr}")
        return json.loads(result.stdout)
    if result.returncode != 1 or result.stdout:
        raise AssertionError(f"{args} should have failed with exit status 1\n{result}")
    return json.loads(result.stderr)["error"]


class CommandTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        remote = os.environ.get("PIPEWIRE_REMOTE")
        if remote != "omarec-test-pw" or os.environ.get("PIPEWIRE_RUNTIME_DIR") != str(ROOT):
            raise RuntimeError("Run with tests/isolated.py")
        if not (ROOT / remote).is_socket() or ROOT.name[:3] != "pw-":
            raise RuntimeError("Missing private PipeWire socket")

    def test_help_and_agent_guide(self):
        self.assertIn("sample", cli("--help")["usage"])
        self.assertIn("version", cli("--version"))
        path = Path(cli("skill", "install")["path"])
        self.assertTrue(path.is_relative_to(ROOT))
        self.assertIn("omarec inspect", path.read_text())
        self.assertTrue(cli("skill", "install", success=False))

    def test_bad_options(self):
        for args in [
            ("--bad-option",), ("sources", "--seconds", "3"),
            ("record", "--seconds", "3", "--output", ROOT),
            ("record", "--inputs", "all", "--seconds", "0", "--output", ROOT),
            ("sample", "--output", ROOT, "--seconds", "3", "--seconds", "1"),
            ("sample", "--output", ROOT, "--json"), ("inspect", ROOT / "missing"),
        ]:
            self.assertTrue(cli(*args, success=False))

    def test_export(self):
        response = cli("sample", "--seconds", "2", "--output", ROOT / "samples")
        path = Path(response["path"])
        self.assertEqual(cli("inspect", path), response)
        self.assertEqual(response["frames"], 96000)
        data = {p: p.read_bytes() for p in path.iterdir()}
        self.assertEqual(len(data), 4)
        destination = ROOT / "playback test.flac"
        report = cli("export", path, "--output", destination, "--denoise")
        self.assertEqual(report["storage"], "PCM_24")
        self.assertEqual(report["frames"], response["frames"])
        self.assertEqual(len(report["delays"]), 3)
        self.assertEqual(destination.read_bytes()[:4], b"fLaC")
        self.assertTrue(cli("export", path, "--output", destination, success=False))
        self.assertTrue(cli("export", path, "--output", path / "front.wav", success=False))
        self.assertTrue(cli("export", path, "--output", ROOT / "bad.ogg", success=False))
        self.assertTrue(cli("export", path, "--output", ROOT / "bad.wav", "--track", "all",
                            "--denoise", success=False))
        self.assertFalse((ROOT / "bad.wav").exists())
        for source, contents in data.items():
            self.assertEqual(source.read_bytes(), contents)

    def test_virtual_sources_and_recording(self):
        self.assertEqual(cli("sources")["sources"], [])
        with subprocess.Popen([SOURCE]) as mic:
            try:
                for _ in range(20):
                    devices = cli("sources")["sources"]
                    if len(devices) == 4:
                        break
                    time.sleep(.02)
                self.assertEqual([s["key"] for s in devices], ["bottom", "rear", "front", "bottom-right"])
                destination = ROOT / "recordings"
                options = ["--seconds", "1", "--output", destination]
                for inputs in ["front,front", "missing", "rear,mic-9999"]:
                    self.assertTrue(cli("record", "--inputs", inputs, *options, success=False))
                self.assertFalse(destination.exists())
                take = cli("record", "--inputs", "all", *options)
                self.assertEqual(take["frames"], 48000)
                self.assertTrue(take["complete"])
                self.assertEqual([s["channel"] for s in take["channels"]], ["AUX0", "AUX1", "AUX2", "AUX3"])
                # A virtual DSP source cannot prove a physical sample width.
                self.assertTrue(all(s["sourceBits"] is None for s in take["channels"]))
                self.assertEqual(cli("export", take["path"], "--output", ROOT / "all.wav",
                                     "--track", "all")["storage"], "FLOAT")
                self.assertEqual(cli("inspect", take["path"]), take)
                self.assertEqual(len(cli("export", take["path"], "--output", ROOT / "mix.wav")["delays"]), 4)
                right = cli("record", "--inputs", "bottom-right", *options)
                self.assertEqual([s["key"] for s in right["channels"]], ["bottom-right"])
                self.assertEqual(set(p.name for p in Path(right["path"]).glob("*.wav")), {"bottom-right.wav"})
                self.assertEqual(cli("inspect", right["path"]), right)
                single = cli("export", take["path"], "--output", ROOT / "right.wav", "--track", "bottom-right")
                self.assertEqual(single["frames"], take["frames"])
                self.interrupt_recording(ROOT / "partial")
            finally:
                mic.terminate()
                mic.wait(timeout=5)

    def interrupt_recording(self, root):
        args = [EXE, "record", "--inputs", "front", "--seconds", "25", "--output", root, "--json"]
        with subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) as recorder:
            try:
                for _ in range(200):
                    if list(root.glob("*/take.json")) or recorder.poll() is not None:
                        break
                    time.sleep(.02)
                recorder.send_signal(signal.SIGINT)
                out, err = recorder.communicate(timeout=8)
                self.assertEqual(recorder.returncode, 0, err)
                self.assertEqual(err, "")
                take = json.loads(out)
                self.assertTrue(0 < take["frames"] < 25 * 48000)
                self.assertTrue(take["complete"])
                self.assertEqual([s["key"] for s in take["channels"]], ["front"])
                self.assertEqual(cli("inspect", take["path"]), take)
            finally:
                if recorder.poll() is None:
                    recorder.terminate()


if __name__ == "__main__":
    unittest.main(argv=sys.argv[:1], verbosity=2)
