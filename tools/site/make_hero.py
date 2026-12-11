"""Paints the website's hero picture: a boss's desk at night, seen from above, out of focus.

    python tools/site/make_hero.py      -> site/assets/hero.jpg (2400 x 1350)

Everything is drawn here (wood grain, a leather blotter, papers, a ledger, a glass, an ashtray, banknotes, a pistol,
a lamp's warm pool of light) and then blurred, so it reads as a mood, not as objects. No game content. To use another
picture instead, replace site/assets/hero.jpg (any 16:9 image, about 2400 px wide)."""
import math
import os
import random

from PIL import Image, ImageChops, ImageDraw, ImageEnhance, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(os.path.dirname(os.path.dirname(HERE)), 'site', 'assets', 'hero.jpg')
W, H = 2400, 1350
rng = random.Random(1929)


def wood():
    """Dark mahogany: long grain along x, a few knots, planks."""
    base = Image.new('RGB', (W, H), (58, 24, 14))
    grain = Image.effect_noise((W // 16, H // 2), 90).resize((W, H), Image.BICUBIC)
    grain = grain.filter(ImageFilter.GaussianBlur((1, 0)))
    streaks = Image.effect_noise((W // 2, H // 40), 120).resize((W, H), Image.BICUBIC)
    mix = ImageChops.blend(grain, streaks, 0.5)
    light = Image.new('RGB', (W, H), (110, 52, 28))
    base = Image.composite(light, base, mix.point(lambda v: max(0, min(255, (v - 100) * 2))))
    d = ImageDraw.Draw(base)
    for y in range(0, H, 270):   # plank joints
        d.line((0, y, W, y), fill=(30, 12, 6), width=4)
    return base


def objects(img):
    d = ImageDraw.Draw(img, 'RGBA')
    # the blotter: green leather with a darker border
    d.rounded_rectangle((520, 260, 1880, 1120), 18, fill=(28, 52, 36, 255))
    d.rounded_rectangle((540, 280, 1860, 1100), 12, outline=(16, 30, 20, 255), width=14)
    # papers, a little turned
    for (cx, cy, w, h, a) in [(860, 660, 400, 540, -9), (1180, 600, 380, 500, 7)]:
        paper = Image.new('RGBA', (w, h), (176, 160, 128, 255))
        pd = ImageDraw.Draw(paper)
        for ly in range(60, h - 40, 34):   # typed lines
            pd.line((40, ly, w - 40 - rng.randint(0, 140), ly), fill=(90, 80, 70, 180), width=6)
        paper = paper.rotate(a, expand=True, resample=Image.BICUBIC)
        img.paste(paper, (cx - paper.width // 2, cy - paper.height // 2), paper)
    # a ledger, closed, dark red
    d.rounded_rectangle((1880, 340, 2240, 860), 16, fill=(84, 16, 18, 255))
    d.rectangle((1880, 340, 1920, 860), fill=(52, 8, 10, 255))
    # banknotes in a stack, green-grey
    for i in range(6):
        x, y = 260 + rng.randint(-14, 14), 820 + i * 10
        d.rounded_rectangle((x, y, x + 320, y + 150), 6, fill=(118, 132, 104, 255), outline=(70, 82, 60, 255), width=3)
    # a whiskey glass: amber in a ring of glass
    d.ellipse((1620, 230, 1800, 410), fill=(200, 200, 190, 90))
    d.ellipse((1640, 250, 1780, 390), fill=(170, 92, 24, 230))
    d.ellipse((1665, 270, 1720, 320), fill=(255, 220, 160, 160))
    # an ashtray with a cigar
    d.ellipse((260, 300, 470, 510), fill=(40, 40, 44, 255))
    d.ellipse((290, 330, 440, 480), fill=(20, 20, 22, 255))
    d.rounded_rectangle((350, 390, 560, 420), 14, fill=(96, 60, 36, 255))
    d.ellipse((546, 388, 576, 422), fill=(255, 120, 40, 255))
    # a pistol, dark blued steel
    gun = Image.new('RGBA', (560, 240), (0, 0, 0, 0))
    gd = ImageDraw.Draw(gun)
    gd.rounded_rectangle((20, 40, 460, 110), 16, fill=(24, 26, 30, 255))      # slide and barrel
    gd.polygon([(300, 100), (420, 100), (470, 230), (360, 230)], fill=(36, 26, 22, 255))   # grip
    gd.arc((240, 90, 330, 170), 0, 180, fill=(24, 26, 30, 255), width=12)      # trigger guard
    gun = gun.rotate(-22, expand=True, resample=Image.BICUBIC)
    img.paste(gun, (1040, 960), gun)


def light(img):
    """A warm desk lamp at the top left, the rest of the room dark; a cold window light from the right."""
    lamp = Image.new('L', (W, H), 0)
    ImageDraw.Draw(lamp).ellipse((-500, -700, 1700, 1300), fill=255)
    lamp = lamp.filter(ImageFilter.GaussianBlur(320))
    warm = ImageEnhance.Brightness(ImageChops.multiply(img, Image.new('RGB', (W, H), (255, 200, 140)))).enhance(0.9)
    dark = ImageEnhance.Brightness(img).enhance(0.34)
    out = Image.composite(warm, dark, lamp)
    cold = Image.new('L', (W, H), 0)
    ImageDraw.Draw(cold).polygon([(W, 200), (W, 1100), (1500, H), (1700, H)], fill=60)
    cold = cold.filter(ImageFilter.GaussianBlur(200))
    out = Image.composite(Image.new('RGB', (W, H), (70, 90, 130)), out, cold)
    return out


def vignette(img):
    v = Image.radial_gradient('L').resize((W, H))
    v = v.point(lambda x: int(255 - min(255, x * 0.9)))
    black = Image.new('RGB', (W, H), (8, 4, 4))
    return Image.composite(img, black, v)


img = wood()
objects(img)
img = img.filter(ImageFilter.GaussianBlur(16))   # out of focus
img = light(img)
img = vignette(img)
grain = Image.effect_noise((W, H), 10).convert('RGB')   # film grain around 128: added and taken away
img = ImageChops.subtract(ImageChops.add(img, grain.point(lambda v: max(0, v - 128))),
                          grain.point(lambda v: max(0, 128 - v)))
os.makedirs(os.path.dirname(OUT), exist_ok=True)
img.save(OUT, quality=86, optimize=True, progressive=True)
print('wrote', OUT)
