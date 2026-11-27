const NAMES = ['bootloader_CUBE.bin', 'CUBE_BL.bin', 'CUBEx4_BL.bin'];

// GitHub release downloads do not offer the CORS contract needed by a static
// flasher. Pages stages the release's unmodified Cube binaries on the same origin.
export async function loadRelease(application, fetcher = fetch, digest = bytes => crypto.subtle.digest('SHA-256', bytes)) {
  if (application && !NAMES.slice(1).includes(application)) throw new Error('Unknown Cube application.');
  const response = await fetcher('./firmware/release.json', { cache: 'no-store' });
  if (!response.ok) throw new Error('Release firmware is unavailable. Deploy the Cube web flasher workflow, or select local files.');
  const manifest = await response.json();
  if (typeof manifest.tag !== 'string' || !manifest.tag ||
      typeof manifest.url !== 'string' || !manifest.url.startsWith('https://github.com/fensoft/a-culfw/releases/tag/')) {
    throw new Error('Invalid release metadata.');
  }
  const files = [];
  for (const name of [NAMES[0], ...(application ? [application] : [])]) {
    const entry = manifest.files?.[name];
    const max = name === NAMES[0] ? 16384 : 524288 - 16384;
    if (!entry || !Number.isInteger(entry.size) || entry.size < 32 || entry.size > max || !/^[a-f0-9]{64}$/.test(entry.sha256)) {
      throw new Error(`Release ${manifest.tag} has no valid ${name}.`);
    }
    const result = await fetcher(`./firmware/${name}`, { cache: 'no-store' });
    if (!result.ok) throw new Error(`Could not download ${name} from release ${manifest.tag}.`);
    const bytes = new Uint8Array(await result.arrayBuffer());
    if (bytes.length !== entry.size) throw new Error(`${name}: release size mismatch. Reload the page and try again.`);
    const sha = Array.from(new Uint8Array(await digest(bytes)), b => b.toString(16).padStart(2, '0')).join('');
    if (sha !== entry.sha256) throw new Error(`${name}: release checksum mismatch. Reload the page and try again.`);
    files.push({ name, arrayBuffer: async () => bytes.slice().buffer });
  }
  return { tag: manifest.tag, url: manifest.url, files };
}
