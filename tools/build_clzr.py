"""Package the bundled Canglong resources with the separately compiled 3DS engine."""
from functools import lru_cache
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import shutil
import struct
import subprocess

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / "mods/clzr"
BUILD = ROOT / "build/clzr"
TITLE = "苍龙逐日"


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"Unexpected source layout for {old!r}")
    return text.replace(old, new)


def scripts(rom):
    source = MOD / "script"
    out = rom / "script"
    (out / "oldevent").mkdir(parents=True)
    main = (ROOT / "script/jymain.lua").read_bytes().decode("utf-8")
    (out / "jymain.lua").write_bytes(main.encode("gbk"))
    for file in [source / "jyconst.lua", source / "jymodify.lua", *sorted(source.glob("oldevent/*.lua"))]:
        (out / file.relative_to(source)).write_bytes(file.read_text(encoding="utf8").encode("gbk"))
    dialogue = (source / "oldtalk.grp").read_text(encoding="utf8").encode("gbk")
    (out / "oldtalk.grp").write_bytes(dialogue)
    with (out / "oldtalk.idx").open("wb") as index:
        offset = 0
        for line in (out / "oldtalk.grp").open("rb"):
            offset += len(line)
            index.write(struct.pack("<I", offset))
    config = (ROOT / "config.lua").read_bytes()
    (rom / "config.lua").write_bytes(config + b"\nCONFIG.SkipLegacyImport = true\n")


def world_locations():
    data = MOD / "data/save"
    offsets = struct.unpack("<6I", (data / "ranger.idx").read_bytes())
    scenes = (data / "ranger.grp").read_bytes()[offsets[2]:offsets[3]]
    # Both outside entrances generally describe adjacent tiles of the same doorway.
    # Scene IDs in Lua are row indices, including later rows with reused on-disk IDs.
    locations = []
    for scene, (raw_name, x1, y1, x2, y2) in enumerate(struct.iter_unpack("<2x10s8x4h24x", scenes)):
        for x, y in ((x1, y1), (x2, y2)):
            if 0 < x < 480 and 0 <= y < 480:
                name = raw_name.split(b"\0", 1)[0].decode("cp950")
                locations.append((scene, name, x, y))
                break
    return locations


def label_map(image, locations, size, max_gap=None):
    draw = ImageDraw.Draw(image)
    font = ImageFont.truetype(str(ROOT / "font/simsun.ttf"), size)
    points = [((2*x+1) * image.width // 960, (2*y+1) * image.height // 960)
              for _, _, x, y in locations]
    occupied = [(x-2, y-2, x+2, y+2) for x, y in points]
    labels = []
    for (_, name, _, _), (x, y) in zip(locations, points):
        width = int(draw.textlength(name, font=font)) + 4
        height = size + 4
        # Search immediately around the entrance first, extending the leader in dense areas.
        for gap in range(3, max_gap or image.width, 4):
            candidates = [(x+gap, y-height//2), (x-gap-width, y-height//2),
                          (x-width//2, y-gap-height), (x-width//2, y+gap),
                          (x+gap, y-gap-height), (x-gap-width, y+gap),
                          (x-gap-width, y-gap-height), (x+gap, y+gap)]
            for left, top in candidates:
                right, bottom = left+width, top+height
                if left < 0 or top < 0 or right >= image.width or bottom >= image.height:
                    continue
                if any(left <= r and right >= l and top <= b and bottom >= t for l,t,r,b in occupied):
                    continue
                break
            else:
                continue
            occupied.append((left, top, right, bottom))
            labels.append((name, left, top))
            draw.line((x, y, max(left, min(x, right)), max(top, min(y, bottom))), fill="#fff2c4")
            break
        else:
            if max_gap is None:
                raise ValueError(f"无法放置地图标注：{name}")
    for x, y in points:
        draw.ellipse((x-2, y-2, x+2, y+2), fill="#ffdb75", outline="#382513")
    for name, left, top in labels:
        draw.text((left+2, top+2), name, font=font, anchor="lt", fill="#fff3cc",
                  stroke_width=1, stroke_fill="#2e2119")
    return image


def world_map(pic):
    data = MOD / "data"
    palette = (data / "mmap.col").read_bytes()
    sprites = (data / "mmap.grp").read_bytes()
    offsets = [0] + [n for n, in struct.iter_unpack("<I", (data / "mmap.idx").read_bytes())]

    @lru_cache(None)
    def tile_color(number):
        index = number // 2
        sprite = sprites[offsets[index]:offsets[index + 1]]
        colors = []
        pos = 8
        while pos < len(sprite):
            end = pos + 1 + sprite[pos]
            pos += 1
            while pos + 1 < end:
                count = sprite[pos + 1]
                pos += 2
                colors.extend(sprite[pos:pos + count])
                pos += count
            pos = end
        if not colors:
            return (130, 123, 85)
        return tuple(sum(palette[c * 3 + channel] * 4 for c in colors) // len(colors)
                     for channel in range(3))

    layers = [struct.unpack("<230400h", (data / f"{name}.002").read_bytes())
              for name in ("earth", "surface", "building")]
    image = Image.new("RGB", (480, 480))
    image.putdata([tile_color(max(0, building) or surface or earth)
                   for earth, surface, building in zip(*layers)])
    locations = world_locations()
    detail = image.resize((960, 960), Image.Resampling.NEAREST).convert("RGBA")
    label_map(detail, locations, 16).save(pic / "world.png")
    # The full-map viewport is only 201 x 209 pixels. Use a few landmarks for orientation.
    landmarks = {2, 11, 40, 43, 67, 70, 72, 74, 75}
    # Place text after resampling terrain so the 3DS can blit every level 1:1.
    # In crowded regions keep all entrance dots, favor landmarks and short leaders.
    ordered = sorted(locations, key=lambda place: place[0] not in landmarks)
    for extent in (640, 480, 320):
        level = image.resize((extent, extent), Image.Resampling.LANCZOS)
        label_map(level, ordered, 14, max_gap=20).save(pic / f"world-{extent}.png")
    overview = image.resize((201, 209), Image.Resampling.LANCZOS)
    label_map(overview, [p for p in locations if p[0] in landmarks], 12).save(pic / "overview.png")


def music(sound, work):
    src = MOD / "sound"
    for wav in src.glob("*.wav"):
        shutil.copyfile(wav, sound / wav.name)
    # The common 3DS player formats its filename using music ID + 1.
    for mid in sorted(src.glob("*.mid")):
        raw = work / "music.raw"
        subprocess.run(["fluidsynth", "-ni", "-q", "-r", "22050", "-F", str(raw),
                        "-T", "raw", "-O", "s16", str(src / "mid.sf2"), str(mid)], check=True)
        dest = sound / f"game{int(mid.stem) + 1:02}.wav"
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "s16le", "-ar", "22050",
                        "-ac", "2", "-i", str(raw), "-ac", "1", "-flags", "+bitexact",
                        "-fflags", "+bitexact", str(dest)], check=True)
    for track in ("game01.wav", "game25.wav"):
        shutil.copyfile(ROOT / "sound" / track, sound / track)


def stage(rom, work):
    for name in ("data/fight", "font", "pic", "sound"):
        (rom / name).mkdir(parents=True)
    shutil.copyfile(ROOT / "hzmb.dat", rom / "hzmb.dat")
    shutil.copyfile(ROOT / "font/simsun.ttf", rom / "font/simsun.ttf")
    data = MOD / "data"
    for pattern in ("*.002", "mmap.*", "eft.*", "thing.*", "hdgrp.*", "warfld.*",
                    "war.sta", "sdx", "smp", "wdx", "wmp"):
        for file in data.glob(pattern):
            shutil.copyfile(file, rom / "data" / file.relative_to(data))
    # Only paired sprite banks are loadable. Upstream also ships an empty orphan index.
    for grp in (data / "fight").glob("fight*.grp"):
        for file in (grp, grp.with_suffix(".idx")):
            shutil.copyfile(file, rom / "data/fight" / file.name)
    for file in ("ranger.grp", "ranger.idx", "alldef.grp", "allsin.grp", "r1.idx", "r2.idx", "r3.idx"):
        shutil.copyfile(data / "save" / file, rom / "data" / file)
    for name, picture in (("title", "open"), ("end", "end"), ("dead", "dead")):
        image = Image.open(data / f"{picture}.png").convert("RGB")
        image.thumbnail((400, 240), Image.Resampling.LANCZOS)
        image.save(rom / "pic" / f"{name}.png")
    scripts(rom)
    world_map(rom / "pic")
    music(rom / "sound", work)


def home_icon(path):
    # Keep the platform flags from the original SMDH. Write all 16 language entries.
    icon = bytearray((ROOT / "meta/logo.bin").read_bytes())
    for lang in range(16):
        pos = 8 + lang * 512
        for label, size in ((TITLE, 128), ("金庸群侠传之苍龙逐日", 256), ("SDL / 3DS", 128)):
            icon[pos:pos + size] = label.encode("utf-16le").ljust(size, b"\0")
            pos += size
    pos = 0x2040
    dragon = Image.open(MOD / "data/dragon.png").convert("RGBA")
    for size in (24, 48):
        image = Image.new("RGB", (size, size), (89, 37, 28))
        badge = dragon.resize((size, size), Image.Resampling.NEAREST)
        image.paste(badge, mask=badge.getchannel("A"))
        for y in range(0, size, 8):
            for x in range(0, size, 8):
                for i in range(64):
                    dx = (i & 1) + ((i >> 1) & 2) + ((i >> 2) & 4)
                    dy = ((i >> 1) & 1) + ((i >> 2) & 2) + ((i >> 3) & 4)
                    r, g, b = image.getpixel((x + dx, y + dy))
                    struct.pack_into("<H", icon, pos, (r >> 3) << 11 | (g >> 2) << 5 | b >> 3)
                    pos += 2
    path.write_bytes(icon)


def main():
    with TemporaryDirectory(dir=BUILD) as temp:
        work = Path(temp)
        rom = work / "romfs"
        stage(rom, work)
        home_icon(work / "icon.bin")
        rsf = (ROOT / "meta/jy.rsf").read_text()
        for old, new in (("Jinyong For 3DS", "Canglong"), ("CTR-P-JYQX", "CTR-P-CLZR"),
                         ("0x1985", "0x1986"), ("build/romfs", str(rom))):
            rsf = replace_once(rsf, old, new)
        (work / "title.rsf").write_text(rsf)
        cia = work / "canglong-zhuri-3ds.cia"
        subprocess.run([os.environ.get("MAKEROM", "makerom"), "-f", "cia", "-o", str(cia),
                        "-elf", str(BUILD / "engine.elf"), "-rsf", str(work / "title.rsf"),
                        "-icon", str(work / "icon.bin"), "-banner", str(ROOT / "meta/banner.bin"),
                        "-exefslogo", "-target", "t"], check=True)
        cia.replace(ROOT / cia.name)


if __name__ == "__main__":
    main()
