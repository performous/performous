// Runs the web microphone's pitch detection as a browser would: 128 samples at a time, in place of a real AudioWorklet.
// node micworklettest.mjs WORKLET RATE IN OUT: IN holds 32-bit float samples; OUT gets each reading's "Hz dB"
import { readFileSync, writeFileSync } from 'node:fs';
import vm from 'node:vm';

const [, , worklet, rate, input, output] = process.argv;
const bytes = readFileSync(input);
const samples = new Float32Array(bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.length));
const readings = [];
let Processor;
const browser = vm.createContext({
  sampleRate: Number(rate),
  currentFrame: 0,
  AudioWorkletProcessor: class { port = { postMessage: (m) => readings.push(m) }; },
  registerProcessor: (name, c) => { Processor = c; },
});
vm.runInContext(readFileSync(worklet, 'utf8'), browser);
const processor = new Processor();
for (let i = 0; i + 128 <= samples.length; i += 128) {
  browser.currentFrame = i;
  processor.process([[samples.subarray(i, i + 128)]]);
}
writeFileSync(output, readings.map((r) => `${r.hz} ${r.db}\n`).join(''));
