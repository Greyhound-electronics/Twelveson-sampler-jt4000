/* Put a sample kit behind TWELVESON's code and write the update file, or check one.
 *
 *   node tools/twelveson_kit.mjs code.bin out.bin [plain.bin]    the factory kit
 *   node tools/twelveson_kit.mjs --list file.bin                 what is in a finished .bin
 *
 * Your own samples: web/taller/index.html does the same with files you drop on it. */
import { readFileSync, writeFileSync } from "node:fs";
import { buildImage, decrypt, encrypt, readKit, FMT } from "../web/taller/kit.js";
import { factoryKit } from "../web/taller/factory.js";
const [a, b, c] = process.argv.slice(2), F = Object.fromEntries(Object.entries(FMT).map(([k, v]) => [v, k]));
if (a === "--list") {
  const k = readKit(decrypt(new Uint8Array(readFileSync(b))));
  if (!k) { console.error("error: no tiene un kit de TWELVESON"); process.exit(1); }
  console.log(k.name); k.pads.forEach((p, i) => console.log(String(i + 1).padStart(2), p ? `${p.name.padEnd(8)} ${F[p.fmt]} ${String(p.data.length).padStart(6)} bytes ${(p.len / 26040 / 2 ** (p.tune / 1200)).toFixed(2)} s` : "-"));
} else {
  const { img, layout: l } = buildImage(new Uint8Array(readFileSync(a)), factoryKit(), "FABRICA", 0x12);
  writeFileSync(b, encrypt(img)); if (c) writeFileSync(c, img);
  console.log(`kit: ${l.used} de ${l.room} bytes + ${l.tail} de 2032; libre para grabar por USB: ${l.usb} bytes`);
}
