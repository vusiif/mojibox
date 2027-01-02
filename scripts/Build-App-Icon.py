"""Draw app/Mojibox.ico, the icon of Mojibox.exe and its shortcuts: the mark of ui::appIcon() in the default blue.

    python scripts/Build-App-Icon.py

Needs Pillow. The result is committed, so the build itself does not run this.
"""
from pathlib import Path
from PIL import Image, ImageDraw

BLUE = (0, 103, 192, 255)
SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)


def draw(size: int) -> Image.Image:
    k = 8 if size >= 128 else 16  # draw larger, then shrink: smooth edges
    s = size * k
    pad = s * 0.06
    box = s - pad * 2
    cell, gap = box * 0.28, box * 0.11
    origin = pad + (box - (cell * 2 + gap)) * 0.5
    far = origin + cell + gap
    shift = box * 0.04
    corner = max(k, s * 0.055)
    image = Image.new("RGBA", (s, s), BLUE[:3] + (0,))
    pen = ImageDraw.Draw(image)
    pen.rounded_rectangle((pad, pad, pad + box, pad + box), s * 0.22, fill=BLUE)
    soft = tuple(round(255 * 190 / 255 + c * 65 / 255) for c in BLUE[:3]) + (255,)
    for x, y, color in ((origin, origin, "white"), (origin, far, "white"), (far, far, "white"),
                        (far + shift, origin - shift, soft)):
        pen.rounded_rectangle((x, y, x + cell, y + cell), corner, fill=color)
    return image.resize((size, size), Image.LANCZOS)


pictures = [draw(size) for size in SIZES]
target = Path(__file__).resolve().parent.parent / "app" / "Mojibox.ico"
pictures[-1].save(target, sizes=[(s, s) for s in SIZES], append_images=pictures[:-1])
print(target, target.stat().st_size)
