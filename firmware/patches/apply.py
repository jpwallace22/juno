"""Before a build: fixes the Bluetooth library (README.md here). Stops the build if the library has changed under it."""

import subprocess
from pathlib import Path

Import("env")  # noqa: F821 (PlatformIO)

HERE = Path(env.subst("$PROJECT_DIR")).parent / "firmware" / "patches"  # noqa: F821
LIB = Path(env.subst("$PROJECT_LIBDEPS_DIR")) / env.subst("$PIOENV") / "NimBLE-Arduino"  # noqa: F821
PATCH = HERE / "nimble-connection-tables.patch"


def fits(*how):
    cmd = ["patch", "-p1", "-f", "-s", "--dry-run", *how, "-i", str(PATCH)]
    return subprocess.run(cmd, cwd=LIB, capture_output=True).returncode == 0


if not fits("-R"):  # -R fits: already applied
    if fits():
        subprocess.run(["patch", "-p1", "-f", "-s", "-i", str(PATCH)], cwd=LIB, check=True)
        print("NimBLE: connection tables fixed")
    else:
        source = (LIB / "src/nimble/nimble/host/src/ble_gap.c").read_text()
        fixed = "slave_conn[" not in source and "g_max_tx_time[" not in source
        print(
            "NimBLE: this version has the fix itself. Delete firmware/patches and the extra_scripts lines that use it."
            if fixed
            else "NimBLE: this version still has the bug and the patch doesn't fit it. See firmware/patches/README.md."
        )
        env.Exit(1)  # noqa: F821
