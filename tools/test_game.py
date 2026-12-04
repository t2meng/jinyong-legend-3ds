"""Check source/runtime text, optionally followed by an Azahar save/load round trip."""
import argparse
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import time

import build_clzr
from run_clzr_test import emulator_paths
from stage_romfs import stage

ROOT = build_clzr.ROOT


def check_text(source, rom, files):
    for path in files:
        text = (source / path).read_text(encoding="utf-8")
        packaged = (rom / "script" / path).read_text(encoding="gbk")
        if packaged != text:
            raise ValueError(f"源码和打包后的中文不一致：{source / path}")
    dialogue = rom / "script/oldtalk.grp"
    offset = 0
    offsets = bytearray()
    with dialogue.open("rb") as lines:
        for line in lines:
            offset += len(line)
            offsets.extend(struct.pack("<I", offset))
    if offsets != dialogue.with_suffix(".idx").read_bytes():
        raise ValueError(f"对白偏移表错误：{dialogue}")
    if "新的场景事件函数实例" not in (source / "jymodify.lua").read_text(encoding="utf-8"):
        raise ValueError(f"中文注释回归：{source / 'jymodify.lua'}")


def encoding_test(work):
    for source, rom in [(ROOT / "script", work / "original"), (build_clzr.MOD / "script", work / "clzr")]:
        for path in source.rglob("*.lua"):
            path.read_bytes().decode("utf-8")
        if source == ROOT / "script":
            stage(rom)
            scripts = ["jyconst.lua", "jymodify.lua", "jymain.lua", "oldtalk.grp"]
            scripts.extend(p.relative_to(source) for p in (source / "newevent").glob("*.lua"))
        else:
            build_clzr.scripts(rom)
            scripts = ["jyconst.lua", "jymodify.lua", "oldtalk.grp"]
            if (rom / "script/jymain.lua").read_bytes() != (work / "original/script/jymain.lua").read_bytes():
                raise ValueError("两个版本的共用主脚本打包结果不同")
        scripts.extend(p.relative_to(source) for p in (source / "oldevent").glob("*.lua"))
        check_text(source, rom, scripts)
    print("通过：两版 Lua 源码、运行时中文和对白索引", flush=True)


def tool(name):
    local = ROOT / "build/test-tools" / (name + ".exe" if os.name == "nt" else name)
    return os.getenv(name.upper()) or shutil.which(name) or str(local)


def boot(work, executable, core, marker):
    saves = work / "saves"
    cmd = [executable, "-v", "--appendconfig", str(work / "retroarch.cfg"),
           "-L", core, str(work / "probe.cxi")]
    with (work / (marker + ".log")).open("wb") as log, subprocess.Popen(cmd, stdout=log, stderr=log) as proc:
        try:
            deadline = time.monotonic() + 180
            while time.monotonic() < deadline:
                result = next(saves.glob(f"**/00198600/data/00000001/{marker}"), None)
                if result and result.stat().st_size:
                    time.sleep(1)
                    return result.parent
                if proc.poll() is not None or any(saves.rglob("crash.log")):
                    raise RuntimeError(f"模拟器异常退出：{work}")
                time.sleep(0.5)
            raise TimeoutError(f"等待 {marker} 超时：{work}")
        finally:
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    proc.kill()


def emulator_test(work, expected):
    executable, core = emulator_paths()
    rom = work / "romfs"
    with (work / "extract.log").open("wb") as log:
        subprocess.run([tool("ctrtool"), "--romfsdir=" + str(rom), "--exefsdir=" + str(work / "exefs"),
                        str(ROOT / "canglong-zhuri-3ds.cia")], stdout=log, check=True)
    for file in expected.rglob("*"):
        if file.is_file() and file.read_bytes() != (rom / file.relative_to(expected)).read_bytes():
            raise ValueError("CIA 和当前源码不一致，请先运行 make clzr-cia")
    with (rom / "script/jymain.lua").open("ab") as out:
        out.write(b"\n" + (ROOT / "tests/title_roundtrip.lua").read_text(encoding="utf8").encode("gbk"))
    rsf = (ROOT / "meta/jy.rsf").read_text().replace("0x1985", "0x1986").replace("build/romfs", rom.as_posix())
    (work / "test.rsf").write_text(rsf)
    subprocess.run([tool("makerom"), "-f", "cxi", "-o", str(work / "probe.cxi"), "-elf",
                    str(ROOT / "build/clzr/engine.elf"), "-rsf", str(work / "test.rsf"),
                    "-icon", str(work / "exefs/icon.bin"), "-banner", str(work / "exefs/banner.bin"),
                    "-target", "t"], check=True)
    saves = work / "saves"
    saves.mkdir()
    (work / "retroarch.cfg").write_text(f'savefile_directory = "{saves.as_posix()}"\n'
                                        'config_save_on_exit = "false"\nvideo_driver = "vulkan"\n'
                                        'pause_nonactive = "false"\n', encoding="utf8")
    boot(work, executable, core, "saved.ok")
    slot = boot(work, executable, core, "after.txt")
    before = (slot / "before.txt").read_bytes()
    if before != (slot / "after.txt").read_bytes():
        raise ValueError(f"标题读档改变了人物属性或武功，请对比 {slot} 的 before.txt 和 after.txt")
    words = before.splitlines()[0].decode("ascii")
    record = b"".join(struct.pack("<H", int(words[i:i+4], 16)) for i in range(0, len(words), 4))
    offset, = struct.unpack_from("<I", (rom / "data/r1.idx").read_bytes())
    if len(record) != 182 or record != (slot / "r1.grp").read_bytes()[offset:offset+182]:
        raise ValueError(f"存档人物记录与保存前不一致：{slot}")
    print("通过：新开档、第一槽保存、重启后标题读档，182 字节人物记录和前六格武功一致")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--emulator", action="store_true", help="同时运行 Azahar 标题读档测试")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        temp = Path(directory)
        encoding_test(temp)
        if args.emulator:
            base = ROOT / "build/clzr"
            base.mkdir(parents=True, exist_ok=True)
            work = Path(tempfile.mkdtemp(dir=base, prefix="regression-"))
            print("测试目录：", work, flush=True)
            emulator_test(work, temp / "clzr")
            shutil.rmtree(work)
