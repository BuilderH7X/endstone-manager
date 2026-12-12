"""Derive public PNG and ICO sizes from the selected Phase 10 master."""
from io import BytesIO
from pathlib import Path
from struct import pack
import sys

from PIL import Image, ImageDraw, ImageOps


ROOT = Path(__file__).resolve().parents[1] / "resources" / "branding"
SIZES = (16, 24, 32, 48, 64, 128, 256)


def small_icon(size):
    image = Image.new("RGBA", (256, 256))
    draw = ImageDraw.Draw(image)
    faces = (
        ("#63748a", [(32, 3), (57, 17), (57, 47), (32, 61), (7, 47), (7, 17)]),
        ("#303c4c", [(32, 5), (55, 18), (32, 32), (9, 18)]),
        ("#18222e", [(9, 19), (32, 32), (32, 59), (9, 46)]),
        ("#101822", [(33, 32), (55, 19), (55, 46), (33, 59)]),
        ("#52b9f5", [(11, 17), (15, 15), (37, 28), (33, 31)]),
        ("#55e87a", [(22, 29), (35, 22), (48, 29), (35, 36)]),
        ("#22bb63", [(22, 29), (35, 36), (35, 51), (22, 43)]),
        ("#29d76b", [(35, 36), (48, 29), (48, 43), (35, 51)]),
    )
    for color, vertices in faces:
        draw.polygon([(x * 4, y * 4) for x, y in vertices], fill=color)
    return image.resize((size, size), Image.Resampling.LANCZOS)


def write_ico(path, images):
    offset = 6 + 16 * len(images)
    header = bytearray(pack("<HHH", 0, 1, len(images)))
    payloads = bytearray()
    for image in images:
        entry = BytesIO()
        image.save(entry, format="PNG", optimize=True)
        data = entry.getvalue()
        header += pack("<BBBBHHII", image.width % 256, image.height % 256, 0, 0, 1, 32, len(data), offset)
        payloads += data
        offset += len(data)
    path.write_bytes(header + payloads)


def main():
    source = Image.open(sys.argv[1]).convert("RGBA")
    alpha = source.getchannel("A")
    source = source.crop(alpha.point(lambda value: 255 if value > 100 else 0).getbbox())
    master = Image.new("RGBA", (1024, 1024))
    mark = ImageOps.contain(source, (920, 920), Image.Resampling.LANCZOS)
    master.alpha_composite(mark, ((1024 - mark.width) // 2, (1024 - mark.height) // 2))
    master.save(ROOT / "icon_master.png", optimize=True)
    icons = []
    for size in SIZES:
        icon = small_icon(size) if size <= 48 else master.resize((size, size), Image.Resampling.LANCZOS)
        icon.save(ROOT / f"icon_{size}.png", optimize=True)
        icons.append(icon)
    for scheme, color in (("dark", "#0b1117"), ("light", "#f1f5f9")):
        background = Image.new("RGBA", (256, 256), color)
        background.alpha_composite(icons[-1])
        background.convert("RGB").save(ROOT / f"icon_{scheme}.png", optimize=True)
    write_ico(ROOT / "endstone_manager.ico", icons)
    write_ico(ROOT / "favicon.ico", icons[:4])
    assert Image.open(ROOT / "endstone_manager.ico").ico.sizes() == {(size, size) for size in SIZES}


if __name__ == "__main__":
    main()
