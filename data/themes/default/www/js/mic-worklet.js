// Performous's web microphone (mic.html): finds the pitch sung, exactly as the game does for its own microphones.
//
// This is game/analyzer.cc in JavaScript: the same steps, in the same order and precision, so that a phone and a wired
// microphone score alike. CHANGE BOTH TOGETHER: testing/micworklettest.cc compares them.
//
// Posts {c, hz, db, peak} every 10 ms, as often as the game reads a microphone: c is the context sample frame at the
// centre of the newest window, hz and db the tone's frequency and stable level (0 and -200 for none), and peak the
// level of the input in dB.

const FFT_N = 1024;
const STEP = 200;
const FFT_MINFREQ = 45, FFT_MAXFREQ = 5000;
const MAXHARM = 48, MINAGE = 2;
const TAU = 2 * Math.PI;
const f32 = Math.fround;  // The game's FFT is in single precision
const round = (x) => (x < 0 ? -Math.round(-x) : Math.round(x));  // Halves away from zero, as in C++

// Tones are ordered by frequency, and those within 5 % of each other are the same
const same = (l, r) => Math.abs(l.freq / r.freq - 1) < 0.05;
const below = (l, r) => l.freq < r.freq && !same(l, r);

// "The same" does not carry over from one tone to the next, so the order depends on how they are sorted: this is the
// merge sort of C++'s std::list
function sortTones(tones) {
  const merge = (a, b) => {
    const out = [];
    let i = 0, j = 0;
    while (i < a.length && j < b.length) out.push(below(b[j], a[i]) ? b[j++] : a[i++]);
    return out.concat(a.slice(i), b.slice(j));
  };
  const bins = [];
  for (const t of tones) {
    let carry = [t], i = 0;
    for (; bins[i]?.length; i++) { carry = merge(bins[i], carry); bins[i] = []; }
    bins[i] = carry;
  }
  return bins.reduce((sorted, bin) => merge(bin, sorted), []);
}

class Analyzer {
  constructor(rate) {
    this.rate = rate;
    this.buf = new Float32Array(FFT_N);  // The newest samples, the oldest of them at pos
    this.pos = 0;
    this.missing = FFT_N;  // Samples to come before the next FFT
    this.window = Float32Array.from({ length: FFT_N }, (_, i) => 0.53836 - 0.46164 * Math.cos((TAU * i) / (FFT_N - 1)));
    this.re = new Float32Array(FFT_N);
    this.im = new Float32Array(FFT_N);
    this.reversed = Uint16Array.from({ length: FFT_N }, (_, i) => {
      let r = 0;
      for (let bit = 1; bit < FFT_N; bit <<= 1) r = (r << 1) | (i & bit ? 1 : 0);
      return r;
    });
    // Each stage's factors, multiplied up one from another as libda/fft.hpp does
    this.stages = [];
    for (let n = 2; n <= FFT_N; n *= 2) {
      const wr = new Float32Array(n / 2), wi = new Float32Array(n / 2);
      const sr = f32(Math.cos(f32(TAU / n))), si = f32(-Math.sin(f32(TAU / n)));
      wr[0] = 1;
      for (let i = 1; i < n / 2; i++) {
        wr[i] = f32(wr[i - 1] * sr) - f32(wi[i - 1] * si);
        wi[i] = f32(wr[i - 1] * si) + f32(wi[i - 1] * sr);
      }
      this.stages.push({ n, wr, wi });
    }
    this.lastPhase = new Float32Array(FFT_N / 2 + 1);
    this.freqs = new Float64Array(FFT_N / 2 + 1);
    this.dbs = new Float64Array(FFT_N / 2 + 1);
    this.peak = 0;
    this.tones = [];
    this.oldfreq = 0;
  }

  // Adds a sample; returns whether that made a new analysis
  input(sample) {
    this.buf[this.pos] = sample;
    this.pos = (this.pos + 1) % FFT_N;
    if (--this.missing > 0) return false;
    this.missing = STEP;
    this.calcFFT();
    this.calcTones();
    return true;
  }

  getPeak() { return 10 * Math.log10(this.peak); }

  calcFFT() {
    const { buf, pos, re, im } = this;
    for (let i = FFT_N - STEP; i < FFT_N; i++) {
      const s = buf[(pos + i) % FFT_N], p = f32(s * s);
      if (p > this.peak) this.peak = p; else this.peak *= 0.999;
    }
    for (let i = 0; i < FFT_N; i++) re[this.reversed[i]] = buf[(pos + i) % FFT_N] * this.window[i];
    im.fill(0);
    for (const { n, wr, wi } of this.stages) {
      const half = n / 2;
      for (let start = 0; start < FFT_N; start += n) {
        for (let i = 0; i < half; i++) {
          const a = start + i, b = a + half;
          const tr = f32(f32(re[b] * wr[i]) - f32(im[b] * wi[i])), ti = f32(f32(re[b] * wi[i]) + f32(im[b] * wr[i]));
          re[b] = re[a] - tr;
          im[b] = im[a] - ti;
          re[a] += tr;
          im[a] += ti;
        }
      }
    }
  }

  calcTones() {
    const freqPerBin = this.rate / FFT_N;
    const stepRate = this.rate / STEP;  // Steps per second
    const phaseStep = STEP / FFT_N;
    const normCoeff = 1 / FFT_N;
    const minMagnitude = 10 ** (-80 / 20) / normCoeff;  // -80 dB
    // Limit frequency range of processing
    const kMin = Math.max(1, Math.floor(FFT_MINFREQ / freqPerBin));
    const kMax = Math.min(FFT_N / 2, Math.floor(FFT_MAXFREQ / freqPerBin));
    // The peak at each bin: its frequency and level (arrays, not objects: this runs 240 times a second)
    const freqs = this.freqs.fill(0), dbs = this.dbs.fill(-Infinity);
    const clear = (k) => { freqs[k] = 0; dbs[k] = -Infinity; };
    for (let k = 1; k <= kMax; k++) {
      const re = this.re[k], im = this.im[k];
      const magnitude = f32(Math.sqrt(re * re + im * im));
      const phase = f32(Math.atan2(im, re)) / TAU;
      const delta = phase - this.lastPhase[k];
      this.lastPhase[k] = phase;
      // Use phase difference over a step to calculate what the frequency must be
      const freq = stepRate * (round(k * phaseStep - delta) + delta);
      if (freq > 1 && magnitude > minMagnitude) {
        freqs[k] = freq;
        dbs[k] = 20 * Math.log10(normCoeff * magnitude);
      }
    }
    // Prefilter peaks
    let prevdb = dbs[0];
    for (let k = 1; k < kMax; k++) {
      const db = dbs[k];
      if (db > prevdb) clear(k - 1);
      if (db < prevdb) clear(k);
      prevdb = db;
    }
    // The bin of the strongest peak at or next to one
    const match = (pos) => {
      let best = pos;
      if (dbs[pos - 1] > dbs[best]) best = pos - 1;
      if (dbs[pos + 1] > dbs[best]) best = pos + 1;
      return best;
    };
    // Find the tones (collections of harmonics) from the peaks
    const tones = [];
    for (let k = kMax - 1; k >= kMin; k--) {
      if (dbs[k] < -60) continue;
      // Find the best divider for getting the fundamental from this peak
      let bestDiv = 1, bestScore = 0;
      for (let div = 2; div <= MAXHARM && ((k / div) | 0) > 1; div++) {
        const freq = freqs[k] / div;  // Fundamental
        const last = Math.min(div - 1, 7);
        let score = 0;
        for (let n = 1; n <= last; n++) {
          // Each adds one at most, after the fundamental: stop when it cannot win (the game goes on, to no effect)
          if (n > 1 && score + last - n + 1 <= bestScore) break;
          const p = match(((k * n) / div) | 0);
          score--;
          if (dbs[p] < -80 || Math.abs(freqs[p] / n / freq - 1) > 0.03) continue;
          if (n === 1) score += 4;  // Extra for fundamental
          score += 2;
        }
        if (score > bestScore) { bestScore = score; bestDiv = div; }
      }
      // Construct a tone by combining the fundamental frequency (freq) and all harmonics
      const t = { freq: 0, db: dbs[k], stabledb: -Infinity, age: 0 };
      const freq = freqs[k] / bestDiv;
      let count = 0;
      for (let n = 1; n <= bestDiv; n++) {
        const p = match(((k * n) / bestDiv) | 0);  // The peak for n'th harmonic
        if (Math.abs(freqs[p] / n / freq - 1) > 0.03) continue;  // Does it match the fundamental freq?
        if (dbs[p] > t.db - 10) {
          t.db = Math.max(t.db, dbs[p]);
          count++;
          t.freq += freqs[p] / n;
        }
        clear(p);
      }
      t.freq /= count;
      // If the tone seems strong enough, add it (-3 dB compensation for each harmonic)
      if (t.db > -40 - 3 * count) {
        t.stabledb = t.db;
        tones.push(t);
      }
    }
    this.tones = this.mergeWithOld(sortTones(tones));
  }

  mergeWithOld(tones) {
    let i = 0;
    for (const old of this.tones) {
      // Try to find a matching new tone
      while (i < tones.length && below(tones[i], old)) i++;
      if (i < tones.length && same(tones[i], old)) {
        // Merge the old tone into the new tone
        const t = tones[i];
        t.age = old.age + 1;
        t.stabledb = 0.8 * old.stabledb + 0.2 * t.db;
        t.freq = 0.5 * old.freq + 0.5 * t.freq;
      } else if (old.db > -70) {
        // Insert a decayed version of the old tone into new tones
        tones.splice(i++, 0, { ...old, db: old.db - 5, stabledb: old.stabledb - 0.1 });
      }
    }
    return tones;
  }

  // The tone within the singing range; prefers strong tones around 200-400 Hz
  findTone(minfreq = 65, maxfreq = 1000) {
    const db = this.tones.reduce((most, t) => Math.max(most, t.db), -Infinity);
    let best = null, bestscore = 0;
    for (const t of this.tones) {
      if (t.db < db - 20 || t.freq < minfreq || t.age < MINAGE) continue;
      if (t.freq > maxfreq) break;
      let score = t.db - Math.max(180, Math.abs(t.freq - 300)) / 10;
      if (this.oldfreq !== 0 && Math.abs(t.freq / this.oldfreq - 1) < 0.05) score += 10;
      if (best && bestscore > score) break;
      best = t;
      bestscore = score;
    }
    this.oldfreq = best ? best.freq : 0;
    return best;
  }
}

class PitchProcessor extends AudioWorkletProcessor {
  constructor() {
    super();
    this.analyzer = new Analyzer(sampleRate);
    this.hop = Math.round(sampleRate / 100);
    this.sinceHop = 0;
    this.analysed = 0;  // The context sample frame at the end of the newest window
    this.silence = new Float32Array(128);
  }

  process(inputs) {
    // No input (Firefox gives none for a disabled track, which is how the page mutes) counts as silence, so that
    // frames go on coming at the same rate
    const ch = (inputs[0] && inputs[0][0]) || this.silence;
    for (let i = 0; i < ch.length; i++) {
      if (this.analyzer.input(ch[i])) this.analysed = currentFrame + i + 1;
      if (++this.sinceHop < this.hop) continue;
      this.sinceHop = 0;
      if (!this.analysed) continue;
      const tone = this.analyzer.findTone();
      this.port.postMessage({
        c: this.analysed - FFT_N / 2, hz: tone ? tone.freq : 0, db: tone ? tone.stabledb : -200,
        peak: Math.max(this.analyzer.getPeak(), -200),
      });
    }
    return true;
  }
}

registerProcessor('pitch', PitchProcessor);
