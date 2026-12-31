/* The page's end of sdk/examples/twelveson/xfer.c: whole kits to and from a TWELVESON, as MIDI messages over USB.
 * Every question waits for its answer. `midi` is what navigator.requestMIDIAccess gives. */
import { kitsAt } from "./kit.js";
const PG = 2048, KITPAGE = 0x17000, LASTPAGE = 0x17800, TAILBYTES = 2032;
export const crc32 = d => { let c = ~0; for (const x of d) { c ^= x; for (let k = 0; k < 8; k++) c = c >>> 1 ^ (c & 1 ? 0xEDB88320 : 0); } return ~c >>> 0; };
const pack = d => { const o = []; for (let i = 0; i < d.length; i += 7) { const g = [...d.slice(i, i + 7)]; o.push(g.reduce((t, x, k) => t | (x >> 7) << k, 0), ...g.map(x => x & 127)); } return o; };
const unpack = d => { const o = []; for (let i = 0; i < d.length; i += 8) for (let k = 1; k < 8 && i + k < d.length; k++) o.push(d[i + k] | (d[i] >> k - 1 & 1) << 7); return Uint8Array.from(o); };
const a3 = a => [a & 255, a >> 8 & 255, a >> 16];

export class Link {
  constructor(out, inp) {
    this.out = out; this.inp = inp; this.no = 0; this.want = null; this.part = [];
    inp.onmidimessage = e => {                                     /* some systems hand a long message over in pieces */
      for (const x of e.data) {
        if (x === 0xF0) this.part = []; else if (x >= 0x80 && x !== 0xF7) continue;
        this.part.push(x); if (x !== 0xF7) continue;
        const m = this.part; this.part = [];
        if (m[1] === 0x7D && m[2] === 0x12 && this.want && m[3] === this.want.what && m[4] === this.want.no) { const w = this.want; this.want = null; clearTimeout(w.timer); w.ok(unpack(m.slice(5, -1))); }
      }
    };
  }
  static async find(midi) {
    const ins = [...midi.inputs.values()], outs = [...midi.outputs.values()], ours = p => /JT-?4000/i.test(p.name || "");
    let seen = false;
    for (const o of outs.sort((a, b) => ours(b) - ours(a))) for (const i of ins.filter(i => i.name === o.name || ours(i) && ours(o))) {
      if (!ours(o)) continue; seen = true;
      try { await o.open(); await i.open(); const l = new Link(o, i); await l.hello(600); return l; } catch { /* another program's, or not a TWELVESON of this age */ }
    }
    throw new Error(seen ? "old" : "none");
  }
  ask(what, body = [], ms = 1500) {
    this.no = this.no + 1 & 127; const no = this.no;
    return new Promise((ok, bad) => {
      this.want = { what: what | 0x40, no, ok, timer: setTimeout(() => { this.want = null; bad(new Error("silence")); }, ms) };
      try { this.out.send([0xF0, 0x7D, 0x12, what, no, ...pack(body), 0xF7]); } catch (e) { clearTimeout(this.want?.timer); this.want = null; bad(e); }
    }).then(r => { if (r[0]) throw new Error("refused"); return r.slice(1); });
  }
  async again(what, body, tries = 3) { for (;;) try { return await this.ask(what, body); } catch (e) { if (!--tries) throw e; } }       /* only for what may be asked twice */
  async hello(ms) { const r = await this.ask(1, [], ms); return this.info = { protocol: r[0], code: r[1] | r[2] << 8 | r[3] << 16, id: (r[4] | r[5] << 8 | r[6] << 16 | r[7] << 24) >>> 0, patterns: r[8] | r[9] << 8, settings: r[10] | r[11] << 8, formats: r[12] || 3 }; }
  async read(place, at, n, tick) {
    const o = new Uint8Array(n);
    for (let i = 0; i < n; i += 128) { const r = await this.again(3, [place, ...a3(at + i)]); if (r.length < Math.min(128, n - i)) throw new Error("short"); o.set(r.subarray(0, n - i), i); tick?.(Math.min(128, n - i)); }
    return o;
  }
  async write(place, at, d, tick) { for (let i = 0; i < d.length; i += 256) { const b = d.subarray(i, i + 256); await this.ask(5, [place, ...a3(at + i), ...b], 2500); tick?.(b.length); } }
  crc = async at => { const r = await this.again(2, [0, ...a3(at)]); return (r[0] | r[1] << 8 | r[2] << 16 | r[3] << 24) >>> 0; };

  /* img: a finished image; end: where its samples end. patterns, settings: bytes, or null to leave those of the synth */
  async send(img, from, end, patterns, settings, progress) {
    await this.hello();
    if (this.info.protocol !== 1 || this.info.code > from) throw new Error("old");
    if (img[KITPAGE + 5] && this.info.formats < 5) throw new Error("old");                       /* it knows one kit, and squeezed sounds from 4 on */
    for (let q = KITPAGE + 32; q < KITPAGE + 544; q += 32) if (img[q + 22] === 4 && this.info.formats < 4) throw new Error("old");
    if (patterns && patterns.length !== this.info.patterns || settings && settings.length !== this.info.settings) patterns = settings = null;
    const page = p => img.subarray(p, p + PG), todo = [];
    for (let p = from; p < end; p += PG) if (await this.crc(p) !== crc32(page(p))) todo.push(p);
    todo.sort((a, b) => b - a);                                    /* what the bootloader sums comes last, so that the time it is wrong is short */
    const all = (todo.length + 1) * PG + TAILBYTES + (patterns?.length || 0) + (settings?.length || 0); let done = 0;
    const tick = n => progress?.(Math.min(1, (done += n) / all));
    await this.ask(4, [], 4000);
    try {
      if (patterns) await this.write(1, 0, patterns, tick);
      if (settings) await this.write(2, 0, settings, tick);
      await this.write(0, LASTPAGE, img.subarray(LASTPAGE, LASTPAGE + TAILBYTES), tick);
      for (const p of [...todo, KITPAGE]) for (let tries = 3; ;) {
        const was = done;
        try {
          if (p === KITPAGE && tries < 3) throw new Error("kit");  /* its page is erased only when all begins */
          await this.write(0, p, page(p), tick); if (await this.crc(p) !== crc32(page(p))) throw new Error("differs"); break;
        } catch (e) { done = was; if (!--tries || p === KITPAGE) throw e; }
      }
      await this.ask(6, [(patterns ? 1 : 0) | (settings ? 2 : 0)], 60000);
    } catch (e) { try { await this.ask(7, [], 4000); } catch { /* it gives up by itself after 6 seconds */ } throw e; }
    const tail = await this.read(0, LASTPAGE, TAILBYTES); if (crc32(tail) !== crc32(img.subarray(LASTPAGE, LASTPAGE + TAILBYTES))) throw new Error("differs");
    return { pages: todo.length + 2 };
  }

  /* -> an image with only the kits in it, and the synth's patterns and settings */
  async fetch(progress) {
    await this.hello(); const img = new Uint8Array(0x18000), kit = await this.read(0, KITPAGE, 544);
    if (String.fromCharCode(...kit.subarray(0, 4)) !== "DOCE") throw new Error("nokit");
    img.set(kit, KITPAGE); const parts = new Map(), [, ...more] = kitsAt(img); for (const at of more) img.set(await this.read(0, at, 544), at);
    for (const o of [KITPAGE, ...more]) for (let q = o + 32, v = new DataView(img.buffer); q < o + 544; q += 32) {
      const fmt = img[q + 22], at = v.getUint32(q + 8, true), len = v.getUint32(q + 12, true), n = fmt === 1 ? len + (len + 1 >> 1) : fmt === 2 ? len : fmt === 3 ? Math.ceil(len / 256) * 132 : fmt === 4 ? v.getUint16(q + 28, true) : 0;
      if (n && at + n <= 0x17FF0) parts.set(at, Math.max(n, parts.get(at) || 0));
    }
    const all = [...parts.values()].reduce((a, b) => a + b, 0) + this.info.patterns + this.info.settings; let done = 0; const tick = n => progress?.((done += n) / all);
    for (const [at, n] of parts) img.set(await this.read(0, at, n, tick), at);
    return { img, patterns: await this.read(1, 0, this.info.patterns, tick), settings: await this.read(2, 0, this.info.settings, tick) };
  }
}
