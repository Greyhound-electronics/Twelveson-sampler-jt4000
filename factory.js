/* The kit TWELVESON comes with, synthesised here: nothing is sampled from a record or a machine. */
import { RATE, FMT, encode, prepare, resample } from "./kit.js";
const SR = 52080, TAU = Math.PI * 2;                               /* made at twice the rate, then brought down */
let seed = 1;
const noise = () => ((seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0) / 2147483648 - 1);
const make = (sec, f) => { const a = new Float32Array(Math.round(sec * SR)); for (let i = 0; i < a.length; i++) a[i] = f(i / SR, i); return a; };
const env = (t, d) => Math.exp(-t / d), sat = (x, k) => Math.tanh(x * k) / Math.tanh(k);
function band(x, lo, hi) {                                         /* one-pole low-pass, then what is left over a one-pole */
  const a = 1 - Math.exp(-TAU * hi / SR), b = 1 - Math.exp(-TAU * lo / SR); let l = 0, l2 = 0, h = 0;
  return x.map(s => { l += (s - l) * a; l2 += (l - l2) * a; h += (l2 - h) * b; return l2 - h; });
}
function ring(x, hz, q) {                                          /* a resonance: two-pole band-pass */
  const w = TAU * hz / SR, r = 1 - w / (2 * q), c = 2 * r * Math.cos(w); let a = 0, b = 0;
  return x.map(s => { const y = s * (1 - r) + c * a - r * r * b; b = a; a = y; return y; });
}
const level = x => { let m = 1e-9; for (const s of x) m = Math.max(m, Math.abs(s)); return x.map(s => s / m); };
const add = (...l) => l[0].map((s, i) => l.reduce((n, x) => n + (x[i] || 0), 0));
const kick = (sec, hz, drop, d, k, tick) => { let p = 0; return make(sec, t => { p += hz * (1 + drop * env(t, 0.018)) / SR; return sat(Math.sin(TAU * p) * env(t, d) + tick * noise() * env(t, 0.002), k); }); };
const snare = (sec, hz, tone, d, bright) => { let p = 0; const n = band(make(sec, t => noise() * env(t, d)), 700, bright), b = make(sec, t => { p += hz * (1 + 0.6 * env(t, 0.01)) / SR; return Math.sin(TAU * p) * env(t, 0.05) * tone; }); return add(n.map(x => x * 1.6), b).map(x => sat(x, 1.8)); };
const metal = (sec, d, lo) => { const F = [2050, 3040, 3690, 4110, 5400, 6050], x = make(sec, t => F.reduce((s, f) => s + Math.sign(Math.sin(TAU * f * 1.31 * t)), 0) / 6 * env(t, d) + 0.5 * noise() * env(t, d)); return band(x, lo, 14000); };

const SOUNDS = [
  ["KICK", FMT.B4, 1, () => kick(0.24, 52, 4.5, 0.085, 2.4, 0.5)],
  ["SNARE", FMT.B4, 1, () => snare(0.2, 190, 0.9, 0.055, 9000)],
  ["HAT", FMT.B8, 1, () => metal(0.07, 0.016, 6500), { choke: 1 }],
  ["HAT AB", FMT.B4, 1, () => metal(0.24, 0.085, 6000), { choke: 1 }],
  ["CLAP", FMT.B4, 1, () => { const x = make(0.2, t => noise() * (env(t % 0.011, 0.004) * (t < 0.033 ? 1 : 0) + (t >= 0.033 ? env(t - 0.033, 0.05) : 0))); return level(ring(x, 1150, 1.6)).map(s => sat(s * 1.3, 1.5)); }],
  ["RIM", FMT.B8, 1, () => make(0.035, t => sat((Math.sin(TAU * 1720 * t) + 0.7 * Math.sin(TAU * 480 * t)) * env(t, 0.006) + noise() * env(t, 0.001), 2))],
  ["TOM", FMT.B4, 1.35, () => kick(0.3, 98, 0.9, 0.1, 1.5, 0.25)],
  ["TOM AG", null, 0, "TOM", { tune: 700 }],
  ["808", FMT.B4, 1.35, () => kick(0.5, 46, 2.2, 0.2, 1.7, 0.15)],
  ["SNARE 2", FMT.B4, 1.35, () => snare(0.24, 238, 0.5, 0.075, 6500)],
  ["CENCERRO", FMT.B4, 1, () => band(make(0.2, t => (Math.sign(Math.sin(TAU * 540 * t)) + Math.sign(Math.sin(TAU * 800 * t))) * 0.5 * (0.6 * env(t, 0.012) + 0.4 * env(t, 0.07))), 450, 3800)],
  ["SHAKER", FMT.B4, 1, () => band(make(0.07, t => noise() * Math.sin(Math.min(1, t / 0.02) * 1.57) * env(t, 0.02)), 5000, 14000)],
  /* C2, with a loop of whole cycles at the end */
  ["BAJO", FMT.B8, 1, () => { const f = SR / 796, a = make(796 * 7 / SR, t => { let s = 0; for (let h = 1; h < 24; h++) s += Math.sin(TAU * f * h * t) / h * Math.exp(-h * (0.10 + 0.22 * Math.min(1, t / 0.06))); return sat(s, 1.6); }); return a; }, { mode: 2, loopTail: 796 * 2 / 2, decay: 96 }],
  ["ACORDE", FMT.B4, 2, () => { const N = [57, 60, 64, 67, 71].map(n => 440 * 2 ** ((n - 69) / 12)); let l = 0, m = 0; return make(0.34, t => { const s = N.reduce((q, f) => q + ((f * t) % 1 + (f * 1.006 * t) % 1 - 1), 0) / 5, a = 0.05 + 0.4 * env(t, 0.09); l += (s - l) * a; m += (l - m) * a; return sat(m * env(t, 0.2) * 1.8, 1.4); }); }],
  ["VOZ", FMT.B4, 1.35, () => { let p = 0; const g = make(0.26, t => { p += (165 - 90 * t) / SR; const q = p % 1; return (q < 0.4 ? Math.sin(q / 0.4 * Math.PI) ** 2 : 0) - 0.18 + 0.05 * noise(); }), w = [[640, 6, 1], [1180, 9, 0.6], [2600, 12, 0.35]].map(([f, q, a]) => level(ring(g, f, q)).map(x => x * a)); return level(add(...w)).map((x, i) => sat(x * Math.min(1, i / SR / 0.012) * env(i / SR, 0.11) * 1.3, 1.2)); }],
  ["PLATO", FMT.B4, 2.31, () => { const F = [1130, 1570, 2210, 2870, 3650, 4870]; return band(make(0.8, t => (F.reduce((s, f) => s + Math.sign(Math.sin(TAU * f * t)), 0) / 9 + 0.7 * noise()) * env(t, 0.26)), 1500, 9000); }],
];
export function factoryKit() {
  seed = 1; const by = {};
  return SOUNDS.map(([name, fmt, turbo, f, o = {}]) => {
    if (typeof f === "string") return { ...by[f], name, tune: by[f].tune + o.tune };
    let pcm, tune;
    if (o.loopTail) { pcm = resample(f(), SR, RATE); let top = 0; for (const s of pcm) top = Math.max(top, Math.abs(s)); pcm = pcm.map(s => s * 0.95 / top); tune = 0; }
    else ({ pcm, tune } = prepare(f(), SR, { turbo }));
    const len = pcm.length;
    return by[name] = { name, fmt, len, data: encode(fmt, pcm), tune, loop: o.loopTail ? len - o.loopTail : 0, mode: o.mode || 0, level: 100, decay: o.decay || 127, filter: 127, choke: o.choke || 0 };
  });
}
