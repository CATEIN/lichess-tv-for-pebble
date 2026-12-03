"""Captures the store screenshots and GIFs from a running emulator.

Run with the pebble-tool Python (it has Pillow and the SDK's colour table):
    ~/.local/share/uv/tools/pebble-tool/bin/python tools/store-capture.py emery|gabbro|flint
The app must already be installed and open on that emulator. Writes
store/<version>/<platform>/*.png|gif. Frames are grabbed through the QEMU
monitor (~30fps), mapped back to the Pebble palette and through the SDK's
LCD colour correction, like  does. The demo game uses
made-up players and a Ruy Lopez position.
"""
import json
import os
import socket
import subprocess
import sys
import tempfile
import threading
import time

from PIL import Image, ImageDraw

from pebble_tool.commands.screenshot import ScreenshotCommand

PROJECT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VERSION = json.load(open(os.path.join(PROJECT, 'package.json')))['version']
OUT = os.path.join(PROJECT, 'store', VERSION)
LEVELS = (0, 85, 170, 255)


def colour_table():
    """The SDK's emulator -> real-LCD colour correction, as a dict."""
    colours = [(r, g, b) for r in LEVELS for g in LEVELS for b in LEVELS]
    row = [c for rgb in colours for c in rgb]
    fixed = ScreenshotCommand._correct_colours(None, [row])[0]
    return {colours[i]: tuple(fixed[i * 3:i * 3 + 3]) for i in range(len(colours))}


COLOURS = colour_table()


def monitor(port, cmd):
    s = socket.create_connection(('127.0.0.1', port), timeout=1)
    s.settimeout(1)
    try:
        s.recv(4096)
    except Exception:
        pass
    s.sendall((cmd + '\n').encode())
    try:
        s.recv(4096)
    except Exception:
        pass
    s.close()


def grab_raw(port, path):
    if os.path.exists(path):
        os.remove(path)
    monitor(port, 'screendump ' + path)
    deadline = time.time() + 1
    while time.time() < deadline:
        if os.path.exists(path) and os.path.getsize(path) > 0:
            time.sleep(0.01)
            return path
        time.sleep(0.003)
    return None


def process(path, round_display, black_and_white=False):
    """Emulator frame -> Pebble palette -> LCD colours. The emulator dims
    its framebuffer when the backlight is off (white = ~100) and not when
    it's on (a button press lights it), so scale by the frame's own peak.
    Black-and-white screens (flint) are thresholded to pure black/white."""
    im = Image.open(path).convert('RGB')
    peak = max(hi for lo, hi in im.getextrema()) or 255
    if black_and_white:
        return im.convert('L').point(lambda v: 255 if v * 2 >= peak else 0).convert('RGB')
    lut = [LEVELS[min(3, int(v * 3.0 / peak + 0.5))] for v in range(256)]
    im = im.point(lut * 3)
    data = [COLOURS.get(p, p) for p in im.get_flattened_data()]
    im.putdata(data)
    if round_display:
        mask = Image.new('L', im.size, 0)
        ImageDraw.Draw(mask).ellipse((0, 0, im.size[0] - 1, im.size[1] - 1), fill=255)
        rgba = im.convert('RGBA')
        rgba.putalpha(mask)
        return rgba
    return im


class Watch:
    def __init__(self, platform):
        self.platform = platform
        versions = json.load(open('/tmp/pb-emulator.json'))[platform]
        info = versions[sorted(versions)[-1]]
        self.port = info['qemu']['monitor']
        self.round = platform == 'gabbro'
        self.bw = platform == 'flint'
        self.tmp = os.path.join(tempfile.gettempdir(), 'lichess-tv-store-frames')
        os.makedirs(self.tmp, exist_ok=True)

    def button(self, action, *buttons):
        subprocess.run(['pebble', 'emu-button', '--emulator', self.platform, action] + list(buttons),
                       cwd=PROJECT, check=True, capture_output=True)

    def hold(self, button, secs=0.9):
        self.button('push', button)
        time.sleep(secs)
        self.button('release', button)

    def send(self, *pairs):
        subprocess.run([os.path.join(PROJECT, 'tools', 'emu-send.py'), '--emulator', self.platform] + list(pairs),
                       cwd=PROJECT, check=True, capture_output=True)

    def still(self, name):
        raw = grab_raw(self.port, os.path.join(self.tmp, 'still.ppm'))
        im = process(raw, self.round, self.bw)
        path = os.path.join(OUT, self.platform, name + '.png')
        os.makedirs(os.path.dirname(path), exist_ok=True)
        im.save(path)
        print('saved', path)

    def gif(self, name, actions, duration, fps=30, hold_last_ms=1500):
        """Records `duration` seconds while running `actions()` in parallel."""
        frames = []
        stop = time.time() + duration

        def capture():
            i = 0
            nxt = time.time()
            while time.time() < stop:
                if time.time() < nxt:
                    time.sleep(nxt - time.time())
                p = grab_raw(self.port, os.path.join(self.tmp, 'f%04d.ppm' % i))
                if p:
                    frames.append((time.time(), p))   # converted after recording
                i += 1
                nxt += 1.0 / fps

        t = threading.Thread(target=capture)
        t.start()
        actions()
        t.join()
        frames = [(ts, process(p, self.round, self.bw)) for ts, p in frames]

        # Collapse runs of identical frames into one longer frame.
        out, times = [], []
        for ts, im in frames:
            if out and im.tobytes() == out[-1].tobytes():
                continue
            out.append(im)
            times.append(ts)
        durations = [max(20, int((times[i + 1] - times[i]) * 1000)) for i in range(len(times) - 1)] + [hold_last_ms]
        path = os.path.join(OUT, self.platform, name + '.gif')
        os.makedirs(os.path.dirname(path), exist_ok=True)
        if self.round:
            # GIF has 1-bit transparency: keep the area outside the circle black.
            out = [Image.alpha_composite(Image.new('RGBA', im.size, (0, 0, 0, 255)), im).convert('RGB') for im in out]
        pal = [im.convert('P', palette=Image.ADAPTIVE, colors=64) for im in out]
        pal[0].save(path, save_all=True, append_images=pal[1:], duration=durations, loop=0, optimize=False, disposal=1)
        print('saved', path, len(out), 'frames')


def fen_board(fen):
    rows = []
    for rank in fen.split()[0].split('/'):
        row = ''
        for ch in rank:
            row += '.' * int(ch) if ch.isdigit() else ch
        rows.append(row)
    return ''.join(rows)


# Ruy Lopez, Closed - after 9.h3 (Black's main lines: Nb8 Breyer, Na5 Chigorin, Be6).
POSITION = 'r1bq1rk1/2p1bppp/p1np1n2/1p2p3/4P3/1BP2N1P/PP1P1PP1/RNBQR1K1 b - - 0 9'
GAME = [
    'BoardFEN:str=' + fen_board(POSITION),
    'StatusText:str=Blitz • Lichess TV • live',
    'WhiteTitle:str=GM', 'WhiteName:str=TacticalTortoise', 'WhiteRating:str=2694',
    'WhiteScore:str=3.5', 'WhitePatron=1', 'WhiteClockSecs=167',
    'BlackTitle:str=IM', 'BlackName:str=EndgameEagle', 'BlackRating:str=2651',
    'BlackScore:str=2.5', 'BlackPatron=0', 'BlackClockSecs=185',
    'ActiveColor:str=b', 'LastMove:str=h2h3', 'LastMoveSAN:str=h3',
    'WhiteFlagged=0', 'BlackFlagged=0', 'GameResult:str=', 'BroadcastActive=0', 'StreamerActive=0',
]
SETTINGS = ['DarkMode=1', 'BoardTheme=0', 'BoardSize=0', 'PieceSet=0', 'EvalBarFlags=15',
            'ShowBestMove=1', 'Backlight=0', 'EvalEngine=0']
EVAL = ['EvalWhite=527', 'EvalText:str=+0.3', 'BestMove:str=c6b8',
        'EvalLines:str=Nb8 +0.3|Na5 +0.4|Be6 +0.4', 'EvalDepth=18', 'EvalBusy=0']
QR_URL = 'https://lichess.org/KjyG1XPc'


def qr_hex():
    js = ("global.localStorage={getItem:()=>null,setItem:()=>{}};let m;"
          "global.Pebble={addEventListener:()=>{},sendAppMessage:(x)=>{m=x}};"
          "global.XMLHttpRequest=function(){this.open=()=>{};this.send=()=>{};};"
          "const api=new Function('require',require('fs').readFileSync('src/pkjs/index.js','utf8')+"
          "'\\nreturn {setGameLink};')(p=>require('./src/pkjs/'+p.replace('./','')));"
          "api.setGameLink('%s');console.log(Buffer.from(m.GameQr).toString('hex'));process.exit(0)" % QR_URL)
    return subprocess.run(['node', '-e', js], cwd=PROJECT, capture_output=True, text=True).stdout.strip()


def main():
    w = Watch(sys.argv[1])
    w.send(*SETTINGS)
    w.send(*GAME)
    w.send(*EVAL)
    w.send('GameQr:hex=' + qr_hex())
    time.sleep(1.5)

    # 1. Board view with the best-move arrow.
    w.still('1-board')

    # 2. GIF: board -> info -> everything (morph + eval bar pop).
    def views():
        time.sleep(0.5)
        w.button('click', 'down')
        time.sleep(1.6)
        w.button('click', 'down')
    # Long enough for the slower emulator button commands to land.
    w.gif('2-views', views, duration=8.0, hold_last_ms=2500)

    # 3. Everything view still.
    w.still('3-everything')

    # 4. Game over in the everything view: result chips.
    w.send('GameResult:str=w:resign', 'StatusText:str=1-0 • Black resigned', 'ActiveColor:str=')
    time.sleep(1.2)
    w.still('4-result')
    w.send('GameResult:str=', 'ActiveColor:str=b', 'StatusText:str=Blitz \u2022 Lichess TV \u2022 live')
    time.sleep(0.5)
    w.button('click', 'down')   # back to the board view
    time.sleep(1.2)

    # 5. GIF: UP + DOWN -> panels flip to the QR code.
    def flip():
        time.sleep(0.6)
        w.button('push', 'up', 'down')
        time.sleep(0.15)
        w.button('release', 'up', 'down')
    w.gif('5-qr-flip', flip, duration=3.2, hold_last_ms=2500)
    w.button('click', 'back')
    time.sleep(1.5)

    # 6. Piece set picker (Settings > Appearance > Piece Set), on Fantasy -
    # row 13 of all the sets, row 9 of the Duo's (DUO_SETS).
    w.hold('down')
    time.sleep(1)
    w.button('click', 'down')        # Backlight -> Appearance
    time.sleep(0.4)
    w.button('click', 'select')
    time.sleep(0.8)
    w.button('click', 'down', '--repeat', '3', '--interval', '150')   # Theme, Status Bar, Animate Flip -> Piece Set
    time.sleep(0.4)
    w.button('click', 'select')
    time.sleep(1)
    w.button('click', 'down', '--repeat', '9' if w.platform == 'flint' else '13', '--interval', '150')
    time.sleep(1.2)
    w.still('6-piece-sets')
    for _ in range(3):
        w.button('click', 'back')
        time.sleep(0.6)


if __name__ == '__main__':
    main()
