/* An image whose pads are squeezed, and what the page says they decode to: for test_squeeze.py.
 *     node tools/squeeze_case.mjs code.bin out.img out.json [one.f32 ...] */
import { readFileSync, writeFileSync } from "node:fs";
import { buildImage, decode, encode, squeezeReady, FMT, PRICES } from "../web/taller/kit.js";
import { factoryKit } from "../web/taller/factory.js";
const [code, out, json, ...more] = process.argv.slice(2), R = 26040;
await squeezeReady(readFileSync(new URL("../sdk/build/web/squeeze.wasm", import.meta.url)));
let seed = 1; const rnd = () => (seed = seed * 1103515245 + 12345 >>> 0) / 2 ** 31 - 1;
const make = (n, f) => Float32Array.from({ length: n }, (_, i) => f(i));
const hard = [["RUIDO", make(4000, () => rnd())], ["CUADRADA", make(6001, i => i % 90 < 45 ? 1 : -1)], ["CORTO", make(17, i => Math.sin(i))], ["CLICKS", make(5000, i => i % 1000 ? 0 : 1)], ["TONO", make(9000, i => .9 * Math.sin(i * .11))], ["SILENCIO", make(30000, () => 0)]];
const sounds = more.length ? more.map(f => { const b = readFileSync(f); return [f.replace(/.*\/|\.f32/g, ""), new Float32Array(b.buffer.slice(b.byteOffset, b.byteOffset + b.length))]; })
  : [...factoryKit().slice(0, 10).map(p => [p.name, decode(p.fmt, p.data, p.len)]), ...hard];
const pads = Array(16).fill(null).map((_, i) => { if (!sounds[i]) return null; const [name, pcm] = sounds[i], data = encode(FMT.SQ, pcm, more.length ? PRICES[2] : PRICES[i % 4]); return { name, data, fmt: FMT.SQ, len: pcm.length, loop: pcm.length >> 1, mode: 0 }; });
const { img } = buildImage(new Uint8Array(readFileSync(code)), pads, "SQUEEZE", 5); writeFileSync(out, img);
writeFileSync(json, JSON.stringify(pads.map((p, i) => p && { name: p.name, bytes: p.data.length, pcm: Array.from(decode(4, p.data, p.len), x => Math.round(x * 32768)) })));
