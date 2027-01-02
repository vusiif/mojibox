"""Render the icon drawings in resources/icons/app (*.svg) to every picture that is made from them:

- resources/icons/app/*.png: the window icon and the home page, light or dark with the theme
- app/Mojibox.ico: Mojibox.exe, the installer and the shortcuts, always the light icon
- installer/msix/Assets: the Store package

    python scripts/Build-App-Icon.py [path to msedge.exe]

Needs Pillow and Microsoft Edge, which draws the SVG files. The results are committed, so the build itself does
not run this. The box is left of the centre on purpose: centred, the icon reads as the character 画.
"""
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
ART = ROOT / "resources" / "icons" / "app"
ASSETS = ROOT / "installer" / "msix" / "Assets"
EDGE = sys.argv[1] if len(sys.argv) > 1 else r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"
SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)
SMALL = 32  # up to this size, the drawing with thicker lines and no question mark
SIDE = 2048


def render(name: str, folder: Path) -> Image.Image:
    svg = (ART / f"{name}.svg").read_text(encoding="utf-8")
    page, shot = folder / f"{name}.html", folder / f"{name}.png"
    page.write_text(f'<meta charset="utf-8"><style>body{{margin:0;overflow:hidden}}'
                    f"svg{{display:block;width:{SIDE}px;height:{SIDE}px}}</style>{svg}", encoding="utf-8")
    subprocess.run([EDGE, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=1",
                    "--default-background-color=00000000", f"--user-data-dir={folder / 'edge'}",
                    f"--window-size={SIDE},{SIDE}", f"--screenshot={shot}", page.as_uri()],
                   check=True, capture_output=True, timeout=120)
    with Image.open(shot) as image:
        image = image.convert("RGBA")
    if image.size != (SIDE, SIDE) or image.getpixel((0, 0))[3] != 0:
        raise SystemExit(f"{name}: unexpected picture {image.size}")
    return image


with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as temporary:
    masters = {name: render(name, Path(temporary)) for name in ("light", "light-small", "dark", "dark-small")}


def draw(variant: str, size: int) -> Image.Image:
    master = masters[variant + ("-small" if size <= SMALL else "")]
    return master.resize((size, size), Image.Resampling.HAMMING)


for variant in ("light", "dark"):
    for size in SIZES:
        draw(variant, size).save(ART / f"{variant}-{size}.png", optimize=True)

pictures = [draw("light", size) for size in SIZES]
target = ROOT / "app" / "Mojibox.ico"
pictures[-1].save(target, sizes=[(s, s) for s in SIZES], append_images=pictures[:-1])
print(target, target.stat().st_size)

ASSETS.mkdir(parents=True, exist_ok=True)


def save(name: str, side: int, mark: int, variant: str = "light") -> None:
    """A transparent square with the icon in the middle."""
    image = Image.new("RGBA", (side, side), (0, 0, 0, 0))
    image.paste(draw(variant, mark), ((side - mark) // 2,) * 2)
    image.save(ASSETS / name, optimize=True)


for scale in (100, 200, 400):
    for name, side, share in (("StoreLogo", 50, 1), ("Square44x44Logo", 44, 1), ("Square150x150Logo", 150, 0.5)):
        side = side * scale // 100
        save(f"{name}.scale-{scale}.png", side, round(side * share / 2) * 2)
for side in (16, 24, 32, 48, 256):  # taskbar and Start list; Windows takes "unplated" in its dark mode
    for form, variant in (("", "light"), ("_altform-unplated", "dark"), ("_altform-lightunplated", "light")):
        save(f"Square44x44Logo.targetsize-{side}{form}.png", side, side, variant)
print(ASSETS, len(list(ASSETS.iterdir())))
