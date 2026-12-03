# [Lichess TV](https://lichess.org/tv) for [Pebble](https://repebble.com/)
Watch live chess on your wrist! Lichess TV, live broadcasts and streamers' games on a Pebble Time 2, Pebble Round 2 or Pebble 2 Duo.

<p>
  <img src="store/1.2.0/emery/2-views.gif" alt="Switching between the board, info and analysis views" width="200">
  <img src="store/1.2.0/emery/5-qr-flip.gif" alt="The board flipping into a QR code of the game" width="200">
  <img src="store/1.2.0/gabbro/4-result.png" alt="Analysis view on Pebble Round 2" width="200">
</p>

Get it on the [Pebble app store](https://apps.repebble.com/lichess-tv_42e5e2cf8c1e4dcdac540555).

## Features
- **Lichess TV** (every channel), **live broadcasts** (pick a tournament, then a game) and **streamers**' current games
- **Lookup player**: say a name into the watch (main menu), pick the match, and follow that player's games as they start
- Every move as it happens, with names, titles, ratings, head-to-head score and live clocks
- Three views, switched with DOWN: board, board + player info, and an **analysis view** with the players above and below a smaller board, an **eval bar** and the engine's **top 3 moves**
- **Best-move arrow**, like on Lichess (on / analysis view only / off)
- Evals from Lichess (broadcast PGNs and cloud evals), or **Stockfish 19 running on your phone**, or chess-api.com / stockfish.online - no account needed
- **Game results** next to each rating: who won and how (resigned, out of time, checkmate, draw...)
- **UP + DOWN** flips every square of the board around, one after another, into a **QR code** of the game - scan it to open the game on your phone
- Pause and step back through earlier moves (hold SELECT)
- A spinning-piece loader while switching channels or connecting: each turn ends on a different piece
- 41 of Lichess's piece sets, 9 board themes, dark/light theme, dimmable backlight
- Shortcuts: hold UP for the main menu, hold DOWN for settings; double-press SELECT (or flick your wrist, if enabled) to flip the board
- **Pebble 2 Duo** (black & white, 144x168): a full-width board with dithered dark squares and 25 of the most popular piece sets redrawn in 1-bit
- **Plugin**: watchfaces, dashboard tiles and the phone's assistant can show Lichess TV without opening the app - see below

## Plugin
The app carries a Pebble plugin (`src/plugin/index.js`, declared under `pebble.plugin` in `package.json`) that runs on the phone and serves Lichess data to anything that reads plugin sources:

| Source | Instances | Properties |
|---|---|---|
| `lichess/tv` | the game on the channel the app is set to | `name`, `channel`, `players`, `white`, `black`, `white_rating`, `black_rating`, `status`, `live`, `last_move`, `moves`, `speed`, `opening`, `fen`, `started`, `url` |
| `lichess/channels` | one per TV channel | `name`, `player`, `url` |
| `lichess/streamers` | one per live Lichess streamer | `name`, `live`, `stream_title`, `service`, `url` |
| `lichess/broadcasts` | one per running top broadcast | `name`, `round`, `live`, `starts`, `players`, `url` |

Action `set_channel` (`{"channel": "blitz"}`; `best` is Top Rated) sets which channel the app opens on next time.

```js
// From another app's or watchface's PebbleKit JS:
Pebble.subscribeToSource({ category: 'lichess', item: 'tv',
  onData: function (env) { var game = env.instances[0].properties; /* game.players.shortText.text ... */ } });
```

The plugin shares only `localStorage` with the app's own JS, and both reach the network only through the domains declared in `usesPermissions` (lichess.org, plus stockfish.online and chess-api.com for the optional hosted engines). Plugins need phone app 2.0+ and an SDK 4.44+ build.

## Building
Needs the [Pebble SDK](https://developer.repebble.com) (`pebble` tool).

```sh
pebble build                            # build for Pebble Time 2 (emery), Round 2 (gabbro) and 2 Duo (flint)
pebble install --emulator emery         # run in the emulator
pebble install --phone <phone ip>       # install on your watch through the phone app
```

The build strips the JS source map from the `.pbw` (see `wscript`) - with Stockfish bundled in, it would double the file size and push it past the app store's upload limit.

## Tools
```sh
python3 tools/build-piece-sets.py            # re-download/regenerate every Lichess piece set
python3 tools/build-stockfish.py             # re-download the bundled Stockfish (WebAssembly)
tools/emu-send.py --emulator gabbro --demo   # push a sample game into the emulator
tools/emu-send.py --emulator emery DarkMode=0 WhiteRating:str=2830
~/.local/share/uv/tools/pebble-tool/bin/python tools/store-capture.py emery   # store screenshots/GIFs
python3 tools/store-banner.py                # store banner from those screenshots
```

- `build-piece-sets.py` writes one sprite sheet per piece set per board size to `resources/images/pieces/{big,biggest,small,round,round_small,duo,duo_small}/` (the `duo` ones only for the sets in `DUO_SETS`, redrawn in 1-bit with a white halo and stored pre-decoded for the Duo's black & white screen and small heap), plus `src/c/piece_sets.h`, `src/pkjs/piece_sets.js`, the `PIECES_*` entries in `package.json` and the piece credits. Only append new sets to its list - the index is what gets saved on the watch.
- `emu-send.py` sends AppMessages by key name. It's the easiest way to test the watch UI, since the emulator can't follow Lichess's never-ending live feeds itself.

## Project layout
```
src/c/lichess-tv.c       the watch app
src/c/piece_sets.h       piece set table (generated)
src/pkjs/index.js        phone side: Lichess streams, evals, settings page
src/plugin/index.js      phone-side plugin serving lichess/* sources to other apps
src/pkjs/phone_engine.js runs Stockfish in a Web Worker on the phone
src/pkjs/stockfish_engine.js, qrcode.js, piece_sets.js   bundled/generated modules
resources/               piece sprite sheets, icons
tools/                   the scripts above
store/                   app store screenshots, GIFs, banner and text per release
```

## Credits and licenses
The app's own code is MIT licensed (see [LICENSE](LICENSE)). It bundles third-party work under its own licenses:
- **Stockfish 19** via [stockfish.js](https://github.com/nmrugg/stockfish.js) (`src/pkjs/stockfish_engine.js`) - GPLv3
- **[qrcode-generator](https://github.com/kazuhikoarase/qrcode-generator)** (`src/pkjs/qrcode.js`) - MIT
- **Piece sets** from [Lichess](https://github.com/lichess-org/lila/tree/master/public/piece) - various authors and licenses (GPL, CC BY-NC-SA, CC BY, MIT...), listed in [resources/images/pieces/CREDITS.md](resources/images/pieces/CREDITS.md)

Uses the public [Lichess API](https://lichess.org/api). Unofficial - not made by or affiliated with Lichess.org.

## Notes
Things I still want to add:
- "login" via users pasting an API token in settings
