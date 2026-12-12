"""Hyperspawner's 2D art, in the sister mods' style (navy blueprint grid, Open Sans Bold):
  assets/icons/T_Hyperspawner*_256.png    build-menu icons, Lanczos from render-icons-blender.py's 512 px renders
  Hyperspawner/Resources/Icon128.png       the Mod Manager / mod list mark, white on transparent
  docs/media/logo.png, docs/media/banner.png   the ficsit.app logo (1024 square) and banner (3200x800)
  docs/media/lineup.png                    the listing's "What you get": each building, labelled (as Hyperbelt's lineups)
Run after render-icons-blender.py (512 px into assets/icons, and 1024 px into assets/renders):
  uv run --with pillow python scripts/make-art.py
"""
import subprocess
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parents[1]
ICONS, RENDERS, MEDIA = ROOT / "assets/icons", ROOT / "assets/renders", ROOT / "docs/media"
NAMES = ("Item", "Fluid", "ItemSink", "FluidSink")
BOLD = str(ROOT / "assets/vendor/OpenSans/OpenSans-Bold.ttf")
REGULAR = subprocess.run(["fc-match", "-f", "%{file}", "Liberation Sans"], capture_output=True, text=True).stdout
NAVY, MINOR, MAJOR = (26, 39, 51), (33, 47, 60), (45, 59, 72)
WHITE, KICKER, SUB = (244, 246, 248), (128, 146, 163), (205, 214, 222)
MEDIA.mkdir(parents=True, exist_ok=True)


def grid(w, h, step=80):
    im = Image.new("RGBA", (w, h), NAVY + (255,))
    d = ImageDraw.Draw(im)
    for i, x in enumerate(range(0, w, step)):
        d.line([(x, 0), (x, h)], MAJOR if i % 4 == 0 else MINOR, 2)
    for i, y in enumerate(range(0, h, step)):
        d.line([(0, y), (w, y)], MAJOR if i % 4 == 0 else MINOR, 2)
    return im


def render(name, height):
    im = Image.open(RENDERS / f"T_Hyperspawner{name}_512.png").convert("RGBA")
    im = im.crop(im.getbbox())
    return im.resize((round(im.width * height / im.height), height), Image.Resampling.LANCZOS)


def shadowed(base, im, xy):
    """Paste with a soft drop shadow, as the sister mods' renders sit on the grid."""
    pad = 48  # room for the blur, which a canvas the render's own size cuts off in a straight line
    alpha = Image.new("L", (im.width + 2 * pad, im.height + 2 * pad), 0)
    alpha.paste(im.getchannel("A").point(lambda a: a * 0.45), (pad, pad))
    alpha = alpha.filter(ImageFilter.GaussianBlur(14))
    x, y = xy[0] + 10 - pad, xy[1] + 18 - pad
    shadow = Image.new("RGBA", alpha.size, (0, 0, 0, 0))
    shadow.putalpha(alpha)
    base.alpha_composite(shadow, (max(x, 0), max(y, 0)), (max(-x, 0), max(-y, 0)))
    base.alpha_composite(im, xy)


def spaced(d, xy, text, font, fill, gap):
    x, y = xy
    for ch in text:
        d.text((x, y), ch, font=font, fill=fill)
        x += d.textlength(ch, font=font) + gap


def fit(text, width, start):
    size = start
    while ImageFont.truetype(BOLD, size).getlength(text) > width:
        size -= 2
    return ImageFont.truetype(BOLD, size)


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

# ficsit.app logo: name, the two spawners, the claim.
logo = grid(1024, 1024)
d = ImageDraw.Draw(logo)
for text, y in (("HYPERSPAWNER", 50), ("UP TO 240k IPM!", 850)):
    font = fit(text, 940, 170)
    w = d.textlength(text, font=font)
    d.text(((1024 - w) / 2 + 4, y + 6), text, font=font, fill=(10, 16, 22))
    d.text(((1024 - w) / 2, y), text, font=font, fill=WHITE)
fluid, item = render("Fluid", 430), render("Item", 500)
shadowed(logo, fluid, (1024 - 40 - fluid.width, 380))
shadowed(logo, item, (40, 270))
logo.convert("RGB").save(MEDIA / "logo.png", optimize=True)

# Banner.
banner = grid(3200, 800)
d = ImageDraw.Draw(banner)
spaced(d, (180, 228), "SCHEMATIC // TESTING", ImageFont.truetype(BOLD, 30), KICKER, 14)
d.text((180, 296), "HYPERSPAWNER", font=ImageFont.truetype(BOLD, 152), fill=WHITE)
d.multiline_text((182, 500), "Spawners and sinks for items and fluids,\nup to 240,000 a minute.", font=ImageFont.truetype(REGULAR, 52), fill=SUB, spacing=14)
shots = [render(name, 320) for name in NAMES]
x = 3200 - 140 - sum(im.width for im in shots) - 20 * (len(shots) - 1)  # right-aligned, the text's margin
for im in shots:
    shadowed(banner, im, (x, 400 - im.height // 2))
    x += im.width + 20
banner.convert("RGB").save(MEDIA / "banner.png", optimize=True)
# "What you get": the four buildings, each with its name (spawners orange, sinks teal) and what it moves.
ORANGE, TEAL, GREY = (255, 142, 35), (28, 221, 177), (159, 179, 195)
LINEUP = (("Item", "Item Spawner", "any item, up to 240,000 / min", ORANGE),
          ("Fluid", "Fluid Spawner", "any fluid, as fast as the pipe takes", ORANGE),
          ("ItemSink", "Item Sink", "takes up to 240,000 / min", TEAL),
          ("FluidSink", "Fluid Sink", "drains a pipe at full flow", TEAL))
lineup = grid(1720, 600)
d = ImageDraw.Draw(lineup)
name_font, line_font = ImageFont.truetype(BOLD, 36), ImageFont.truetype(BOLD, 24)
cell = 1720 // 4
for i, (model, name, line, colour) in enumerate(LINEUP):
    im = render(model, 330)
    if im.width > cell - 30:
        im = im.resize((cell - 30, round(im.height * (cell - 30) / im.width)), Image.Resampling.LANCZOS)
    cx = i * cell + cell // 2
    shadowed(lineup, im, (cx - im.width // 2, 400 - im.height))
    for text, font, fill, y in ((name, name_font, colour, 440), (line, line_font, GREY, 492)):
        d.text((cx - d.textlength(text, font=font) / 2, y), text, font=font, fill=fill)
lineup.convert("RGB").save(MEDIA / "lineup.png", optimize=True)
print("art written:", ", ".join(str(p.relative_to(ROOT)) for p in (ICONS, ROOT / "Hyperspawner/Resources/Icon128.png", MEDIA)))
