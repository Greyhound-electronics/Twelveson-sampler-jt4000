"""How fast a firmware's main loop turns on the chip, with the sound running: the ARM image under a
clock of its own cycles. Finds what tools/emu.py cannot: a control that is read too seldom.

    uv run --with unicorn --with capstone tools/timing.py x.elf                   how long the main loop takes
    uv run --with unicorn --with capstone tools/timing.py x.elf 19 0+4+7          taps and touches, with three notes held

The second form wants a firmware that keeps its jt_ui_t in a variable called ui. Its number is how long the button
chip has to be left alone before it notes a button: two of its frames, 19 ms by its data sheet, 23 at the slowest.

The clock counts Cortex-M4F cycles (Technical Reference Manual, tables 3-1 and 7-1, with the one-cycle
wait for a float result used by the next instruction) and 4 wait states for each 8 bytes of code that
are not in the 1 KiB instruction cache. Not counted: contention with DMA, data read from flash. """
from __future__ import annotations

import re
import struct
import subprocess
import tempfile
import sys
from collections import OrderedDict

from capstone import CS_ARCH_ARM, CS_MODE_MCLASS, CS_MODE_THUMB, Cs
from emu import FLASH, SYST_CSR, Board
from unicorn import UC_HOOK_BLOCK, UcError
from unicorn.arm_const import UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_PRIMASK

HZ = 170_000_000
MD = Cs(CS_ARCH_ARM, CS_MODE_THUMB | CS_MODE_MCLASS)
FP = re.compile(r"s\d+")


def cost(m: str, ops: str) -> int:
    if m.startswith(("vdiv", "vsqrt")): return 14
    if m.startswith(("vfma", "vfms", "vfnm", "vmla", "vmls", "vnml")): return 3
    if m.startswith(("vldm", "vstm", "vpush", "vpop", "ldm", "stm", "push", "pop")): return 2 + ops.count(",")
    if m.startswith(("vldr", "vstr", "ldr", "str")): return 2
    if m.startswith(("sdiv", "udiv")): return 8
    if m.startswith(("bl", "bx", "tb")) or m in ("b", "b.w"): return 3
    return 1


IT = 0x0600FC00                                                 # the IT bits of the status register


class Timed(Board):
    def __init__(self, elf: str, wait: int = 4):
        with tempfile.NamedTemporaryFile() as f:            # not /dev/stdout: as root, objcopy puts a file in its place
            subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", elf, f.name], check=True)
            image = open(f.name, "rb").read()
        super().__init__(image, False, False, False)
        self.sym = {n: int(a, 16) & (~1 if k in 'tTwW' else ~0) for a, k, n in (x.split() for x in subprocess.run(["arm-none-eabi-nm", elf], capture_output=True, text=True, check=True).stdout.splitlines() if len(x.split()) == 3)}
        self.wait, self.t, self.blocks_t, self.lines, self.fall = wait, 0, {}, OrderedDict(), 0
        self.tick, self.stop_at, self.irq_t, self.irqs, self.calls = 0, 0, 0, [], {}
        self.watch: dict[int, str] = {}
        self.uc.hook_add(UC_HOOK_BLOCK, self.block)
        self.pc = self.entry
        self.t7, self.in_t7, self.want7, self.t7_time, self.t7_n = 0, False, False, 0, 0
# The LED/key chip. Reading its key bytes clears them AND starts its debounce over: a button is there
        # only if it has been down, and nobody has asked, for chip_ms. Found on a real JT-4000M: read every
        # 8 or every 28 ms its buttons never came, every 10 and 16 ms by turns they came sometimes. 0: a plain level.
        self.chip_ms, self.level, self.since, self.read_at, self.chip_reads = 0.0, 0, {}, 0, 0

    def on_block(self, *a): pass

    def on_read(self, uc, access, addr, size, value, user):
        if addr == SYST_CSR:                                       # COUNTFLAG: a millisecond has passed since the last look
            csr, ms = self.r32(SYST_CSR) & ~0x10000, self.t // (HZ // 1000)
            if csr & 1 and ms > self.tick: csr |= 0x10000
            self.tick = ms
            self.w32(SYST_CSR, csr); return
        super().on_read(uc, access, addr, size, value, user)

    def on_write(self, uc, access, addr, size, value, user):
        if addr == SYST_CSR and value & 1: self.tick = self.t // (HZ // 1000)
        if addr == 0x40001400: self.t7 = self.t + self.r32(0x4000142C) if value & 1 else 0
        bit = self.key_bit
        super().on_write(uc, access, addr, size, value, user)
        if self.key_read and self.key_bit == 8 and bit == 7:       # asked: the answer is what it has by now
            self.chip_reads += 1
            wait = self.chip_ms * HZ / 1000
            self.keys = sum(m for m in self.since if self.level & m and self.t - max(self.since[m], self.read_at) >= wait)
            self.read_at = self.t

    def press(self, button: str, down: bool):
        m = self.BUTTONS[button]
        if down: self.since[m] = self.t
        self.level = self.level | m if down else self.level & ~m

    def learn(self, addr, size):
        ins = list(MD.disasm(bytes(self.uc.mem_read(addr, size)), addr)); c, last = 0, None
        for i in ins:
            c += cost(i.mnemonic, i.op_str)
            if last and any(r in FP.findall(i.op_str.split(",", 1)[-1] if not i.mnemonic.startswith(("vstr", "vcmp")) else i.op_str) for r in last): c += 1
            m = i.mnemonic
            last = FP.findall(i.op_str.split(",")[0]) if m[0] == "v" and not m.startswith(("vldr", "vstr", "vcmp", "vmrs", "vldm", "vstm", "vpush", "vpop")) else None
        cond = bool(ins) and (ins[-1].mnemonic.startswith("cb") or (ins[-1].mnemonic[0] == "b" and ins[-1].mnemonic.split(".")[0] in ("beq", "bne", "bcs", "bcc", "bmi", "bpl", "bvs", "bvc", "bhi", "bls", "bge", "blt", "bgt", "ble", "bhs", "blo")))
        return c, range(addr >> 3, (addr + size - 1 >> 3) + 1) if FLASH - 0x8000 <= addr < 0x08020000 else (), addr + size if cond else 0

    def block(self, uc, addr, size, user):
        if self.fall and addr != self.fall: self.t += 2            # a conditional branch that was taken
        k = self.blocks_t.get((addr, size))
        if k is None: k = self.blocks_t[addr, size] = self.learn(addr, size)
        c, lines, self.fall = k
        for x in lines:
            if x in self.lines: self.lines.move_to_end(x)
            else:
                c += self.wait; self.lines[x] = 1
                if len(self.lines) > 128: self.lines.popitem(last=False)
        self.t += c
        if self.t7 and self.t >= self.t7 and not self.in_t7 and not self.uc.reg_read(UC_ARM_REG_PRIMASK): uc.emu_stop(); self.want7 = True
        name = self.watch.get(addr)
        if name: self.calls.setdefault(name, []).append(self.t)
        if self.t >= self.stop_at: uc.emu_stop()

    def see(self, *names):
        for n in names: self.watch[self.sym[n]] = n

    def tim7(self):
        """the panel's timer (scan.c), run between two blocks of whatever is running, also inside the sound's interrupt"""
        uc, t = self.uc, self.t
        handler = struct.unpack("<I", uc.mem_read(FLASH + 4 * (16 + 55), 4))[0]
        ctx, stop, self.stop_at = uc.context_save(), self.stop_at, 1 << 62
        self.in_t7, self.want7, self.fall = True, False, 0; self.t += 26
        uc.reg_write(UC_ARM_REG_CPSR, uc.reg_read(UC_ARM_REG_CPSR) & ~IT)      # taken inside an IT block: the chip stacks its state and starts clean
        uc.reg_write(UC_ARM_REG_LR, 0x08000001); uc.emu_start(handler | 1, 0x08000000)
        uc.context_restore(ctx); self.stop_at = stop; self.in_t7 = False; self.fall = 0
        self.t7 += self.r32(0x4000142C) + 1; self.t7_time += self.t - t; self.t7_n += 1

    def sound(self) -> bool:
        """Board.audio_irq, but one that TIM7 can cut into"""
        if not (self.r32(0x40020008) & 1 and self.nvic & (1 << 11)): return False
        uc, second = self.uc, self.blocks & 1
        handler = struct.unpack("<I", uc.mem_read(FLASH + 4 * 27, 4))[0]
        ring, half = self.r32(0x40020014), self.r32(0x4002000C) // 2
        self.blocks += 1; self.w32(0x40020000, 0x3 if second else 0x5)
        ctx = uc.context_save(); uc.reg_write(UC_ARM_REG_CPSR, uc.reg_read(UC_ARM_REG_CPSR) & ~IT); uc.reg_write(UC_ARM_REG_LR, 0x08000001); pc = handler
        while pc != 0x08000000:
            uc.emu_start(pc | 1, 0x08000000); pc = uc.reg_read(UC_ARM_REG_PC)
            if self.want7: self.tim7()
        uc.context_restore(ctx)
        self.rate = HZ / (self.r32(0x4000102C) + 1); self.audio_ms += half * 1000 / self.rate
        return True

    def go(self, ms: float):
        end = self.t + int(ms * HZ / 1000)
        while self.t < end:
            nxt = int(self.audio_ms * HZ / 1000)
            if nxt <= self.t and not self.uc.reg_read(UC_ARM_REG_PRIMASK):
                t = self.t; self.uc.reg_write(UC_ARM_REG_PC, self.pc | 1); self.t += 24; stop, self.stop_at = self.stop_at, 1 << 62; self.fall = 0
                if self.sound(): self.irqs.append(self.t - t)
                else: self.t = t; self.audio_ms = self.t * 1000 / HZ + 0.5
                self.stop_at = stop; self.fall = 0; self.ms = self.t * 1000 // HZ
                continue
            self.stop_at = min(end, max(nxt, self.t + 200)); self.uc.emu_start(self.pc | 1, 0xFFFFFFFE)
            self.pc = self.uc.reg_read(UC_ARM_REG_PC); self.ms = self.t * 1000 // HZ
            if self.want7: self.tim7()


def controls(elf: str, chip_ms: float, notes: str, n: int = 10):
    """n taps of AMP, 80 ms long, at different moments of everybody's clocks: how many arrive, and how late"""
    import statistics as st
    b = Timed(elf); b.go(700); b.chip_ms = chip_ms; ui = b.sym["ui"]
    held = lambda: b.uc.mem_read(ui, 1)[0]; keys = lambda: struct.unpack("<H", b.uc.mem_read(ui + 4, 2))[0]
    b.act("enc+8"); b.go(40)
    if notes: b.act("key=" + notes); b.go(150)
    seen, extra, late, off = 0, 0, [], []
    for i in range(n):
        t0, on, edges, was, gone = b.t, 0, 0, held() & 8, 0
        b.press("amp", True)
        while (b.t - t0) / HZ < 0.080: b.go(1.0); h = held() & 8; edges += h > was; on = on or (b.t if h else 0); was = h
        b.press("amp", False); t1 = b.t
        while (b.t - t1) / HZ < 0.107 + 0.0037 * i: b.go(1.0); h = held() & 8; edges += h > was; on = on or (b.t if h else 0); gone = gone or (0 if h else b.t); was = h
        seen += edges > 0; extra += max(0, edges - 1)
        if edges: late.append((on - t0) * 1000 / HZ); off.append((gone - t1) * 1000 / HZ)
    b.act("key="); b.go(200); touch = []
    base = notes + "+" if notes else ""
    if notes: b.act("key=" + notes); b.go(150)
    for i in range(6):
        t0 = b.t; b.act("key=" + base + "11")
        while not keys() >> 11 & 1 and (b.t - t0) / HZ < 0.2: b.go(1.0)
        touch.append((b.t - t0) * 1000 / HZ); b.go(23.3); b.act("key=" + notes); b.go(91.7 + 3.1 * i)
    f = lambda a: f"{st.mean(a):.0f} ms, up to {max(a):.0f}" if a else "-"
    print(f"button chip needs {chip_ms:4.1f} ms, playing {len(notes.split('+')) if notes else 0} notes: {seen} of {n} taps seen, {extra} seen twice; press after {f(late)}; let go after {f(off)}; a touch key after {f(touch)}", flush=True)


def main() -> None:
    import statistics as st
    elf = sys.argv[1]
    if len(sys.argv) > 2: controls(elf, float(sys.argv[2]), sys.argv[3] if len(sys.argv) > 3 else ""); return
    b = Timed(elf); b.see("app_loop"); b.go(700)
    for name, keys in (("silence", ""), ("three notes", "0+4+7"), ("six notes", "0+2+4+7+9+12")):
        b.act("key=" + keys); b.go(160); b.irqs.clear(); b.calls.clear(); b.go(240)
        p = [(y - x) * 1000 / HZ for x, y in zip(b.calls["app_loop"], b.calls["app_loop"][1:])]
        per = 64 / b.rate * HZ
        print(f"{name:12s} sound {100 * st.mean(b.irqs) / per:3.0f} % of the time, worst block {100 * max(b.irqs) / per:3.0f} %   main loop, ms: {st.mean(p):5.1f}, longest {max(p):5.1f}", flush=True)
    if b.t7_n: print(f"the panel's timer: {b.t7_time / b.t7_n:.0f} cycles a time, {100 * b.t7_time / b.t:.1f} % of the processor")


if __name__ == "__main__":
    try: main()
    except UcError as e: sys.exit(f"CPU fault: {e}")
