#!/usr/bin/env python3
"""Send AppMessages to the running app by key *name*, like index.js does.

Wraps `pebble send-app-message`, which only takes numeric keys, using the
name -> number map the build generates (build/js/message_keys.json - run
`pebble build` first). Works against the emulator or a real watch.

    tools/emu-send.py --emulator gabbro --demo
    tools/emu-send.py --emulator emery DarkMode=0
    tools/emu-send.py --emulator gabbro WhiteName="Magnus Carlsen" WhiteRating:str=2830

Values that look like integers are sent as int32; append ":str" to the key
to force a string (ratings, scores, etc. are strings on the watch side), or
":hex" to send hex digits as a byte array (e.g. GameQr).

Handy when the emulator's phone simulator can't follow a live Lichess feed
itself - its XHR only completes when the response does, and the TV/
broadcast streams never finish.
"""
import argparse
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KEYS_JSON = os.path.join(ROOT, 'build', 'js', 'message_keys.json')

# A mid-game position with every player-info field filled in, for checking
# layout (titles, patron wings, score badges, clocks, last-move highlight).
DEMO = [
    'BoardFEN:str=r.bqkb.rpppp.ppp..n..n......p.......P.....N..N..PPPP.PPPRNBQKB.R',
    'StatusText:str=Blitz • Lichess TV • live',
    'WhiteTitle:str=GM', 'WhiteName:str=TacticalTortoise', 'WhiteRating:str=3201',
    'WhiteScore:str=4.5', 'WhitePatron=1', 'WhiteClockSecs=154',
    'BlackTitle:str=IM', 'BlackName:str=SomeVeryLongUsername_123', 'BlackRating:str=2874',
    'BlackScore:str=1.5', 'BlackPatron=0', 'BlackClockSecs=3725',
    'ActiveColor:str=w', 'LastMove:str=b8c6', 'LastMoveSAN:str=Nc6',
]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--emulator', help='emulator platform (e.g. emery, gabbro)')
    parser.add_argument('--phone', help='phone IP, to send to a real watch instead')
    parser.add_argument('--demo', action='store_true', help='send a sample game with full player info')
    parser.add_argument('pairs', nargs='*', metavar='KEY[:str]=VALUE')
    args = parser.parse_args()

    try:
        keys = json.load(open(KEYS_JSON))
    except OSError:
        sys.exit('No %s - run `pebble build` first.' % KEYS_JSON)

    cmd = ['pebble', 'send-app-message']
    if args.emulator:
        cmd += ['--emulator', args.emulator]
    if args.phone:
        cmd += ['--phone', args.phone]

    ints, strings, byte_arrays = [], [], []
    for pair in (DEMO if args.demo else []) + args.pairs:
        if '=' not in pair:
            sys.exit('Expected KEY=VALUE, got %r' % pair)
        name, value = pair.split('=', 1)
        force_str = name.endswith(':str')
        force_hex = name.endswith(':hex')
        name = name[:-4] if (force_str or force_hex) else name
        if name not in keys:
            sys.exit('Unknown message key %r (see package.json messageKeys)' % name)
        if force_hex:
            byte_arrays.append('%d=%s' % (keys[name], value))
            continue
        try:
            if force_str:
                raise ValueError
            int(value)
            ints.append('%d=%s' % (keys[name], value))
        except ValueError:
            strings.append('%d=%s' % (keys[name], value))

    if not ints and not strings and not byte_arrays:
        sys.exit('Nothing to send - pass KEY=VALUE pairs or --demo.')
    if ints:
        cmd += ['--int'] + ints
    if strings:
        cmd += ['--string'] + strings
    if byte_arrays:
        cmd += ['--bytes'] + byte_arrays
    sys.exit(subprocess.call(cmd, cwd=ROOT))


if __name__ == '__main__':
    main()
