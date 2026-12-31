"""A computer for the simulated synth: runs the ARM image with models of the chip's USB
peripheral and flash controller, enumerates it as a host does, and plays sound into it.

    python3 tools/usbhost.py sdk/build/twelveson/twelveson.img        # needs unicorn and numpy

What it proves: the descriptors parse, the enumeration, SET_INTERFACE, the double-buffered
isochronous endpoint and MIDI beside it work against RM0440's register rules (toggle bits, buffer
table, which buffer is whose), and flash is only written when unlocked, erased and inside the
allowed area. What it cannot prove: electrical timing, and how each operating system behaves. """
from __future__ import annotations

import struct
import sys

import numpy as np
from emu import AIRCR, FLASH, Board  # noqa: F401
from unicorn import UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UcError
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_PRIMASK

USB, PMA, FC = 0x40005C00, 0x40006000, 0x40022000


class Host(Board):
    def __init__(self, image: bytes):
        super().__init__(image, False, False, False)
        uc = self.uc
        uc.mem_map(0x1FFF7000, 0x1000)
        uc.mem_write(0x1FFF7590, bytes(range(12)))
        uc.mem_write(0x08000000 + 0x8000, image.ljust(0x18000, b"\xff"))
        self.ep = [0] * 8
        self.istr = 0
        self.daddr = 0
        self.fcr, self.fsr, self.fkey = 1 << 31, 0, 0
        self.half: tuple[int, int] | None = None
        self.erased: list[int] = []
        self.written: list[int] = []
        self.errors: list[str] = []
        self.last_page, self.trailers = -1, 0
        self.t = 0.0
        self.hooks_ms: list = []
        uc.hook_add(UC_HOOK_MEM_WRITE, self.usb_write, begin=USB, end=USB + 0x5F)
        uc.hook_add(UC_HOOK_MEM_READ, self.usb_read, begin=USB, end=USB + 0x5F)
        uc.hook_add(UC_HOOK_MEM_WRITE, self.fc_write, begin=FC, end=FC + 0x1F)
        uc.hook_add(UC_HOOK_MEM_READ, self.fc_read, begin=FC, end=FC + 0x1F)
        uc.hook_add(UC_HOOK_MEM_WRITE, self.flash_write, begin=0x08000000, end=0x0801FFFF)

    # ---- flash controller
    def fc_read(self, uc, access, addr, size, value, user):
        if addr == FC + 0x10: self.w32(addr, self.fsr)
        if addr == FC + 0x14: self.w32(addr, self.fcr)

    def fc_write(self, uc, access, addr, size, value, user):
        value &= 0xFFFFFFFF
        if addr == FC + 0x08:
            if value == 0xCDEF89AB and self.fkey == 0x45670123: self.fcr &= ~(1 << 31)
            self.fkey = value
        elif addr == FC + 0x10: self.fsr &= ~value
        elif addr == FC + 0x14:
            if self.fcr >> 31: self.errors.append(f"FLASH_CR written while locked: {value:#x}") if value >> 31 == 0 else None; return
            self.fcr = value & ~(1 << 16)
            if value & (1 << 16) and value & 2:
                page = value >> 3 & 0x7F
                self.erased.append(page)
                self.rule(page * 2048 - 0x8000)
                uc.mem_write(0x08000000 + page * 2048, b"\xff" * 2048)
            if value >> 31: self.fcr |= 1 << 31

    def flash_write(self, uc, access, addr, size, value, user):
        if self.fcr >> 31 or not self.fcr & 1 or size != 4: self.errors.append(f"stray write to {addr:#x}"); return
        self.rule(addr - FLASH)
        if addr % 8 == 0:
            if self.uc.mem_read(addr, 8) != b"\xff" * 8: self.errors.append(f"write over data at {addr:#x}"); self.fsr |= 8
            self.half = (addr, value)
        else:
            if not self.half or self.half[0] != addr - 4: self.errors.append(f"half a double word at {addr:#x}")
            self.half = None; self.written.append(addr - 4)

    def boots(self) -> bool:
        """docs/BOOTLOADER.md, "Boot decision": would the synth start this if it were switched off now?"""
        img = bytes(self.uc.mem_read(FLASH, 0x18000)); length, total = struct.unpack_from("<2I", img, 0x17FF0)
        return 0x10000 <= length <= 0x18000 and img[0x17FF8:0x17FFC] == b"\xac\xef\xac\xef" and sum(img[: length + 1]) == total

    def rule(self, at: int) -> None:
        """The last page holds the trailer: it may be written once, to stop the checksum short of the
        area. The area may be written only once that is so, and the synth must start at any moment of it."""
        page = at // 2048
        if page == 47:
            if self.last_page != page: self.trailers += 1
            if self.trailers > 1: self.errors.append("the trailer's page written twice")
        elif not 33 <= page <= 46: self.errors.append(f"flash touched at {at:#x}")
        elif self.last_page != page or len(self.written) % 64 == 0:
            if not self.boots(): self.errors.append(f"would not start: {at:#x} written under the checksum")
        self.last_page = page

    # ---- USB peripheral: endpoint registers with their toggle and clear-on-0 bits
    def usb_read(self, uc, access, addr, size, value, user):
        off = addr - USB
        if off < 0x20 and off % 4 == 0: self.uc.mem_write(addr, struct.pack("<H", self.ep[off // 4]))
        elif off == 0x44:
            v = self.istr & 0x0400
            for n, r in enumerate(self.ep):
                if r & 0x8080: v |= 0x8000 | n | (0x10 if r & 0x8000 else 0); break
            self.uc.mem_write(addr, struct.pack("<H", v))

    def usb_write(self, uc, access, addr, size, value, user):
        off, value = addr - USB, value & 0xFFFF
        if off < 0x20 and off % 4 == 0:
            r = self.ep[off // 4]
            self.ep[off // 4] = (r & value & 0x8080) | ((r ^ value) & 0x7070) | (r & 0x0800) | (value & 0x070F)
        elif off == 0x44: self.istr &= value
        elif off == 0x4C: self.daddr = value

    def h(self, off): return struct.unpack("<H", self.uc.mem_read(PMA + off, 2))[0]

    def irq(self, n: int = 20) -> None:
        if not self.nvic >> n & 1: self.errors.append("USB interrupt not enabled"); return
        handler = struct.unpack("<I", self.uc.mem_read(FLASH + 4 * (16 + n), 4))[0]
        ctx = self.uc.context_save(); self.uc.reg_write(UC_ARM_REG_LR, 0x08000001)
        self.uc.emu_start(handler | 1, 0x08000000, count=2_000_000); self.uc.context_restore(ctx)

    def reset_bus(self): self.ep = [0] * 8; self.istr |= 0x0400; self.irq()

    def room(self, count): return ((count >> 10 & 31) + 1) * 32 if count & 0x8000 else (count >> 10 & 31) * 2

    def put(self, n: int, data: bytes, setup=False) -> bool:
        """a packet to OUT endpoint n; False when the device is not ready"""
        r, b = self.ep[n], 8 * n
        if (r >> 12 & 3) != 3 and not setup: return False
        iso = (r & 0x0600) == 0x0400
        slot = b + (4 if not iso or r & 0x4000 else 0)           # isochronous: the toggle picks the buffer
        if len(data) > self.room(self.h(slot + 2)): self.errors.append(f"EP{n}: {len(data)} bytes into {self.room(self.h(slot + 2))}")
        self.uc.mem_write(PMA + self.h(slot), data); self.uc.mem_write(PMA + slot + 2, struct.pack("<H", self.h(slot + 2) & 0xFC00 | len(data)))
        self.ep[n] = (r ^ 0x4000) & ~0x0800 | 0x8000 | (0x0800 if setup else 0)
        if not iso: self.ep[n] = self.ep[n] & ~0x3000 | 0x2000
        if setup: self.ep[n] = self.ep[n] & ~0x0030 | 0x0020
        self.irq(); return True

    def get(self, n: int) -> bytes | None:
        """what IN endpoint n offers, or None (NAK), or 'STALL'"""
        r, b = self.ep[n], 8 * n; st = r >> 4 & 3
        if st == 1: return "STALL"
        if st != 3: return None
        data = bytes(self.uc.mem_read(PMA + self.h(b), self.h(b + 2) & 0x3FF))
        self.ep[n] = (r ^ 0x40) & ~0x30 | 0x20 | 0x80
        self.irq(); return data

    def control(self, kind, req, value, index, length) -> bytes | str:
        self.put(0, struct.pack("<BBHHH", kind, req, value, index, length), setup=True)
        out = b""
        if kind & 0x80:
            while True:
                d = self.get(0)
                if d == "STALL" or d is None: return "STALL" if d else "NAK"
                out += d
                if len(d) < 64 or len(out) >= length: break
            self.put(0, b""); return out
        d = self.get(0); return d if d in ("STALL", None) else "OK"

    # ---- time
    def go(self, ms: float, each_ms=None) -> None:
        pc, end = getattr(self, "pc", self.entry), self.t + ms
        while self.t < end:
            while self.events and self.events[0][0] <= self.t: self.act(self.events.pop(0)[1])
            before = self.ms
            try: self.uc.emu_start(pc | 1, 0xFFFFFFFE, count=19_997)         # a prime: a waiting loop must not fall in step with it, or its interrupt never comes
            except UcError as e: self.errors.append(f"CPU FAULT at {self.uc.reg_read(UC_ARM_REG_PC):#x}: {e}"); return
            pc = self.uc.reg_read(UC_ARM_REG_PC); step = max(self.ms - before, 0.2)
            for _ in range(int(self.t + step) - int(self.t)):
                if each_ms and not self.uc.reg_read(UC_ARM_REG_PRIMASK): each_ms()
            self.t += step; self.ms = int(self.t)
            self.panel_irqs()
            while self.audio_ms < self.t and not self.uc.reg_read(UC_ARM_REG_PRIMASK) and self.audio_irq(): pass
            self.pc = pc


def descriptors(b: bytes) -> list[bytes]:
    out = []
    while b: out.append(b[: b[0]]); b = b[b[0]:]
    return out


def main() -> None:
    img = open(sys.argv[1], "rb").read(); h = Host(img); ok = bad = 0

    def check(name, cond, extra=""):
        nonlocal ok, bad
        ok, bad = ok + bool(cond), bad + (not cond); print(("  ok   " if cond else "  FALLA ") + name, extra)

    h.go(400); h.reset_bus()
    dev = h.control(0x80, 6, 0x0100, 0, 64)
    check("descriptor de dispositivo", len(dev) == 18 and dev[8:14] == bytes([0x97, 0x13, 0x7D, 0x12, 0x10, 0x02]), dev.hex(" "))
    check("SET_ADDRESS", h.control(0, 5, 7, 0, 0) == "OK" and h.daddr == 0x87, f"{h.daddr:#x}")
    head = h.control(0x80, 6, 0x0200, 0, 9); total = head[2] | head[3] << 8
    cfg = h.control(0x80, 6, 0x0200, 0, total); d = descriptors(cfg)
    check("configuracion entera", len(cfg) == total == 175 and sum(map(len, d)) == total, f"{total} bytes, {len(d)} descriptores")
    faces = [(x[2], x[3], x[4], x[5], x[6]) for x in d if x[1] == 4]
    check("interfaces: control, MIDI, audio cerrado, audio abierto", faces == [(0, 0, 0, 1, 1), (1, 0, 2, 1, 3), (2, 0, 0, 1, 2), (2, 1, 1, 1, 2)], faces)
    name = h.control(0x80, 6, 0x0302, 0x0409, 255); check("nombre", name[2:].decode("utf-16le") == "JT-4000 SDK", name[2:].decode("utf-16le"))
    check("pedido de clase rechazado sin colgarse", h.control(0xA1, 0x81, 0x0100, 0x0200, 2) == "STALL")
    check("SET_CONFIGURATION", h.control(0, 9, 1, 0, 0) == "OK")
    check("audio cerrado: el endpoint no acepta", not h.put(2, bytes(192)))
    h.put(1, bytes([0x09, 0x90, 36, 100])); peak = len(h.dac); h.go(120)
    check("una nota MIDI dispara el pad 1", max(abs(x - 0x8000) for x in h.dac[peak:]) > 6000)
    check("abre el audio (SET_INTERFACE 2, alt 1)", h.control(1, 11, 1, 2, 0) == "OK" and h.control(0x81, 10, 0, 2, 1) == b"\x01")

    # play into it: go to SETTINGS > SAMPLEAR, SELECT, SELECT (arm), then a tone after some silence
    n = [0]; lost = [0]; sound = [False]
    def packet():
        k = np.arange(n[0], n[0] + 48); n[0] += 48
        x = (0.6 * 32767 * np.sin(2 * np.pi * 440 * k / 48000)).astype("<i2") if sound[0] else np.zeros(48, "<i2")
        if not h.put(2, np.repeat(x, 2).tobytes()): lost[0] += 1
    def tap(b): h.act("+" + b); h.go(70, packet); h.act("-" + b); h.go(110, packet)
    h.go(1000, packet); tap("settings"); tap("select"); sound[0] = True; at = len(h.dac); h.go(400, packet)
    w = np.array(h.dac[-2000:], float) - 0x8000; check("se escucha en vivo", w.std() > 3000, f"rms {w.std():.0f}")
    sound[0] = False; h.go(80, packet); h.act("key=4"); h.go(80, packet); h.act("key="); h.go(300, packet)
    e0 = len(h.erased); tap("select"); h.go(200, packet); print(h.oled.render())
    check("al armar borra solo paginas libres", len(h.erased) > e0 and min(h.erased) >= 49 and h.erased.count(63) == 1 and h.erased[0] == 63, sorted(set(h.erased)))
    sound[0] = True; h.go(300, packet); print(h.oled.render()); sound[0] = False; h.go(60, packet); tap("select"); h.go(300, packet)
    check("ningun paquete perdido", lost[0] == 0, f"{n[0] // 48} paquetes")
    check("la flash se escribio en regla", not h.errors, h.errors[:4])
    now = bytes(h.uc.mem_read(FLASH, 0x18000))
    check("la ultima pagina quedo igual, salvo largo y suma", now[0x17800:0x17FF0] == img[0x17800:0x17FF0] and now[0x17FF8:] == img[0x17FF8:])
    check("si se apaga ahora, arranca", h.boots())
    kit = bytes(h.uc.mem_read(FLASH + 0x17000, 544)); at_, ln, _ = struct.unpack_from("<3I", kit, 32 + 32 * 4 + 8)
    check("el kit guardo la grabacion en el pad 5", kit[32 + 128: 32 + 134] == b"USB 05" and 7000 < ln < 12000, f"{kit[160:168]} en {at_:#x}, {ln} muestras = {ln/26041.7:.2f} s")
    h.act("+osc"); h.go(70); h.act("-osc"); h.go(900); a = len(h.dac); h.act("key=4"); h.go(60); h.act("key="); h.go(400)
    x = np.array(h.dac[a:], float) - 0x8000; i = np.flatnonzero(abs(x) > 3000)[0] + 400; x = x[i: i + 4096]; sp = np.abs(np.fft.rfft(x * np.hanning(4096), 65536)); f = np.argmax(sp) * h.rate / 65536
    check("y suena a 440 Hz desde el binario ARM", abs(f - 440) < 2, f"{f:.1f} Hz")
    print(f"\n{ok} bien, {bad} mal"); sys.exit(bad > 0)


if __name__ == "__main__": main()
