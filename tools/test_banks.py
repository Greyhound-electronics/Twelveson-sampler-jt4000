"""Two kits in the synth, and clearing every pattern.
    node tools/kits_case.mjs sdk/build/twelveson/twelveson.bin /tmp/two.img && python3 tools/test_banks.py [/tmp/two.img] [one kit's image]"""
import ctypes as C, struct, sys
import numpy as np
from step import Synth
A = open(sys.argv[1] if len(sys.argv) > 1 else "/tmp/two.img", "rb").read(); ONE = open(sys.argv[2] if len(sys.argv) > 2 else "sdk/build/twelveson/twelveson.img", "rb").read(); ok = bad = 0
def check(n, c, x=""):
    global ok, bad; ok += bool(c); bad += not c; print(("  ok   " if c else "  FALLA ") + n, x)
def boot(img, rom=None):
    def setup(s):
        C.memmove(s.l.jt_step_flash(), img, len(img))
        if rom: C.memmove(s.l.jt_step_eeprom(), rom, len(rom))
    s = Synth("twelveson", setup); s.raw = 1; s.run(3000); return s
def key(s, k, ms=60, after=500): s.keys(k); a = s.run(ms); s.keys(); return np.concatenate([a, s.run(after)])
def use(s, k): s.down("settings"); s.run(80); s.keys(k); s.run(80); s.keys(); s.run(60); s.up("settings"); s.run(1000)
def hold(s, b, ms): s.down("select"); s.run(80); s.down(b); s.run(ms); s.up(b); s.run(60); s.up("select"); s.run(1000)
bank = lambda s: s.l.app_pad() >> 4
s = boot(A); s.tap("settings"); s.run(200); a1, a16 = key(s, 0), key(s, 15); use(s, 1); s.show("kit 2"); b1, b16 = key(s, 0), key(s, 15)
n = 6000; 
def same(x, y):                                     # wherever in the block the hit fell
    f = np.fft.irfft(np.fft.rfft(x[:n], 2 * n) * np.conj(np.fft.rfft(y[:n], 2 * n))); return float(f.max() / np.sqrt((x[:n]**2).sum() * (y[:n]**2).sum() + 1e-12))
check("SETTINGS + 2: el kit 2, con los mismos sonidos al reves", bank(s) == 1 and same(a1, b16) > .9 and same(a16, b1) > .9 and same(a1, b1) < .8, f"{same(a1, b16):.3f} {same(a1, b1):.3f}")
s.tap("settings"); s.tap("settings"); s.tap("settings"); s.show("parametro KIT"); s.turn(-1); check("con SELECT tambien", bank(s) == 0); s.turn(9); check("y para arriba", bank(s) == 1); s.turn(-9); check("y no pasa del primero", bank(s) == 0)
use(s, 1); s.tap("select"); s.run(500); a = s.run(600); check("los patterns siguen con el kit nuevo", abs(a).max() > .05); use(s, 0); check("se cambia mientras suena", bank(s) == 0 and abs(s.run(800)).max() > .05); s.tap("select"); use(s, 1)
hold(s, "settings", 1300); rom = C.string_at(s.l.jt_step_eeprom(), 0x8000); t = boot(A, rom); check("guardado: al prender vuelve al kit 2", bank(t) == 1); check("y suena el", same(b1, key(t, 0)) > .9)
s.tap("osc"); s.tap("settings"); s.run(100); s.tap("select"); s.run(200); s.show("samplear en el kit 2"); check("solo el primero acepta grabaciones", not s.l.app_pad() >> 4 == 0)
import os
if os.path.exists("/tmp/four.img"): s = boot(open("/tmp/four.img", "rb").read()); s.tap("settings"); use(s, 1); check("un .bin de v9 con cuatro: usa los dos primeros", bank(s) == 1 and same(b1, key(s, 0)) > .9)
s = boot(A); s.tap("settings"); use(s, 1); use(s, 2); check("la tecla 3 no cambia de kit", bank(s) == 1)
s = boot(ONE); s.tap("settings"); use(s, 1); check("con un solo kit, los otros no existen", bank(s) == 0); x = key(s, 0); check("y sigue sonando", abs(x).max() > .1)
s = boot(ONE); use(s, 0); s.tap("arp"); hold(s, "amp", 1400); s.show("un pattern"); s.tap("select"); a = s.run(900); s.tap("select"); check("un segundo borra uno", abs(a).max() < .01)
s.down("select"); s.run(60); s.keys(1); s.run(60); s.keys(); s.up("select"); s.run(900); s.tap("select"); a = s.run(900); s.tap("select"); check("y los demas quedan", abs(a).max() > .05)
s.down("select"); s.run(80); s.down("amp"); s.run(2200); s.show("siguiendo"); s.run(1300); s.show("tres segundos"); s.up("amp"); s.run(60); s.up("select"); s.run(1000); q = []
for p in range(3):
    s.down("select"); s.run(60); s.keys(p); s.run(60); s.keys(); s.up("select"); s.run(900); s.tap("select"); q.append(abs(s.run(700)).max()); s.tap("select")
check("tres segundos los borra todos", max(q) < .01, q); t = boot(ONE, C.string_at(s.l.jt_step_eeprom(), 0x8000)); t.tap("select"); check("sin guardar, vuelven al prender", abs(t.run(900)).max() > .05)
print(f"\n{ok} bien, {bad} mal"); sys.exit(bad > 0)
