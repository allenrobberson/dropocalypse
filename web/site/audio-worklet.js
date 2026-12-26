// Mixes whatever is playing down to mono and hands it to the page in short blocks (about 5 ms).
class Tap extends AudioWorkletProcessor {
  constructor() {
    super();
    this.block = new Float32Array(256);
    this.used = 0;
  }
  process(inputs) {
    const channels = inputs[0];
    if (!channels.length) return true;
    const gain = 1 / channels.length;
    for (let i = 0; i < channels[0].length; i++) {
      let sum = 0;
      for (const channel of channels) sum += channel[i];
      this.block[this.used++] = sum * gain;
      if (this.used === this.block.length) {
        this.port.postMessage(this.block, [this.block.buffer]);
        this.block = new Float32Array(256);
        this.used = 0;
      }
    }
    return true;
  }
}
registerProcessor("tap", Tap);
