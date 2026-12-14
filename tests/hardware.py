"""Run against a USB-connected SleepAware and a debug iPhone build, on macOS.
Close other serial monitors and stop the local bridge before starting.
"""
import argparse
import pathlib
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))
from sleepaware_usb import UsbDevice, export_csv

APP = "com.sametkarli.SleepAware"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("iphone")
    parser.add_argument("port")
    args = parser.parse_args()
    device = UsbDevice()
    threading.Thread(target=device.read_port, args=(args.port,), daemon=True).start()
    time.sleep(1)

    def query(command):
        code, data = device.request(command)
        if code != 200:
            raise RuntimeError(f"{command} returned {code}")
        return data

    def phone(*command):
        subprocess.run(["xcrun", "devicectl", "device", *command[:2], "--device", args.iphone,
                        "--timeout", "12", *command[2:]], check=True, stdout=subprocess.DEVNULL)

    print("Initial memory", query("MEMORY"))
    before = export_csv(device).splitlines()
    assert len(before) > 1 and query("STATUS")["wifiBagli"]
    phone("process", "launch", "--terminate-existing", APP, "--", "-check-links")
    dropped = False
    previous = ""
    with tempfile.TemporaryDirectory() as temp:
        for i in range(100):
            time.sleep(1)
            dest = pathlib.Path(temp)/str(i)
            try:
                phone("copy", "from", "--domain-type", "appDataContainer", "--domain-identifier", APP,
                      "--source", "Documents/hardware-check.txt", "--destination", str(dest))
            except subprocess.CalledProcessError:
                if i < 3:
                    continue
                raise
            stage = dest.read_text().strip()
            if stage != previous:
                print(stage, flush=True)
                previous = stage
            if stage == "drop-wifi-now" and not dropped:
                query("TEST-WIFI-DROP")
                dropped = True
                time.sleep(1)
                assert not query("STATUS")["wifiBagli"]
                assert export_csv(device).splitlines()[:len(before)] == before
                assert not query("STATUS")["wifiBagli"]
                print("USB export while station offline OK", flush=True)
            if stage == "passed" and dropped:
                assert query("STATUS")["wifiBagli"]
                print("Final memory", query("MEMORY"))
                return
            if stage.startswith("timeout-") or stage.endswith(("-failed", "-lost", "-changed")):
                raise RuntimeError(stage)
    raise TimeoutError("Hardware run did not finish")


if __name__ == "__main__":
    main()
