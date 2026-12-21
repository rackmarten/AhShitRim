"""Writes asr_dance.cs, the CLEO script scenarios/cleo-scripts.json needs, into the folder given.

There is no CLEO compiler on the test desktop, so the script is assembled here byte by byte (a CLEO4 .cs file is plain
San Andreas script code). What it does, in San Andreas's own script commands:

    wait 0
    0@ = the player's character (GET_PLAYER_CHAR 0)
    wait 500
    REQUEST_ANIMATION "DANCING", wait 1500
    TASK_PLAY_ANIM 0@ "dnce_M_a" "DANCING" 4.0 looping
    loop: wait 250

Nothing in it needs a key, a file or a car, so with CLEO's scripts running CJ dances at once and keeps on dancing.

Usage: python scripts/cleo-test-script.py <folder>     (the test San Andreas's cleo folder)
"""
import os
import struct
import sys


def i8(v):
    return b'\x04' + struct.pack('<b', v)


def i16(v):
    return b'\x05' + struct.pack('<h', v)


def i32(v):
    return b'\x01' + struct.pack('<i', v)


def f32(v):
    return b'\x06' + struct.pack('<f', v)


def short_string(text):
    raw = text.encode()
    return b'\x0e' + bytes([len(raw)]) + raw


def local(n):
    return b'\x03' + struct.pack('<H', n)


def op(code, *args):
    return struct.pack('<H', code) + b''.join(args)


def dance():
    code = bytearray()
    code += op(0x0001, i8(0))                    # WAIT 0
    code += op(0x01F5, i8(0), local(0))          # GET_PLAYER_CHAR 0 -> 0@
    code += op(0x0001, i16(500))                 # WAIT 500
    code += op(0x04ED, short_string('DANCING'))  # REQUEST_ANIMATION
    code += op(0x0001, i16(1500))                # WAIT 1500
    code += op(0x0605, local(0), short_string('dnce_M_a'), short_string('DANCING'), f32(4.0),
               i8(1), i8(0), i8(0), i8(0), i32(-1))  # TASK_PLAY_ANIM, looping
    loop = len(code)
    code += op(0x0001, i16(250))                 # WAIT 250
    code += op(0x0002, i32(-loop))               # GOTO loop (negative: from the script's start)
    return bytes(code)


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    path = os.path.join(sys.argv[1], 'asr_dance.cs')
    with open(path, 'wb') as out:
        out.write(dance())
    print(path)
