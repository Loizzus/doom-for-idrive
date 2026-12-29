"""Writes src/doom/font.h: the letters beside and around the game, from Pillow's built-in Aileron font (CC0, public domain).
Doom's own letters are 7 pixels high with a thick outline, and cannot be read on the car's screen. Needs: pip install pillow"""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

SIZE = 48           # drawn once at this size, and made smaller in the car
BOLD = 1            # a little heavier than the font: easier to read on a dark screen
font = ImageFont.load_default(SIZE)
assert font.getname()[0] == "Aileron", font.getname()
ascent, descent = font.getmetrics()
height = ascent + descent
glyphs, data = [], []
for code in range(32, 127):
    advance = round(font.getlength(chr(code)) + BOLD)
    image = Image.new("L", (advance + 8, height + 8))
    ImageDraw.Draw(image).text((4, 4), chr(code), 255, font, stroke_width=BOLD)
    x0, y0, x1, y1 = image.getbbox() or (4, 4, 4, 4)
    pixels = [round(v / 17) for v in image.crop((x0, y0, x1, y1)).tobytes()] if x1 > x0 else []
    glyphs.append((len(data), advance, x0 - 4, y0 - 4, x1 - x0, y1 - y0))
    pixels += [0] * (len(pixels) % 2)
    data += [a << 4 | b for a, b in zip(pixels[::2], pixels[1::2])]
text = ["/* Written by tools/make_font.py from Aileron (CC0). Two pixels in a byte, 0 to 15, for the letters from space to ~. */",
        "#define FONT_SIZE %d" % SIZE, "#define FONT_CAPITAL %d        /* the height of a capital letter */" % glyphs[ord("H") - 32][5],
        "#define FONT_TOP %d            /* where a capital letter begins */" % glyphs[ord("H") - 32][3],
        "static const struct { uint32_t at; int8_t advance, left, top, width, height; } font[95] = {"]
text += ["    " + " ".join("{ %d, %d, %d, %d, %d, %d }," % g for g in glyphs[i:i + 5]) for i in range(0, 95, 5)] + ["};", "static const uint8_t font_pixels[%d] = {" % len(data)]
text += ["    " + ",".join(map(str, data[i:i + 40])) + "," for i in range(0, len(data), 40)] + ["};", ""]
(Path(__file__).parent.parent / "src/doom/font.h").write_text("\n".join(text), newline="\n")
print(len(data), "bytes")
