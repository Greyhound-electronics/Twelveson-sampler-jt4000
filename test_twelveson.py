"""TWELVESON played by a script: every gesture, sampling over (simulated) USB, and what must come out.

    ./build.sh && python3 tools/test_twelveson.py          # needs numpy and scipy
"""
import ctypes as C
import struct
import sys

import numpy as np
from step import Synth, wav

IMG = open(sys.argv[1] if len(sys.argv) > 1 else "sdk/build/twelveson/twelveson.img", "rb").read()
ok = bad = 0


def check(name, cond, extra=""):
    global ok, bad
    ok, bad = ok + bool(cond), bad + (not cond)
    print(("  ok   " if cond else "  FALLA ") + name, extra)


def boot(rom=None, img=IMG):
    def setup(s):
        C.memmove(s.l.jt_step_flash(), img, len(img))
        if rom: C.memmove(s.l.jt_step_eeprom(), rom, len(rom))
    s = Synth("twelveson", setup); s.raw = 1; s.run(1500)
    return s


def rms(a): return float(np.sqrt((a**2).mean())) if len(a) else 0.0


def onsets(a, sr=32000, th=0.3):
    e = np.sqrt(np.convolve(a**2, np.ones(64) / 64, "same")); d = np.maximum(0, e[160:] - e[:-160]); d /= d.max() + 1e-9
    out, last = [], -9999
    for i in np.flatnonzero(d > th):
        if i - last > 1600: out.append(i / sr)
        last = i
    return np.array(out)


def key(s, k, ms=60, after=60):
    s.keys(k); a = s.run(ms); s.keys(); return np.concatenate([a, s.run(after)])


def hold(s, a, b, ms=80):
    s.down(a); s.run(80); s.down(b); s.run(ms); s.up(b); s.run(80); s.up(a); s.run(80)


def with_key(s, btn, k):
    s.down(btn); s.run(80); s.keys(k); s.run(80); s.keys(); s.run(80); s.up(btn); s.run(1000)


def pitch(a, lo=30, hi=2000, sr=32000):
    n = len(a); w = np.abs(np.fft.rfft(a * np.hanning(n), 4 * n)); r = np.fft.irfft(w**2)[:n]
    i0, i1 = int(sr / hi), int(sr / lo); return sr / (i0 + np.argmax(r[i0:i1]))


def usb(s, pcm, sr=48000):
    """a second of host audio is a thousand packets of 48 frames, interleaved with the synth's own time"""
    st = np.repeat((np.clip(pcm, -1, 1) * 32767).astype(np.int16), 2); out = []
    for i in range(0, len(st) - 95, 96):
        s.l.jt_step_usb_audio(st[i:i + 96].ctypes.data_as(C.POINTER(C.c_int16)), 48); out.append(s.run(1))
    return np.concatenate(out)


s = boot(); s.show("arranque")
check("arranca en silencio", rms(s.run(200)) < 1e-4)
lv = []
for k in range(16):
    a = key(s, k, 200, 900); lv.append(abs(a).max())
print("  picos por pad:", " ".join(f"{x:.2f}" for x in lv))
check("los 16 pads suenan", min(lv) > 0.12)
s.tap("osc"); s.run(100); key(s, 14, 100, 800); s.show("pad VOZ")

# ---- the bass loops at C2 while its key is held; the PITCH page plays it in tune
key(s, 12, 60, 500); s.tap("lfo")
s.keys(1); s.run(200); a = s.run(400); s.keys(); s.run(400); f = pitch(a)
check("BAJO en Do", abs(1200 * np.log2(f / 65.41)) < 12, f"{f:.2f} Hz")
s.keys(8); s.run(200); a = s.run(400); s.keys(); s.run(200); g = pitch(a)
check("la tecla G es una quinta arriba", abs(1200 * np.log2(g / 65.41) - 700) < 12, f"{g:.2f} Hz")
check("suelta y se calla", rms(s.run(300)[4800:]) < 1e-3)

# ---- the pattern keeps time
s.show("pitch"); s.down("select"); s.run(80); s.turn(8); s.up("select"); s.run(1000)  # 100 BPM
with_key(s, "select", 1)
for m in (12, 13, 4, 3, 11):  # leave only the kick of pattern 2
    s.tap("amp") if m == 12 else None
    s.down("amp"); s.run(80); s.keys(m); s.run(80); s.keys(); s.run(80); s.up("amp"); s.run(80)
s.run(900); a = np.concatenate([s.tap("select"), s.run(5000)]); o = onsets(a)
check("negras a 100 BPM", abs(np.median(np.diff(o)) - 0.6) < 0.002, f"{np.median(np.diff(o))*1000:.1f} ms")
s.tap("select"); s.run(500)

# ---- steps: write a pattern on an empty one
with_key(s, "select", 8); s.tap("arp"); s.down("arp"); s.run(80); s.keys(5); s.run(80); s.keys(); s.run(80); s.up("arp"); s.run(1000)
for k in (0, 3, 6, 10, 12): key(s, k, 80, 120)
s.keys(6); s.run(80); s.turn(5); s.keys(); s.run(100)     # step 7 five semitones up
s.keys(12); s.run(80); s.down("select"); s.run(80); s.up("select"); s.run(80); s.keys(); s.run(1000)  # step 13 accented
s.show("pasos")
key(s, 3, 80, 120)                                         # and step 4 off again
a = np.concatenate([s.tap("select"), s.run(2300)]); o = onsets(a, th=0.15)
check("suenan los pasos puestos", len(o) == 4, f"{np.round(o, 3)}")
s.tap("select"); s.run(300)

S16 = 60 / 92 / 4                                   # a 16th at the tempo it starts with
# ---- a melody: LFO, then ARP, and the keys go on being notes
s2 = boot(); with_key(s2, "select", 8); s2.keys(12); s2.run(120); s2.keys(); s2.run(600); s2.tap("lfo"); s2.tap("arp"); s2.show("melodia vacia")
for k in (1, 5): key(s2, k, 80, 120)
s2.turn(2); s2.run(80); key(s2, 8, 80, 120); s2.keys(13); s2.run(80); s2.keys(); s2.run(120); s2.show("melodia")
s2.turn(-1); s2.run(80); key(s2, 13, 80, 120)              # the same note again on its step: out
a = np.concatenate([s2.tap("select"), s2.run(2300)]); t0 = float(onsets(a, th=0.12)[0]); at = lambda i: a[int((t0 + S16 * i + .015) * 32000): int((t0 + S16 * i + .15) * 32000)]
f = [pitch(at(i), 50, 300) for i in (0, 1, 4)]
check("melodia: cada tecla en el paso del cursor, girar deja silencios", abs(f[1] / f[0] - 2 ** (4 / 12)) < .02 and abs(f[2] / f[0] - 2 ** (7 / 12)) < .02, f"{np.round(f, 1)} Hz")
check("melodia: la misma nota otra vez la borra", abs(pitch(at(5), 50, 300) / f[0] - 2) > .1, f"paso 6: {pitch(at(5), 50, 300):.1f} Hz")
s2.tap("select"); s2.run(400); s2.tap("arp"); s2.show("melodia: tempo"); s2.tap("osc"); s2.tap("arp"); s2.run(100); key(s2, 4, 80, 120); s2.show("desde OSC: pasos como siempre")

# ---- live recording waits for the first hit
with_key(s, "select", 9); s.tap("osc"); hold(s, "select", "arp", 1100); s.run(1000)
for i in range(4): s.keys(0 if i % 2 == 0 else 1); s.run(130); s.keys(); s.run(600 - 130)
hold(s, "select", "arp", 1100); s.tap("arp"); s.run(900); s.show("vivo pad 2"); s.tap("select"); s.run(400)
s.tap("osc"); a = np.concatenate([s.tap("select"), s.run(2350)]); o = onsets(a, th=0.1)
check("grabacion en vivo: 4 golpes en negras", len(o) in (4, 5) and abs(np.median(np.diff(o)) - 0.6) < 0.003, f"{np.round(o, 3)}")
s.tap("select"); s.run(300)

# ---- save, off, on
hold(s, "select", "settings", 1300); s.run(1000)
rom = C.string_at(s.l.jt_step_eeprom(), 0x8000)
t = boot(rom); a = np.concatenate([t.tap("select"), t.run(2350)])
check("el pattern sobrevive al apagado", len(onsets(a, th=0.1)) == len(o)); t.tap("select")

# ---- mixer: SELECT + a tap mutes a channel; held, the button does its other job
s = boot(); hold(s, "select", "arp"); s.tap("select"); s.run(100 + 480); nobass = s.run(2600)
s = boot(); hold(s, "select", "arp"); hold(s, "select", "osc"); s.tap("select"); s.run(100 + 480); a = s.run(2600)
s = boot(); s.tap("select"); s.run(100 + 480); b = s.run(2600); low = lambda x: float((np.abs(np.fft.rfft(x))[: int(75 * len(x) / 32000)] ** 2).sum())
check("SELECT + OSC mutea el canal 1", low(a) < 0.2 * low(nobass) and rms(a) > 0.02, f"graves {low(a) / low(nobass):.2f}, con el bajo aparte")
s = boot(); s.down("select"); s.run(400); s.show("mixer"); s.tap("osc"); s.run(200); s.show("mixer 1 mudo"); s.tap("osc")
for n in ("osc", "lfo", "filter", "amp", "arp", "settings"): s.tap(n)
s.run(100); s.up("select"); s.run(200); s.tap("select"); s.run(300); check("los seis muteados: silencio", rms(s.run(2000)) < 0.001)
a = key(s, 0); check("a mano suena igual", rms(a) > 0.05); s.run(600)
hold(s, "select", "settings", 1300); s.run(1000); t = boot(C.string_at(s.l.jt_step_eeprom(), 0x8000)); t.tap("select"); t.run(300)
check("los mutes sobreviven al apagado", rms(t.run(1500)) < 0.001)
s = boot(); hold(s, "select", "osc", 1200); s.run(1000); s.tap("select"); s.run(580); c = s.run(2600); check("mantener OSC copia y no mutea", low(c) > 0.7 * low(b), f"graves {low(c) / low(b):.2f}")
s = boot(); [s.tap("osc") for _ in range(6)]; s.show("mixer pad 1"); s.turn(5); s.run(60); s.show("canal 6"); hold(s, "select", "settings"); s.tap("select"); s.run(400); a = s.run(2600)
check("un pad cambia de canal", low(a) < 0.6 * low(b), f"graves {low(a) / low(b):.2f}")

# ---- punch-in effects: FILTER's third slider, over the pattern
FX = ["repite 4", "build", "stretch", "eco"] + [f"{n} {d}" for d in (8, 16, 32) for n in ("repite", "baja", "sube", "acorta")]
S16 = 60 / 92 / 4                                   # a 16th at the tempo it starts with
def spectrum(x): return np.log(1e-6 + np.abs(np.fft.rfft(x[: len(x) // 2048 * 2048].reshape(-1, 2048) * np.hanning(2048), axis=1)))
def on_glitch(): s = boot(); s.tap("filter"); s.tap("filter"); s.tap("filter"); return s
s = on_glitch(); s.show("glitch"); s.tap("select"); s.run(1000 - 80); dry = s.run(2000)
odd = []; level = []
for k, name in enumerate(FX):
    t = on_glitch(); t.tap("select"); t.run(1000 - 80); t.keys(k); a = t.run(2000)
    if k in (2, 11): t.show(name)
    t.keys(); t.run(1200); b = t.run(1000)
    diff = float(np.abs(spectrum(a) - spectrum(dry)).mean()); odd.append(diff); level.append(float(np.abs(a).max()))
    if len(sys.argv) > 2: wav(f"{sys.argv[2]}/{k:02d}_{name.replace(' ', '_')}.wav", a)
    if not (diff > 0.25 and 0.05 < level[-1] <= 1.0 and rms(b) > 0.02): check(f"fx {name}", False, f"cambio {diff:.2f}, pico {level[-1]:.2f}, despues {rms(b):.3f}")
check("los 16 efectos cambian el sonido, no saturan y sueltan", min(odd) > 0.25, f"el que menos cambia: {FX[int(np.argmin(odd))]} {min(odd):.2f}; picos {min(level):.2f} a {max(level):.2f}")
def stopped(k, ms): s = on_glitch(); s.keys(k); return s.run(ms)      # stopped: the chosen pad, a kick, again and again
def blocks(a, step, n): m = int(step * 32000); return [a[int(i * step * 32000): int(i * step * 32000) + m] for i in range(n)]
for k, every in ((0, 4), (3, 3), (4, 2), (8, 1), (12, .5)):
    a = stopped(k, 2600); m = int(every * S16 * 32000); lag = int(m * 1.4); w = a[2000: 2000 + 24000]
    r = [float(np.dot(w, a[2000 + j: 2000 + j + 24000]) / (np.linalg.norm(w) * np.linalg.norm(a[2000 + j: 2000 + j + 24000]) + 1e-9)) for j in range(m // 2, lag, 8)]
    got = (m // 2 + 8 * int(np.argmax(r))) / 32
    check(f"{FX[k]} vuelve a tempo", abs(got - every * S16 * 1000) < 2.5, f"{got:.1f} ms, esperado {every * S16 * 1000:.1f}")
a = stopped(1, 3300); e = blocks(a, S16 / 2, 30); loud = np.array([rms(x[:900]) for x in e]); on = np.flatnonzero(loud > 0.5 * loud.max())
check("build: 1/4, 1/8, 1/16, 1/32, un tiempo cada uno", all(i in on for i in (0, 8, 12, 16, 18, 20, 22, 24, 25, 26, 27)), str(on.tolist()))
zc = lambda x: float((np.diff(np.sign(x)) != 0).sum())
dn, up = [blocks(stopped(k, 1500), 2 * S16, 4) for k in (5, 6)]
cent = lambda x: float((np.abs(np.fft.rfft(x[:8000]))[:400] * np.arange(400)).sum() / np.abs(np.fft.rfft(x[:8000]))[:400].sum())
c = [cent(x) for x in dn]; d = [cent(x) for x in up]
check("baja y sube de altura en cada vuelta", c[0] > c[1] > c[2] > c[3] and d[0] < d[1] < d[2] < d[3], f"baja {[round(x) for x in c]}, sube {[round(x) for x in d]}")
g = [rms(x) for x in blocks(stopped(7, 2600), 2 * S16, 7)]; check("acorta: cada vez menos", all(x > y for x, y in zip(g, g[1:])), str([round(x, 3) for x in g]))
g = [rms(x) for x in blocks(stopped(3, 2600), 3 * S16, 4)]; check("eco: cada vez mas bajo", all(x > y for x, y in zip(g, g[1:])), str([round(x, 3) for x in g]))
def turned(n): s = on_glitch(); s.turn(n); s.run(60); s.tap("select"); s.run(920); return s
for n, name in ((1, "feed"), (2, "lofi"), (3, "oct")):
    s = turned(n); a = s.run(2000); s.show(name); diff = float(np.abs(spectrum(a) - spectrum(dry)).mean())
    if len(sys.argv) > 2: wav(f"{sys.argv[2]}/capa_{name}.wav", a)
    check(f"capa {name}: cambia el sonido con el volumen parejo", diff > 0.2 and 0.5 < rms(a) / rms(dry) < 1.6, f"cambio {diff:.2f}, volumen {rms(a) / rms(dry):.2f}")
s = on_glitch(); hold(s, "select", "arp", 1100); s.tap("select"); s.run(1200); s.keys(8); s.run(500); s.keys(); s.run(300); s.tap("select"); s.run(1500)
quiet = rms(s.run(300)); rom0 = boot(); rom0.tap("select"); plain = rom0.run(5100); s.tap("select"); again = s.run(5100)
lag = lambda x: int(np.argmax([np.dot(x[k: k + 16000], plain[1600: 17600]) for k in range(3200)])) - 1600      # play starts within a turn of the main loop
again = np.roll(again, -lag(again))
m = 1600; d = np.array([rms(again[i: i + m] - plain[i: i + m]) / (rms(plain[i: i + m]) + 0.02) for i in range(0, 4900 * 32 - m, m)]) > 0.5; at = np.flatnonzero(d) * 50
check("un efecto grabado vuelve a sonar solo, en su lugar", quiet < 0.01 and 4 <= d.sum() <= 24 and at.max() - at.min() < 1300, f"distinto a los {at.tolist()} ms")
s.tap("select"); s.run(300); hold(s, "select", "filter", 1200); s.show("borrados"); s.run(1000); s.tap("select"); again = s.run(5100); again = np.roll(again, -lag(again))
check("SELECT + FILTER borra los glitches y deja los golpes", rms(again) > 0.05 and rms(again[3200:-3200] - plain[3200:-3200]) < 0.3 * rms(plain), f"difiere {rms(again[3200:-3200] - plain[3200:-3200]):.3f} de {rms(plain):.3f}")

# ---- the file itself: what the bootloader wants to start it, and what the flashers want to send it
def boots(img):
    """docs/BOOTLOADER.md, "Boot decision": otherwise the synth stays in update mode"""
    length, total = struct.unpack_from("<2I", img, 0x17FF0)
    return 0x10000 <= length <= 0x18000 and img[0x17FF8:0x17FFC] == b"\xac\xef\xac\xef" and sum(img[: length + 1]) == total
length = struct.unpack_from("<I", IMG, 0x17FF0)[0]
check("el .bin arranca", boots(IMG)); check("y el flasher lo acepta: nada queda fuera del checksum", length <= 0x17FF0 and not any(IMG[length + 1 : 0x17FF0]), f"cubre hasta {length:#x}")
s = boot(); s.tap("settings"); s.run(200); s.tap("settings"); s.show("kit original, sin grabar"); s.tap("select"); s.run(300); s.tap("select"); s.run(200)
check("volver al kit original sin haber grabado: sigue arrancando", boots(C.string_at(s.l.jt_step_flash(), 0x18000)))

# ---- sampling over USB: a 440 Hz tone that starts after silence
s = boot(); before = C.string_at(s.l.jt_step_flash(), 0x18000)
s.tap("settings"); s.run(100); s.show("samplear"); s.tap("select"); s.show("sin audio")
tone = lambda sec, f=440.0, a=0.6: a * np.sin(2 * np.pi * f * np.arange(int(48000 * sec)) / 48000)
m = usb(s, tone(0.4)); check("se escucha lo que entra por USB", rms(m[-6400:]) > 0.1); s.show("escuchando")
for q, (name, turn) in enumerate([("12 bits", -1), ("8 bits", 1), ("4 bits", 1), ("4 bits largo", 1)]):
    s.enc += 8 * turn; s.push(); usb(s, tone(0.1, a=0))
    s.keys(0); s.run(60); s.keys(); usb(s, tone(0.3, a=0))
    s.down("select"); usb(s, tone(0.1, a=0)); s.up("select"); usb(s, tone(0.4, a=0))
    if q == 0: s.show("armado")
    usb(s, tone(0.18))
    if q == 1: s.show("grabando")
    usb(s, tone(0.02, a=0))
    s.down("select"); usb(s, tone(0.08, a=0)); s.up("select"); usb(s, tone(0.12, a=0))
    if q == 0: s.show("grabado")
    usb(s, tone(1.0, a=0))
    s.keys(0); s.run(40); s.keys(); a = s.run(700); usb(s, tone(0.9, a=0))
    f = pitch(a[1600:6400], 200, 1000); n = np.flatnonzero(np.abs(a) > 0.05); d = (n[-1] - n[0]) / 32000 if len(n) else 0
    k = a[1600:6400]; w = np.abs(np.fft.rfft(k * np.hanning(len(k))))**2; fr = np.fft.rfftfreq(len(k), 1 / 32000); sig = np.abs(fr - 440) < 30
    snr = 10 * np.log10(w[sig].sum() / w[(fr > 60) & (fr < 11000) & ~sig].sum())
    check(f"{name}: vuelve a sonar afinado", abs(1200 * np.log2(f / 440)) < 8 and 0.12 < d < 0.22, f"{f:.1f} Hz, {d*1000:.0f} ms, ruido {snr:.0f} dB abajo")
after = C.string_at(s.l.jt_step_flash(), 0x18000)
diff = [i for i in range(0x18000) if before[i] != after[i]]
check("solo toco la zona permitida de la flash, y largo y suma", min(diff) >= 0x10800 and all(i < 0x17800 or 0x17FF0 <= i < 0x17FF8 for i in diff), f"{min(diff):#x}..{max(diff):#x}")
check("con lo grabado, arranca igual", boots(after))
s.tap("osc"); s.show("pad grabado")
t = boot(None, after); a = key(t, 0, 60, 500); check("la grabacion sobrevive al apagado", abs(pitch(a[1600:6400], 200, 1000) - 440) < 3)

# ---- it stops by itself when the flash is full, and the kit can be put back
s.tap("settings"); s.tap("select"); s.enc += 0; s.keys(7); s.run(60); s.keys(); usb(s, tone(0.1, a=0))
s.down("select"); usb(s, tone(0.1, a=0)); s.up("select"); usb(s, tone(6.0)); s.show("llena")
s.tap("settings"); s.run(200); s.tap("settings"); s.show("kit original"); s.tap("select"); s.run(300); s.tap("select"); s.run(200); s.show("vuelto")
back = C.string_at(s.l.jt_step_flash(), 0x18000)
check("vuelve el kit original", back[0x17000:0x17000 + 544] == IMG[0x17000:0x17000 + 544])
check("y arranca", boots(back))
print(f"\n{ok} bien, {bad} mal"); raise SystemExit(bad > 0)
