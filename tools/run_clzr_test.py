"""Run the current Canglong CIA's executable in RetroArch with a dedicated virtual SD."""
from pathlib import Path
from tempfile import NamedTemporaryFile
import os
import shutil
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
TEST = ROOT / "build/clzr/emulator"


def extract_game(cia):
    # makerom emits a single unencrypted NCCH. CIA sections are aligned to 64 bytes.
    with cia.open("rb") as source:
        header_size, _, _, cert, ticket, tmd, _, size = struct.unpack("<IHHIIIIQ", source.read(32))
        offset = sum((n + 63) & ~63 for n in (header_size, cert, ticket, tmd))
        source.seek(offset + 0x100)
        header = source.read(0x20)
        if (header[:4] != b"NCCH" or header[0x18:] != bytes.fromhex("0086190000000400")
                or size != int.from_bytes(header[4:8], "little") * 512
                or offset + size > cia.stat().st_size):
            raise ValueError(f"不是完整的苍龙逐日 3DS 安装包：{cia}")
        source.seek(offset)
        game = TEST / "canglong-zhuri.cxi"
        with NamedTemporaryFile(dir=TEST, delete=False) as output:
            temp = Path(output.name)
            try:
                remaining = size
                while remaining:
                    chunk = source.read(min(remaining, 1024 * 1024))
                    if not chunk:
                        raise EOFError("CIA 文件不完整")
                    output.write(chunk)
                    remaining -= len(chunk)
            except BaseException:
                output.close()
                temp.unlink()
                raise
        temp.replace(game)
        return game


def emulator_paths():
    if os.name == "nt":
        executable = (os.getenv("RETROARCH") or shutil.which("retroarch.exe")
                      or Path(os.environ["APPDATA"]) / "RetroArch/retroarch.exe")
        default_core = Path(executable).parent / "cores/azahar_libretro.dll"
    else:
        executable = os.getenv("RETROARCH", "/Applications/RetroArch.app/Contents/MacOS/RetroArch")
        default_core = ROOT / "build/mac-test/azahar_libretro.dylib"
    core = Path(os.getenv("AZAHAR_CORE", default_core))
    if not Path(executable).is_file() or not core.is_file():
        raise FileNotFoundError("请通过 RETROARCH 和 AZAHAR_CORE 指定 RetroArch 程序和 Azahar 核心的完整路径。")
    return str(executable), str(core)


def main():
    executable, core = emulator_paths()
    saves = TEST / "saves"
    saves.mkdir(parents=True, exist_ok=True)
    config = TEST / "retroarch.cfg"
    config.write_text(f'savefile_directory = "{saves.as_posix()}"\n'
                      'config_save_on_exit = "false"\nvideo_driver = "vulkan"\n'
                      'video_fullscreen = "false"\npause_nonactive = "false"\n', encoding="utf8")
    game = extract_game(ROOT / "canglong-zhuri-3ds.cia")
    return subprocess.call([str(executable), "--appendconfig", str(config), "-L", str(core),
                            *sys.argv[1:], str(game)])


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, EOFError, struct.error) as error:
        sys.exit(str(error))
