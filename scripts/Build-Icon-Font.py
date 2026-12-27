"""Build the icon font of the app from Microsoft's Fluent UI System Icons (MIT).

Reads third_party/FluentIcons/icons.txt and writes the font and the matching ElaIconType list, so
an icon that is not in the font does not compile. The family keeps the name ElaWidgetTools looks for.

Usage: Build-Icon-Font.py --fluent DIR     (needs: pip install fonttools)
DIR holds FluentSystemIcons-Regular.ttf and .json from the "fonts" folder of
https://github.com/microsoft/fluentui-system-icons, revision acc9fdaa5aa29883ff9acf9b5c944c18d2eb7331.
"""
import argparse
import json
import re
from pathlib import Path

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.boundsPen import BoundsPen
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont

ROOT = Path(__file__).resolve().parents[1]
ELA = ROOT / "third_party/ElaWidgetTools-main/ElaWidgetTools"
EM, ASCENT, DESCENT = 1000, 850, -150
UNIT = 60  # font units for one pixel of the 20 px design; its drawing area of 16 px fills the line


def rounded_rect(pen, left, bottom, right, top, radius, hole=False):
    k = radius * 0.4477
    curves = [((left, top - radius), (left, top - k), (left + k, top), (left + radius, top)),
              ((right - radius, top), (right - k, top), (right, top - k), (right, top - radius)),
              ((right, bottom + radius), (right, bottom + k), (right - k, bottom), (right - radius, bottom)),
              ((left + radius, bottom), (left + k, bottom), (left, bottom + k), (left, bottom + radius))]
    if hole:
        curves = [tuple(reversed(curve)) for curve in reversed(curves)]
    pen.moveTo(curves[0][0])
    for index, curve in enumerate(curves):
        if index:
            pen.lineTo(curve[0])
        pen.curveTo(*curve[1:])
    pen.closePath()


def draw_dice(pen):
    rounded_rect(pen, 2.5, 2.5, 17.5, 17.5, 3.5)
    rounded_rect(pen, 3.5, 3.5, 16.5, 16.5, 2.5, hole=True)
    for x, y in ((6.75, 6.75), (13.25, 6.75), (10, 10), (6.75, 13.25), (13.25, 13.25)):
        rounded_rect(pen, x - 1.15, y - 1.15, x + 1.15, y + 1.15, 1.15)


OWN = {"dice": draw_dice}


def read_map():
    icons = [line.split() for line in (ROOT / "third_party/FluentIcons/icons.txt").read_text(encoding="utf-8").splitlines()
             if line.strip() and not line.startswith("#")]
    codes = [int(code, 16) for _, code, _ in icons]
    if len(set(codes)) != len(codes) or len({name for name, _, _ in icons}) != len(icons):
        raise SystemExit("Duplicate name or code point in icons.txt")
    return [(name, int(code, 16), source) for name, code, source in icons]


def build_font(icons, fluent):
    font = TTFont(fluent / "FluentSystemIcons-Regular.ttf")
    names = json.loads((fluent / "FluentSystemIcons-Regular.json").read_text(encoding="utf-8"))
    cmap, source_glyphs = font.getBestCmap(), font.getGlyphSet()
    source_unit = font["head"].unitsPerEm / 20
    glyphs, metrics = {".notdef": TTGlyphPen(None).glyph()}, {".notdef": (EM, 0)}
    for name, _, source in icons:
        record = DecomposingRecordingPen(source_glyphs)
        if source.startswith("own:"):
            OWN[source[4:]](record)
            scale = UNIT
        else:
            source_glyphs[cmap[names[f"ic_fluent_{source}_20_regular"]]].draw(record)
            scale = UNIT / source_unit
        bounds = BoundsPen(None)
        record.replay(bounds)
        left, bottom, right, top = (value * scale for value in bounds.bounds)
        width = max(625, round(right - left) + 60)
        # Horizontally the ink is centred; vertically the 20 px box is, which keeps the design's own balance.
        box_bottom = 0 if source.startswith("own:") else font["hhea"].descent * scale
        shift = ((width - left - right) / 2, (ASCENT + DESCENT) / 2 - (box_bottom + 10 * UNIT))
        pen = TTGlyphPen(None)
        # Curves of our own drawings are cubic; TrueType needs quadratic ones.
        record.replay(TransformPen(Cu2QuPen(pen, 1), (scale, 0, 0, scale, *shift)))
        glyphs[name] = pen.glyph()
        metrics[name] = (width, round(left + shift[0]))
    builder = FontBuilder(EM, isTTF=True)
    builder.setupGlyphOrder(list(glyphs))
    builder.setupCharacterMap({code: name for name, code, _ in icons})
    builder.setupGlyf(glyphs)
    builder.setupHorizontalMetrics(metrics)
    builder.setupHorizontalHeader(ascent=ASCENT, descent=DESCENT)
    builder.setupNameTable({
        "familyName": "ElaAwesome", "styleName": "Regular", "fullName": "ElaAwesome", "psName": "ElaAwesome",
        "uniqueFontIdentifier": "Mojibox icons", "version": "Version 2.0",
        "copyright": "Fluent UI System Icons, Copyright (c) 2020 Microsoft Corporation; dice icon by Mojibox contributors",
        "licenseDescription": "MIT License",
        "licenseInfoURL": "https://github.com/microsoft/fluentui-system-icons/blob/main/LICENSE"})
    builder.setupOS2(sTypoAscender=ASCENT, sTypoDescender=DESCENT, sTypoLineGap=0, usWinAscent=ASCENT, usWinDescent=-DESCENT)
    builder.setupPost()
    builder.updateHead(created=0, modified=0)
    builder.font.recalcTimestamp = False
    builder.save(ELA / "Font/ElaAwesome.ttf")


def write_enum(icons):
    path = ELA / "ElaWidgetToolsDef.h"
    text = path.read_bytes().decode("utf-8")
    newline = "\r\n" if "\r\n" in text else "\n"
    body = newline.join(["enum IconName", "{", "    // Written by scripts/Build-Icon-Font.py from third_party/FluentIcons/icons.txt.",
                         "    None = 0x0,", *(f"    {name} = 0x{code:04x}," for name, code, _ in icons), "};"])
    text, count = re.subn(r"enum IconName\r?\n\{.*?\};", lambda _: body, text, flags=re.S)
    if count != 1:
        raise SystemExit("ElaIconType::IconName not found")
    path.write_bytes(text.encode("utf-8"))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--fluent", type=Path, required=True)
    icons = read_map()
    build_font(icons, parser.parse_args().fluent)
    write_enum(icons)
    print(f"Icons: {len(icons)}")


if __name__ == "__main__":
    main()
