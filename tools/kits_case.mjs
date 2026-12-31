/* An image with two kits; with a third argument, four, as v9 had them, for test_banks.py:  node tools/kits_case.mjs code.bin out.img */
import { readFileSync, writeFileSync } from "node:fs";
import { buildImage, decode, encode, readKit, squeezeReady, FMT, PRICES } from "../web/taller/kit.js";
import { factoryKit } from "../web/taller/factory.js";
const [code, out, four] = process.argv.slice(2); await squeezeReady(readFileSync(new URL("../sdk/build/web/squeeze.wasm", import.meta.url)));
const f = factoryKit().map(p => ({ ...p, data: encode(FMT.SQ, decode(p.fmt, p.data, p.len), PRICES[1]), fmt: FMT.SQ })), back = [...f].reverse(), kits = [{ name: "DOS", pads: back }, { name: "TRES", pads: f.map((p, i) => i < 3 ? p : null) }, { name: "CUATRO", pads: f.map((p, i) => i === 12 ? { ...p, level: 55 } : null) }].slice(0, four ? 3 : 1);
const { img, layout } = buildImage(new Uint8Array(readFileSync(code)), f, "UNO", 1000, kits), r = readKit(img);
if ([r, ...r.more].map(k => k.name).join() !== (four ? "UNO,DOS,TRES,CUATRO" : "UNO,DOS") || r.more[0].pads[0].name !== back[0].name) throw new Error("no vuelve igual");
writeFileSync(out, img); console.log(kits.length + 1, "kits en", layout.used, "bytes");
