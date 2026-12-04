"""Read legacy FishEdit exports and feed UTF-8 input to the Lua event converter."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

script = Path(__file__).resolve().parents[1] / "script"
with TemporaryDirectory() as temp:
    inputs = []
    for name in ("kdefout.txt", "talk.txt"):
        raw = (script / name).read_bytes()
        try:
            text = raw.decode("utf-8-sig")
        except UnicodeDecodeError:
            text = raw.decode("gbk")
        path = Path(temp) / name
        path.write_bytes(text.encode("utf-8"))
        inputs.append(path)
    subprocess.run(["lua5.1", "convertkdef2.lua", *inputs], cwd=script, check=True)
