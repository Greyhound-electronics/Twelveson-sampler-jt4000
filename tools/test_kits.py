"""The page (dist/taller.html, in Chrome) and the ARM image (usbhost.py) with a USB-MIDI cable between them:
kits sent, fetched, cut short, saved to a file and opened again.

    ./build-all.sh && python3 tools/test_kits.py          # needs playwright, unicorn, numpy
"""
import asyncio
import base64
import json
import math
import os
import random
import struct
import subprocess
import sys
import wave

from playwright.async_api import async_playwright
from emu import FLASH
from usbhost import Host

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
CODE = os.path.getsize(f"{ROOT}/sdk/build/twelveson/twelveson.bin"); FIRST = (CODE + 2047) // 2048
ok = bad = 0


def check(name, cond, extra=""):
    global ok, bad
    ok, bad = ok + bool(cond), bad + (not cond); print(("  ok   " if cond else "  FALLA ") + name, extra, flush=True)


BSS = max(int(l.split()[0], 16) for l in subprocess.check_output(["arm-none-eabi-nm", f"{ROOT}/sdk/build/twelveson/twelveson.elf"], text=True).splitlines() if l.split()[1:2] and l.split()[1] in "bB") + 64


class Synth(Host):
    def paint(self): self.uc.mem_write(BSS, b"\xA5" * (0x20008000 - 256 - BSS)); return self
    def stack_left(self): m = bytes(self.uc.mem_read(BSS, 0x20008000 - BSS)); return next(i for i, x in enumerate(m) if x != 0xA5)

    def rule(self, at):                             # anything behind the code; whether it would start is looked at when it matters
        if not FIRST <= at // 2048 <= 47: self.errors.append(f"flash touched at {at:#x}")

    def plug(self):
        self.go(500); self.reset_bus(); self.control(0x80, 6, 0x0100, 0, 64); self.control(0, 5, 7, 0, 0); self.control(0, 9, 1, 0, 0); self.go(50); return self

    dead = False
    sent = 0
    def talk(self, m, ms=30000):                    # a message in, what comes back
        self.sent += 1; import time; t0 = time.time(); r = self.talk1(m, ms); self.slow = max(getattr(self, "slow", (0,)), (round(time.time() - t0, 2), m[3], self.sent)); return r

    def talk1(self, m, ms):
        if self.dead: return []
        ev = b"".join(bytes([4 if len(m) - i > 3 else 4 + len(m) - i]) + bytes(m[i: i + 3]).ljust(3, b"\0") for i in range(0, len(m), 3))
        for i in range(0, len(ev), 64):
            while not self.put(1, ev[i: i + 64]): self.go(1)
        out, t = [], self.t
        while self.t - t < ms:
            d = self.get(1)
            if isinstance(d, bytes):
                for i in range(0, len(d), 4): out += d[i + 1: i + 1 + {4: 3, 5: 1, 6: 2, 7: 3}.get(d[i] & 15, 0)]
                if out and out[-1] == 0xF7: return out
            else: self.go(1)
        return []

    def image(self): return bytes(self.uc.mem_read(FLASH, 0x18000))


FAKE = """
window.slow = 30; const wait = window.setTimeout; window.setTimeout = (f, ms, ...a) => wait(f, ms >= 1500 ? ms * slow : ms, ...a);      // the simulated synth is slower than the real one
navigator.requestMIDIAccess = async () => {
  const inp = { name: "JT-4000 SDK", open: async () => {}, close() {}, onmidimessage: null };
  const out = { name: "JT-4000 SDK", open: async () => {}, close() {}, send: m => jtTalk(m).then(r => { for (let i = 0; i < r.length; i += 40) inp.onmidimessage?.({ data: Uint8Array.from(r.slice(i, i + 40)) }); }) };
  return { inputs: new Map([["i", inp]]), outputs: new Map([["o", out]]) };
};"""


async def main():
    first = open(f"{ROOT}/sdk/build/twelveson/twelveson.img", "rb").read(); s = [Synth(first).paint().plug()]; tmp = "/tmp/kits"; os.makedirs(tmp, exist_ok=True)
    async with async_playwright() as p:
        b = await p.chromium.launch(executable_path=os.environ.get("CHROME", "/usr/bin/google-chrome"), args=["--no-sandbox"])
        pg = await (await b.new_context(accept_downloads=True, viewport={"width": 390, "height": 800})).new_page(); errs = []; pg.on("pageerror", lambda e: errs.append(str(e)))
        async def talk(m): return s[0].talk(m)
        await pg.expose_function("jtTalk", talk); await pg.goto(f"file://{ROOT}/dist/taller.html#twelveson"); await pg.wait_for_timeout(1500)
        check("archivo local: contexto seguro y con Web MIDI", await pg.evaluate("isSecureContext && 'requestMIDIAccess' in navigator")); await pg.evaluate(FAKE)
        click = lambda i: pg.evaluate(f"document.getElementById('{i}').click()"); text = lambda i: pg.evaluate(f"document.getElementById('{i}').textContent")
        async def until():
            for _ in range(2400):
                await pg.wait_for_timeout(100)
                if not await pg.evaluate("document.getElementById('kitsend').disabled"): return await text("usbmsg")
            return "no termino"
        async def saved(i, name):
            async with pg.expect_download() as d: await click(i)
            await (await d.value).save_as(f"{tmp}/{name}"); return f"{tmp}/{name}"
        kit = lambda f: json.load(open(f)); sound = lambda k: [q and (q["name"], q["fmt"], q["len"], q["data"], q["mode"], q["choke"], q["level"]) for q in k["pads"]]

        await click("empty"); await click("kitget"); m = await until(); check("traer el kit de la JT", "16 sonidos" in m, m); got = kit(await saved("savekit", "fab.json"))
        await click("factory"); fab = kit(await saved("savekit", "f2.json")); check("es el de fabrica, byte por byte", sound(got) == sound(fab) and got["patterns"] and not fab["patterns"])

        # a full kit of my own, over the patterns that came from the synth
        k = kit(f"{tmp}/fab.json"); pats = bytearray(base64.b64decode(k["patterns"])); assert len(pats) == 772 * 16
        struct.pack_into("<HbB", pats, 772 * 5, 24 | 3 << 11, -7, 9); pats[772 * 5 + 768: 772 * 5 + 771] = bytes([1, 2, 3])               # pattern 6: one hit, two bars, then pattern 3
        st = bytearray(base64.b64decode(k["settings"])); st[214] = 133; st[221] = 0b100010; st[4 + 9] = 0x60; k["pads"][0]["ed"][9] = 0x60
        k["patterns"] = base64.b64encode(pats).decode(); k["settings"] = base64.b64encode(st).decode(); json.dump(k, open(f"{tmp}/fab.json", "w"))
        await pg.set_input_files("#binfile", f"{tmp}/fab.json"); await pg.wait_for_timeout(500); files = []
        for i in range(7):
            f = f"{tmp}/s{i}.wav"; w = wave.open(f, "wb"); w.setnchannels(1); w.setsampwidth(2); w.setframerate(44100)
            w.writeframes(b"".join(struct.pack("<h", int(20000 * math.sin(k * .02 * (i + 1)) * random.uniform(.5, 1))) for k in range(int(44100 * .3)))); w.close(); files.append(f)
        await pg.set_input_files("#files", files); await pg.wait_for_timeout(4000); mem = await text("memtext"); await pg.evaluate("document.getElementById('kname').value='MIO'")
        await pg.evaluate("e=>{const x=document.getElementById('withpat');x.checked=true}"); n = s[0].sent; await click("kitsend"); m = await until(); check("mandar un kit propio con patterns", m.startswith("Listo"), f"{m} | {mem} | {s[0].sent - n} mensajes")
        img = s[0].image(); check("la flash se escribio en regla y el codigo quedo igual", not s[0].errors and img[:CODE] == first[:CODE], s[0].errors[:3]); check("si se apaga ahora, arranca", s[0].boots()); print(s[0].oled.render())
        full = kit(await saved("savekit", "mio.json")); low = min(struct.unpack_from("<I", img, 0x17000 + 32 + 32 * i + 8)[0] for i in range(16)); check("usa tambien la memoria que antes no se podia", low < 0x10000, hex(low))
        a = len(s[0].dac); s[0].put(1, bytes([0x09, 0x90, 36, 100])); s[0].go(200); check("y suena", max(abs(x - 0x8000) for x in s[0].dac[a:]) > 6000)

        await click("factory"); await click("kitget"); m = await until(); again = kit(await saved("savekit", "otra.json")); st2 = base64.b64decode(again["settings"])
        check("lo que la JT devuelve es lo que se mando: sonidos, patterns, tempo, mutes, canales", sound(again) == sound(full) and base64.b64decode(again["patterns"]) == bytes(pats) and st2[214] == 133 and st2[221] == 0b100010 and st2[4 + 19] >> 4 == 2, f"{m} tempo {st2[214]}")
        t = Synth(img); s[0] = t.paint().plug(); await click("factory"); await click("kitget"); m = await until(); check("se apaga y se prende: el kit sigue", sound(kit(await saved("savekit", "otra2.json"))) == sound(full), m)      # the simulated synth has no EEPROM: patterns after a restart are test_twelveson.py's
        await pg.set_input_files("#binfile", f"{tmp}/otra.json"); await pg.wait_for_timeout(500)
        n = s[0].sent; e = len(s[0].erased); await click("kitsend"); m = await until(); check("mandar lo mismo: solo la pagina del kit y la ultima", m.startswith("Listo") and len(s[0].erased) - e == 2, f"{s[0].sent - n} mensajes, {len(s[0].erased) - e} paginas")
        await click("empty"); await pg.set_input_files("#binfile", f"{tmp}/mio.json"); await pg.wait_for_timeout(600); back = kit(await saved("savekit", "vuelta.json")); check("guardar en un archivo y abrirlo: identico, con sus cortes", sound(back) == sound(full) and back["patterns"] == full["patterns"] and len(back["sources"]) == len(full["sources"]) == 7, f"{os.path.getsize(tmp + '/mio.json') // 1024} KB")
        await click("empty"); await pg.set_input_files("#binfile", f"{ROOT}/dist/TWELVESON.bin"); await pg.wait_for_timeout(500); check("abrir un .bin sigue andando", sound(kit(await saved("savekit", "bin.json"))) == sound(fab))
        open(f"{tmp}/malo.json", "w").write('{"format":"twelveson-kit"}'); await pg.set_input_files("#binfile", f"{tmp}/malo.json"); await pg.wait_for_timeout(300); check("un archivo roto no rompe nada", "no es un kit" in await text("savemsg"))

        # squeezed: 24 seconds of drums over 16 pads, made to fit, sent, played and fetched again
        await click("empty"); files = []
        for i in range(16):
            f = f"{tmp}/l{i}.wav"; w = wave.open(f, "wb"); w.setnchannels(1); w.setsampwidth(2); w.setframerate(44100); random.seed(i); y = 0; o = []
            for n in range(int(44100 * 1.5)):
                t = n % 11025 / 44100; e = math.exp(-t * 14); y += (random.uniform(-1, 1) - y) * (.8 if n // 11025 % 2 else .1); o.append(int(15000 * e * (math.sin(6.283 * (50 * t - 6 * math.exp(-t * 30))) + y)))
            w.writeframes(struct.pack(f"<{len(o)}h", *o)); w.close(); files.append(f)
        await pg.set_input_files("#files", files); await pg.wait_for_timeout(9000); print("   ", await text("memtext")); await click("fit")
        for _ in range(900):
            await pg.wait_for_timeout(200)
            if not await pg.evaluate("fit.disabled"): break
        mem = await text("memtext"); check("24 s de bateria entran comprimidos", "Calidad" in mem and mem.startswith("24"), mem); big = kit(await saved("savekit", "sq.json"))
        n = s[0].sent; await click("kitsend"); m = await until(); check("mandar un kit comprimido", m.startswith("Listo") and s[0].boots() and not s[0].errors, m); a = len(s[0].dac); s[0].put(1, bytes([0x09, 0x90, 40, 100])); s[0].go(300); check("y suena en la JT", max(abs(x - 0x8000) for x in s[0].dac[a:]) > 6000)
        await click("empty"); await click("kitget"); m = await until(); check("vuelve identico", sound(kit(await saved("savekit", "sq2.json"))) == sound(big), m)
        await click("empty"); await pg.set_input_files("#binfile", f"{tmp}/sq.json"); await pg.wait_for_timeout(900); check("y de un archivo tambien", sound(kit(await saved("savekit", "sq3.json"))) == sound(big))
        check("la pila nunca llego a las variables", s[0].stack_left() > 500, f"{s[0].stack_left()} bytes sin tocar")
        if os.path.exists("/tmp/v7/twelveson/twelveson.img"):
            new = s[0]; s[0] = Synth(open("/tmp/v7/twelveson/twelveson.img", "rb").read()).plug(); await click("kitsend"); m = await until(); check("una JT con v7 no recibe lo que no entiende", "1.0" in m and not s[0].erased, m)
            await click("factory"); await click("kitsend"); m = await until(); check("pero los kits de siempre si", m.startswith("Listo") and s[0].boots(), m); s[0] = new; await pg.set_input_files("#binfile", f"{tmp}/mio.json"); await pg.wait_for_timeout(900)
        # two kits
        img4 = open("/tmp/two.img", "rb").read(); s4 = Synth(img4).plug(); was = s[0]; s[0] = s4; await click("kitget"); m = await until(); four = kit(await saved("savekit", "k4.json")); every = lambda k: [(b["name"], sound(b)) for b in [k, *k["more"]]]
        check("traer dos kits", m.startswith("Traje 2 kits") and [b["name"] for b in [four, *four["more"]]] == ["UNO", "DOS"] and sum(bool(q) for b in [four, *four["more"]] for q in b["pads"]) == 32, m)
        s[0] = was; await click("kitsend"); m = await until(); check("mandarlos a otra", "2 kits" in m and s[0].boots() and not s[0].errors, m); await click("kitget"); m = await until(); check("y vuelven identicos", every(kit(await saved("savekit", "k5.json"))) == every(four), m)
        if os.path.exists("/tmp/v8/twelveson/twelveson.img"):
            new = s[0]; s[0] = Synth(open("/tmp/v8/twelveson/twelveson.img", "rb").read()).plug(); await click("kitsend"); m = await until(); check("una JT con v8 no recibe dos", "1.0" in m and not s[0].erased, m); s[0] = new
        await pg.evaluate("document.querySelectorAll('.kitb')[1].click()"); await click("empty"); await pg.evaluate("document.querySelectorAll('.kitb')[0].click()")
        await pg.set_input_files("#binfile", f"{tmp}/mio.json"); await pg.wait_for_timeout(900); await pg.evaluate("scrollTo(0, document.getElementById('kit').offsetTop)"); await pg.wait_for_timeout(300); await pg.screenshot(path=f"{tmp}/kit.png")

        # the cable pulled in the middle, the synth still on
        real = s[0].talk; left = [90]
        def flaky(m, ms=30000): left[0] -= 1; s[0].dead = left[0] < 0; return real(m, ms)
        await pg.evaluate("slow = 3"); s[0].talk = flaky; await click("kitsend"); m = await until(); await pg.evaluate("slow = 30"); check("si se corta, avisa", "cort" in m.lower(), m); during = s[0].boots(); s[0].talk = real; s[0].dead = False; s[0].go(7000)
        check("y a los 6 s la JT se deja arrancable sola", s[0].boots() and not s[0].errors, f"en el medio: {'arrancaba' if during else 'no arrancaba'}"); print(s[0].oled.render())
        await click("kitsend"); m = await until(); check("se manda de nuevo y anda", m.startswith("Listo") and s[0].boots() and not s[0].errors, m)
        await pg.evaluate("document.getElementById('usb').scrollIntoView()"); await pg.wait_for_timeout(300); await pg.screenshot(path=f"{tmp}/usb.png"); check("sin errores en la pagina", not errs, errs[:3]); await b.close()
    print("mas lento (s, que, cual):", s[0].slow); print(f"\n{ok} bien, {bad} mal"); sys.exit(bad > 0)


asyncio.run(main())
