"""Convert ui/icons/fluent-sprite.svg into Direct2D fixed-point cubic outlines (src/icons.inc)."""
import re
import xml.etree.ElementTree as ET
from pathlib import Path
from fontTools.svgLib.path import parse_path
from fontTools.pens.recordingPen import RecordingPen

ROOT = Path(__file__).resolve().parent.parent
SPRITE = ROOT / "ui" / "icons" / "fluent-sprite.svg"
OUT = ROOT / "src" / "icons.inc"

def fix_svg_d(d: str) -> str:
    # Fix rare consecutive 'zz' or trailing z followed by lowercase relative cmd without M
    return re.sub(r'[zZ]\s*[zZ]+', 'z', d).strip()

tree = ET.parse(SPRITE)
svg_root = tree.getroot()

names = []
lines = [
    "// Auto-generated from ui/icons/fluent-sprite.svg (Microsoft Fluent UI System Icons 20px Regular/Filled, MIT).",
    "// Coordinates encoded in 20x20 viewBox fixed-point (x * 256).",
]

idx = 0
for elem in svg_root.iter():
    if not elem.tag.endswith("symbol"):
        continue
    sym_id = elem.get("id", "")
    if not sym_id.startswith("icon-"):
        continue
    name = sym_id[len("icon-"):]
    data = []
    for child in elem.iter():
        if not child.tag.endswith("path"):
            continue
        d = fix_svg_d(child.get("d", ""))
        if not d:
            continue
        pen = RecordingPen()
        try:
            parse_path(d, pen)
        except Exception:
            # Handle SVG path where 'z' is immediately followed by a non-M command (e.g. 'zh5')
            # Split after z and re-anchor or replace z followed by non-M/m
            fixed = re.sub(r'([zZ])(?=[a-ln-yA-LN-Y])', r'\1m0 0', d)
            pen = RecordingPen()
            parse_path(fixed, pen)
        data.append(-1 if child.get("fill-rule") == "evenodd" else -2)
        for cmd, pts in pen.value:
            code = {"moveTo": 1, "lineTo": 2, "curveTo": 3, "qCurveTo": 5, "closePath": 4, "endPath": 4}[cmd]
            data.append(code)
            if cmd == "qCurveTo":
                data.append(len(pts))
            for p in pts:
                data.append(round(p[0] * 256))
                data.append(round(p[1] * 256))
    assert data, f"Empty icon: {name}"
    names.append(name)
    lines.append(f"static const short sk_ico_{idx}[] = {{{','.join(map(str, data))},0}};")
    idx += 1

lines.append(f"static constexpr int SK_ICON_COUNT = {len(names)};")
lines.append("static const char* const SK_ICON_NAMES[] = {" + ",".join(f'"{n}"' for n in names) + "};")
lines.append("static const short* const SK_ICON_OUTLINES[] = {" + ",".join(f"sk_ico_{i}" for i in range(len(names))) + "};")

OUT.write_text("\n".join(lines) + "\n", encoding="utf-8")
print(f"Generated {OUT} with {len(names)} icons.")
