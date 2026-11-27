import assert from 'node:assert/strict';
import { test } from 'node:test';
import { webcrypto } from 'node:crypto';
import { loadRelease } from './release.js';

const digest = data => webcrypto.subtle.digest('SHA-256', data);
async function fixture() {
  const bytes = new Uint8Array(64).fill(0x55);
  bytes.set([0x78, 0, 0x9f, 0xe5]);
  const sha256 = Array.from(new Uint8Array(await digest(bytes)), b => b.toString(16).padStart(2, '0')).join('');
  const manifest = { tag: 'v1.2.3', url: 'https://github.com/fensoft/a-culfw/releases/tag/v1.2.3', files: {} };
  for (const name of ['bootloader_CUBE.bin', 'CUBE_BL.bin', 'CUBEx4_BL.bin']) manifest.files[name] = { size: bytes.length, sha256 };
  const calls = [];
  const fetcher = async (url, options) => {
    calls.push(url); assert.equal(options.cache, 'no-store');
    return { ok: true, json: async () => manifest, arrayBuffer: async () => bytes.slice().buffer };
  };
  return { bytes, manifest, calls, fetcher };
}
test('loads bootloader and chosen application from the same release with verified bytes', async () => {
  const { bytes, calls, fetcher } = await fixture();
  const release = await loadRelease('CUBEx4_BL.bin', fetcher, digest);
  assert.equal(release.tag, 'v1.2.3');
  assert.deepEqual(calls, ['./firmware/release.json', './firmware/bootloader_CUBE.bin', './firmware/CUBEx4_BL.bin']);
  assert.deepEqual(new Uint8Array(await release.files[1].arrayBuffer()), bytes);
  const copy = new Uint8Array(await release.files[1].arrayBuffer()); copy[0] = 0;
  assert.equal(new Uint8Array(await release.files[1].arrayBuffer())[0], 0x78);
});
test('bootloader-only selection downloads no application', async () => {
  const { calls, fetcher } = await fixture();
  const release = await loadRelease('', fetcher, digest);
  assert.equal(release.files.length, 1); assert.equal(calls.length, 2);
});
test('unavailable deployment and failed binary download return actionable errors', async () => {
  await assert.rejects(loadRelease('', async () => ({ ok: false }), digest), /Deploy.*or select local files/);
  const { fetcher } = await fixture();
  await assert.rejects(loadRelease('', async (url, options) => url.endsWith('.bin') ? { ok: false } : fetcher(url, options), digest), /Could not download/);
});
test('corrupt bytes, size mismatch and missing files cannot be selected for flashing', async () => {
  for (const failure of ['checksum', 'size', 'missing']) {
    const { manifest, fetcher } = await fixture();
    if (failure === 'checksum') manifest.files['CUBE_BL.bin'].sha256 = '0'.repeat(64);
    if (failure === 'size') manifest.files['CUBE_BL.bin'].size++;
    if (failure === 'missing') delete manifest.files['CUBE_BL.bin'];
    await assert.rejects(loadRelease('CUBE_BL.bin', fetcher, digest), /mismatch|no valid/);
  }
});
test('invalid metadata and unknown variants never fetch arbitrary asset URLs', async () => {
  const { manifest, calls, fetcher } = await fixture();
  await assert.rejects(loadRelease('../other.bin', fetcher, digest), /Unknown/); assert.equal(calls.length, 0);
  manifest.url = 'https://evil.example/';
  await assert.rejects(loadRelease('', fetcher, digest), /Invalid release metadata/); assert.equal(calls.length, 1);
});
