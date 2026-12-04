"""Stage the runtime files and build the dialogue offset table for makerom."""
from pathlib import Path
import shutil
import struct

root = Path(__file__).resolve().parents[1]


def stage(dest):
    dest.mkdir(parents=True, exist_ok=True)
    files = [root / name for name in (
        "config.lua", "hzmb.dat", "font/simsun.ttf",
        "pic/title.png", "pic/dead.png", "pic/end.png",
        "script/jyconst.lua", "script/jymain.lua", "script/jymodify.lua", "script/oldtalk.grp",
    )]
    save_files = {f"{kind}{slot}.grp" for kind in "rsd" for slot in range(1, 4)}
    for directory, pattern in (("data", "*"), ("sound", "*.wav"),
                               ("script/oldevent", "*.lua"), ("script/newevent", "*.lua")):
        files.extend(p for p in (root / directory).glob(pattern)
                     if p.is_file() and not p.name.startswith(".") and p.name != "allsinbk.grp"
                     and p.name not in save_files)
    expected = {p.relative_to(root) for p in files}
    expected.add(Path("script/oldtalk.idx"))
    for old in dest.rglob("*"):
        if old.is_file() and old.relative_to(dest) not in expected:
            old.unlink()
    for source in files:
        target = dest / source.relative_to(root)
        target.parent.mkdir(parents=True, exist_ok=True)
        if (root / "script") in source.parents:
            # Game text and Lua string keys use GBK in the 3DS runtime.
            target.write_bytes(source.read_bytes().decode("utf-8").encode("gbk"))
        else:
            shutil.copyfile(source, target)
    with (dest / "script/oldtalk.grp").open("rb") as dialogue, (dest / "script/oldtalk.idx").open("wb") as index:
        offset = 0
        for line in dialogue:
            offset += len(line)
            index.write(struct.pack("<I", offset))


if __name__ == "__main__":
    stage(root / "build/romfs")
