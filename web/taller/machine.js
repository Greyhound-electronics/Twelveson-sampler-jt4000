/* One firmware running as WebAssembly (sdk/host/step.c). The class is plain enough to be sent
 * as text into the audio thread, where it makes its own sound clock; without an AudioWorklet
 * it runs on the page. */
export class Machine {
  constructor(instance, flash) {
    const x = this.x = instance.exports; x._initialize?.();
    if (flash) this.flash(flash);
    x.jt_step_input(0, 0, 0, 4095, 0, 0); x.jt_step_start();
    this.seen = -1; this.left = 0; this.at = 0; this.last = 0; this.next = 0; this.pos = 0;
  }
  flash(img) { new Uint8Array(this.x.memory.buffer, this.x.jt_step_flash(), img.length).set(img); }
  on(m) {
    if (m.input) this.x.jt_step_input(...m.input);
    if (m.midi) this.x.jt_step_midi(...m.midi);
    if (m.flash) this.flash(m.flash);
    if (m.bank !== undefined && this.x.app_pad && m.bank !== this.x.app_pad() >> 4) this.x.app_bank(m.bank); else if (m.flash) this.x.app_kit_changed?.(m.mask);
  }
  sample() {                                                       /* one at 32 kHz */
    if (!this.left) { this.at = this.x.jt_step_audio(64, 0) >> 1; this.left = 64; this.heap = new Int16Array(this.x.memory.buffer); }
    this.left--; return this.heap[this.at++] / 32768;
  }
  fill(out, rate) {                                                /* any rate, in a straight line between samples */
    const step = 32000 / rate;
    for (let i = 0; i < out.length; i++) {
      this.pos += step;
      while (this.pos >= 1) { this.pos--; this.last = this.next; this.next = this.sample(); }
      out[i] = this.last + (this.next - this.last) * this.pos;
    }
  }
  screen() {
    const n = this.x.jt_step_flushes(); if (n === this.seen) return null; this.seen = n;
    return { px: new Uint8Array(this.x.memory.buffer, this.x.jt_step_display(), 4096).slice(), leds: this.x.jt_step_leds(), pad: this.x.app_pad?.() ?? -1 };
  }
}
export const WORKLET = () => `${Machine.toString()}
registerProcessor("jt", class extends AudioWorkletProcessor {
  constructor(o) {
    super(); const { wasm, flash } = o.processorOptions; this.n = 0;
    this.m = new Machine(new WebAssembly.Instance(new WebAssembly.Module(wasm), {}), flash);
    this.port.onmessage = e => { if (e.data.stop) this.dead = true; else this.m.on(e.data); };
  }
  process(_, out) {
    if (this.dead) return false;
    this.m.fill(out[0][0], sampleRate);
    if ((this.n += 128) > sampleRate / 40) { this.n = 0; const s = this.m.screen(); if (s) this.port.postMessage(s, [s.px.buffer]); }
    return true;
  }
});`;
