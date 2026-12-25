"""Puts a built firmware on the fan's board: over the van Wi-Fi, or FAN_SERIAL=1 over the serial adapter.

One build for both. The update password comes from the hub's gitignored secrets.h and is never printed.
"""

import glob
import os
import re
import runpy
import subprocess
import sys

firmware, core = sys.argv[1:3]  # core: where its tools are (core_dir in platformio.ini)
build = os.path.dirname(firmware)
arduino = core + "/packages/framework-arduinoespressif32/tools"

if os.environ.get("FAN_SERIAL"):
    ports = glob.glob("/dev/cu.usbserial*")
    if len(ports) != 1:
        sys.exit("expected one serial adapter, found: %s" % (ports or "none"))
    sys.exit(
        subprocess.call(
            [
                core + "/penv/bin/esptool",
                "--chip",
                "esp32c3",
                "--port",
                ports[0],
                "--baud",
                "115200",
                # the adapter has no reset line: hold CALIBRATE while powering up
                "--before",
                "no-reset",
                "--after",
                "watchdog-reset",
                "write-flash",
                "0x0",
                build + "/bootloader.bin",
                "0x8000",
                build + "/partitions.bin",
                "0xe000",
                arduino + "/partitions/boot_app0.bin",
                "0x10000",
                firmware,
            ]
        )
    )

here = os.path.dirname(os.path.abspath(__file__))
secrets = open(here + "/../firmware/include/secrets.h").read()
password = re.search(r'^\s*#define\s+OTA_PASSWORD\s+"([^"]+)"', secrets, re.M)
if not password:
    sys.exit("OTA_PASSWORD is missing from firmware/include/secrets.h")
sys.argv = [
    "espota.py",
    "-i",
    os.environ.get("FAN_ADDRESS", "junofan.local"),
    "-p",
    "3232",
    "--auth=" + password.group(1),
    "-f",
    firmware,
]
runpy.run_path(arduino + "/espota.py", run_name="__main__")
