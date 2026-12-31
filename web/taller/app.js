const PATCHES = DATA.patches;
const $ = id => document.getElementById(id), css = n => getComputedStyle(document.body).getPropertyValue(n);
const unb64 = s => Uint8Array.from(atob(s), c => c.charCodeAt(0));
const WASM = { twelveson: unb64(DATA.twelvesonWasm), juniper: unb64(DATA.juniperWasm) }, CODE = { twelveson: unb64(DATA.twelvesonBin), juniper: unb64(DATA.juniperBin) };

/* ===== the machine: runs on the page until the first touch, then in the audio thread ===== */
let app = "twelveson", ctx = null, node = null, here = null, gen = 0, image = null;
const inp = { b: 0, k: 0, kb: 0, cut: 4095, res: 0, enc: 0 };
const send = m => node?.port ? node.port.postMessage(m) : here?.on(m);
const push = () => send({ input: [inp.b, inp.k, inp.kb, inp.cut, inp.res, inp.enc] });
const oled = $("oled").getContext("2d"), pic = oled.createImageData(128, 32);
function show(s) {
  if (!s) return;
  for (let i = 0; i < 4096; i++) { const o = i * 4, on = s.px[i]; pic.data[o] = on ? 214 : 5; pic.data[o + 1] = on ? 238 : 7; pic.data[o + 2] = on ? 255 : 11; pic.data[o + 3] = 255; }
  oled.putImageData(pic, 0, 0);
  six.forEach((el, i) => el.classList.toggle("lit", !!(s.leds >> i & 1)));
  /* a pad chosen on the machine is chosen here too; the first one it reports is only where it starts */
  if (app === "twelveson" && s.pad >= 0 && s.pad !== itsPad) { const first = itsPad < 0, k = s.pad >> 4, p = s.pad & 15; itsPad = s.pad; if (first) return; if (k !== bk) toKit(k, false); if (p !== cur) pick(p, false); }
}
let itsPad = -1;
async function boot() {
  const my = ++gen; node?.port?.postMessage({ stop: 1 }); node?.disconnect?.(); node = here = null; itsPad = -1;
  const flash = app === "twelveson" ? image : null;
  if (ctx) {
    try {
      const n = new AudioWorkletNode(ctx, "jt", { numberOfInputs: 0, outputChannelCount: [1], processorOptions: { wasm: WASM[app], flash } });
      n.port.onmessage = e => { if (my === gen) show(e.data); }; n.connect(ctx.destination); node = n; push(); if (flash) send({ bank: bk }); return;
    } catch { /* no AudioWorklet here: the page makes the sound */ }
  }
  const { instance } = await WebAssembly.instantiate(WASM[app], {}); if (my !== gen) return;
  here = new Machine(instance, flash); push(); if (flash) send({ bank: bk });
  if (ctx) { const n = ctx.createScriptProcessor(1024, 0, 1); n.onaudioprocess = e => { if (my === gen && here) { here.fill(e.outputBuffer.getChannelData(0), ctx.sampleRate); show(here.screen()); } }; n.connect(ctx.destination); node = n; return; }
  const mute = new Float32Array(320); let t = performance.now();
  (function idle() { if (my !== gen || !here || ctx) return; const n = performance.now(); for (let k = 0; t < n && k < 8; k++, t += 10) here.fill(mute, 32000); if (t < n) t = n; show(here.screen()); requestAnimationFrame(idle); })();
}
let waking = null;
const wake = () => waking ??= (async () => {
  try { ctx = new AudioContext({ sampleRate: 32000, latencyHint: "interactive" }); } catch { ctx = new AudioContext(); }
  const url = URL.createObjectURL(new Blob([WORKLET()], { type: "text/javascript" }));
  try { await ctx.audioWorklet.addModule(url); } catch { try { await ctx.audioWorklet.addModule("data:text/javascript;charset=utf-8," + encodeURIComponent(WORKLET())); } catch { /* falls back in boot */ } }
  await ctx.resume(); await boot(); $("hint").textContent = "Suena. Bajá el volumen antes de subir la resonancia: el filtro silba solo.";
})();
const strike = (note, on) => wake().then(() => send({ midi: [on ? 0x90 : 0x80, note, on ? 100 : 0] }));       /* also when this very touch is what starts the sound */
addEventListener("pointerdown", () => { wake(); ctx?.resume(); }, true); addEventListener("keydown", () => { wake(); }, true);

/* ---- its controls. A press lasts at least 70 ms: the firmware wants two readings that agree ---- */
const BTN = [["OSC", "b", 1, "1"], ["LFO", "k", 1, "2"], ["FILTER", "k", 2, "3"], ["AMP", "k", 4, "4"], ["ARP", "k", 8, "5"], ["SETTINGS", "b", 2, "6"]];
$("six").innerHTML = BTN.map(b => `<button class="hw"><i></i>${b[0] === "SETTINGS" ? "SETT." : b[0]}</button>`).join("");
const six = [...$("six").children], presses = new Map();
function press(el, f, bit, down) {
  if (down) { if (presses.has(el)) return; presses.set(el, performance.now()); el.classList.add("down"); inp[f] |= bit; push(); }
  else if (presses.has(el)) { const wait = Math.max(0, 70 - (performance.now() - presses.get(el))); setTimeout(() => { presses.delete(el); el.classList.remove("down"); inp[f] &= ~bit; push(); }, wait); }
}
function wire(el, f, bit) {
  el.onpointerdown = e => { e.preventDefault(); if (e.shiftKey && presses.has(el)) return press(el, f, bit, false); el.setPointerCapture?.(e.pointerId); el.latch = e.shiftKey; press(el, f, bit, true); };
  el.onpointerup = el.onpointercancel = () => { if (!el.latch) press(el, f, bit, false); };
  el.onkeydown = e => { if ((e.key === "Enter" || e.key === " ") && !e.repeat) { e.preventDefault(); press(el, f, bit, true); } };
  el.onkeyup = e => { if (e.key === "Enter" || e.key === " ") press(el, f, bit, false); };
  el.oncontextmenu = e => e.preventDefault();
}
six.forEach((el, i) => wire(el, BTN[i][1], BTN[i][2])); wire($("select"), "k", 0x20);
const turn = n => { inp.enc += 8 * n; push(); };
for (const [id, d] of [["less", -1], ["more", 1]]) {
  let t; const stop = () => clearTimeout(t), go = n => { turn(d); t = setTimeout(() => go(n + 1), n ? Math.max(45, 150 - n * 12) : 380); };
  $(id).onpointerdown = e => { e.preventDefault(); $(id).setPointerCapture?.(e.pointerId); go(0); }; $(id).onpointerup = $(id).onpointercancel = stop; $(id).onclick = e => { if (!e.detail) turn(d); }; $(id).oncontextmenu = e => e.preventDefault();
}
$("select").onwheel = e => { e.preventDefault(); turn(e.deltaY > 0 ? 1 : -1); };
$("cut").oninput = e => { inp.cut = +e.target.value; push(); }; $("res").oninput = e => { inp.res = +e.target.value; push(); };
const BLACK = [2, 4, 7, 9, 11, 14]; { let w = 0; $("keys").innerHTML = Array.from({ length: 16 }, (_, k) => BLACK.includes(k) ? `<button class="k" data-k="${k}" style="left:${w * 10 - 3.5}%" aria-label="Tecla ${k + 1}"></button>` : `<button class="w" data-k="${k}" style="left:${w++ * 10}%" aria-label="Tecla ${k + 1}"></button>`).join(""); }
const keyEl = [...$("keys").children], held = new Map();                /* pointer or letter -> key */
function keysNow() { const on = new Set(held.values()); inp.kb = 0; keyEl.forEach((el, k) => { el.classList.toggle("down", on.has(k)); if (on.has(k)) inp.kb |= 0x8000 >> k; }); push(); }
const drop = id => { if (!held.has(id)) return; const k = held.get(id); setTimeout(() => { if (held.get(id) === k) { held.delete(id); keysNow(); } }, 45); };
$("keys").onpointerdown = e => { const k = e.target.dataset.k; if (k === undefined) return; e.preventDefault(); e.target.releasePointerCapture?.(e.pointerId); held.set(e.pointerId, +k); keysNow(); };
$("keys").onpointermove = e => { if (!held.has(e.pointerId)) return; const k = document.elementFromPoint(e.clientX, e.clientY)?.dataset?.k; if (k !== undefined && held.get(e.pointerId) !== +k) { held.set(e.pointerId, +k); keysNow(); } };
addEventListener("pointerup", e => drop(e.pointerId)); addEventListener("pointercancel", e => drop(e.pointerId)); $("keys").oncontextmenu = e => e.preventDefault();
const LETTERS = "zxdcfvbhnjmk,.ñ-";                                        /* two rows of a keyboard, as a piano */
const ROW = { z: 0, x: 1, d: 2, c: 3, f: 4, v: 5, b: 6, h: 7, n: 8, j: 9, m: 10, k: 11, ",": 12, ".": 13, "ñ": 14, "-": 15, ";": 14, "/": 15 };
const typing = e => /INPUT|SELECT|TEXTAREA/.test(e.target.tagName) && e.target.type !== "range" || e.ctrlKey || e.metaKey || e.altKey;
addEventListener("keydown", e => {
  if (typing(e) || e.repeat && !e.key.startsWith("Arrow")) return; const k = e.key.toLowerCase(), i = BTN.findIndex(b => b[3] === k);
  if (k in ROW) { held.set(k, ROW[k]); keysNow(); } else if (i >= 0) press(six[i], BTN[i][1], BTN[i][2], true);
  else if (k === " " && e.target.tagName !== "BUTTON") { e.preventDefault(); press($("select"), "k", 0x20, true); }
  else if (k === "arrowup" || k === "arrowdown") { if (e.target.type === "range") return; e.preventDefault(); turn(k === "arrowup" ? 1 : -1); }
});
addEventListener("keyup", e => { const k = e.key.toLowerCase(), i = BTN.findIndex(b => b[3] === k); if (k in ROW) drop(k); if (i >= 0) press(six[i], BTN[i][1], BTN[i][2], false); if (k === " ") press($("select"), "k", 0x20, false); });
addEventListener("blur", () => { held.clear(); keysNow(); for (const [el] of presses) { const i = six.indexOf(el); press(el, i < 0 ? "k" : BTN[i][1], i < 0 ? 0x20 : BTN[i][2], false); } });

/* ===== the kit ===== */
/* what a kit has besides its sounds: the synth's patterns and settings, as bytes (sdk/examples/twelveson/xfer.c). A pad's own
 * settings, ten bytes of them, ride on the pad, as `ed`: tune, fine, start, end, level, decay, filter, envelope, mode, choke | channel << 4 */
let extra = null; const ED = { level: 4, mode: 8, choke: 9 }, CHANNEL = [0, 1, 2, 2, 1, 1, 3, 3, 0, 1, 3, 2, 4, 5, 5, 2];
let pads = Array(16).fill(null), cur = 0, view = [0, 1], past = [], lay = null, dirty = 0;
/* two kits to a synth, one in hand: `pads` are its, and its name is in the box */
const KITS = 2;
let banks = Array.from({ length: KITS }, () => ({ name: "", pads: Array(16).fill(null) })), bk = 0;
const inHand = () => { banks[bk] = { name: $("kname").value, pads }; return banks; }, full = b => b.pads.some(Boolean);
const remember = () => { past.push({ bk, banks: inHand().map(b => ({ name: b.name, pads: b.pads.map(p => p && { ...p }) })) }); if (past.length > 40) past.shift(); $("undo").disabled = false; };
const FLAT = [0, 0, 0], EQ = ["eql", "eqm", "eqh"];
const fromRaw = p => p && { name: p.name, out: { data: p.data, len: p.len, tune: p.tune, loop: p.loop }, src: null, rate: 0, a: 0, z: 0, fmt: p.fmt, q: 1, eq: FLAT, turbo: 1, norm: true, rev: false, semi: 0, mode: p.mode, choke: p.choke, level: p.level, decay: p.decay, filter: p.filter, loopAt: p.len ? p.loop / p.len : 0 };
/* a pad that came ready made gets a recording to cut only when somebody wants to cut it */
function source(p) { if (p.src) return p; p.src = decode(p.fmt, p.out.data, p.out.len); p.cutFrom = "out"; p.rate = RATE * 2 ** (p.out.tune / 1200); p.a = 0; p.z = p.src.length / p.rate; p.peak = null; return p; }
function render(p) {
  const cut = p.src.subarray(Math.floor(p.a * p.rate), Math.max(Math.floor(p.a * p.rate) + 64, Math.ceil(p.z * p.rate)));
  const { pcm, tune } = prepare(equalize(cut, p.rate, p.eq), p.rate, { turbo: p.turbo, reverse: p.rev, normalize: p.norm }); let loop = Math.round(p.loopAt * pcm.length);
  if (p.mode === 2) {                                              /* slide the loop's start to where the wave best meets its end */
    let least = Infinity, best = loop; const n = pcm.length;
    for (let L = Math.max(64, loop - 500); L < Math.min(n - 64, loop + 500); L++) { let e = 0; for (let k = 1; k <= 48; k++) e += Math.abs(pcm[L - k] - pcm[n - 41 - k]); if (e < least) { least = e; best = L; } }
    loop = best; p.out = { data: encode(p.fmt, pcm.subarray(0, n - 40), PRICES[p.q]), len: n - 40, tune, loop }; return;
  }
  p.out = { data: encode(p.fmt, pcm, PRICES[p.q]), len: pcm.length, tune, loop };
}
const packed = pads => pads.map(p => p && { name: p.name, data: p.out.data, fmt: p.fmt, len: p.out.len, loop: p.out.loop, tune: p.out.tune + 100 * p.semi, mode: p.mode, level: p.level, decay: p.decay, filter: p.filter, choke: p.choke });
const secs = p => p.out.len / RATE / 2 ** (p.out.tune / 1200);
let idOf = 1;
/* the image with the kits up to the last that has anything, or up to `least` */
const makeImage = (least = 0) => { inHand(); let n = Math.max(least, banks.findLastIndex(full)) + 1 || 1; return buildImage(CODE.twelveson, packed(banks[0].pads), banks[0].name || "KIT", idOf, banks.slice(1, n).map((b, i) => ({ name: b.name || `KIT ${i + 2}`, pads: packed(b.pads) }))); };
const everyData = () => { const n = Math.max(bk, banks.findLastIndex(full)), l = [...new Set(inHand().flatMap(b => b.pads).filter(Boolean).map(p => p.out.data))].map(d => d.length); if (n > 0) l.push(544 * n); return l; };
function commit(mask) {                                            /* pads changed: image, synth, drawing, memory */
  const list = everyData(); lay = layout(CODE.twelveson.length, list);
  if (lay.fits) { image = makeImage(bk).img; if (app === "twelveson") send({ flash: image, mask: mask | dirty, bank: bk }); dirty = 0; } else dirty |= mask;
  const total = lay.room + 2032, used = lay.used + lay.tail, own = new Set(pads.filter(Boolean).map(p => p.out.data)); drawKits();
  $("bar").className = "bar" + (lay.fits ? "" : " bad");
  $("bar").innerHTML = barItems().map(d => `<i class="${d === pads[cur]?.out.data ? "on" : own.has(d) ? "" : "far"}" style="flex:0 0 ${(d.length / Math.max(total, used) * 100).toFixed(2)}%"></i>`).join("");
  const kb = n => (n / 1024).toFixed(1).replace(".", ","), left = Math.max(0, total - used), s = (n, d = 1) => (n / d).toFixed(1).replace(".", ","), kits = banks.filter(full).length, long = [...new Map(banks.flatMap(b => b.pads).filter(Boolean).map(p => [p.out.data, secs(p)])).values()].reduce((a, b) => a + b, 0);
  $("memtext").innerHTML = lay.fits ? `<b>${s(long)} s de sonido${kits > 1 ? ` en ${kits} kits, ` : " en "}${kb(used)} de ${kb(total)} KB.</b> Queda lugar para unos ${s(left, RATE * .24)} s más comprimidos, o ${s(left, RATE * .5156)} s en 4 bits. Para grabar por USB: ${lay.usb >= 2048 ? s(lay.usb, RATE * .5156) + " s en 4 bits" : "nada, dejá más lugar si lo vas a usar"}.` : `<span class="warn">Te pasaste por ${kb(lay.over)} KB.</span> Son ${s(long)} s de sonido${kits > 1 ? ` en ${kits} kits` : ""}. Tocá Comprimir todo para que entren.`;
  $("save").disabled = app === "twelveson" && !lay.fits; $("fit").disabled = fitting || !banks.some(full); keep();
}
function change(f, mask = 1 << cur, again = true) { remember(); const p = pads[cur]; if (p && again) source(p); f(p); if (p && again && pads[cur] === p) { render(p); p.mini = null; } commit(mask); drawPads(); drawEd(); }
/* The whole kit squeezed, as well as fits: each step sounds a little less good than the one before. Last ones slow the samples down */
const TRIES = [[0, 1], [1, 1], [0, 1.35], [2, 1], [1, 1.35], [2, 1.35], [1, 2], [2, 2], [2, 2.31], [3, 2], [2, 3], [3, 3], [2, 4], [3, 4]], BEST = ["alta", "media", "baja", "mínima"];
let fitting = false;
$("fit").onclick = async () => {
  if (fitting || busy) return; fitting = true; $("fit").disabled = true; const was = pads, mark = past.at(-1), all = inHand().flatMap(b => b.pads).map(p => p && { ...p }), extraKits = Math.max(bk, banks.findLastIndex(full)), src = new Map(); let done = null;
  for (const p of all) if (p && !p.src) { const s = src.get(p.out.data); if (s) Object.assign(p, s); else { source(p); src.set(p.out.data, { src: p.src, rate: p.rate, a: p.a, z: p.z, cutFrom: p.cutFrom }); } }
  const ids = new Map(all.filter(Boolean).map((p, i) => [p.src, i]));
  for (const [i, [q, turbo]] of TRIES.entries()) {
    const seen = new Map(), next = all.map(p => p && { ...p, fmt: 4, q, turbo: Math.max(p.turbo, turbo), mini: null });
    for (const p of next) if (p) {
      const id = [ids.get(p.src), p.a, p.z, p.turbo, p.norm, p.rev, p.mode === 2, p.loopAt, p.eq].join(); if (seen.has(id)) { p.out = seen.get(id); continue; }
      $("memtext").textContent = `Comprimiendo ${p.name || "un pad"}… (${i + 1} de ${TRIES.length} intentos como mucho)`; await new Promise(r => setTimeout(r)); render(p); seen.set(id, p.out);
    }
    if (pads !== was || past.at(-1) !== mark) { done = null; break; }        /* somebody changed the kit meanwhile */
    if (layout(CODE.twelveson.length, [...seen.values()].map(o => o.data.length).concat(extraKits > 0 ? 544 * extraKits : [])).fits) { done = [next, q, turbo]; break; }
  }
  fitting = false; if (!done) { commit(0); if (pads === was && past.at(-1) === mark) $("memtext").innerHTML = `<span class="warn">No entra ni comprimido al máximo.</span> Acortá algún corte.`; return; }
  remember(); banks = banks.map((b, i) => ({ name: b.name, pads: done[0].slice(16 * i, 16 * i + 16) })); pads = banks[bk].pads; commit(0xFFFF); drawPads(); if (pads[cur]) fitView(source(pads[cur])); drawEd();
  $("memtext").innerHTML += ` <b>Calidad ${BEST[done[1]]}${done[2] > 1 ? `, a 1/${String(done[2]).replace(".", ",")} de velocidad` : ""}.</b> Con Deshacer volvés.`;
};
let later; const soon = f => { clearTimeout(later); later = setTimeout(f, 140); };

$("pads").innerHTML = Array.from({ length: 16 }, (_, i) => `<button class="pad" id="pad${i}"><canvas width="96" height="36"></canvas><b></b><small></small></button>`).join("");
const padEl = [...$("pads").children], narrow = matchMedia("(max-width:560px)");
function mini(p) { if (p.mini) return p.mini; const x = decode(p.fmt, p.out.data, p.out.len), m = p.mini = new Float32Array(48); for (let i = 0; i < 48; i++) for (let k = Math.floor(i * x.length / 48); k < (i + 1) * x.length / 48; k += 3) m[i] = Math.max(m[i], Math.abs(x[k])); return m; }
function drawPads() {
  padEl.forEach((el, i) => {
    const p = pads[i], c = el.firstChild.getContext("2d"); el.setAttribute("aria-pressed", i === cur); el.children[1].textContent = p ? p.name || `PAD ${i + 1}` : `${i + 1}`; el.children[2].textContent = p ? `${secs(p).toFixed(2).replace(".", ",")} s${narrow.matches ? "" : ` · ${+(p.out.data.length * 8 / p.out.len).toFixed(1)} bits`.replace(".", ",")}` : "vacío";
    c.clearRect(0, 0, 96, 36); if (p) { c.fillStyle = getComputedStyle(el).color; mini(p).forEach((v, x) => c.fillRect(x * 2, 18 - v * 17, 1.4, Math.max(1, v * 34))); }
  });
}
function pick(i, sound = true) { cur = i; const p = pads[i]; if (p) source(p), fitView(p); if (sound) { strike(36 + i, 1); setTimeout(() => strike(36 + i, 0), 220); } drawPads(); drawEd(); commitBar(); $("put").textContent = `Poner en el pad ${cur + 1}`; }
const barItems = () => [...new Set(banks.flatMap(b => b.pads).filter(Boolean).map(p => p.out.data))];
function commitBar() { barItems().forEach((d, i) => $("bar").children[i]?.classList.toggle("on", d === pads[cur]?.out.data)); }
const fitView = p => { const d = p.src.length / p.rate, m = Math.max(0.02, (p.z - p.a) * 0.25); view = d > 6 && p.z - p.a < d / 6 ? [Math.max(0, p.a - m), Math.min(d, p.z + m)] : [0, d]; };
padEl.forEach((el, i) => { el.onclick = () => pick(i); el.ondragover = e => { e.preventDefault(); el.classList.add("over"); }; el.ondragleave = () => el.classList.remove("over"); el.ondrop = e => { e.preventDefault(); e.stopPropagation(); el.classList.remove("over"); if (e.dataTransfer.files.length) take([...e.dataTransfer.files], i); else if (chosen) put(i); }; });
addEventListener("dragover", e => e.preventDefault()); addEventListener("drop", e => { e.preventDefault(); if (e.dataTransfer?.files.length) take([...e.dataTransfer.files], cur); });

/* ---- the chosen pad ---- */
$("turbo").innerHTML = TURBO.map(([n, v]) => `<option value="${v}">${n}${v > 1 ? ` (÷${String(v).replace(".", ",")})` : ""}</option>`).join("");
const eqSay = id => { const v = +$(id).value; $(id + "v").textContent = `${v > 0 ? "+" : v < 0 ? "−" : ""}${Math.abs(v)} dB`; };
const FIELDS = ["name", "a", "z", "fmt", "turbo", "mode", "choke", "semi", "level", "loop", "norm", "rev", ...EQ, "eq0", "hear", "zin", "zout", "zcut", "chop", "clear"];
function drawEd() {
  const p = pads[cur]; FIELDS.forEach(f => $(f).disabled = !p); $("name").placeholder = `PAD ${cur + 1}`;
  if (!p) { $("name").value = ""; $("cutinfo").textContent = "Pad vacío: cargá un audio o soltalo encima."; drawWave(); return; }
  const set = (id, v) => { if (document.activeElement !== $(id)) $(id).value = v; };
  set("name", p.name); set("a", p.a.toFixed(3)); set("z", p.z.toFixed(3)); set("fmt", p.fmt === 4 ? `4${p.q}` : p.fmt); set("turbo", p.turbo); set("mode", p.mode); set("choke", p.choke); set("semi", p.semi); set("level", p.level); set("loop", p.loopAt); EQ.forEach((id, i) => { $(id).value = p.eq[i]; eqSay(id); });
  $("norm").checked = p.norm; $("rev").checked = p.rev; $("looplab").hidden = p.mode !== 2; $("cutinfo").textContent = `${(p.z - p.a).toFixed(2).replace(".", ",")} s, ${(p.out.data.length / 1024).toFixed(1).replace(".", ",")} KB`; drawWave();
}
const wave = $("wave");
function drawWave() {
  const w = wave.clientWidth, h = wave.clientHeight, r = Math.min(2, devicePixelRatio || 1), c = wave.getContext("2d"), p = pads[cur]; if (!w) return;
  if (wave.width !== Math.round(w * r)) { wave.width = Math.round(w * r); wave.height = Math.round(h * r); } c.setTransform(r, 0, 0, r, 0, 0); c.clearRect(0, 0, w, h); if (!p?.src) return;
  const [v0, v1] = view, px = t => (t - v0) / (v1 - v0) * w, spp = (v1 - v0) * p.rate / w, step = Math.max(1, Math.floor(spp / 60));
  const xa = px(p.a), xz = px(p.z); c.fillStyle = "#3a3524"; c.fillRect(xa, 0, xz - xa, h);
  for (let x = 0; x < w; x++) { let lo = 0, hi = 0; for (let k = Math.floor(v0 * p.rate + x * spp), e = k + Math.max(1, spp); k < e && k < p.src.length; k += step) { const s = p.src[k]; if (s < lo) lo = s; if (s > hi) hi = s; } c.fillStyle = x >= xa && x <= xz ? "#ffcd0a" : "#7d7867"; c.fillRect(x, h / 2 - hi * h * .46, 1, Math.max(1, (hi - lo) * h * .46)); }
  c.fillStyle = "#fff"; for (const [x, d] of [[xa, 1], [xz, -1]]) { c.fillRect(x - 1, 0, 2, h); c.fillRect(d > 0 ? x : x - 12, 0, 12, 18); c.fillRect(d > 0 ? x : x - 12, h - 18, 12, 18); }
  if (p.mode === 2) { c.fillStyle = "#ff5a3f"; c.fillRect(px(p.a + (p.z - p.a) * p.loopAt) - 1, 0, 2, h); }
}
let grab = null;
wave.onpointerdown = e => { const p = pads[cur]; if (!p?.src) return; wave.setPointerCapture(e.pointerId); const w = wave.clientWidth, x = e.offsetX, px = t => (t - view[0]) / (view[1] - view[0]) * w, da = Math.abs(px(p.a) - x), dz = Math.abs(px(p.z) - x); remember(); grab = { how: Math.min(da, dz) < 26 ? (da < dz ? "a" : "z") : "pan", x, a: p.a, z: p.z, v: [...view] }; };
wave.onpointermove = e => {
  const p = pads[cur]; if (!grab || !p) return; const d = p.src.length / p.rate, dt = (e.offsetX - grab.x) / wave.clientWidth * (view[1] - view[0]);
  if (grab.how === "a") p.a = Math.min(p.z - .004, Math.max(0, grab.a + dt)); else if (grab.how === "z") p.z = Math.max(p.a + .004, Math.min(d, grab.z + dt)); else { const s = grab.v[1] - grab.v[0], v = Math.max(0, Math.min(d - s, grab.v[0] - dt)); view = [v, v + s]; }
  drawEd();
};
wave.onpointerup = wave.onpointercancel = () => { if (!grab) return; const p = pads[cur], cut = grab.how !== "pan"; grab = null; if (cut) { render(p); p.mini = null; commit(1 << cur); drawPads(); drawEd(); hear(); } else past.pop(); };
const zoom = k => { const p = pads[cur]; if (!p) return; source(p); const d = p.src.length / p.rate, m = Math.min(Math.max((p.a + p.z) / 2, view[0]), view[1]), s = Math.min(d, Math.max(.01, (view[1] - view[0]) * k)), v = Math.max(0, Math.min(d - s, m - s / 2)); view = [v, v + s]; drawWave(); };
$("zin").onclick = () => zoom(.5); $("zout").onclick = () => zoom(2); $("zcut").onclick = () => { const p = pads[cur], d = p.src.length / p.rate, m = (p.z - p.a) * .08; view = [Math.max(0, p.a - m), Math.min(d, p.z + m)]; drawWave(); };
const hear = () => { const c = cur; strike(36 + c, 1); setTimeout(() => strike(36 + c, 0), Math.min(1500, pads[c] ? Math.max(220, secs(pads[c]) * 1000) : 200)); }; $("hear").onclick = hear;
$("name").onchange = e => change(p => p.name = e.target.value.toUpperCase(), 0, false);
$("a").onchange = e => change(p => { p.a = Math.max(0, Math.min(p.z - .004, +e.target.value || 0)); }); $("z").onchange = e => change(p => { p.z = Math.min(p.src.length / p.rate, Math.max(p.a + .004, +e.target.value || 0)); });
const edSet = (p, id) => { if (!p.ed) return; p.ed = p.ed.slice(); p.ed[ED[id]] = id === "choke" ? p.ed[9] & 0xF0 | p.choke : p[id]; };
$("fmt").onchange = e => { const v = +e.target.value; change(p => { p.fmt = v > 4 ? 4 : v; if (v > 4) p.q = v % 10; }); hear(); };
for (const id of ["turbo", "mode"]) $(id).onchange = e => { change(p => { p[id] = +e.target.value; if (ED[id]) edSet(p, id); if (id === "mode" && p.mode === 2 && !p.loopAt) p.loopAt = .5; }); hear(); };
for (const id of ["choke", "semi", "level"]) $(id).onchange = e => { change(p => { p[id] = +e.target.value; if (ED[id]) edSet(p, id); }, 1 << cur, false); hear(); };
EQ.forEach((id, i) => { $(id).oninput = () => eqSay(id); $(id).onchange = e => { const v = +e.target.value; change(p => p.eq = p.eq.map((x, k) => k === i ? v : x)); hear(); }; });
$("eq0").onclick = () => { if (pads[cur]) change(p => p.eq = FLAT); hear(); };
$("loop").oninput = e => { const p = pads[cur]; p.loopAt = +e.target.value; drawWave(); soon(() => { change(q => q.loopAt = +e.target.value); hear(); }); };
$("norm").onchange = e => { change(p => p.norm = e.target.checked); hear(); }; $("rev").onchange = e => { change(p => p.rev = e.target.checked); hear(); };
$("clear").onclick = () => change(() => pads[cur] = null, 1 << cur, false);
$("chop").onclick = () => { const p = pads[cur], n = +$("slices").value, d = (p.z - p.a) / n, from = cur; let mask = 0; remember(); source(p); for (let i = 0; i < n && from + i < 16; i++) { const q = pads[from + i] = { ...p, name: `${(p.name || "CORTE").slice(0, 5)} ${i + 1}`.slice(0, 8), a: p.a + d * i, z: p.a + d * (i + 1), mini: null }; render(q); mask |= 1 << from + i; } commit(mask); pick(from); };
$("undo").onclick = () => { if (busy || !past.length) return; const u = past.pop(); banks = u.banks; bk = u.bk; pads = banks[bk].pads; $("kname").value = banks[bk].name; $("undo").disabled = !past.length; if (pads[cur]) source(pads[cur]), fitView(pads[cur]); commit(0xFFFF); drawPads(); drawEd(); };

/* ---- audio files ---- */
const newPad = (name, x, rate, a, z) => ({ name: name.normalize("NFD").replace(/[^\w ]/g, "").replace(/_/g, " ").trim().slice(0, 8).toUpperCase(), src: x, rate, a, z, fmt: 4, q: 1, eq: FLAT, turbo: 1, norm: true, rev: false, semi: 0, mode: 0, choke: 0, level: 100, decay: 127, filter: 127, loopAt: 0, mini: null });
async function decodeFile(f) {
  const own = readAiff(new Uint8Array(await f.arrayBuffer())); if (own) return own;
  const buf = await new OfflineAudioContext(1, 1, 48000).decodeAudioData(await f.arrayBuffer()), n = Math.min(buf.length, buf.sampleRate * 600), x = new Float32Array(n);
  for (let c = 0; c < buf.numberOfChannels; c++) { const d = buf.getChannelData(c); for (let i = 0; i < n; i++) x[i] += d[i] / buf.numberOfChannels; }
  return { x, rate: buf.sampleRate };
}
/* a drum kit of an OP-1 or OP-Z: takes the place of the whole kit */
async function openHits(f, k) {
  const list = Array(16).fill(null), hits = k.hits.slice(0, 16); $("memtext").textContent = `Leyendo ${f.name}…`; await new Promise(r => setTimeout(r));
  hits.forEach((h, i) => { const p = list[i] = newPad(`OP ${i + 1}`, k.x, k.rate, h.a, h.z); p.level = h.level; render(p); });
  useKit(list, f.name.replace(/\.[^.]*$/, "").slice(0, 15).toUpperCase(), extra); drawUsb();
  $("savemsg").textContent = `Abrí un kit de OP-1: ${hits.length} golpes${k.hits.length > 16 ? ` de ${k.hits.length}, los que entran en 16 pads` : ""}.`;
}
/* ---- sounds to choose from: any number of kits and recordings, open beside the pads ---- */
let shelf = [], chosen = null, heard = null;
async function openShelf(files) {
  const bad = [];
  for (const f of files) {
    $("shelfsay").textContent = `Leyendo ${f.name}…`; await new Promise(r => setTimeout(r)); const base = f.name.replace(/\.[^.]*$/, ""), add = (name, list) => { const l = list.filter(Boolean); if (l.length) shelf.push({ name, list: l }); else throw 0; };
    try {
      if (/\.json$/i.test(f.name)) { const k = readKitFile(await f.text()); [k, ...k.more].filter(full).forEach((b, i) => add(b.name || `${base} ${i + 1}`, b.pads)); continue; }
      if (/\.bin$/i.test(f.name)) { const k = readKit(decrypt(new Uint8Array(await f.arrayBuffer()))); [k, ...k.more].forEach(b => add(b.name || base, b.pads.map(fromRaw))); continue; }
      const g = await decodeFile(f), short = base.replace(/[-_.]/g, " ").trim().slice(0, 5);
      if (g.hits) add(base, g.hits.map((h, i) => Object.assign(newPad(`${short} ${i + 1}`, g.x, g.rate, h.a, h.z), { level: h.level })));
      else add(base, [newPad(base.replace(/[-.]/g, " "), g.x, g.rate, 0, Math.min(g.x.length / g.rate, 6))]);
    } catch { bad.push(f.name); }
  }
  $("shelf").hidden = !shelf.length && !bad.length; drawShelf(); if (bad.length) $("shelfsay").textContent = `No pude abrir ${bad.join(", ")}.`; $("shelf").scrollIntoView({ block: "nearest" });
}
function drawShelf() {
  const box = $("shelflist"); box.textContent = "";
  shelf.forEach((k, n) => {
    const row = document.createElement("div"), head = document.createElement("div"), name = document.createElement("b"), shut = document.createElement("button"), chips = document.createElement("div");
    row.className = "srow"; head.className = "row"; name.textContent = k.name; shut.className = "x"; shut.textContent = "Cerrar"; shut.setAttribute("aria-label", `Cerrar ${k.name}`); shut.onclick = () => { shelf.splice(n, 1); if (!shelf.length) $("shelf").hidden = true; drawShelf(); }; head.append(name, shut); chips.className = "chips";
    k.list.forEach(p => { const c = document.createElement("button"); c.className = "chip"; c.textContent = p.name || "Sin nombre"; c.draggable = true; c.setAttribute("aria-pressed", chosen === p); c.onclick = () => { chosen = p; listen(p); drawShelf(); }; c.ondragstart = e => { chosen = p; e.dataTransfer.setData("text/plain", p.name); }; chips.append(c); });
    row.append(head, chips); box.append(row);
  });
  const there = shelf.some(k => k.list.includes(chosen)); if (!there) chosen = null; $("put").disabled = !chosen; $("put").textContent = `Poner en el pad ${cur + 1}`; $("shelfsay").textContent = chosen ? `Elegiste ${chosen.name}.` : "Tocá un sonido para escucharlo.";
}
async function listen(p) {
  await wake(); try { heard?.stop(); } catch { /* it had ended */ }
  const s = { ...p }; source(s); const x = s.src.subarray(Math.floor(s.a * s.rate), Math.ceil(s.z * s.rate)), b = ctx.createBuffer(1, x.length, Math.max(3000, s.rate)); b.copyToChannel(x, 0); let top = .01; for (const v of x) top = Math.max(top, Math.abs(v));
  const g = ctx.createGain(); g.gain.value = .6 / top; heard = ctx.createBufferSource(); heard.buffer = b; heard.connect(g).connect(ctx.destination); heard.start();
}
/* the chosen sound on a pad; then the next empty one is in turn */
function put(i) {
  if (!chosen) return; remember(); const p = pads[i] = { ...chosen, ed: null, mini: null }; if (!p.out) render(p); source(p); commit(1 << i);
  let n = i; for (let k = 1; k < 16; k++) if (!pads[(i + k) % 16]) { n = (i + k) % 16; break; } pick(n, false); drawShelf();
}
$("put").onclick = () => put(cur); $("shelfopen").onclick = $("shelfmore").onclick = () => $("shelffiles").click(); $("shelffiles").onchange = e => { const f = [...e.target.files]; e.target.value = ""; if (f.length) openShelf(f); };
$("shelfshut").onclick = () => { shelf = []; chosen = null; $("shelf").hidden = true; drawShelf(); };
async function take(files, at) {
  if (files.length > 1) {                                          /* kits among them go to the shelf */
    const kits = []; for (const f of files) if (/\.(json|bin)$/i.test(f.name) || /\.aif[fc]?$/i.test(f.name) && readAiff(new Uint8Array(await f.arrayBuffer()))?.hits) kits.push(f);
    if (kits.length) { await openShelf(kits); files = files.filter(f => !kits.includes(f)); if (!files.length) return; }
  }
  if (files.length === 1 && /\.(bin|zip|json)$/i.test(files[0].name)) return openBin(files[0]);
  remember(); let mask = 0, bad = [], i = at;
  for (const f of files) {
    if (i > 15) break; $("memtext").textContent = `Leyendo ${f.name}…`;
    try {
      const got = await decodeFile(f), { x, rate } = got; if (got.hits && files.length === 1) { past.pop(); await openHits(f, got); return; } let top = 0; for (const s of x) top = Math.max(top, Math.abs(s)); if (top < 1e-4) throw 0;
      let a = 0; while (a < x.length && Math.abs(x[a]) < top * .02) a++; a = Math.max(0, a - 40);
      const d = x.length / rate, z = d - a / rate > 6 ? a / rate + 3 : d;      /* long ones start with their first three seconds */
      const p = pads[i] = newPad(f.name.replace(/\.[^.]*$/, "").replace(/[-.]/g, " "), x, rate, a / rate, z);
      render(p); mask |= 1 << i++;
    } catch { bad.push(f.name); }
  }
  if (!mask) past.pop();
  commit(mask); pick(at, !!mask); if (bad.length) { $("memtext").textContent = `No pude leer ${bad.join(", ")}. Probá con WAV o MP3.`; }
}
$("load").onclick = () => $("file").click(); $("many").onclick = () => $("files").click();
$("file").onchange = e => { if (e.target.files[0]) take([e.target.files[0]], cur); e.target.value = ""; }; $("files").onchange = e => { if (e.target.files.length) take([...e.target.files], cur); e.target.value = ""; };

/* ---- the kit across visits: this browser only ---- */
const db = new Promise(r => { try { const q = indexedDB.open("taller-jt4000", 1); q.onupgradeneeded = () => q.result.createObjectStore("k"); q.onsuccess = () => r(q.result); q.onerror = () => r(null); } catch { r(null); } });
let saving; function keep() { clearTimeout(saving); saving = setTimeout(async () => { try { (await db)?.transaction("k", "readwrite").objectStore("k").put({ v: 1, extra, ...(([b, ...more]) => ({ name: b.name, pads: b.pads, more }))(inHand().map(b => ({ name: b.name, pads: b.pads.map(p => p && { ...p, mini: null }) }))) }, "kit"); } catch { /* private window: nothing is kept */ } }, 250); }
const recall = async () => { try { const d = await db; return d && await new Promise(r => { const q = d.transaction("k").objectStore("k").get("kit"); q.onsuccess = () => r(q.result); q.onerror = () => r(null); }); } catch { return null; } };

/* ---- files in and out ---- */
const factory = () => factoryKit().map(fromRaw);
/* others: the rest of a set of kits, which takes the place of all; without, only the kit in hand changes */
function useKit(list, name, more = null, others = null) {
  remember(); extra = more; if (others) { spill(others.slice(KITS - 1)); banks = Array.from({ length: KITS }, (_, i) => others[i - 1] || { name: "", pads: Array(16).fill(null) }); bk = 0; }
  pads = list; $("kname").value = name; commit(0xFFFF); pick(0, false);
}
/* v9 had four kits: what does not have a place now is not lost, it goes to the shelf */
function spill(kits) { const l = kits.filter(full); if (!l.length) return; for (const b of l) shelf.push({ name: b.name || "Kit", list: b.pads.filter(Boolean) }); $("shelf").hidden = false; drawShelf(); $("shelfsay").textContent = "Acá quedaron los kits que no entran en los dos de la JT."; }
$("kits").innerHTML = Array.from({ length: KITS }, (_, i) => `<button class="kitb" data-k="${i}"><b>Kit ${i + 1}</b><small></small></button>`).join("");
$("kits").onclick = e => { const b = e.target.closest("button"); if (b) toKit(+b.dataset.k); };
function drawKits() { [...$("kits").children].forEach((el, i) => { const b = banks[i], n = b.pads.filter(Boolean).length; el.setAttribute("aria-pressed", i === bk); el.lastChild.textContent = n ? `${b.name || "Sin nombre"}, ${n}` : "vacío"; }); }
function toKit(k, tell = true) { if (k === bk || busy || fitting) return; inHand(); bk = k; pads = banks[k].pads; $("kname").value = banks[k].name || (full(banks[k]) ? "" : `KIT ${k + 1}`); if (tell || !lay?.fits) commit(0xFFFF); else { drawKits(); commitBar(); [...$("bar").children].forEach((el, i) => el.classList.toggle("far", !pads.some(p => p?.out.data === barItems()[i]))); keep(); } pick(cur, false); }
$("factory").onclick = () => useKit(factory(), "FABRICA"); $("empty").onclick = () => useKit(Array(16).fill(null), "MI KIT"); $("open").onclick = () => $("binfile").click(); $("binfile").onchange = e => { if (e.target.files[0]) openBin(e.target.files[0]); e.target.value = ""; };
const b64 = d => { let s = ""; for (let i = 0; i < d.length; i += 8192) s += String.fromCharCode(...d.subarray(i, i + 8192)); return btoa(s); };
/* The whole kit as one file: the sounds as the synth has them, the recordings they were cut from (what is in use of them, and a
 * second to each side), patterns, mixer and settings */
function kitFile() {
  const src = new Map(); inHand();
  for (const p of banks.flatMap(b => b.pads)) if (p?.src && p.rate !== undefined && p.cutFrom !== "out") { const s = src.get(p.src) || src.set(p.src, { rate: p.rate, a: 1e9, z: 0 }).get(p.src); s.a = Math.min(s.a, Math.max(0, p.a - 1)); s.z = Math.max(s.z, Math.min(p.src.length / p.rate, p.z + 1)); }
  const order = [...src.keys()], sources = order.map(x => { const s = src.get(x); s.from = Math.floor(s.a * s.rate); const c = x.subarray(s.from, Math.ceil(s.z * s.rate)), i = new Int16Array(c.length); for (let k = 0; k < c.length; k++) i[k] = Math.max(-32768, Math.min(32767, Math.round(c[k] * 32767))); return { rate: s.rate, pcm: b64(new Uint8Array(i.buffer)) }; });
  return JSON.stringify({ format: "twelveson-kit", version: 1, name: banks[0].name, sources, pads: banks[0].pads.map(one), more: banks.slice(1).map(b => ({ name: b.name, pads: b.pads.map(one) })), patterns: extra ? b64(extra.patterns) : null, settings: extra ? b64(extra.settings) : null });
  function one(p) { if (!p) return null; const s = src.get(p.src), off = s ? s.from / s.rate : 0; return { name: p.name, fmt: p.fmt, q: p.q, data: b64(p.out.data), len: p.out.len, tune: p.out.tune, loop: p.out.loop, turbo: p.turbo, norm: p.norm, rev: !!s && p.rev, eq: s ? p.eq : FLAT, semi: p.semi, mode: p.mode, choke: p.choke, level: p.level, decay: p.decay, filter: p.filter, loopAt: p.loopAt, ed: p.ed ? [...p.ed] : null, source: s ? order.indexOf(p.src) : -1, a: s ? p.a - off : 0, z: s ? p.z - off : 0 }; }
}
const listOf = p => p?.more?.some(k => k.pads.some(Boolean));
function openKitFile(text) {
  const k = readKitFile(text); useKit(k.pads, k.name, k.extra, listOf(k) ? k.more : null); drawUsb();
}
function readKitFile(text) {
  const k = JSON.parse(text), num = (x, lo, hi, d) => Number.isFinite(x) ? Math.max(lo, Math.min(hi, x)) : d; if (k.format !== "twelveson-kit" || k.version !== 1 || k.pads?.length !== 16) throw 0;
  const src = (k.sources || []).map(s => { const b = unb64(s.pcm), i = new Int16Array(b.buffer, 0, b.length >> 1), x = new Float32Array(i.length); for (let n = 0; n < x.length; n++) x[n] = i[n] / 32767; return { x, rate: num(s.rate, 1000, 200000, 48000) }; }), same = new Map();
  const one = p => {
    if (!p) return null; const fmt = num(p.fmt | 0, 1, 4, 3), len = num(p.len | 0, 1, LONGEST, 1); if (!same.has(p.data)) same.set(p.data, unb64(p.data)); const data = same.get(p.data); if (fmt === 4 ? !squeezedOk(data, len) : data.length !== bytesFor(fmt, len)) throw 0;
    const s = src[p.source], d = s ? s.x.length / s.rate : 0, a = num(p.a, 0, d, 0), z = num(p.z, a + .004, Math.max(d, a + .004), d);
    return { name: String(p.name || "").slice(0, 8), out: { data, len, tune: num(p.tune, -12000, 12000, 0), loop: num(p.loop, 0, len, 0) }, src: s?.x || null, rate: s?.rate || 0, a, z, fmt, q: num(p.q | 0, 0, 3, 1), eq: FLAT.map((_, i) => num(p.eq?.[i], -12, 12, 0)), turbo: num(p.turbo, 1, 4, 1), norm: !!p.norm, rev: !!p.rev, semi: num(p.semi, -24, 24, 0), mode: num(p.mode | 0, 0, 2, 0), choke: num(p.choke | 0, 0, 4, 0), level: num(p.level, 0, 200, 100), decay: num(p.decay, 0, 127, 127), filter: num(p.filter, 0, 127, 127), loopAt: num(p.loopAt, 0, 1, 0), ed: p.ed?.length === 10 ? Uint8Array.from(p.ed) : null, mini: null };
  }, kit = b => ({ name: String(b.name || "").slice(0, 15), pads: b.pads.map(one) });
  return { ...kit(k), more: (Array.isArray(k.more) ? k.more : []).filter(b => b?.pads?.length === 16).slice(0, 3).map(kit), extra: k.patterns && k.settings ? { patterns: unb64(k.patterns), settings: unb64(k.settings) } : null };
}
async function openBin(f) {
  if (/\.json$/i.test(f.name)) { try { openKitFile(await f.text()); $("savemsg").textContent = `Abrí el kit ${$("kname").value}, ${extra ? "con sus patterns, mixer y ajustes" : "solo los sonidos"}.`; } catch { $("savemsg").textContent = "Ese archivo no es un kit de TWELVESON, o está dañado."; } return; }
  let b = new Uint8Array(await f.arrayBuffer()); if (b[0] === 0x50 && b[1] === 0x4B) { const v = new DataView(b.buffer), o = 30 + v.getUint16(26, true) + v.getUint16(28, true); b = b.slice(o, o + v.getUint32(18, true)); }   /* the .zip this page saves: stored, the .bin first */
  const k1 = readAiff(b); if (k1?.hits) return openHits(f, k1);
  if (b[0] === 0x7B) return openBin(new File([b], "kit.json"));
  const k = b.length === IMAGE ? readKit(decrypt(b)) : null; if (!k) { $("savemsg").textContent = "Ese archivo no es un kit de TWELVESON ni de OP-1. Si es un audio suelto, cargalo en un pad."; return; }
  useKit(k.pads.map(fromRaw), k.name, null, k.more.length ? k.more.map(m => ({ name: m.name, pads: m.pads.map(fromRaw) })) : null); drawUsb(); $("savemsg").textContent = `Abrí el kit ${k.name}.`;
}
function zip(files) {                                              /* stored, not squeezed */
  const T = Array.from({ length: 256 }, (_, n) => { for (let k = 0; k < 8; k++) n = n & 1 ? 0xEDB88320 ^ n >>> 1 : n >>> 1; return n >>> 0; }), crc = d => { let c = ~0; for (const x of d) c = T[(c ^ x) & 255] ^ c >>> 8; return ~c >>> 0; };
  const parts = [], dir = []; let at = 0; const now = new Date(), dt = (now.getFullYear() - 1980 << 9 | now.getMonth() + 1 << 5 | now.getDate()) << 16 | now.getHours() << 11 | now.getMinutes() << 5;
  for (const [name, data] of files) { const n = new TextEncoder().encode(name), h = new DataView(new ArrayBuffer(30)), c = new DataView(new ArrayBuffer(46)), sum = crc(data); [[0, 0x04034b50], [10, dt], [14, sum], [18, data.length], [22, data.length]].forEach(([o, v]) => h.setUint32(o, v, true)); h.setUint16(4, 20, true); h.setUint16(26, n.length, true); [[0, 0x02014b50], [12, dt], [16, sum], [20, data.length], [24, data.length], [42, at]].forEach(([o, v]) => c.setUint32(o, v, true)); c.setUint16(4, 20, true); c.setUint16(6, 20, true); c.setUint16(28, n.length, true); parts.push(h, n, data); dir.push(c, n); at += 30 + n.length + data.length; }
  const size = dir.reduce((s, x) => s + x.byteLength, 0), e = new DataView(new ArrayBuffer(22)); e.setUint32(0, 0x06054b50, true); e.setUint16(8, files.length, true); e.setUint16(10, files.length, true); e.setUint32(12, size, true); e.setUint32(16, at, true); return new Blob([...parts, ...dir, e], { type: "application/zip" });
}
const slugOf = () => $("kname").value.normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/[^\w-]+/g, " ").trim().replace(/ +/g, "-") || "kit";
async function saveFile(name, data, type, done) {                  /* where the page is: a download, or through the app that shows it */
  const msg = $("savemsg");
  if (!embedded) { const a = document.createElement("a"); a.href = URL.createObjectURL(new Blob([data], { type })); a.download = name; a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 9000); msg.textContent = done; return; }
  vault ??= await claude.use("downloads"); if (!vault) { msg.textContent = "Acá no se pueden guardar archivos. Abrí el taller.html en un navegador."; return; }
  const put = async () => { try { await vault.save({ filename: name, data }); } catch (e) { if (["declined", "host_unavailable"].includes(e?.code)) throw e; await vault.save({ filename: name.replace(/\.\w+$/, ".zip"), data: zip([[name, data]]) }); } };       /* a kind of file the app does not take goes in a .zip */
  try { await put(); msg.textContent = done; }
  catch (e) { msg.textContent = e?.code === "declined" ? "No se guardó." : e?.code === "host_unavailable" ? "La app no puede guardar archivos. Abrí esta página en un navegador." : "No se pudo guardar. Probá de nuevo."; }
}
$("savekit").onclick = () => { const name = `TWELVESON-${slugOf()}.json`; return saveFile(name, new TextEncoder().encode(kitFile()), "application/json", `${name} guardado: ${extra ? "sonidos, patterns, mixer y ajustes" : "los sonidos y sus cortes. Para que lleve también patterns y mixer, traé el kit de la JT"}.`); };

/* ===== the synth over USB ===== */
let link = null, busy = false;
const usbSay = t => $("usbmsg").textContent = t, usbBar = x => { $("usbbar").hidden = x < 0; $("usbbar").value = Math.max(0, x); };
function drawUsb() { $("kitsend").disabled = $("kitget").disabled = busy; $("withpat").disabled = busy || !extra; if (!extra) $("withpat").checked = false; $("patsay").textContent = extra ? "Mandar también sus patterns, mixer y ajustes. Reemplaza los de la JT" : "Este kit no trae patterns: en la JT quedan los que tenga"; }
const WHY = { none: "No encuentro la JT. Fijate que esté prendida, con TWELVESON, y con un cable USB que lleve datos.", old: "La JT no contesta. Tiene que tener el TWELVESON 1.0 o más nuevo para los sonidos comprimidos y los dos kits: flasheá el .bin de esta página una vez, y de ahí en más los kits van por USB. Si ya lo tiene, cerrá los otros programas que la estén usando.", nokit: "La JT no tiene ningún kit adentro.", noaccess: "El navegador no dio permiso para usar MIDI. Tocá el candado de la barra de direcciones y permitilo." };
async function usb(job) {
  if (busy) return;
  if (!navigator.requestMIDIAccess) { usbSay(isSecureContext ? "Este navegador no puede hablar con la JT. En la compu o en Android usá Chrome o Edge; en iPhone y iPad no se puede." : "Así abierto, el navegador no deja usar el USB. En la compu abrí el taller.html con Chrome; en el teléfono la página tiene que estar en una dirección https."); return; }
  busy = true; drawUsb(); usbSay("Buscando la JT…"); let began = false;
  try {
    let midi; try { midi = await navigator.requestMIDIAccess({ sysex: true }); } catch { throw new Error(embedded ? "embedded" : "noaccess"); }
    link = await Link.find(midi); usbBar(0); began = true; await job(link);
  } catch (e) { usbSay(e.message === "embedded" ? "Adentro de Claude no se puede usar el USB. Abrí el archivo taller.html con Chrome." : WHY[e.message] || (began ? "Se cortó. Revisá el cable y probá de nuevo. Si la JT no prende, quedó esperando firmware: flasheale el .bin y listo." : "No pude hablar con la JT. Probá de nuevo.")); }
  if (link) { link.inp.onmidimessage = null; link.inp.close?.(); link.out.close?.(); link = null; }
  busy = false; usbBar(-1); drawUsb();
}
$("kitget").onclick = () => usb(async l => {
  usbSay("Trayendo el kit…"); const r = await l.fetch(usbBar), k = readKit(r.img); if (!k) throw new Error("nokit");
  const inUse = new DataView(r.settings.slice(0, 4).buffer).getUint32(0, true), raw = b => ({ name: b.name, pads: b.pads.map((p, i) => { const q = fromRaw(p); if (!q || b.id !== inUse) return q; q.ed = r.settings.slice(4 + 10 * i, 14 + 10 * i); q.level = q.ed[4]; q.mode = q.ed[8]; q.choke = q.ed[9] & 15; return q; }) }), list = raw(k).pads;
  useKit(list, k.name || "DE LA JT", { patterns: r.patterns, settings: r.settings }, k.more.map(raw)); drawUsb(); $("withpat").checked = true; usbSay(`Traje ${k.more.length ? `${k.more.length + 1} kits` : `el kit ${$("kname").value}`}: ${banks.flatMap(b => b.pads).filter(Boolean).length} sonidos, patterns, mixer y ajustes. Con Guardar todo te queda en un archivo.`);
});
function settingsBytes() { const s = extra.settings.slice(); inHand()[0].pads.forEach((p, i) => s.set(p?.ed || [0, 0, 0, 255, p?.level ?? 100, p?.decay ?? 127, p?.filter ?? 127, 0, p?.mode ?? 0, (p?.choke ?? 0) | CHANNEL[i] + 1 << 4], 4 + 10 * i)); return s; }
$("kitsend").onclick = () => usb(async l => {
  if (!lay.fits) { usbSay("El kit no entra. Acortá algún sample primero."); return; }
  idOf = crypto.getRandomValues(new Uint32Array(1))[0]; const b = makeImage(), kits = b.img[KIT_AT + 5] + 1, all = extra && $("withpat").checked, from = KIT_AT - b.layout.room;
  usbSay("Mandando. No desenchufes la JT."); const t = performance.now(); await l.send(b.img, from, b.layout.end, all ? extra.patterns : null, all ? settingsBytes() : null, x => { usbBar(x); if (x >= 1) usbSay("La JT está guardando. No la desenchufes."); });
  usbSay(`Listo en ${Math.max(1, Math.round((performance.now() - t) / 1000))} s: ${kits > 1 ? `los ${kits} kits están` : `${banks[0].name || "el kit"} está`} en la JT, verificado. Queda guardado aunque la apagues.`);
});
addEventListener("beforeunload", e => { if (busy) e.preventDefault(); });

let vault = null; const embedded = !!globalThis.claude?.use; if (embedded) claude.use("downloads").then(d => vault = d, () => { });
$("save").onclick = async () => {
  const slug = slugOf(), name = app === "twelveson" ? `TWELVESON-${slug}.bin` : "JUNIPER-6.bin", msg = $("savemsg");
  if (app === "twelveson") { idOf = crypto.getRandomValues(new Uint32Array(1))[0]; image = makeImage().img; }
  const enc = encrypt(app === "twelveson" ? image : plainImage(CODE.juniper));
  if (!embedded) return saveFile(name, enc, "application/octet-stream", `${name} bajado: 96 KB, listo para flashear.`);
  vault ??= await claude.use("downloads"); if (!vault) { msg.textContent = "Acá no se pueden guardar archivos. Abrí esta página en un navegador, o usá el taller.html que está en el repo."; return; }
  try { await vault.save({ filename: name.replace(".bin", ".zip"), data: zip([[name, enc]]) }); msg.textContent = `Guardado. Adentro del .zip está ${name}: descomprimilo antes de flashear.`; }
  catch (e) { msg.textContent = e?.code === "declined" ? "No se guardó." : e?.code === "host_unavailable" ? "La app no puede guardar archivos. Abrí esta página en un navegador." : "No se pudo guardar. Probá de nuevo."; }
};
$("kname").onchange = () => commit(0);

/* ===== TWELVESON or JUNIPER-6 ===== */
const MOVES = {
  twelveson: [["Un botón", "abre su página. OSC: pads. LFO: el pad elegido a 16 alturas. FILTER, AMP: sus perillas. ARP: los 16 pasos. SETTINGS: samplear por USB"], ["El mismo botón otra vez", "pasa a la perilla siguiente; − y + la mueven"], ["SELECT", "play y stop"], ["Mantené SELECT y tocá un botón", "mutea su canal del mixer, 1 a 6, o lo vuelve a abrir. En qué canal va cada pad: OSC, séptima perilla, MIXER"], ["Mantené SELECT y ARP un segundo", "graba. Parada, espera tu primer golpe. Igual con OSC copia el pattern, con LFO lo pega, con AMP lo borra (tres segundos, los borra todos), y con SETTINGS guarda todo"], ["Mantené SELECT y una tecla", "elige el pattern 1 a 16"], ["Mantené SETTINGS y tocá 1 o 2", "carga ese kit. Los patterns siguen siendo los mismos"], ["Mantené SELECT y − o +", "tempo"], ["Mantené ARP y una tecla", "elige de qué pad son los pasos"], ["Mantené un paso y − o +", "le cambia la altura"], ["Mantené AMP y una tecla", "mutea ese pad"], ["Mantené FILTER y una tecla", "un punch-in FX mientras la tengas: 1 a 4 repite 1/4, build, stretch y eco; después repite, baja, sube y acorta, en 1/8, 1/16 y 1/32. En la tercera perilla de FILTER, GLITCH, las teclas los tocan solas, y − o + suma feedback, lo-fi u octava abajo. Si estás grabando, quedan en el pattern"], ["En la compu", "1 a 6 los botones, espacio SELECT, flechas − y +, y Z X D C F V… las teclas. Con Shift + clic un botón queda trabado"]],
  juniper: [["Un botón", "abre su página de faders. OSC: DCO. LFO. FILTER: VCF y HPF. AMP: envolvente y chorus. ARP: secuenciador y arpegiador. SETTINGS: patches"], ["El mismo botón otra vez", "pasa al fader siguiente; − y + lo mueven"], ["SELECT", "play y stop"], ["Mantené SELECT y tocá ARP", "graba. Parado, paso a paso; andando, en vivo"], ["Mantené SELECT y una tecla", "elige el pattern 1 a 16"], ["Mantené SELECT y − o +", "octava"], ["Mantené SELECT y tocá FILTER", "filtro digital o el analógico de la máquina"], ["Mantené SETTINGS y una tecla", "tu patch 1 a 16; un segundo más y guarda ahí"], ["En la compu", "1 a 6 los botones, espacio SELECT, flechas − y +, y Z X D C F V… las teclas. Con Shift + clic un botón queda trabado"]]
};
$("juniperinfo").innerHTML = `<h2 class="lines">JUNIPER-6</h2><p><b>Seis voces, como la Juno-6.</b></p><p>Sierra, pulso con PWM, sub y ruido por voz, filtro de cuatro polos con el envolvente propio de cada una, pasaaltos y el chorus I, II o los dos juntos. Todo pasa después por el filtro analógico de la JT.</p><div class="ed"><h3>Para empezar</h3><ul style="margin:0;padding-left:1.2em;display:grid;gap:8px"><li>SELECT: suena el pattern 1, cuatro acordes.</li><li>− y + recorren los 128 patches de fábrica de la Juno-106.</li><li>AMP y después AMP seis veces más: el chorus.</li><li>ARP cinco veces más y +: el arpegiador. Tocá un acorde.</li></ul></div><h3>Los 128 patches</h3><div class="patches" id="patches">${PATCHES.map((n, i) => `<button data-n="${i}"><b>${i < 64 ? "A" : "B"}${(i >> 3 & 7) + 1}${(i & 7) + 1}</b> ${n}</button>`).join("")}</div><p>Los patches salen de <a href="https://github.com/shorepine/amy" target="_blank" rel="noopener">AMY</a>. El motor es otro: AMY pesa unos 400 KB y acá entran 96.</p>`;
$("patches").onclick = e => { const b = e.target.closest("button"); if (!b) return; send({ midi: [0xC0, +b.dataset.n, 0] }); for (const x of $("patches").children) x.setAttribute("aria-pressed", x === b); setTimeout(() => [48, 55, 60, 64].forEach(n => { send({ midi: [0x90, n, 90] }); setTimeout(() => send({ midi: [0x80, n, 0] }), 900); }), 90); };
addEventListener("click", e => { if (e.detail && e.target.closest?.("button")) document.activeElement?.blur(); });      /* so that the space bar stays SELECT */
function choose(a) {
  app = a; for (const x of ["twelveson", "juniper"]) $("to-" + x).setAttribute("aria-pressed", x === a); $("main").className = "band " + a; $("kit").hidden = a !== "twelveson"; $("juniperinfo").hidden = a !== "juniper"; $("usb").hidden = $("savekit").hidden = $("kitname").hidden = $("more-kit").hidden = a !== "twelveson";
  $("outtitle").textContent = a === "twelveson" ? "Bajá tu TWELVESON" : "Bajá JUNIPER-6"; $("savemsg").textContent = ""; $("save").disabled = a === "twelveson" && lay && !lay.fits;
  keyEl.forEach((el, k) => el.textContent = a === "twelveson" ? k + 1 : ""); if (innerWidth >= 1000) document.querySelector(".how[open],details.how").open = true; $("moves").innerHTML = MOVES[a].map(([t, d]) => `<dt>${t}</dt><dd>${d}</dd>`).join(""); inp.b = inp.k = inp.kb = 0; inp.cut = 4095; inp.res = 0; $("cut").value = 4095; $("res").value = 0; boot(); if (a === "twelveson") { drawPads(); drawEd(); }
}
$("to-twelveson").onclick = () => { if (app !== "twelveson") { history.replaceState(null, "", "#twelveson"); choose("twelveson"); } }; $("to-juniper").onclick = () => { if (app !== "juniper") { history.replaceState(null, "", "#juniper-6"); choose("juniper"); } };
const ro = new ResizeObserver(drawWave); ro.observe(wave);
{
  await squeezeReady(unb64(DATA.squeezeWasm));
  const old = await recall(), fresh = l => l.map(p => p && { q: 1, eq: FLAT, ...p }); pads = old?.v === 1 ? fresh(old.pads) : factory(); { const more = (old?.more || []).map(b => ({ name: b.name, pads: fresh(b.pads) })); if (more[0]) banks[1] = more[0]; spill(more.slice(1)); } extra = old?.v === 1 && old.extra || null; drawUsb(); $("kname").value = old?.name ?? "FABRICA"; commit(0); past = []; $("undo").disabled = true;
  if (pads[0]) source(pads[0]), fitView(pads[0]); choose(/^#(juniper-6|seis)$/.test(location.hash) ? "juniper" : "twelveson");
}
