"""Draws Gangland Reborn's icon: a blood-red R with drips on black. Writes the Windows icon (all sizes) and PNGs.

    python tools/icon/make_icon.py            -> src/app/resources/reborn.ico, tools/icon/reborn_{256,1024}.png

Needs Pillow and a heavy serif font (Windows: Georgia Bold; elsewhere pass --font path.ttf)."""
import argparse
import os
import random

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
S = 1024   # drawn at this size, scaled down for each icon size


def letter_mask(font_path):
    """The R as a white-on-black mask, centred a little high (room for the drips)."""
    mask = Image.new('L', (S, S), 0)
    d = ImageDraw.Draw(mask)
    font = ImageFont.truetype(font_path, 860)
    box = d.textbbox((0, 0), 'R', font=font)
    w, h = box[2] - box[0], box[3] - box[1]
    d.text(((S - w) / 2 - box[0], (S - h) / 2 - box[1] - 70), 'R', font=font, fill=255)
    return mask


def drips(mask, seed):
    """Blood running down from the letter's lower edges: thin runs that end in a round drop."""
    rng = random.Random(seed)
    px = mask.load()
    out = Image.new('L', (S, S), 0)
    d = ImageDraw.Draw(out)
    # the lowest ink in each column: where blood gathers and runs off
    bottoms = {}
    for x in range(0, S, 2):
        for y in range(S - 1, 0, -1):
            if px[x, y] > 128:
                bottoms[x] = y
                break
    if not bottoms:
        return out
    lowest = max(bottoms.values())
    # runs from the feet (the lowest edges) and a few shorter ones from the bowl and the leg
    feet = [x for x, y in bottoms.items() if y > lowest - 12]
    edges = [x for x, y in bottoms.items() if lowest - 420 < y <= lowest - 12]
    # spread over the width: one run per stretch of the edge, not two side by side
    def spaced(xs, n):
        xs = sorted(xs)
        if not xs:
            return []
        chunk = max(1, len(xs) // n)
        return [rng.choice(xs[i:i + chunk]) for i in range(0, len(xs), chunk)][:n]
    starts = spaced(feet, 5)
    for i, x in enumerate(starts):
        y0 = bottoms[x] - 6
        long_run = i % 2 == 0
        length = rng.randint(110, 230) if long_run else rng.randint(45, 100)
        width = rng.randint(34, 46) if long_run else rng.randint(22, 30)
        y1 = min(S - 60, y0 + length)
        # wide where it leaves the letter (a meniscus), then a run that narrows, then a heavy drop
        for step in range(0, y1 - y0):
            t = step / max(1, y1 - y0)
            half = width * (0.5 * (1 - t) ** 2 + 0.3 * t) if t < 0.25 else width * (0.30 - 0.06 * t)
            half += width * 0.35 * max(0.0, 1 - step / 22.0)
            d.ellipse((x - half, y0 + step - half, x + half, y0 + step + half), fill=255)
        r = width * 0.55   # the drop at its end
        d.ellipse((x - r, y1 - r * 1.2, x + r, y1 + r * 1.1), fill=255)
    return out


def blood(shape, seed):
    """Dark red at the edges and low down, a fresher red in the middle; a wet highlight along the upper left."""
    rng = random.Random(seed)
    base = Image.new('RGB', (S, S))
    top, bottom = (196, 14, 18), (92, 0, 4)
    grad = Image.linear_gradient('L').resize((S, S))
    base = Image.composite(Image.new('RGB', (S, S), bottom), Image.new('RGB', (S, S), top), grad)
    # mottling: dried and fresh blood
    noise = Image.effect_noise((S // 8, S // 8), 60).resize((S, S), Image.BICUBIC).filter(ImageFilter.GaussianBlur(6))
    dark = Image.new('RGB', (S, S), (60, 0, 2))
    base = Image.composite(dark, base, noise.point(lambda v: max(0, v - 150)))
    # darker towards the outline
    inner = shape.filter(ImageFilter.GaussianBlur(18))
    edge = ImageChops.subtract(shape, inner).point(lambda v: min(255, v * 2))
    base = Image.composite(Image.new('RGB', (S, S), (40, 0, 0)), base, edge)
    # the wet shine: the shape moved down-right, subtracted from itself, blurred
    shifted = ImageChops.offset(shape, 6, 8)
    rim = ImageChops.subtract(shape, shifted).filter(ImageFilter.GaussianBlur(3))
    shine = Image.new('RGB', (S, S), (255, 120, 110))
    base = Image.composite(shine, base, rim.point(lambda v: int(v * 0.3)))
    return base


def make(font_path, seed=7):
    letter = letter_mask(font_path)
    shape = ImageChops.lighter(letter, drips(letter, seed))
    shape = shape.filter(ImageFilter.GaussianBlur(1.2))
    icon = Image.new('RGBA', (S, S), (0, 0, 0, 255))
    # a faint red glow behind it, so it reads on a black taskbar too
    glow = shape.filter(ImageFilter.GaussianBlur(40)).point(lambda v: int(v * 0.45))
    icon.paste(Image.new('RGB', (S, S), (120, 0, 0)), (0, 0), glow)
    icon.paste(blood(shape, seed), (0, 0), shape)
    # rounded corners, like a modern app tile
    corners = Image.new('L', (S, S), 0)
    ImageDraw.Draw(corners).rounded_rectangle((0, 0, S - 1, S - 1), radius=150, fill=255)
    icon.putalpha(corners)
    return icon


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--font', default='C:/Windows/Fonts/georgiab.ttf')
    ap.add_argument('--seed', type=int, default=7)
    args = ap.parse_args()
    icon = make(args.font, args.seed)
    icon.save(os.path.join(HERE, 'reborn_1024.png'))
    icon.resize((256, 256), Image.LANCZOS).save(os.path.join(HERE, 'reborn_256.png'))
    out = os.path.join(ROOT, 'src', 'app', 'resources', 'reborn.ico')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    icon.resize((256, 256), Image.LANCZOS).save(out, sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64),
                                                             (128, 128), (256, 256)])
    print('wrote', out)
