"""Squeezed samples (squeeze.h): the ARM code reads what the page's decoder says, bit for bit, wherever it is asked to begin.

    ./build-all.sh && node tools/squeeze_case.mjs sdk/build/twelveson/twelveson.bin /tmp/sq.img /tmp/sq.json && python3 tools/test_squeeze.py
"""
import json
import random
import struct
import subprocess
import sys

from emu import FLASH, Board
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import *

img = open("/tmp/sq.img", "rb").read(); want = json.load(open("/tmp/sq.json")); ELF = "sdk/build/twelveson/twelveson.elf"
sym = {l.split()[2]: int(l.split()[0], 16) for l in subprocess.check_output(["arm-none-eabi-nm", ELF], text=True).splitlines() if len(l.split()) == 3}
b = Board(img, False, False, False); uc = b.uc; uc.mem_write(FLASH, img); R = 0x20006000; STOP = FLASH + 0x17FE0
uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
count = [0]; uc.hook_add(UC_HOOK_CODE, lambda *a: count.__setitem__(0, count[0] + 1), begin=sym["sq_run"], end=sym["sq_run"] + 1000)


def call(i):
    uc.reg_write(UC_ARM_REG_SP, R - 64); uc.reg_write(UC_ARM_REG_R0, R); uc.reg_write(UC_ARM_REG_R1, i); uc.reg_write(UC_ARM_REG_LR, STOP | 1)
    at = struct.unpack("<i", uc.mem_read(R + 8, 4))[0]
    if not 0 <= at - i <= 3: uc.emu_start(sym["read_squeezed"] | 1, STOP); at = struct.unpack("<i", uc.mem_read(R + 8, 4))[0]
    return struct.unpack("<h", uc.mem_read(R + 16 + 4 + 2 * (3 - (at - i)), 2))[0] & ~15                     # as read_sample does


ok = bad = 0; random.seed(4)
for n, w in enumerate(want):
    if not w: continue
    at, length, loop = struct.unpack_from("<3I", img, 0x17000 + 32 + 32 * n + 8); pcm = w["pcm"]; wrong = 0; asked = 0
    def begin(mark=-1): uc.mem_write(R, struct.pack("<IIii", FLASH + at, 4, -1, mark) + bytes(56))
    begin(); count[0] = 0; few = min(length, 6000)
    for i in range(few): wrong += call(i) != pcm[i]
    asked += few; cost = count[0] / few
    for _ in range(25):                             # from anywhere, up to four octaves up
        begin(); i, step = random.randrange(length), random.choice([1, 2, 3, 5, 16, 700])
        for _ in range(60):
            if i < length: wrong += call(i) != pcm[i]; asked += 1
            i += step
    for _ in range(12):                             # round and round a loop: back to the mark, past it, near a key and a block
        lo = random.randrange(length); hi = min(length, lo + random.choice([16, 100, 121, 1919, 2500])); i = random.randrange(lo + 1); begin(lo)
        for _ in range(400):
            wrong += call(i) != pcm[i]; asked += 1; i += random.choice([1, 1, 2, 9])
            if i >= hi: i = lo + (i - hi) % (hi - lo)
    ok += not wrong; bad += bool(wrong)
    print("  ok   " if not wrong else "  FALLA ", f"{w['name']:9s} {length:6d} muestras en {w['bytes']:5d} bytes, {8 * w['bytes'] / length:.2f} bits; {asked} lecturas, {wrong} distintas, {cost:.0f} instrucciones cada una", flush=True)
print(f"\n{ok} bien, {bad} mal"); sys.exit(bad > 0)
