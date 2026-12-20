"""Optional original application icon. A ready-to-build .ico is included."""
from pathlib import Path
from PIL import Image, ImageDraw

im = Image.new("RGBA", (256, 256))
d = ImageDraw.Draw(im)
d.rounded_rectangle((4, 4, 251, 251), 57, "#195BE0")
d.rounded_rectangle((48, 49, 206, 205), 25, "white")
d.rounded_rectangle((66, 67, 188, 146), 12, "#195BE0")
d.rounded_rectangle((70, 168, 125, 184), 8, "#195BE0")
d.ellipse((167, 166, 185, 184), "#195BE0")
d.rounded_rectangle((118, 77, 136, 136), 4, "white")
d.rounded_rectangle((98, 97, 156, 115), 4, "white")
im.save(Path(__file__).with_name("bootfix.ico"), sizes=[(n, n) for n in (16, 24, 32, 40, 48, 64, 128, 256)], bitmap_format="bmp")
