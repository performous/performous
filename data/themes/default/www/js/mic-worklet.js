// Performous's web microphone (mic.html): finds the pitch sung, with YIN's cumulative mean normalised difference.
// Halves the sample rate, keeps 1024 samples (about 43 ms), and analyses every 10 ms.
// Posts {c, hz, db}: c is the context sample frame at the centre of the window.

class PitchProcessor extends AudioWorkletProcessor {
  constructor() {
    super();
    this.N = 1024;
    this.buf = new Float32Array(this.N);
    this.x = new Float32Array(this.N);
    this.pos = 0;
    this.filled = 0;
    this.sr2 = sampleRate / 2;
    this.hop = Math.round(this.sr2 / 100);
    this.sinceHop = 0;
    this.minLag = Math.floor(this.sr2 / 1000);  // 1000 Hz
    this.maxLag = Math.ceil(this.sr2 / 70);     // 70 Hz
    this.d = new Float32Array(this.maxLag + 2);
    this.pending = null;
    this.silence = new Float32Array(128);
  }

  process(inputs) {
    // No input (Firefox gives none for a disabled track, which is how the page mutes) counts as silence, so that
    // frames go on coming at the same rate
    const ch = (inputs[0] && inputs[0][0]) || this.silence;
    for (let i = 0; i < ch.length; i++) {
      if (this.pending === null) { this.pending = ch[i]; continue; }
      this.buf[this.pos] = 0.5 * (this.pending + ch[i]);
      this.pending = null;
      this.pos = (this.pos + 1) % this.N;
      if (this.filled < this.N) this.filled++;
      if (++this.sinceHop >= this.hop) {
        this.sinceHop = 0;
        if (this.filled === this.N) this.analyse(currentFrame + i + 1);
      }
    }
    return true;
  }

  analyse(endFrame) {
    const N = this.N, x = this.x, d = this.d;
    let mean = 0;
    for (let i = 0; i < N; i++) { x[i] = this.buf[(this.pos + i) % N]; mean += x[i]; }
    mean /= N;
    let sum = 0;
    for (let i = 0; i < N; i++) { x[i] -= mean; sum += x[i] * x[i]; }
    const rms = Math.sqrt(sum / N);
    const db = rms > 1e-10 ? 20 * Math.log10(rms) : -200;
    let hz = 0;
    if (db > -55) {
      const W = N - this.maxLag;
      let run = 0;
      d[0] = 1;
      for (let tau = 1; tau <= this.maxLag; tau++) {
        let s = 0;
        for (let i = 0; i < W; i++) { const v = x[i] - x[i + tau]; s += v * v; }
        run += s;
        d[tau] = run > 0 ? (s * tau) / run : 1;
      }
      for (let tau = this.minLag; tau < this.maxLag; tau++) {
        if (d[tau] < 0.15) {
          while (tau + 1 < this.maxLag && d[tau + 1] < d[tau]) tau++;
          const a = d[tau - 1], b = d[tau], c = d[tau + 1], den = a - 2 * b + c;
          const f = this.sr2 / (tau + (den !== 0 ? (0.5 * (a - c)) / den : 0));
          if (f >= 70 && f <= 1000) hz = f;
          break;
        }
      }
    }
    // The window is N samples at half the rate: 2N context frames, so its centre is N frames back
    this.port.postMessage({ c: endFrame - N, hz, db });
  }
}

registerProcessor('pitch', PitchProcessor);
