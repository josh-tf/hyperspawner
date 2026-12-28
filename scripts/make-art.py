"""Hyperspawner's icons (make-banner.mjs draws the banner, logo and line-up):
  assets/icons/T_Hyperspawner*_256.png    build-menu icons, Lanczos from render-icons-blender.py's 512 px renders
  Hyperspawner/Resources/Icon128.png       the Mod Manager / mod list mark, white on transparent
Run after render-icons-blender.py (512 px into assets/icons, and 1024 px into assets/renders):
  uv run --with pillow python scripts/make-art.py
"""
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
ICONS = ROOT / "assets/icons"
NAMES = ("Item", "Fluid", "ItemSink", "FluidSink")
WHITE = (244, 246, 248)


# Build-menu icons.
for name in NAMES:
    Image.open(ICONS / f"T_Hyperspawner{name}_512.png").resize((256, 256), Image.Resampling.LANCZOS).save(
        ICONS / f"T_Hyperspawner{name}_256.png", optimize=True)

# Mod mark: the models' hopper, with an arrow out of it. Drawn at 4x and reduced.
s = 4
mark = Image.new("RGBA", (128 * s, 128 * s), (0, 0, 0, 0))
d = ImageDraw.Draw(mark)
d.rounded_rectangle((12 * s, 14 * s, 116 * s, 28 * s), 4 * s, fill=WHITE)
d.polygon([(20 * s, 33 * s), (108 * s, 33 * s), (76 * s, 72 * s), (52 * s, 72 * s)], fill=WHITE)
d.rectangle((54 * s, 76 * s, 74 * s, 86 * s), fill=WHITE)
d.polygon([(36 * s, 92 * s), (92 * s, 92 * s), (64 * s, 118 * s)], fill=WHITE)
mark.resize((128, 128), Image.Resampling.LANCZOS).save(ROOT / "Hyperspawner/Resources/Icon128.png")


def hyper_tab_icon(size=128, ss=8):
    """The shared Hyper build menu tab: a white italic H with speed lines, solid like the game's own tab icons.
    Hyperbelt and Hyperpipes draw the same one; keep the three copies alike."""
    n = size * ss
    im = Image.new("L", (n, n), 0)
    d = ImageDraw.Draw(im)
    lean, k = 0.22, n * 0.92 / 100  # italic slant; a 0..100 square with 4 units of margin

    def bar(x0, y0, x1, y1):
        def at(x, y):
            return (n * 0.04 + (x + lean * (100 - y) - 12) * k, n * 0.04 + y * k)
        d.polygon([at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)], fill=255)
    bar(34, 10, 52, 90), bar(70, 10, 88, 90), bar(40, 41, 82, 59)  # the H
    for y, length in ((22, 22), (48, 30), (74, 22)):                 # speed lines
        bar(30 - length, y, 26, y + 7)
    out = Image.new("RGBA", (n, n), (245, 245, 245, 0))
    out.putalpha(im)
    return out.resize((size, size), Image.Resampling.LANCZOS)


hyper_tab_icon().save(ICONS / "T_HyperCategory_128.png")

print("art written:", ", ".join(str(p.relative_to(ROOT)) for p in (ICONS, ROOT / "Hyperspawner/Resources/Icon128.png")))
