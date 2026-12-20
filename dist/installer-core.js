import { chunks, listFiles, readFile } from './xdvdfs.js';
import { ZipWriter } from './zip64.js';
import { extractTitleIcon, readXexHeader } from './xex.js';
import { CONTENT_MARKETPLACE, CONTENT_TITLE_UPDATE, readStfsFiles, readStfsHeader } from './stfs.js';
import { customIcon, iconJpeg, withIcon } from './nro.js';

export { customIcon };

const base = 'switch/prostreet-nx/';
const TITLE_ID = 0x45410822;
// Supported discs by default.xex SHA-256, with the Title Update 2 files the build was generated from.
const EDITIONS = {
  '4f8b623a2a1ed06555b57da4e70411574ac962bce4b81bb100629ecc518275c2': {
    name: 'USA',
    titleUpdate: {
      'default.xexp': 'f3a44d929f0c6db239d0d22f6f64260fc89e508cbccf67f2629ca156009846f6',
      '50BOOST.BIN': '2df7e23b8386f4111f91fb417d6aac42ca2bc61b3966a3000b318da6f1cf8102',
      'NAMES.HOO': '96b18aa72ef84533c621f1e813fced9ecab04faf82a51880057bac8d9318e184',
      'ZDIR.BIN': '7dc04dc3ee9d4de4538e27fbcbaffcbda52fec8dab37e644865a10ffbe5b8a06',
    },
  },
};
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

function bytesEntry(path, bytes) {
  return { path: base + path, size: bytes.length, read: async function* read() { yield bytes; } };
}

async function sha256(bytes) {
  const digest = new Uint8Array(await crypto.subtle.digest('SHA-256', bytes));
  return Array.from(digest, (b) => b.toString(16).padStart(2, '0')).join('');
}

// Identifies the game executable: { edition, mediaId, bytes }. Rejects other editions with their media ID.
export async function checkExecutable(bytes) {
  let header;
  try {
    header = readXexHeader(bytes);
  } catch {
    throw new Error('This is not the ProStreet executable.');
  }
  if (header.titleId !== TITLE_ID.toString(16).toUpperCase()) {
    throw new Error('This is not Need for Speed ProStreet (title ID ' + (header.titleId ?? 'unknown') + ').');
  }
  const edition = EDITIONS[await sha256(bytes)];
  if (!edition) {
    throw new Error('This ProStreet edition (media ID ' + header.mediaId + ') is not supported yet. ' +
      'The port currently needs the USA disc.');
  }
  return { edition, mediaId: header.mediaId, bytes };
}

// The icon the player picked, or else the game's own icon from their executable, written into the NRO.
export async function addIcon(build, executable, picked) {
  const jpeg = picked ?? await iconJpeg(await extractTitleIcon(executable.bytes));
  const index = build.findIndex((item) => item.path === base + nro);
  const patched = await withIcon(build[index].file, jpeg);
  const result = [...build];
  result[index] = { ...entry(nro, patched), file: patched };
  return result;
}

// The player's Title Update 2 package, checked against the disc and extracted to tu/.
export async function readTitleUpdate(file, executable) {
  const header = await readStfsHeader(file);
  if (!header || header.titleId !== TITLE_ID || header.contentType !== CONTENT_TITLE_UPDATE) {
    throw new Error(file.name + ' is not a ProStreet title update package.');
  }
  if (header.mediaId !== executable.mediaId) {
    throw new Error('This title update is for media ID ' + header.mediaId + '. Your disc is media ID ' +
      executable.mediaId + '.');
  }
  const { files } = await readStfsFiles(file);
  const expected = executable.edition.titleUpdate;
  const names = [...files.keys()].sort();
  if (names.join() !== Object.keys(expected).sort().join()) {
    throw new Error('This is not Title Update 2 for your disc (it contains ' + names.join(', ') + ').');
  }
  for (const [name, bytes] of files) {
    if (await sha256(bytes) !== expected[name]) {
      throw new Error('This is not Title Update 2 for your disc: ' + name + ' differs.');
    }
  }
  return names.map((name) => bytesEntry('tu/' + name, files.get(name)));
}

// Optional original DLC packages, copied unchanged to DLC/.
export async function readDlc(fileList) {
  const entries = [];
  const names = new Set();
  for (const file of fileList) {
    const header = await readStfsHeader(file);
    if (!header || header.titleId !== TITLE_ID || header.contentType !== CONTENT_MARKETPLACE) {
      throw new Error(file.name + ' is not a ProStreet DLC package.');
    }
    const name = validatePath(file.name);
    if (names.has(name.toLowerCase())) throw new Error('Two DLC files are named ' + file.name + '.');
    names.add(name.toLowerCase());
    entries.push(entry('DLC/' + name, file));
  }
  return entries;
}

// The executable for an update: the ISO, or game_root/default.xex picked from the SD card.
export async function readExecutable(file) {
  if (file.name.toLowerCase().endsWith('.xex')) {
    return checkExecutable(new Uint8Array(await file.arrayBuffer()));
  }
  const files = await listFiles(file);
  const xex = files?.find((item) => item.path.toLowerCase() === '/default.xex');
  if (!xex) throw new Error('Pick your ProStreet ISO or the default.xex from your SD card.');
  return checkExecutable(await readFile(file, xex));
}

export async function readDisc(file) {
  const files = await listFiles(file);
  if (!files) throw new Error('No Xbox 360 game partition found in this ISO.');
  const xex = files.find((item) => item.path.toLowerCase() === '/default.xex');
  if (!xex) throw new Error('This ISO does not contain a game executable.');
  const executable = await checkExecutable(await readFile(file, xex));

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
  return { entries, executable };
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
    { ...entry(nro, selected.get(nro)), file: selected.get(nro) },
    entry(config, selected.get(config)),
  ];
}

// Folder for the user's original DLC packages; existing contents are kept.
const dlcFolder = { path: base + 'DLC/', size: 0, directory: true };

export function installEntries(build, disc, update, titleUpdate = [], dlc = []) {
  if (update) return [...build, ...titleUpdate, dlcFolder, ...dlc];
  if (!disc) throw new Error('A new install requires a disc image.');
  if (!titleUpdate.length) throw new Error('A new install requires your Title Update 2.');
  return [...disc, ...build, ...titleUpdate, dlcFolder, ...dlc];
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
