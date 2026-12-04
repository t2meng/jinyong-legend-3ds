"""Launch RetroArch and retain Azahar's first native exception on the virtual SD."""
from pathlib import Path
import subprocess
import sys

build = Path(__file__).resolve().parents[1] / "build"
sd = build / "cia-test/saves/Azahar/Azahar/sdmc"
command = ["/Applications/RetroArch.app/Contents/MacOS/RetroArch", "-v",
           "--appendconfig", str(build / "cia-test/retroarch.cfg"),
           "-L", str(build / "mac-test/azahar_libretro.dylib"),
           str(build / "cia-test/jinyong.cxi")]
report = None
captured = False
with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as emulator:
    try:
        for line in emulator.stdout:
            if report and line.startswith(b"["):
                report.close()
                report = None
            if not captured and b"exception_handler.cpp:LogException:" in line:
                directory = sd / "3ds/jinyong-legend/logs"
                directory.mkdir(parents=True, exist_ok=True)
                report = (directory / "emulator-crash.log").open("ab", buffering=0)
                captured = True
            if report:
                report.write(line)
    finally:
        if report:
            report.close()
    sys.exit(emulator.wait())
