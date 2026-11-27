"""Pack original PNGs and XML layout into one embedded sprite bank per Manager application."""
import argparse
import io
import itertools
import struct
import xml.etree.ElementTree as ET
from pathlib import Path
from zipfile import ZipFile

from PIL import Image, ImageDraw, ImageFont


NAMES = ("DriveView", "SprintTimer", "WarmupView", "ShiftView")
# Three baseline sizes for the adaptive BMW text labels and Shift options panel.
FONT_SIZES = (22, 27, 34)
FONT_BASE = 62000


def spans(image):
    """Encode horizontal spans as skip, solid, or literal RGBA. Transparent pixels cost 2 bytes/run."""
    w, h = image.size
    raw = image.tobytes()
    out = bytearray()
    for y in range(h):
        row = raw[y*w*4:(y+1)*w*4]
        pixels = [row[n:n+4] if row[n+3] else bytes(4) for n in range(0, len(row), 4)]
        pending = bytearray()
        def flush():
            if pending:
                out.extend(struct.pack("<H", (2 << 14) | (len(pending)//4)))
                out.extend(pending)
                pending.clear()
        for color, group in itertools.groupby(pixels):
            length = sum(1 for _ in group)
            if color[3] == 0 or length >= 3:
                flush()
                out.extend(struct.pack("<H", length | ((1 << 14) if color[3] else 0)))
                if color[3]:
                    out.extend(color)
            else:
                pending.extend(color * length)
        flush()
    return bytes(out)


def glyphs():
    for index, size in enumerate(FONT_SIZES):
        font = ImageFont.load_default(size=size)
        for char in range(32,127):
            text = chr(char)
            width = max(1, round(font.getlength(text)))
            glyph = Image.new("RGBA", (width, size + 8))
            ImageDraw.Draw(glyph).text((0, 1), text, font=font, fill=(232,237,242,255))
            yield FONT_BASE + index*100 + char-32, glyph


def pack(layout, images):
    models = {int(m.attrib["id"]): int(m.get("imageId","0")) for m in layout.findall(".//models/*")}
    components = []
    for n in layout.findall(".//hmiState/components/*"):
        props = {p.get("id"):int(p.get("value")) for p in n.findall("properties/property")
                 if p.get("id") in ("20","21","9","10")}
        mid = int(n.get("model"))
        components.append([mid, models[mid], props["20"],props["21"],props["9"], props["10"]])
    _, _, x, y, width, height = components[0]
    dx, dy = (1280 - width)//2 - x, (480 - height)//2 - y
    rects = [(mid,initial,x+dx,y+dy,w,h) for mid,initial,x,y,w,h in components]
    if any(x < 0 or y < 0 or w <= 0 or h <= 0 or x+w > 1280 or y+h > 480
           for _,_,x,y,w,h in rects):
        raise ValueError("A component lies outside the Manager framebuffer")
    layout_data = b"".join(struct.pack("<HHHHHH", *rect) for rect in rects)

    sprites = []
    with ZipFile(io.BytesIO(images)) as z:
        for name in z.namelist():
            im = Image.open(io.BytesIO(z.read(name))).convert("RGBA")
            sprites.append((int(Path(name).stem), im))
    sprites.extend(glyphs())
    headers = bytearray()
    encoded = bytearray()
    start = 4 + len(layout_data) + len(sprites)*10
    for ident, im in sorted(sprites):
        headers.extend(struct.pack("<HHHI", ident, *im.size, start+len(encoded)))
        encoded.extend(spans(im))
    return struct.pack("<HH",len(components),len(sprites)) + layout_data + headers + encoded


def generate_cpp(bank, dest):
    """String-literal data stays const and is never expanded on the head unit."""
    with dest.open("w", encoding="ascii", newline="\n") as stream:
        stream.write("// Generated from the original standard-display XML and PNGs.\n")
        stream.write("extern const unsigned char deck_art_data[] =\n")
        for start in range(0,len(bank),64):
            stream.write('"' + ''.join(f"\\{b:03o}" for b in bank[start:start+64]) + '"\n')
        stream.write(";\nextern const unsigned deck_art_size = sizeof(deck_art_data)-1;\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--artwork", type=Path, default=Path(__file__).resolve().parents[1] / "artwork")
    parser.add_argument("--out", type=Path, default=Path(__file__).parent / "assets")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    for name in NAMES:
        layout = args.artwork / name / (name + ".xml")
        images = args.artwork / name / (name + "_ALL_Images.zip")
        bank = pack(ET.parse(layout).getroot(), images.read_bytes())
        generate_cpp(bank, args.out / (name + ".cpp"))
        print(f"{name}: {len(bank):,} embedded bytes", flush=True)


if __name__ == "__main__":
    main()
