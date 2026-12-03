#!/usr/bin/env python3
"""Regenerates the bundled chess piece sets from Lichess's GitHub.

For every set in PIECE_SETS below this downloads the 12 piece images from
lichess-org/lila (public/piece/<set>), rasterizes them (rsvg-convert for
SVG, Pillow for the few raster sets) and packs each set into ONE sprite
sheet per board size - 6 columns x 2 rows, in the order
    wK wQ wR wB wN wP
    bK bQ bR bB bN bP
(matching piece_char_to_index in lichess-tv.c). One sheet per set is ~1.2KB
on the watch versus ~2.8KB as 12 separate images, so every set fits well
inside the 256KB per-platform app store resource limit.

Sizes (piece pixels; the cburnett art has ~3px of transparent margin, so
these deliberately run a little larger than the board squares):
    big          26px  emery, 24px squares
    biggest      27px  emery, 25px squares (edge to edge)
    small        21px  emery, 19px squares ("everything view")
    round        24px  gabbro, 22px squares
    round_small  18px  gabbro, 17px squares ("everything view")
    duo          20px  flint, 18px squares (Pebble 2 Duo: 144x168, black & white)
    duo_small    13px  flint, 12px squares ("everything view")

The flint sheets are 1-bit (black, white, transparent) - see to_1bit.

Writes:
    resources/images/pieces/{big,biggest,small,round,round_small}/<set>.png
    package.json         (PIECES_* bitmap resources, replacing old ones)
    src/c/piece_sets.h   (names + resource ID tables for the watch)
    src/pkjs/piece_sets.js (names for the phone config page)
    resources/images/pieces/CREDITS.md

Needs rsvg-convert and Pillow. Downloads are cached in tools/.piece-cache.

Set order is the index stored on the watch/phone (MESSAGE_KEY_PieceSet),
so only ever APPEND new sets - never reorder or remove existing ones.
"""
import json
import os
import subprocess
import sys
import urllib.error
import urllib.request
from io import BytesIO

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CACHE = os.path.join(ROOT, 'tools', '.piece-cache')
OUT = os.path.join(ROOT, 'resources', 'images', 'pieces')
RAW_BASE = 'https://raw.githubusercontent.com/lichess-org/lila/master/public/piece/'

PIECES = ['wK', 'wQ', 'wR', 'wB', 'wN', 'wP', 'bK', 'bQ', 'bR', 'bB', 'bN', 'bP']

# (resource suffix, piece px, platform)
SIZES = [('big', 26, 'emery'), ('biggest', 27, 'emery'), ('small', 21, 'emery'),
         ('round', 24, 'gabbro'), ('round_small', 18, 'gabbro'),
         ('duo', 20, 'flint'), ('duo_small', 13, 'flint')]

# The Duo's 1-bit screen gets the most popular sets that still read at 20px
# and 13px in black and white. Left out: gimmicks (disguised, letter, mono,
# xkcd...) and sets that stay muddy (firi, pixel). Order follows PIECE_SETS.
DUO_SETS = ('cburnett', 'alpha', 'california', 'cardinal', 'celtic', 'chess7',
            'chessnut', 'companion', 'dubrovny', 'fantasy', 'fresca', 'gioco',
            'governor', 'icpieces', 'kosal', 'leipzig', 'maestro', 'merida',
            'mpchess', 'pirouetti', 'reillycraig', 'riohacha', 'spatial',
            'staunty', 'tatiana')


def sets_for(platform):
    return [s for s in PIECE_SETS if platform != 'flint' or s[0] in DUO_SETS]


# On the Duo every white piece is rebuilt from its black piece's silhouette
# (see white_from_black): thin white-piece outlines fill in solid at 20px.
# cburnett keeps its own white king, rook, knight and pawn, which convert
# cleanly, and gets hand-tuned details for the queen and bishop: rows whose
# inside is filled black, and single black pixels, per size.
DUO_WHITE_DETAILS = {
    20: {'wQ': {'rows': [15], 'pixels': []},
         'wB': {'rows': [11], 'pixels': [(9, 7), (10, 7), (9, 8), (10, 8)]}},
    13: {'wQ': {'rows': [], 'pixels': []},
         'wB': {'rows': [7], 'pixels': [(6, 5)]}},
}

# Which platform macro guards each platform's resource ID tables.
PLATFORM_GUARDS = {'emery': 'PBL_PLATFORM_EMERY', 'gabbro': 'PBL_PLATFORM_GABBRO',
                   'flint': 'PBL_PLATFORM_FLINT'}

# (lila directory, author, license) - from lila's COPYING.md. cburnett
# first since index 0 is the default; append-only after that.
PIECE_SETS = [
    ('cburnett', 'Colin M.L. Burnett', 'GPLv2+'),
    ('alpha', 'Eric Bentzen', 'Free for personal non-commercial use'),
    ('anarcandy', 'caderek', 'CC BY-NC-SA 4.0'),
    ('caliente', 'avi', 'CC BY-NC-SA 4.0'),
    ('california', 'Jerry S.', 'CC BY-NC-SA 4.0'),
    ('cardinal', 'sadsnake1', 'CC BY-NC-SA 4.0'),
    ('celtic', 'Maurizio Monge', 'MIT'),
    ('chess7', 'Style-7', 'Freeware'),
    ('chessnut', 'Alexis Luengas', 'Apache 2.0'),
    ('companion', 'David L. Brown', 'Freeware'),
    ('cooke', 'fejfar', 'CC BY-NC-SA 4.0'),
    ('disguised', 'danegraphics', 'CC BY-NC-SA 4.0'),
    ('dubrovny', 'sadsnake1', 'CC BY-NC-SA 4.0'),
    ('fantasy', 'Maurizio Monge', 'MIT'),
    ('firi', 'James Faure', 'CC BY 4.0'),
    ('fresca', 'sadsnake1', 'CC BY-NC-SA 4.0'),
    ('gioco', 'sadsnake1', 'CC BY-NC-SA 4.0'),
    ('governor', 'unknown', 'Not listed in lila COPYING.md'),
    ('horsey', 'cham, michael1241', 'CC BY-NC-SA 4.0'),
    ('icpieces', 'sadsnake1', 'CC BY-NC-SA 4.0'),
    ('kiwen-suwi', 'neverRare', 'CC BY 4.0'),
    ('kosal', 'unknown', 'Not listed in lila COPYING.md'),
    ('leipzig', 'Armando Hernandez Marroquin', 'Freeware'),
    ('letter', 'usolando', 'AGPLv3+'),
    ('maestro', 'sadsnake1', 'CC BY-NC-SA 4.0'),
    ('merida', 'Armando Hernandez Marroquin', 'GPLv2+'),
    ('minimal-warmth', 'blunder_reign', 'CC BY-NC-SA 4.0'),
    ('monarchy', 'slither77', 'CC BY-NC-SA 4.0'),
    ('mono', 'Thibault Duplessis and Colin M.L. Burnett', 'GPLv2+'),
    ('mpchess', 'Maxime Chupin', 'GPLv3+'),
    ('papercut', 'Nikolay Anzarov', 'CC BY 4.0'),
    ('pirouetti', 'pirouetti', 'AGPLv3+'),
    ('pixel', 'therealqtpi', 'AGPLv3+'),
    ('reillycraig', 'Reilly Craig', 'Not specified in lila COPYING.md'),
    ('rhosgfx', 'RhosGFX', 'CC0 1.0'),
    ('riohacha', 'unknown', 'Not specified in lila COPYING.md'),
    ('spatial', 'Maurizio Monge', 'MIT'),
    ('staunty', 'sadsnake1', 'CC BY-NC-SA 4.0'),
    ('tatiana', 'sadsnake1', 'CC BY-NC-SA 4.0'),
    ('totoy', 'Kosal Sen', 'CC BY 4.0'),
    ('xkcd', 'Randall Munroe', 'CC BY-NC-SA 2.5'),
    # Deliberately NOT included: shahi-ivory-brown - its license (Şahî Chess
    # & Shatranj Font License v1.0) forbids derivatives/modification, and
    # resizing + reducing to the watch's 64 colors is exactly that.
]

# Pebble's 64-color palette: 2 bits per channel.
LEVELS = (0, 85, 170, 255)
# Pixels whose channels differ by less than this are treated as gray. The
# SDK's own nearest-color reduction rounds each channel independently, so a
# barely-warm off-white like (220, 205, 200) would come out pink
# (255, 170, 170) - snapping near-grays to true gray first avoids that
# speckling on sets with soft shading (cardinal, dubrovny, maestro...).
GRAY_SPREAD = 48


def display_name(set_id):
    return ' '.join(w.capitalize() for w in set_id.split('-'))


def resource_name(set_id, size):
    return 'PIECES_%s_%s' % (set_id.upper().replace('-', '_'), size.upper())


def fetch(url):
    try:
        with urllib.request.urlopen(url, timeout=30) as r:
            return r.read()
    except urllib.error.HTTPError as e:
        if e.code == 404:
            return None
        raise


def fetch_cached(set_id, filename):
    path = os.path.join(CACHE, set_id, filename)
    if os.path.exists(path):
        return open(path, 'rb').read()
    data = fetch(RAW_BASE + set_id + '/' + filename)
    # Git symlinks come back as a tiny file holding the target's name
    # (e.g. every "disguised" piece points at w.svg / b.svg).
    if data is not None and len(data) < 64 and not data.lstrip().startswith(b'<'):
        data = fetch(RAW_BASE + set_id + '/' + data.decode().strip())
    if data is not None:
        os.makedirs(os.path.dirname(path), exist_ok=True)
        open(path, 'wb').write(data)
    return data


def load_piece(set_id, piece, px):
    # Most sets are wK.svg etc; "mono" has one colorless K.svg per type,
    # and "monarchy" is only published as .webp.
    for filename in (piece + '.svg', piece[1] + '.svg', piece + '.webp'):
        data = fetch_cached(set_id, filename)
        if data is None:
            continue
        if filename.endswith('.svg'):
            png = subprocess.run(['rsvg-convert', '-w', str(px), '-h', str(px)],
                                 input=data, capture_output=True, check=True).stdout
            return Image.open(BytesIO(png)).convert('RGBA')
        return Image.open(BytesIO(data)).convert('RGBA').resize((px, px), Image.LANCZOS)
    sys.exit('No image found for %s/%s' % (set_id, piece))


PALETTE = [(r, g, b) for r in LEVELS for g in LEVELS for b in LEVELS]
_nearest_cache = {}


def nearest_color(rgb):
    # Plain distance plus a penalty for changing the color's *direction*
    # (its r-g and g-b differences), so a warm cream midtone like
    # (215, 200, 150) lands on gray/cream instead of jumping to pink
    # (255, 170, 170) - dubrovny's gradient shading did exactly that.
    if rgb not in _nearest_cache:
        r, g, b = rgb

        def cost(p):
            pr, pg, pb = p
            return ((r - pr) ** 2 + (g - pg) ** 2 + (b - pb) ** 2 +
                    ((r - g) - (pr - pg)) ** 2 + ((g - b) - (pg - pb)) ** 2)
        _nearest_cache[rgb] = min(PALETTE, key=cost)
    return _nearest_cache[rgb]


def quantize(img):
    out = []
    for r, g, b, a in img.getdata():
        if a == 0:
            out.append((0, 0, 0, 0))
            continue
        if max(r, g, b) - min(r, g, b) < GRAY_SPREAD:
            r = g = b = (r * 299 + g * 587 + b * 114) // 1000
        out.append(nearest_color((r, g, b)) + (a,))
    img.putdata(out)
    return img


# --- 1-bit sheets (flint) ---------------------------------------------------
#
# Plain thresholding falls apart on a black & white screen at these sizes:
# white pieces' thin outlines break up and black pieces vanish into the
# dithered dark squares. So each piece is redrawn from its silhouette:
#   - the silhouette is every pixel at least ALPHA_CUT opaque;
#   - a light piece is white inside a forced 1px black outline, keeping
#     only its clearly dark interior lines;
#   - a dark piece is solid black, keeping only clearly light interior
#     details;
#   - every piece gets a 1px white halo, which is what keeps black pieces
#     (and the white pieces' outlines) readable on the dithered squares.
# "Light" is judged from the art itself rather than from wX/bX, so a set
# like "mono" that draws both sides alike stays alike.
ALPHA_CUT = 96
WHITE_DETAIL_MAX = 110   # a light piece's interior pixel darker than this stays black
BLACK_DETAIL_MIN = 170   # a dark piece's interior pixel lighter than this stays white
ONE_BIT = {'transparent': (0, 0, 0, 0), 'black': (0, 0, 0, 255), 'white': (255, 255, 255, 255)}


def to_1bit(img):
    w, h = img.size
    px = img.load()
    solid = [[px[x, y][3] >= ALPHA_CUT for x in range(w)] for y in range(h)]

    def lum(x, y):
        r, g, b, _ = px[x, y]
        return (r * 299 + g * 587 + b * 114) // 1000

    def inside(x, y):
        return 0 <= x < w and 0 <= y < h and solid[y][x]

    opaque = [lum(x, y) for y in range(h) for x in range(w) if solid[y][x]]
    light_piece = bool(opaque) and sum(opaque) / len(opaque) >= 128

    out = Image.new('RGBA', (w, h), ONE_BIT['transparent'])
    o = out.load()
    for y in range(h):
        for x in range(w):
            if solid[y][x]:
                edge = not all(inside(x + dx, y + dy) for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)))
                if light_piece:
                    black = edge or lum(x, y) < WHITE_DETAIL_MAX
                else:
                    black = edge or lum(x, y) <= BLACK_DETAIL_MIN
                o[x, y] = ONE_BIT['black' if black else 'white']
            elif any(inside(x + dx, y + dy) for dx in (-1, 0, 1) for dy in (-1, 0, 1)):
                o[x, y] = ONE_BIT['white']
    return out


def white_from_black(black, details):
    """A white piece in the black piece's outline: cburnett's white queen and
    bishop are made of 1px lines at 20px, which the 1-bit outline turns
    almost solid black. The black piece's silhouette is bolder, so keep its
    edge black, make its inside white, and add back a few details."""
    w, h = black.size
    px = black.load()
    solid = [[px[x, y] == ONE_BIT['black'] for x in range(w)] for y in range(h)]

    def inside(x, y):
        return 0 <= x < w and 0 <= y < h and solid[y][x]

    out = black.copy()
    o = out.load()
    for y in range(h):
        for x in range(w):
            if not solid[y][x]:
                continue
            edge = not all(inside(x + dx, y + dy) for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)))
            black_px = edge or y in details['rows'] or (x, y) in details['pixels']
            o[x, y] = ONE_BIT['black' if black_px else 'white']
    return out


def build_sheet(set_id, px, platform):
    sheet = Image.new('RGBA', (px * 6, px * 2), (0, 0, 0, 0))
    images = {}
    for i, piece in enumerate(PIECES):
        img = load_piece(set_id, piece, px)
        if platform == 'flint':
            img = to_1bit(img)
        images[piece] = img
    if platform == 'flint':
        if set_id == 'cburnett':
            fixes = DUO_WHITE_DETAILS[px]
        else:
            fixes = {p: {'rows': [], 'pixels': []} for p in PIECES[:6]}
        for piece, details in fixes.items():
            images[piece] = white_from_black(images['b' + piece[1]], details)
    for i, piece in enumerate(PIECES):
        sheet.paste(images[piece], ((i % 6) * px, (i // 6) * px))
    return sheet if platform == 'flint' else quantize(sheet)


def write_package_json():
    path = os.path.join(ROOT, 'package.json')
    pkg = json.load(open(path))
    media = pkg['pebble']['resources']['media']
    keep = [m for m in media
            if not m['name'].startswith('IMAGE_PIECE_') and not m['name'].startswith('PIECES_')]
    sheets = []
    for set_id, _, _ in PIECE_SETS:
        for size, _, platform in SIZES:
            if set_id not in [s for s, _, _ in sets_for(platform)]:
                continue
            sheet = {
                'type': 'bitmap',
                'name': resource_name(set_id, size),
                'file': 'images/pieces/%s/%s.png' % (size, set_id),
                'targetPlatforms': [platform],
            }
            if platform == 'flint':
                # Stored already decoded: decoding a PNG needs a scratch
                # buffer the Duo's heap can't spare once the app is running,
                # so switching sets there failed. 2 bits: black, white, clear.
                sheet['memoryFormat'] = '2BitPalette'
                sheet['storageFormat'] = 'pbi'
            sheets.append(sheet)
    pkg['pebble']['resources']['media'] = sheets + keep
    with open(path, 'w') as f:
        json.dump(pkg, f, indent=2, ensure_ascii=False)
        f.write('\n')


def write_c_header():
    lines = [
        '// Generated by tools/build-piece-sets.py - do not edit by hand.',
        '#pragma once',
        '',
        '#define NUM_PIECE_SETS %d' % len(PIECE_SETS),
        '',
        'static const char *const s_piece_set_names[NUM_PIECE_SETS] = {',
    ]
    lines += ['    "%s",' % display_name(s) for s, _, _ in PIECE_SETS]
    lines.append('};')
    indices = {s: i for i, (s, _, _) in enumerate(PIECE_SETS)}
    lines += ['', '#if defined(PBL_PLATFORM_FLINT)',
              '// The Duo has a subset of the sets: their indices, in picker order.',
              '#define NUM_DUO_PIECE_SETS %d' % len(DUO_SETS),
              'static const uint8_t s_duo_piece_sets[NUM_DUO_PIECE_SETS] = {']
    lines += ['    %d,  // %s' % (indices[s], s) for s, _, _ in sets_for('flint')]
    lines += ['};', '#endif']
    for size, _, platform in SIZES:
        guard = PLATFORM_GUARDS[platform]
        sets = sets_for(platform)
        count = 'NUM_PIECE_SETS' if len(sets) == len(PIECE_SETS) else 'NUM_DUO_PIECE_SETS'
        lines += ['', '#if defined(%s)' % guard,
                  'static const uint32_t s_piece_set_%s_ids[%s] = {' % (size, count)]
        lines += ['    RESOURCE_ID_%s,' % resource_name(s, size) for s, _, _ in sets]
        lines += ['};', '#endif']
    open(os.path.join(ROOT, 'src', 'c', 'piece_sets.h'), 'w').write('\n'.join(lines) + '\n')


def write_js_module():
    names = ',\n'.join("  '%s'" % display_name(s) for s, _, _ in PIECE_SETS)
    open(os.path.join(ROOT, 'src', 'pkjs', 'piece_sets.js'), 'w').write(
        '// Generated by tools/build-piece-sets.py - do not edit by hand.\n'
        '// Index = MESSAGE_KEY_PieceSet value (same order as src/c/piece_sets.h).\n'
        'module.exports = [\n' + names + '\n];\n')


def write_credits():
    lines = [
        '# Piece artwork credits',
        '',
        'Every piece set in this app is rasterized from the sets Lichess ships in',
        '[lichess-org/lila](https://github.com/lichess-org/lila/tree/master/public/piece),',
        'resized and reduced to the Pebble\'s 64-color palette (or, for the',
        'black & white Pebble 2 Duo, redrawn in 1-bit) by',
        '`tools/build-piece-sets.py`. Authors and licenses are as listed in',
        'Lichess\'s [COPYING.md](https://github.com/lichess-org/lila/blob/master/COPYING.md);',
        'each converted set remains under its original license.',
        '',
        '| Set | Author | License |',
        '|---|---|---|',
    ]
    lines += ['| %s | %s | %s |' % (display_name(s), a, l) for s, a, l in PIECE_SETS]
    lines += ['', 'The Pebble 2 Duo has %s, each redrawn in 1-bit with its white pieces' % ', '.join(display_name(s) for s in DUO_SETS),
              'traced from the black pieces\' outlines.',
              '', '`shahi-ivory-brown` is not included: its license forbids derivative',
              'or modified versions.']
    open(os.path.join(OUT, 'CREDITS.md'), 'w').write('\n'.join(lines) + '\n')


def main():
    for size, px, _ in SIZES:
        os.makedirs(os.path.join(OUT, size), exist_ok=True)
    for n, (set_id, _, _) in enumerate(PIECE_SETS, 1):
        print('[%2d/%d] %s' % (n, len(PIECE_SETS), set_id))
        for size, px, platform in SIZES:
            path = os.path.join(OUT, size, set_id + '.png')
            if set_id not in [s for s, _, _ in sets_for(platform)]:
                if os.path.exists(path):
                    os.remove(path)
                continue
            build_sheet(set_id, px, platform).save(path, optimize=True)
    write_package_json()
    write_c_header()
    write_js_module()
    write_credits()
    print('Done.')


if __name__ == '__main__':
    main()
