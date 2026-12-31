/* The .bin side of TWELVESON: sample formats, the kit's place in the image, the bootloader's trailer
 * and cipher. Used by the page and by tools/twelveson_kit.mjs, so both make the same file.
 * Layout and formats: sdk/examples/twelveson/twelveson.h. Trailer and cipher: docs/BOOTLOADER.md, docs/FIRMWARE.md. */
export const RATE = 26040, IMAGE = 0x18000, KIT_AT = 0x17000, FREE_FIRST = 0x10800, LAST_PAGE = 0x17800, TRAILER = 0x17FF0;
export const FMT = { NONE: 0, B12: 1, B8: 2, B4: 3, SQ: 4 }, MODES = ["ONE SHOT", "GATE", "LOOP"];
const PAGE = 2048, clamp = (x, a, b) => x < a ? a : x > b ? b : x;

/* ---- sample formats. pcm: Float32Array, -1..1, one value a stored sample ---- */
const STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
  130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
  1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
  7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767];
const INDEX = [-1, -1, -1, -1, 2, 4, 6, 8];
const i16 = x => clamp(Math.round(x * 32767), -32768, 32767);
function adpcmStep(a, c) {
  const st = STEPS[a.i]; let d = st >> 3;
  if (c & 4) d += st; if (c & 2) d += st >> 1; if (c & 1) d += st >> 2;
  a.p = clamp(a.p + (c & 8 ? -d : d), -32768, 32767);
  a.i = clamp(a.i + INDEX[c & 7], 0, 88);
}
/* of a squeezed one: whatever it came to */
export const bytesFor = (fmt, n) => fmt === FMT.B12 ? n + Math.ceil(n / 2) : fmt === FMT.B8 ? n : fmt === FMT.B4 ? Math.ceil(n / 256) * 132 : 0;

/* ---- the squeezed format (sdk/examples/twelveson/squeeze.h). Its encoder is C, sdk/host/squeeze.c ---- */
export const PRICES = [2, 8, 20, 45], LONGEST = 0xC0000;          /* what a byte is worth: high, middle, low and lowest quality */
let squeezer = null;
export async function squeezeReady(wasm) { const { instance } = await WebAssembly.instantiate(wasm, {}); instance.exports._initialize?.(); squeezer = instance.exports; }
function squeeze(pcm, price) {
  if (pcm.length > LONGEST) return new Uint8Array(1 << 20);        /* does not fit any synth, and the page says so */
  const to = new Int16Array(squeezer.memory.buffer, squeezer.sq_pcm(), pcm.length); for (let i = 0; i < pcm.length; i++) to[i] = i16(pcm[i]);
  const n = squeezer.sq_encode(pcm.length, price); return n ? new Uint8Array(squeezer.memory.buffer, squeezer.sq_out(), n).slice() : new Uint8Array(1 << 20);
}
const SQ_LEVELS = [1, 2, 3, 4, 6, 16, 1, 1], SQ_PACKED = [0, 8, 5, 4, 3, 2, 0, 0], SQ_STEP = [2, 3, 4, 5, 7, 9, 12, 16, 21, 28, 38, 51, 69, 92, 124, 167, 224, 300, 403, 542, 728, 977, 1313,
  1764, 2369, 3183, 4275, 5743, 7714, 10362, 13919, 18697];
/* a file could hold anything */
export function squeezedOk(d, n) { const k = Math.ceil(n / 1920); if (n > LONGEST || d.length < 2 * k + 17 || d.length > 65535) return false; for (let i = 0; i < k; i++) if ((d[2 * i] | d[2 * i + 1] << 8) + 16 > d.length) return false; return true; }
function unsqueeze(d, n, out) {
  const h = [0, 0, 0, 0], w = [0, 0, 0, 0], v = new DataView(d.buffer, d.byteOffset, d.length); let q = 0, L = 1, step = 0, byte = 0, left = 0, packs = 0;
  for (let i = 0; i < n; i++) {
    if (i % 1920 === 0) { q = v.getUint16(i / 960, true); for (let k = 0; k < 4; k++) { h[k] = v.getInt16(q + 2 * k, true); w[k] = v.getInt16(q + 8 + 2 * k, true); } q += 16; }
    if (i % 120 === 0) { const b = d[q++]; L = SQ_LEVELS[b >> 5]; packs = SQ_PACKED[b >> 5]; step = SQ_STEP[b & 31]; left = 0; }
    let r = 0; if (packs) { if (!left) { byte = d[q++]; left = packs; } left--; r = (2 * (byte % L) + 1 - L) * step; byte = byte / L | 0; }
    let p = 0; for (let k = 0; k < 4; k++) p = p + h[k] * w[k] | 0;
    const x = clamp((p >> 13) + r, -32768, 32767), t = r >> 4;
    for (let k = 0; k < 4; k++) w[k] = clamp(w[k] + (h[k] < 0 ? -t : t), -32768, 32767);
    h[0] = h[1]; h[1] = h[2]; h[2] = h[3]; h[3] = x; out[i] = (x & ~15) / 32768;
  }
  return out;
}

export function encode(fmt, pcm, price = PRICES[0]) {
  if (fmt === FMT.SQ) return squeeze(pcm, price);
  const n = pcm.length, out = new Uint8Array(bytesFor(fmt, n));
  if (fmt === FMT.B12) {
    for (let i = 0, o = 0; i < n; i++) {
      const s = clamp(Math.round(pcm[i] * 2047), -2048, 2047) & 0xFFF;
      if (i & 1) { out[o - 1] |= (s << 4) & 0xFF; out[o++] = s >> 4; } else { out[o++] = s & 0xFF; out[o++] = s >> 8; }
    }
  } else if (fmt === FMT.B8) {
    for (let i = 0; i < n; i++) {
      let s = i16(pcm[i]), sign = s < 0 ? 0x80 : 0, e = 7;
      s = Math.min(Math.abs(s), 32635) + 0x84;
      for (let m = 0x4000; e > 0 && !(s & m); m >>= 1) e--;
      out[i] = ~(sign | e << 4 | (s >> (e + 3) & 15)) & 0xFF;
    }
  } else {
    /* the first step size: try them all on the opening samples and keep the best, so an attack is not blunted */
    let best = 0, least = Infinity; const head = Math.min(n, 48);
    for (let k = 0; k < 89; k++) {
      const a = { p: i16(pcm[0]), i: k }; let err = 0;
      for (let i = 0; i < head; i++) { const s = i16(pcm[i]); adpcmStep(a, code(a, s)); err += (a.p - s) ** 2; }
      if (err < least) { least = err; best = k; }
    }
    const a = { p: i16(pcm[0]), i: best };
    for (let b = 0, o = 0; b < n; b += 256) {
      out[o++] = a.p & 0xFF; out[o++] = a.p >> 8 & 0xFF; out[o++] = a.i; out[o++] = 0;
      for (let k = 0; k < 256; k++) {
        const c = code(a, i16(pcm[Math.min(b + k, n - 1)]));
        adpcmStep(a, c);
        if (k & 1) out[o++] |= c << 4; else out[o] = c;
      }
    }
  }
  return out;
}
function code(a, s) {
  const st = STEPS[a.i]; let d = s - a.p, c = 0;
  if (d < 0) { c = 8; d = -d; }
  if (d >= st) { c |= 4; d -= st; } if (d >= st >> 1) { c |= 2; d -= st >> 1; } if (d >= st >> 2) c |= 1;
  return c;
}
/* what the synth will read back, for the preview and for opening a .bin again */
export function decode(fmt, data, n) {
  const out = new Float32Array(n);
  if (fmt === FMT.SQ) return unsqueeze(data, n, out);
  if (fmt === FMT.B12) for (let i = 0; i < n; i++) {
    const q = i + (i >> 1), s = i & 1 ? data[q] >> 4 | data[q + 1] << 4 : data[q] | (data[q + 1] & 15) << 8;
    out[i] = (s << 20 >> 20) / 2048;
  } else if (fmt === FMT.B8) for (let i = 0; i < n; i++) {
    const u = ~data[i] & 0xFF, t = (((u & 15) << 3) + 0x84) << (u >> 4 & 7);
    out[i] = ((u & 0x80 ? 0x84 - t : t - 0x84) & ~15) / 32768;
  } else {
    const a = { p: 0, i: 0 };
    for (let i = 0; i < n; i++) {
      const b = (i >> 8) * 132, k = i & 255;
      if (!k) { a.p = (data[b] | data[b + 1] << 8) << 16 >> 16; a.i = Math.min(data[b + 2], 88); }
      adpcmStep(a, data[b + 4 + (k >> 1)] >> (k & 1 ? 4 : 0) & 15);
      out[i] = (a.p & ~15) / 32768;
    }
  }
  return out;
}

/* ---- the image ---- */
export function layout(codeBytes, sizes) {
  /* sizes: bytes of each distinct sample. The last page's 2032 bytes take the biggest that fits there; the rest go after the code */
  const from = (codeBytes + PAGE - 1) & ~(PAGE - 1),      /* on a page of its own: a kit sent over USB rewrites whole pages, and none with code */
    at = sizes.map(() => -1), last = sizes.map((s, i) => [s, i]).filter(([s]) => s > 0 && s <= TRAILER - LAST_PAGE).sort((a, b) => b[0] - a[0]);
  let p = from, tail = LAST_PAGE;
  for (const [s, i] of last) if (tail + s <= TRAILER) { at[i] = tail; tail = (tail + s + 7) & ~7; }
  sizes.forEach((s, i) => { if (s > 0 && at[i] < 0) { at[i] = p; p = (p + s + 7) & ~7; } });
  const freeAt = Math.max(FREE_FIRST, (p + PAGE - 1) & ~(PAGE - 1));
  return { at, end: p, fits: p <= KIT_AT, over: Math.max(0, p - KIT_AT), room: KIT_AT - from, used: p - from, tail: tail - LAST_PAGE, freeAt: Math.min(freeAt, KIT_AT), usb: Math.max(0, KIT_AT - freeAt) };
}

const KIT_BYTES = 544, ascii = s => [...s.normalize("NFD").toUpperCase()].filter(c => c >= " " && c <= "~").map(c => c.charCodeAt(0));
/* pads: 16 of null or {name, data, fmt, len, loop, tune, mode, level, decay, filter, choke}; pads may share one data array.
 * more: up to three kits besides, [{name, pads}]. All share the samples' area; their tables lie in it like one more sample */
export function buildImage(code, pads, name = "KIT", id = 0, more = []) {
  const tables = new Uint8Array(KIT_BYTES * more.length), datas = [...new Set([pads, ...more.map(k => k.pads)].flat().filter(p => p).map(p => p.data))]; if (more.length) datas.push(tables);
  const lay = layout(code.length, datas.map(d => d.length));
  if (!lay.fits) throw new Error(`Los samples se pasan por ${lay.over} bytes`);
  const img = new Uint8Array(IMAGE), v = new DataView(img.buffer), first = more.length ? lay.at.at(-1) : 0;
  img.set(code);
  img.fill(0xFF, lay.freeAt, KIT_AT);
  datas.forEach((d, i) => img.set(d, lay.at[i]));
  const write = (o, pads, name, id) => {
    img.fill(0, o, o + KIT_BYTES);
    img.set(ascii("DOCE"), o); img[o + 4] = 1; img[o + 5] = more.length; v.setUint16(o + 6, first >> 3, true);
    v.setUint32(o + 8, id >>> 0, true); v.setUint32(o + 12, lay.freeAt, true);
    img.set(ascii(name).slice(0, 15), o + 16);
    pads.forEach((p, i) => {
      if (!p) return;
      const q = o + 32 + 32 * i;
      img.set(ascii(p.name).slice(0, 8), q);
      v.setUint32(q + 8, lay.at[datas.indexOf(p.data)], true); v.setUint32(q + 12, p.len, true); v.setUint32(q + 16, p.loop || 0, true);
      v.setInt16(q + 20, Math.round(p.tune || 0), true);
      img.set([p.fmt, p.mode || 0, p.level ?? 100, p.decay ?? 127, p.filter ?? 127, p.choke || 0], q + 22);
      if (p.fmt === FMT.SQ) v.setUint16(q + 28, p.data.length, true);
    });
  };
  for (const o of [KIT_AT, KIT_AT + 1024]) write(o, pads, name, id);
  more.forEach((k, i) => write(first + KIT_BYTES * i, k.pads, k.name, id + i + 1));
  return { img: finish(img), layout: lay };
}
/* where the kits' tables are in an image: the first one's, and the others' */
export function kitsAt(img) { const n = img[KIT_AT + 5], at = (img[KIT_AT + 6] | img[KIT_AT + 7] << 8) << 3; return [KIT_AT, ...(n < 4 && at + n * KIT_BYTES <= TRAILER ? Array.from({ length: n }, (_, i) => at + i * KIT_BYTES) : [])]; }
/* length, byte sum, marker: what the bootloader checks before it starts the image. The length reaches
 * the last byte in use, because the flashers refuse anything outside the sum. TWELVESON shortens it itself
 * before its first recording (sdk/src/flash.c, jt_flash_open). */
export function finish(img) {
  const v = new DataView(img.buffer, img.byteOffset); let sum = 0, end = TRAILER;
  while (end && !img[end - 1]) end--;
  const length = Math.max(0x10000, (end + 3) & ~3);
  v.setUint32(TRAILER, length, true);
  for (let i = 0; i <= length; i++) sum += img[i];
  v.setUint32(TRAILER + 4, sum >>> 0, true); img.set([0xAC, 0xEF, 0xAC, 0xEF], TRAILER + 8);
  return img;
}
/* a plain firmware image with no kit (JUNIPER-6) */
export function plainImage(code) { const img = new Uint8Array(IMAGE); img.set(code); return finish(img); }

/* read the kits back out of an image: the first, with the others in `more` */
export function readKit(img) {
  const v = new DataView(img.buffer, img.byteOffset), str = (o, n) => String.fromCharCode(...img.subarray(o, o + n)).replace(/\0.*$/s, "").trim(), seen = new Map();
  const read = o => str(o, 4) !== "DOCE" ? null : { name: str(o + 16, 16), id: v.getUint32(o + 8, true), pads: Array.from({ length: 16 }, (_, i) => {
    const q = o + 32 + 32 * i, fmt = img[q + 22], at = v.getUint32(q + 8, true), len = v.getUint32(q + 12, true), size = fmt === FMT.SQ ? v.getUint16(q + 28, true) : bytesFor(fmt, len);
    if (!fmt || fmt > 4 || !len || !size || len > LONGEST || at + size > IMAGE) return null;
    const key = at + ":" + len; if (!seen.has(key)) seen.set(key, img.slice(at, at + size));
    return { name: str(q, 8), data: seen.get(key), fmt, len, loop: v.getUint32(q + 16, true), tune: v.getInt16(q + 20, true), mode: img[q + 23], level: img[q + 24], decay: img[q + 25], filter: img[q + 26], choke: img[q + 27] };
  }) };
  const [first, ...more] = kitsAt(img).map(read); return first && { ...first, more: more.filter(Boolean) };
}

/* ---- Speck-64/128 in CBC mode, with the key every JT-4000 image uses (docs/FIRMWARE.md) ---- */
const ror = (v, n) => (v >>> n | v << (32 - n)) >>> 0, rol = (v, n) => (v << n | v >>> (32 - n)) >>> 0;
const KEYS = (() => {
  const w = [0x6B614D2D, 0x766F4C65, 0x746F4E65, 0x2D726157], l = w.slice(1), out = []; let k = w[0];
  for (let i = 0; i < 27; i++) { out.push(k); const j = i % 3; l[j] = ((ror(l[j], 8) + k) ^ i) >>> 0; k = (rol(k, 3) ^ l[j]) >>> 0; }
  return out;
})();
export function encrypt(img) {
  const s = new DataView(img.buffer, img.byteOffset), out = new Uint8Array(img.length), d = new DataView(out.buffer);
  let py = 0x11223344, px = 0x55667788;
  for (let i = 0; i < img.length; i += 8) {
    let y = (s.getUint32(i, true) ^ py) >>> 0, x = (s.getUint32(i + 4, true) ^ px) >>> 0;
    for (const k of KEYS) { x = ((ror(x, 8) + y) ^ k) >>> 0; y = (rol(y, 3) ^ x) >>> 0; }
    d.setUint32(i, py = y, true); d.setUint32(i + 4, px = x, true);
  }
  return out;
}
export function decrypt(enc) {
  const s = new DataView(enc.buffer, enc.byteOffset), out = new Uint8Array(enc.length), d = new DataView(out.buffer);
  let py = 0x11223344, px = 0x55667788;
  for (let i = 0; i < enc.length; i += 8) {
    const cy = s.getUint32(i, true), cx = s.getUint32(i + 4, true); let y = cy, x = cx;
    for (let r = 26; r >= 0; r--) { y = ror((y ^ x) >>> 0, 3); x = rol((((x ^ KEYS[r]) >>> 0) - y) >>> 0, 8); }
    d.setUint32(i, (y ^ py) >>> 0, true); d.setUint32(i + 4, (x ^ px) >>> 0, true); py = cy; px = cx;
  }
  return out;
}

/* ---- AIFF, which Chrome does not open, and the drum kits an OP-1 or OP-Z keeps in one: a JSON among its chunks says where each hit is ---- */
export function readAiff(d) {
  const v = new DataView(d.buffer, d.byteOffset, d.length), id = o => String.fromCharCode(...d.subarray(o, o + 4)); let ch = 0, n = 0, bits = 0, rate = 0, kind = "NONE", at = -1, room = 0, op = null;
  if (d.length < 12 || id(0) !== "FORM" || !/^AIF[FC]$/.test(id(8))) return null;
  for (let o = 12; o + 8 <= d.length;) {
    const what = id(o), size = v.getUint32(o + 4), b = o + 8;
    if (what === "COMM") { ch = v.getUint16(b); n = v.getUint32(b + 2); bits = v.getUint16(b + 6); rate = v.getUint32(b + 10) * 2 ** ((v.getUint16(b + 8) & 0x7FFF) - 16383 - 31); if (id(8) === "AIFC" && size >= 22) kind = id(b + 18); }
    else if (what === "SSND") { at = b + 8 + v.getUint32(b); room = Math.min(d.length, b + size) - at; }
    else if (what === "APPL" && id(b) === "op-1") try { op = JSON.parse(new TextDecoder().decode(d.subarray(b + 4, b + size)).replace(/[\0\s]+$/, "")); } catch { /* only the sound, then */ }
    o = b + size + (size & 1);
  }
  const w = bits + 7 >> 3, little = kind === "sowt", float = /^fl32$/i.test(kind); if (!ch || !(rate >= 1000 && rate <= 400000) || at < 0 || w < 1 || w > 4 || !["NONE", "twos", "sowt", "fl32", "FL32", "in24", "in32"].includes(kind)) return null;
  n = Math.min(n, Math.floor(room / w / ch), Math.floor(rate * 600)); const x = new Float32Array(n);
  for (let i = 0, o = at; i < n; i++) for (let c = 0; c < ch; c++, o += w) x[i] += (float ? v.getFloat32(o) : w === 1 ? v.getInt8(o) / 128 : w === 2 ? v.getInt16(o, little) / 32768 : w === 3 ? (v.getInt8(o + (little ? 2 : 0)) << 16 | d[o + 1] << 8 | d[o + (little ? 0 : 2)]) / 8388608 : v.getInt32(o, little) / 2147483648) / ch;
  let hits = null;
  if (op?.type === "drum" && op.start?.length && op.start.length === op.end?.length) {
    /* places are counted in 1/4058 of a sample. A file whose last end does not agree gets the unit that makes it agree */
    const top = Math.max(...op.end), unit = top / 4058 > n * 1.02 || top / 4058 < n * .4 ? top / n : 4058, seen = new Set(); hits = [];
    op.start.forEach((s, i) => { const a = Math.max(0, Math.round(s / unit)), z = Math.min(n, Math.round(op.end[i] / unit) + 1), key = a + ":" + z; if (!(z - a >= 32) || seen.has(key)) return; seen.add(key); hits.push({ a: a / rate, z: z / rate, level: Math.max(0, Math.min(200, Math.round((op.volume?.[i] ?? 8192) / 81.92))) }); });
    if (!hits.length) hits = null;
  }
  return { x, rate, hits, name: typeof op?.name === "string" ? op.name : "" };
}

/* ---- from a recording to a stored sample ---- */
/* linear-phase low-pass and resample in one: windowed sinc read at the new positions */
export function resample(x, from, to) {
  if (Math.abs(from - to) < 1) return Float32Array.from(x);
  const r = from / to, cut = Math.min(1, to / from) * 0.94, half = Math.ceil(12 / cut), n = Math.max(1, Math.floor(x.length / r)), out = new Float32Array(n);
  for (let i = 0; i < n; i++) {
    const c = i * r, a = Math.max(0, Math.ceil(c - half)), b = Math.min(x.length - 1, Math.floor(c + half)); let s = 0, g = 0;
    for (let k = a; k <= b; k++) {
      const t = c - k, w = 0.5 + 0.5 * Math.cos(Math.PI * t / half), h = (t ? Math.sin(Math.PI * cut * t) / (Math.PI * t) : cut) * w;
      s += x[k] * h; g += h;
    }
    out[i] = s / (Math.abs(g) > 0.5 ? g : 1);
  }
  return out;
}
/* three bands, in dB: a shelf below 150 Hz, a bell at 1 kHz, a shelf above 5 kHz (R. Bristow-Johnson's cookbook) */
export function equalize(x, rate, [low, mid, high]) {
  if (!low && !mid && !high) return x;
  const y = Float32Array.from(x);
  for (const [kind, db, hz] of [[0, low, 150], [1, mid, 1000], [2, high, 5000]]) {
    if (!db) continue;
    const A = 10 ** (db / 40), w = 2 * Math.PI * Math.min(hz, rate * .4) / rate, c = Math.cos(w), al = Math.sin(w) / 2 / (kind === 1 ? .7 : Math.SQRT1_2), r = 2 * Math.sqrt(A) * al, k = kind === 2 ? -1 : 1;
    const [b0, b1, b2, a0, a1, a2] = kind === 1 ? [1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A]
      : [A * (A + 1 - k * (A - 1) * c + r), 2 * k * A * (A - 1 - k * (A + 1) * c), A * (A + 1 - k * (A - 1) * c - r), A + 1 + k * (A - 1) * c + r, -2 * k * (A - 1 + k * (A + 1) * c), A + 1 + k * (A - 1) * c - r];
    let z1 = 0, z2 = 0;
    for (let i = 0; i < y.length; i++) { const v = y[i], o = (b0 * v + z1) / a0; z1 = b1 * v - a1 * o + z2; z2 = b2 * v - a2 * o; y[i] = o; }
  }
  return y;
}
/* turbo: the record at 45 or 78 trick. The sample goes in faster than it should and `tune` brings it back down */
export const TURBO = [["Normal", 1], ["33 a 45", 1.35], ["Doble", 2], ["33 a 78", 2.31], ["Triple", 3], ["Cuádruple", 4]];
export function prepare(pcm, rate, { turbo = 1, reverse = false, normalize = true, gain = 1 } = {}) {
  const y = resample(pcm, rate, RATE / turbo);
  let top = 1e-6; for (const s of y) top = Math.max(top, Math.abs(s));
  const g = (normalize ? 0.97 / top : 1) * gain;
  for (let i = 0; i < y.length; i++) y[i] = clamp(y[i] * g, -1, 1);
  if (reverse) y.reverse();
  const tail = Math.min(40, y.length >> 2);                       /* no click where it was cut */
  for (let i = 0; i < tail; i++) y[y.length - 1 - i] *= i / tail;
  return { pcm: y, tune: -1200 * Math.log2(turbo) };
}
