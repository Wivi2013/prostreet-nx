import {
  addIcon, checkExecutable, customIcon, installEntries, readDisc, readDlc, readExecutable, readTitleUpdate, writeDirectory, writeZip,
} from './installer-core.js';
import { loadRelease, downloadBuild } from './release.js';

const byId = (id) => document.getElementById(id);
const mode = byId('mode');
const disc = byId('disc');
const drop = byId('drop');
const xexInput = byId('xex');
const tuInput = byId('tu');
const dlcInput = byId('dlc');
const iconInput = byId('icon');
const sd = byId('sd');
const zip = byId('zip');
const cancellation = byId('cancel');
const output = byId('status');
const transfer = byId('transfer');
const progress = byId('progress');
const currentFile = byId('transfer-file');

const directoryPicker = typeof window.showDirectoryPicker === 'function';
const filePicker = typeof window.showSaveFilePicker === 'function';
const workerDownload = 'serviceWorker' in navigator;
const updateMode = () => mode.querySelector(':checked').value === 'update';
const show = (node, message = '', tone = '') => {
  node.textContent = message;
  node.dataset.tone = tone;
};

const gigabytes = (bytes) => (bytes / 1e9).toFixed(2) + ' GB';

let discEntries;
let executable;   // { edition, mediaId, bytes } of the player's default.xex (from the ISO or the SD card)
let titleUpdate;  // tu/ entries extracted from the player's Title Update 2 package
let dlcEntries = [];
let pickedIcon;   // 256x256 JPEG from the player's own image (optional)
let release;
let job;
let finished;  // how the last transfer ended: { update, toCard, filename }

function setStep(id, state) {
  const step = byId(id);
  step.dataset.state = state;
  if (state === 'active') step.setAttribute('aria-current', 'step');
  else step.removeAttribute('aria-current');
}

function setTask(id, state, note = '') {
  const task = byId(id);
  task.dataset.state = state;
  task.querySelector('.note').textContent = note;
}

// The start tree: one amber light each for source, download and writing; green when everything is written.
function setLights(count) {
  byId('tree').querySelectorAll('i').forEach((light, index) => light.classList.toggle('lit', index < count));
}

function showDisc(name, message, tone) {
  byId('disc-name').textContent = name;
  show(byId('disc-state'), message, tone);
  drop.dataset.tone = tone || '';
}

function showPick(id, name, message, tone) {
  byId(id + '-name').textContent = name;
  show(byId(id + '-state'), message, tone);
  byId(id + '-drop').dataset.tone = tone || '';
}

function tuPrompt() {
  return executable
    ? 'Your disc: ' + executable.edition.name + ', media ID ' + executable.mediaId +
      '. Attach the Title Update 2 package for this media ID.'
    : 'Attach the Title Update 2 package for your disc.';
}

function resetTitleUpdate() {
  titleUpdate = undefined;
  tuInput.value = '';
  showPick('tu', 'Drop your Title Update 2 package here, or click to pick it', tuPrompt());
}

function sourceReady(update) {
  return update ? true : Boolean(discEntries && titleUpdate);
}

function refreshSteps(update) {
  const source = sourceReady(update);
  setLights(finished ? 4 : job ? 2 : source ? 1 : 0);
  setStep('step-source', source ? 'finished' : 'active');
  setStep('step-build', finished ? 'finished' : source ? 'active' : 'locked');
  setStep('step-play', finished ? 'active' : 'locked');
  byId('update-note').hidden = !update;
  byId('build-title').textContent = update ? 'Get the update' : 'Build your install';
  byId('build-text').textContent = update
    ? 'Your browser downloads the latest Switch build. It replaces the NRO, shader pack, and nfsps.toml, so your custom settings are reset.'
    : 'Your browser downloads the finished Switch build and puts it together with the files from your disc image.';
  byId('play-wait').hidden = Boolean(finished);
  byId('play-steps').hidden = !finished;
  if (!finished) return;
  byId('play-forwarder').hidden = finished.update;
  byId('play-dlc').hidden = finished.dlc;
  byId('play-copy').textContent = finished.toCard
    ? 'Eject the SD card safely and put it back in your Switch.'
    : 'Extract ' + finished.filename + ' to the root of your Switch SD card' +
      (finished.update ? ' and allow it to replace the existing files.' : '.');
}

function refresh() {
  const update = updateMode();
  const ready = release && sourceReady(update);
  // A ZIP update cannot read the SD card: it needs the executable (icon) and the title update here.
  const zipReady = ready && (!update || (executable && titleUpdate));
  refreshSteps(update);
  byId('disc-row').hidden = update;
  byId('xex-row').hidden = !update;
  byId('tu-row').hidden = !(update || discEntries);
  byId('dlc-row').hidden = !(update || discEntries);
  byId('icon-row').hidden = !(update || discEntries);
  mode.disabled = Boolean(job);
  disc.disabled = Boolean(job) || update;
  xexInput.disabled = Boolean(job) || !update;
  tuInput.disabled = Boolean(job);
  dlcInput.disabled = Boolean(job);
  iconInput.disabled = Boolean(job);
  sd.disabled = Boolean(job) || !ready || !directoryPicker;
  zip.disabled = Boolean(job) || !zipReady || (!filePicker && !workerDownload);
  const installHelp = update
    ? 'Select the SD card root. A ZIP update also needs your ISO or default.xex and Title Update 2 above.'
    : 'Select the SD card root, or save a ZIP to extract there.';
  const browserHelp = 'Direct SD access needs desktop Chrome or Edge. Save as ZIP in this browser.';
  const unavailableHelp = 'Use desktop Chrome or Edge to write this installation.';
  const outputHelp = !directoryPicker
    ? (filePicker || workerDownload ? browserHelp : unavailableHelp)
    : installHelp;
  byId('output-help').textContent = job ? 'Keep this tab open until it is done.' : outputHelp;
}

mode.addEventListener('change', () => {
  finished = undefined;
  executable = undefined;
  xexInput.value = '';
  showPick('xex', 'Drop your ISO, or the game_root/default.xex from your SD card',
    'Used for the game icon. Not needed when writing straight to the SD card.');
  if (updateMode()) {
    resetTitleUpdate();
    show(byId('tu-state'), 'Only needed if your SD card has no tu folder yet, or for a ZIP update.');
  } else if (discEntries) {
    executable = discEntries.executable;
    resetTitleUpdate();
  }
  show(output);
  refresh();
});

disc.addEventListener('change', async () => {
  const file = disc.files[0];
  discEntries = undefined;
  executable = undefined;
  finished = undefined;
  resetTitleUpdate();
  show(output);
  if (file) showDisc(file.name, 'Reading the disc directory…');
  else showDisc('Drop your ProStreet ISO here, or click to pick it', 'It stays on this device.');
  refresh();
  if (!file) return;
  try {
    const result = await readDisc(file);
    if (disc.files[0] !== file) return;
    discEntries = result.entries;
    discEntries.executable = result.executable;
    executable = result.executable;
    showDisc(file.name, gigabytes(file.size) + ' · ' + result.entries.length + ' disc files · ' +
      result.executable.edition.name + ', media ID ' + result.executable.mediaId + ' · click to change', 'ok');
    resetTitleUpdate();
  } catch (error) {
    if (disc.files[0] === file) showDisc(file.name, error.message, 'error');
  }
  refresh();
});

xexInput.addEventListener('change', async () => {
  const file = xexInput.files[0];
  executable = undefined;
  refresh();
  if (!file) return;
  showPick('xex', file.name, 'Reading the game executable…');
  try {
    const result = await readExecutable(file);
    if (xexInput.files[0] !== file) return;
    executable = result;
    showPick('xex', file.name, result.edition.name + ', media ID ' + result.mediaId + ' · click to change', 'ok');
  } catch (error) {
    if (xexInput.files[0] === file) showPick('xex', file.name, error.message, 'error');
  }
  refresh();
});

tuInput.addEventListener('change', async () => {
  const file = tuInput.files[0];
  titleUpdate = undefined;
  refresh();
  if (!file) return;
  if (!executable) {
    showPick('tu', file.name, updateMode()
      ? 'Pick your ISO or default.xex above first, so the title update can be checked against it.'
      : 'Pick your disc image first.', 'error');
    return;
  }
  showPick('tu', file.name, 'Checking the title update…');
  try {
    const entries = await readTitleUpdate(file, executable);
    if (tuInput.files[0] !== file) return;
    titleUpdate = entries;
    showPick('tu', file.name, 'Title Update 2 for media ID ' + executable.mediaId + ' · goes to tu · click to change', 'ok');
  } catch (error) {
    if (tuInput.files[0] === file) showPick('tu', file.name, error.message, 'error');
  }
  refresh();
});

dlcInput.addEventListener('change', async () => {
  const files = [...dlcInput.files];
  dlcEntries = [];
  refresh();
  if (!files.length) {
    showPick('dlc', 'Optional: drop your DLC packages here', 'They are copied unchanged to switch/prostreet-nx/DLC.');
    return;
  }
  const label = files.length === 1 ? files[0].name : files.length + ' DLC packages';
  showPick('dlc', label, 'Checking the packages…');
  try {
    const entries = await readDlc(files);
    if (dlcInput.files[0] !== files[0]) return;
    dlcEntries = entries;
    showPick('dlc', label, 'Ready to copy to DLC · click to change', 'ok');
  } catch (error) {
    if (dlcInput.files[0] === files[0]) showPick('dlc', label, error.message, 'error');
  }
  refresh();
});

const iconPrompt = 'Optional: drop a menu icon here (512×512 PNG or JPEG is best)';
const iconDefault = 'Without one, the installer uses the small icon stored in your game.';
iconInput.addEventListener('change', async () => {
  const file = iconInput.files[0];
  pickedIcon = undefined;
  const preview = byId('icon-preview');
  if (preview.src) URL.revokeObjectURL(preview.src);
  preview.hidden = true;
  preview.removeAttribute('src');
  if (!file) {
    showPick('icon', iconPrompt, iconDefault);
    refresh();
    return;
  }
  showPick('icon', file.name, 'Reading the image…');
  try {
    const icon = await customIcon(file);
    if (iconInput.files[0] !== file) return;
    pickedIcon = icon.jpeg;
    preview.src = URL.createObjectURL(new Blob([icon.jpeg], { type: 'image/jpeg' }));
    preview.hidden = false;
    const size = icon.width + '×' + icon.height;
    const crop = icon.cropped ? ' It is not square, so the middle is cut out.' : '';
    if (icon.small) {
      showPick('icon', file.name, 'Warning: this image is only ' + size + '. Scaled up to 256×256 it will look VERY bad. ' +
        'Use a 512×512 icon instead (256×256 at least).' + crop, 'warn');
    } else {
      showPick('icon', file.name, size + ' → 256×256 menu icon · click to change.' + crop, 'ok');
    }
  } catch (error) {
    if (iconInput.files[0] === file) showPick('icon', file.name, error.message, 'error');
  }
  refresh();
});

// A file dropped beside a target would open in this tab and end a running transfer.
const dropTargets = [[drop, disc], [byId('xex-drop'), xexInput], [byId('tu-drop'), tuInput],
  [byId('dlc-drop'), dlcInput], [byId('icon-drop'), iconInput]];
for (const type of ['dragover', 'drop']) {
  window.addEventListener(type, (event) => {
    event.preventDefault();
    const target = dropTargets.find(([zone, input]) => zone.contains(event.target) && !input.disabled && !zone.closest('[hidden]'));
    for (const [zone] of dropTargets) zone.classList.toggle('over', type === 'dragover' && zone === target?.[0]);
    if (!target) {
      event.dataTransfer.dropEffect = 'none';
    } else if (type === 'drop' && event.dataTransfer.files.length) {
      const [, input] = target;
      input.files = event.dataTransfer.files;
      input.dispatchEvent(new Event('change'));
    }
  });
}
window.addEventListener('dragleave', (event) => {
  for (const [zone] of dropTargets) {
    if (!event.relatedTarget || !zone.contains(event.relatedTarget)) zone.classList.remove('over');
  }
});

async function checkRelease() {
  try {
    release = await loadRelease();
    show(byId('payload-state'), release.version + ' is ready to download.', 'ok');
  } catch (error) {
    show(byId('payload-state'), error.message, 'error');
  }
  refresh();
}

async function checkInstallFolder(root, update) {
  let hasInstall = false;
  try {
    const parent = await root.getDirectoryHandle('switch');
    const folder = await parent.getDirectoryHandle('prostreet-nx');
    await folder.getFileHandle(update ? 'nfsps.nro' : 'nfsps.toml');
    hasInstall = folder;
  } catch (error) {
    if (error.name !== 'NotFoundError') throw error;
  }
  if (update && !hasInstall) throw new Error('Select the SD card root of an existing ProStreet NX install.');
  if (!update && hasInstall) throw new Error('This SD card already has ProStreet NX. Select Update.');
  return hasInstall || undefined;
}

async function existing(folder, ...path) {
  try {
    let handle = folder;
    for (const name of path.slice(0, -1)) handle = await handle.getDirectoryHandle(name);
    return await (await handle.getFileHandle(path.at(-1))).getFile();
  } catch (error) {
    if (error.name === 'NotFoundError' || error.name === 'TypeMismatchError') return undefined;
    throw error;
  }
}

// An SD update reads the icon from the installed game and keeps an installed title update.
async function updateSources(folder) {
  let gameExecutable = executable;
  if (!gameExecutable && !pickedIcon) {
    const file = await existing(folder, 'game_root', 'default.xex');
    if (!file) throw new Error('game_root/default.xex is missing on the SD card. Pick your ISO above.');
    gameExecutable = await checkExecutable(new Uint8Array(await file.arrayBuffer()));
  }
  if (!titleUpdate && !(await existing(folder, 'tu', 'default.xexp'))) {
    throw new Error('This install has no title update yet. Attach your Title Update 2 package' +
      (gameExecutable ? ' for media ID ' + gameExecutable.mediaId : '') + ' above.');
  }
  return gameExecutable;
}

async function saveFile(name) {
  const handle = await window.showSaveFilePicker({
    suggestedName: name,
    types: [{ description: 'ZIP archive', accept: { 'application/zip': ['.zip'] } }],
  });
  return handle.createWritable();
}

async function downloadFile(name, controller) {
  const { signal } = controller;
  const registration = await navigator.serviceWorker.register('sw.js');
  await navigator.serviceWorker.ready;
  signal.throwIfAborted();
  const worker = registration.active;
  if (!worker) throw new Error('The download helper could not start. Reload or use Chrome or Edge.');

  const channel = new MessageChannel();
  const id = crypto.randomUUID();
  let pull;
  let requested = false;
  let started;
  const ready = new Promise((resolve) => { started = resolve; });
  channel.port1.onmessage = ({ data }) => {
    if (data.type === 'ready') started();
    if (data.type === 'cancel') controller.abort();
    if (data.type === 'pull') {
      requested = true;
      pull?.();
    }
  };
  worker.postMessage({ type: 'stream', id, name }, [channel.port2]);
  let frame;
  let keepAlive;
  let parts = [];
  let length = 0;

  function end(message) {
    clearInterval(keepAlive);
    channel.port1.postMessage(message);
    channel.port1.close();
  }

  try {
    await waitFor(ready, signal, 'The browser did not start the ZIP download.');
    keepAlive = setInterval(() => worker.postMessage({ type: 'ping' }), 10000);
    frame = document.createElement('iframe');
    frame.hidden = true;
    frame.title = 'ZIP download';
    frame.src = '__download/' + id;
    document.body.appendChild(frame);
  } catch (error) {
    end({ type: 'error', message: error.message });
    throw error;
  }

  async function flush() {
    if (!length) return;
    if (!requested) {
      await waitFor(new Promise((resolve) => { pull = resolve; }), signal,
        'The browser did not accept the ZIP download. Try Chrome or Edge.');
    }
    pull = undefined;
    signal.throwIfAborted();
    requested = false;
    const bytes = new Uint8Array(length);
    let offset = 0;
    for (const part of parts) {
      bytes.set(part, offset);
      offset += part.length;
    }
    parts = [];
    length = 0;
    channel.port1.postMessage({ type: 'chunk', buffer: bytes.buffer }, [bytes.buffer]);
  }

  return {
    async write(bytes) {
      parts.push(bytes);
      length += bytes.length;
      if (length >= 4 * 1024 * 1024) await flush();
    },
    async close() {
      await flush();
      end({ type: 'end' });
      // Replacing this iframe can cancel the browser's current download.
    },
    async abort(error) {
      frame.remove();
      end({ type: 'error', message: error?.message || 'Download cancelled.' });
    },
  };
}

async function waitFor(operation, signal, message) {
  signal.throwIfAborted();
  let timer;
  let abort;
  const interrupt = new Promise((_, reject) => {
    timer = setTimeout(() => reject(new Error(message)), 60000);
    abort = () => reject(signal.reason);
    signal.addEventListener('abort', abort, { once: true });
  });
  try {
    return await Promise.race([operation, interrupt]);
  } finally {
    clearTimeout(timer);
    signal.removeEventListener('abort', abort);
  }
}

async function run(target) {
  const update = updateMode();
  const controller = new AbortController();
  const { signal } = controller;
  job = controller;
  let sink;
  let root;
  let gameExecutable = executable;
  const filename = update ? 'prostreet-nx-update.zip' : 'prostreet-nx-install.zip';
  let bytes = 0;
  let lastPaint = 0;
  finished = undefined;
  show(output);
  refresh();
  try {
    if (target === 'sd') {
      root = await window.showDirectoryPicker({ mode: 'readwrite' });
      const folder = await checkInstallFolder(root, update);
      if (update) gameExecutable = await updateSources(folder);
    } else if (filePicker) {
      sink = await saveFile(filename);
    }
    progress.removeAttribute('value');
    setTask('task-download', 'now', release.version);
    setTask('task-write', 'waiting');
    show(currentFile);
    cancellation.disabled = false;
    transfer.hidden = false;
    const build = await addIcon(await downloadBuild(release, signal), gameExecutable, pickedIcon);
    const entries = installEntries(build, discEntries, update, titleUpdate, dlcEntries);
    if (!root && !sink) sink = await downloadFile(filename, controller);
    const total = entries.reduce((sum, item) => sum + item.size, 0);
    progress.max = total;
    progress.value = 0;
    setLights(3);
    setTask('task-download', 'done', 'done');
    setTask('task-write', 'now', gigabytes(0) + ' of ' + gigabytes(total));
    const onFile = (path) => show(currentFile, path);
    const onBytes = (count) => {
      bytes += count;
      const now = performance.now();
      if (now - lastPaint < 100) return;
      progress.value = bytes;
      setTask('task-write', 'now', gigabytes(bytes) + ' of ' + gigabytes(total));
      lastPaint = now;
    };
    if (root) {
      await writeDirectory(entries, root, signal, onFile, onBytes);
    } else {
      await writeZip(entries, (data) => sink.write(data), signal, onFile, onBytes);
      signal.throwIfAborted();
      await sink.close();
    }
    finished = { update, toCard: Boolean(root), filename, dlc: dlcEntries.length > 0 };
    show(output, root ? (update ? 'Update written to the SD card.' : 'Files written to the SD card.')
      : (filePicker ? 'ZIP written.' : 'ZIP sent to your browser downloads.'), 'ok');
  } catch (error) {
    if (sink) await Promise.resolve(sink.abort(error)).catch(() => {});
    const partial = root && bytes ? ' Earlier files are still on the SD card.' : '';
    show(output, (error.name === 'AbortError' ? 'Cancelled.' : error.message) + partial, 'error');
  } finally {
    transfer.hidden = true;
    job = undefined;
    refresh();
  }
}

sd.addEventListener('click', () => run('sd'));
zip.addEventListener('click', () => run('zip'));
cancellation.addEventListener('click', () => {
  cancellation.disabled = true;
  job?.abort();
});
refresh();
checkRelease();
