/* Puts the page together in one file: node web/taller/build.mjs [out.html]
 * Run first: make -C sdk APP=twelveson && web/taller/wasm.sh. JUNIPER-6 comes ready made in prebuilt/, from its own repository. */
import { readFileSync, writeFileSync } from "node:fs";
const at = f => new URL(f, import.meta.url), text = f => readFileSync(at(f), "utf8"), b64 = f => readFileSync(at(f)).toString("base64");
const plain = s => s.replace(/^import .*$/gm, "").replace(/^export /gm, "").trim();
const names = [...text("prebuilt/patches.h").split("FACTORY_NAMES[128][12] = {")[1].split("};")[0].matchAll(/"([^"]*)"/g)].map(m => m[1]);
const data = { patches: names, twelvesonWasm: b64("../../sdk/build/web/twelveson.wasm"), squeezeWasm: b64("../../sdk/build/web/squeeze.wasm"), juniperWasm: b64("prebuilt/juniper6.wasm"), twelvesonBin: b64("../../sdk/build/twelveson/twelveson.bin"), juniperBin: b64("prebuilt/juniper6.bin") };
const js = [plain(text("kit.js")), `/* ===== usb.js ===== */\n${plain(text("usb.js"))}`, `/* ===== factory.js ===== */\n{ /* its own names */\n${plain(text("factory.js")).replace("function factoryKit()", "globalThis.factoryKit = function ()").replace(/\}\s*$/, "};")}\n}\nconst factoryKit = globalThis.factoryKit;`, `/* ===== machine.js ===== */\n${plain(text("machine.js"))}`, `/* ===== the firmwares: WebAssembly to play here, ARM code to flash ===== */\nconst DATA = ${JSON.stringify(data)};`, `/* ===== app.js ===== */\n${text("app.js")}`].join("\n\n");
const out = process.argv[2] ? process.argv[2] : at("taller.html"); writeFileSync(out, text("page.html").replace("/*APP*/", () => js)); console.log("ok", js.length);
