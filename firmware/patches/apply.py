"""Before a build: patches two libraries (README.md here). Stops the build if one has changed under its patch."""

import subprocess
from pathlib import Path

Import("env")  # noqa: F821 (PlatformIO)

HERE = Path(env.subst("$PROJECT_DIR")).parent / "firmware" / "patches"  # noqa: F821
LIBS = Path(env.subst("$PROJECT_LIBDEPS_DIR")) / env.subst("$PIOENV")  # noqa: F821
USED = " ".join(env.GetProjectOption("lib_deps"))  # noqa: F821

PATCHES = {
    "NimBLE-Arduino": "nimble-connection-tables.patch",
    "WebSockets": "websockets-handshake-limit.patch",  # the hub only
}


def patch(lib, file, *how):
    cmd = ["patch", "-p1", "-f", "-s", *how, "-i", str(HERE / file)]
    return subprocess.run(cmd, cwd=LIBS / lib, capture_output=True).returncode == 0


for lib, file in PATCHES.items():
    if f"/{lib}@" not in USED:
        continue
    if not (HERE / file).stat().st_size:  # an empty patch always "fits"
        print(f"{file} is empty")
        env.Exit(1)  # noqa: F821
    if patch(lib, file, "--dry-run", "-R"):  # -R fits: already applied
        continue
    if not patch(lib, file, "--dry-run") or not patch(lib, file):
        print(f"{lib}: {file} doesn't fit this version. See firmware/patches/README.md.")
        env.Exit(1)  # noqa: F821
    print(f"{lib}: patched ({file})")
