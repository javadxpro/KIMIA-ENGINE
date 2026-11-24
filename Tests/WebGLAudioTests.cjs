const assert = require('node:assert/strict');
const { create } = require('../Web/game-audio.js');

(async () => {
  let decodeCalls = 0, seenBytes, sources = [];
  class Audio {
    constructor() { this.state = 'suspended'; this.destination = {}; }
    resume() { this.state = 'running'; return Promise.resolve(); }
    decodeAudioData(data) { ++decodeCalls; seenBytes = [...new Uint8Array(data)]; return Promise.resolve({}); }
    createBufferSource() {
      const source = { connect() {}, start() {} };
      sources.push(source); return source;
    }
  }
  const audio = create(Audio, 2);
  const input = new Uint8Array([1, 2, 3]);
  audio.register('kick', input); input[0] = 9;
  assert.equal(audio.play('kick'), false, 'locked audio is dropped');
  audio.unlock();
  assert.equal(audio.play('kick'), true);
  assert.equal(audio.play('kick'), true);
  assert.equal(audio.play('kick'), false, 'pending decodes count against voice cap');
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(decodeCalls, 1, 'concurrent play shares one decode');
  assert.deepEqual(seenBytes, [1, 2, 3], 'registration copies the WASM memory');
  assert.equal(audio.status().started, 2);
  sources[0].onended(); sources[1].onended();
  assert.equal(audio.status().active, 0);
  assert.equal(audio.play('kick'), true);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(decodeCalls, 1, 'cached sound does not re-decode');
  assert.equal(audio.play('unknown'), false);
  sources[2].onended();
  const unavailable = create(null);
  unavailable.unlock(); assert.equal(unavailable.play('kick'), false);
  class BrokenAudio extends Audio { decodeAudioData() { return Promise.reject(new Error('bad wav')); } }
  const broken = create(BrokenAudio);
  broken.register('bad', new Uint8Array([1])); broken.unlock();
  assert.equal(broken.play('bad'), true);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(broken.status().active, 0, 'decode failure releases the voice');
  class ThrowingAudio extends Audio { decodeAudioData() { throw new Error('synchronous error'); } }
  const throwing = create(ThrowingAudio);
  throwing.register('bad', new Uint8Array([1])); throwing.unlock();
  assert.equal(throwing.play('bad'), true);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(throwing.status().active, 0, 'synchronous decode error releases the voice');
  console.log('WebGL audio bridge tests passed');
})().catch(error => { console.error(error); process.exitCode = 1; });
