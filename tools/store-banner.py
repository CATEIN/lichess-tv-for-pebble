"""Draws the 720x320 store marketing banner from the captured screenshots.

    python3 tools/store-banner.py      (after tools/store-capture.py for both platforms)
"""
import json
import os

from PIL import Image, ImageDraw, ImageFilter, ImageFont

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STORE = os.path.join(PROJECT, 'store', json.load(open(os.path.join(PROJECT, 'package.json')))['version'])
W, H = 720, 320
BOLD = '/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf'
REGULAR = '/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf'
GREEN = (98, 153, 36)


def background():
    bg = Image.new('RGB', (W, H), (22, 21, 18))
    # Faint chessboard, fading in toward the right where the watches sit.
    tiles = Image.new('RGB', (W, H), (22, 21, 18))
    d = ImageDraw.Draw(tiles)
    sq = 40
    for y in range(0, H, sq):
        for x in range(0, W, sq):
            if (x // sq + y // sq) % 2 == 0:
                d.rectangle((x, y, x + sq - 1, y + sq - 1), fill=(38, 36, 32))
    # 0 at the left (text stays on a plain background) -> ~230 at the right.
    fade = Image.linear_gradient('L').rotate(90, expand=True).transpose(Image.FLIP_LEFT_RIGHT).resize((W, H))
    fade = fade.point(lambda v: max(0, int((v - 70) * 1.25)))
    bg.paste(tiles, (0, 0), fade)
    # Soft vignette.
    vignette = Image.new('L', (W, H), 0)
    ImageDraw.Draw(vignette).ellipse((-200, -260, W + 260, H + 260), fill=255)
    vignette = vignette.filter(ImageFilter.GaussianBlur(80))
    return Image.composite(bg, Image.new('RGB', (W, H), (12, 11, 10)), vignette)


def shadow(canvas, box, radius, blur=14, offset=(0, 8), ellipse=False):
    sh = Image.new('L', canvas.size, 0)
    d = ImageDraw.Draw(sh)
    x0, y0, x1, y1 = box
    box = (x0 + offset[0], y0 + offset[1], x1 + offset[0], y1 + offset[1])
    if ellipse:
        d.ellipse(box, fill=170)
    else:
        d.rounded_rectangle(box, radius, fill=170)
    sh = sh.filter(ImageFilter.GaussianBlur(blur))
    canvas.paste((0, 0, 0), (0, 0), sh)


def time2(canvas, screen, x, y):
    """Pebble Time 2: squared body with rounded corners, buttons on the sides."""
    sw, sh = screen.size
    bez_x, bez_top, bez_bottom = 18, 30, 34
    body = (x, y, x + sw + 2 * bez_x, y + sh + bez_top + bez_bottom)
    shadow(canvas, body, 34)
    d = ImageDraw.Draw(canvas)
    for bx, by in ((body[0] - 5, y + 70), (body[2] - 1, y + 50), (body[2] - 1, y + 120), (body[2] - 1, y + 190)):
        d.rounded_rectangle((bx, by, bx + 6, by + 34), 3, fill=(58, 56, 52))
    d.rounded_rectangle(body, 34, fill=(34, 33, 31), outline=(70, 68, 64), width=2)
    d.rounded_rectangle((body[0] + 6, body[1] + 6, body[2] - 6, body[3] - 6), 28, fill=(10, 10, 10))
    canvas.paste(screen.convert('RGB'), (x + bez_x, y + bez_top))


def round2(canvas, screen, cx, cy, size):
    """Pebble Round 2: round body around a circular screen (resampled to size)."""
    scr = screen.convert('RGBA').resize((size, size), Image.LANCZOS)
    ring = 22
    body = (cx - size // 2 - ring, cy - size // 2 - ring, cx + size // 2 + ring, cy + size // 2 + ring)
    shadow(canvas, body, 0, ellipse=True)
    d = ImageDraw.Draw(canvas)
    d.rounded_rectangle((body[2] - 3, cy - 52, body[2] + 4, cy - 20), 3, fill=(58, 56, 52))
    d.rounded_rectangle((body[2] - 3, cy + 20, body[2] + 4, cy + 52), 3, fill=(58, 56, 52))
    d.ellipse(body, fill=(34, 33, 31), outline=(70, 68, 64), width=2)
    d.ellipse((body[0] + 8, body[1] + 8, body[2] - 8, body[3] - 8), fill=(10, 10, 10))
    mask = Image.new('L', (size, size), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, size - 1, size - 1), fill=255)
    canvas.paste(scr.convert('RGB'), (cx - size // 2, cy - size // 2), mask)


def main():
    img = background()

    # Watches: Round 2 behind, Time 2 in front.
    round2(img, Image.open(STORE + '/gabbro/1-board.png'), cx=620, cy=176, size=150)
    time2(img, Image.open(STORE + '/emery/3-everything.png'), x=300, y=12)

    d = ImageDraw.Draw(img)
    x = 34
    d.rounded_rectangle((x, 66, x + 10, 76), 3, fill=GREEN)
    d.text((x + 20, 48), 'Lichess TV', font=ImageFont.truetype(BOLD, 42), fill=(240, 240, 238))
    d.text((x, 104), 'Live chess on your wrist', font=ImageFont.truetype(REGULAR, 21), fill=(186, 186, 186))

    feature_font = ImageFont.truetype(REGULAR, 15)
    features = ['TV, broadcasts & streamers', 'Eval bar + best-move arrows', 'QR code to open the game']
    for i, text in enumerate(features):
        fy = 156 + i * 30
        d.ellipse((x, fy + 6, x + 8, fy + 14), fill=GREEN)
        d.text((x + 18, fy), text, font=feature_font, fill=(214, 214, 212))

    d.text((x, 272), 'Pebble Time 2 & Round 2  ·  Unofficial app', font=ImageFont.truetype(REGULAR, 12),
           fill=(110, 107, 102))

    img.save(STORE + '/banner-720x320.png')
    print('saved', STORE + '/banner-720x320.png')


if __name__ == '__main__':
    main()
