"""A new PipeWire daemon with no sound-card modules or session manager per test."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

def run(command):
    with tempfile.TemporaryDirectory(prefix="pw-") as folder:
        root = Path(folder)
        remote = "omarec-test-pw"
        env = {
            "PATH": os.environ["PATH"],
            "LANG": "C.UTF-8",
            "HOME": folder,
            "TMPDIR": folder,
            "XDG_RUNTIME_DIR": folder,
            "XDG_CONFIG_HOME": folder,
            "PIPEWIRE_RUNTIME_DIR": folder,
            "PIPEWIRE_REMOTE": remote,
            "DBUS_SESSION_BUS_ADDRESS": f"unix:path={root}/no-dbus",
            "PULSE_SERVER": f"unix:{root}/no-pulse",
            "QT_QPA_PLATFORM": "offscreen",
            "QT_QUICK_BACKEND": "software",
            "QT_FORCE_STDERR_LOGGING": "1",
        }
        # Give pw-play a DSP port without relying on a session manager.
        conf = root / "pipewire" / "client.conf.d"
        conf.mkdir(parents=True)
        (conf / "80-test.conf").write_text("stream.properties = { adapter.auto-port-config = { mode = dsp } }\n")
        config = Path(__file__).resolve().with_name("isolated.conf")
        with subprocess.Popen(["pipewire", "-c", config], env=env) as daemon:
            try:
                for _ in range(150):
                    if daemon.poll() is not None:
                        raise RuntimeError("Isolated PipeWire daemon exited")
                    if (root / remote).is_socket():
                        break
                    time.sleep(.02)
                else:
                    raise RuntimeError("Isolated PipeWire socket did not appear")
                return subprocess.run(command, env=env, timeout=50).returncode
            finally:
                daemon.terminate()
                daemon.wait(timeout=5)

if __name__ == "__main__":
    sys.exit(run(sys.argv[1:]))
