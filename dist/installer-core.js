import { chunks, listFiles, readFile, xexTitleId } from './xdvdfs.js';
import { ZipWriter } from './zip64.js';

const base = 'switch/prostreet-nx/';
const xexHash = '4f8b623a2a1ed06555b57da4e70411574ac962bce4b81bb100629ecc518275c2';
const nro = 'nfsps.nro';
const config = 'nfsps.toml';
const shader = 'nfsps_shaders.nfsp';

function validatePath(path) {
  for (const part of path.split('/')) {
    if (!part || /[<>:"\\|?*\u0000-\u001f\u007f]/u.test(part) || /[. ]$/u.test(part) ||
        /^(con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\.|$)/iu.test(part)) {
      throw new Error('The ISO contains a filename that cannot be written to an SD card.');
    }
  }
  return path;
}

function entry(path, file, offset = 0, size = file.size) {
  return { path: base + path, size, read: () => chunks(file, offset, size) };
}

export async function readDisc(file) {
  const files = await listFiles(file);
  if (!files) throw new Error('No Xbox 360 game partition found in this ISO.');
  const xex = files.find((item) => item.path.toLowerCase() === '/default.xex');
  if (!xex || xex.size !== 4812800) throw new Error('This ISO does not contain the supported ProStreet executable.');
  const xexBytes = await readFile(file, xex);
  const digest = new Uint8Array(await crypto.subtle.digest('SHA-256', xexBytes));
  const hex = Array.from(digest, (b) => b.toString(16).padStart(2, '0')).join('');
  if (hex !== xexHash) {
    const id = xexTitleId(xexBytes)?.toString(16).toUpperCase();
    throw new Error('This port build needs a different edition of the disc' + (id ? ' (title ID ' + id + ')' : '') + '.');
  }

  const entries = [entry('game_root/default.xex', file, xex.offset, xex.size)];
  const paths = new Set();
  let movies = 0;
  let globalData = false;
  for (const item of files) {
    const [, top, ...parts] = item.path.split('/');
    const folder = { movies: 'Movies', nfs: 'NFS' }[top.toLowerCase()];
    if (!parts.length || (folder !== 'Movies' && folder !== 'NFS')) continue;
    const path = validatePath(folder + '/' + parts.join('/'));
    const key = path.toLowerCase();
    if (paths.has(key)) throw new Error('The ISO contains conflicting filenames under ' + folder + '.');
    paths.add(key);
    if (folder === 'Movies' && item.size) movies++;
    if (key === 'nfs/00global.bin' && item.size) globalData = true;
    entries.push(entry('game_root/' + path, file, item.offset, item.size));
  }
  if (!movies || !globalData) throw new Error('The ISO is missing ProStreet movie or NFS data.');
  return entries;
}

async function verifyMagic(file, offset, expected) {
  const bytes = new Uint8Array(await file.slice(offset, offset + expected.length).arrayBuffer());
  if (bytes.length !== expected.length || String.fromCharCode(...bytes) !== expected) {
    throw new Error(file.name + ' has an invalid file header.');
  }
}

export async function readBuild(files) {
  const selected = new Map();
  for (const file of files) {
    const name = file.name.toLowerCase();
    if (!file.size || ![nro, config, shader].includes(name) || selected.has(name)) {
      throw new Error('Unexpected, empty, or duplicate file: ' + file.name);
    }
    selected.set(name, file);
  }
  for (const name of [nro, shader, config]) {
    if (!selected.has(name)) throw new Error('The release is missing ' + name + '.');
  }
  await Promise.all([
    verifyMagic(selected.get(nro), 16, 'NRO0'),
    verifyMagic(selected.get(shader), 0, 'NFSSPV\0\0'),
  ]);
  return [
    entry('shaders/' + shader, selected.get(shader)),
    entry(nro, selected.get(nro)),
    entry(config, selected.get(config)),
  ];
}

// Empty folder for the user's original DLC packages; existing contents are kept.
const dlcFolder = { path: base + 'DLC/', size: 0, directory: true };

export function installEntries(build, disc, update) {
  if (update) return [...build, dlcFolder];
  if (!disc) throw new Error('A new install requires a disc image.');
  return [...disc, ...build, dlcFolder];
}

export async function writeZip(entries, write, signal, onFile, onBytes) {
  const zip = new ZipWriter((data) => {
    signal.throwIfAborted();
    return write(data);
  });
  for (const item of entries) {
    onFile(item.path);
    if (item.directory) await zip.addDirectory(item.path);
    else await zip.addFile(item.path, item.size, item.read(), onBytes);
  }
  await zip.finish();
}

export async function writeDirectory(entries, root, signal, onFile, onBytes) {
  const folders = new Map([['', root]]);
  for (const item of entries) {
    signal.throwIfAborted();
    onFile(item.path);
    const parts = item.path.split('/');
    const name = parts.pop();
    let path = '';
    let folder = root;
    for (const part of parts) {
      path += '/' + part;
      if (!folders.has(path)) folders.set(path, await folder.getDirectoryHandle(part, { create: true }));
      folder = folders.get(path);
    }
    if (item.directory) continue;
    const handle = await folder.getFileHandle(name, { create: true });
    const writer = await handle.createWritable();
    try {
      for await (const data of item.read()) {
        signal.throwIfAborted();
        await writer.write(data);
        onBytes(data.length);
      }
      signal.throwIfAborted();
      await writer.close();
    } catch (error) {
      await writer.abort().catch(() => {});
      throw error;
    }
  }
}
