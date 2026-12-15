import { installEntries, readDisc, writeDirectory, writeZip } from './installer-core.js';
import { loadRelease, downloadBuild } from './release.js';

const byId = (id) => document.getElementById(id);
const mode = byId('mode');
const disc = byId('disc');
const drop = byId('drop');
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

function refreshSteps(update) {
  const source = update || discEntries;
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
  byId('play-copy').textContent = finished.toCard
    ? 'Eject the SD card safely and put it back in your Switch.'
    : 'Extract ' + finished.filename + ' to the root of your Switch SD card' +
      (finished.update ? ' and allow it to replace the existing files.' : '.');
}

function refresh() {
  const update = updateMode();
  const ready = release && (update || discEntries);
  refreshSteps(update);
  byId('disc-row').hidden = update;
  mode.disabled = Boolean(job);
  disc.disabled = Boolean(job) || update;
  sd.disabled = Boolean(job) || !ready || !directoryPicker;
  zip.disabled = Boolean(job) || !ready || (!filePicker && !workerDownload);
  const installHelp = 'Select the SD card root, or save a ZIP to extract there.';
  const browserHelp = 'Direct SD access needs desktop Chrome or Edge. Save as ZIP in this browser.';
  const unavailableHelp = 'Use desktop Chrome or Edge to write this installation.';
  const outputHelp = !directoryPicker
    ? (filePicker || workerDownload ? browserHelp : unavailableHelp)
    : installHelp;
  byId('output-help').textContent = job ? 'Keep this tab open until it is done.' : outputHelp;
}

mode.addEventListener('change', () => {
  finished = undefined;
  show(output);
  refresh();
});

disc.addEventListener('change', async () => {
  const file = disc.files[0];
  discEntries = undefined;
  finished = undefined;
  show(output);
  if (file) showDisc(file.name, 'Reading the disc directory…');
  else showDisc('Drop your ProStreet ISO here, or click to pick it', 'It stays on this device.');
  refresh();
  if (!file) return;
  try {
    const entries = await readDisc(file);
    if (disc.files[0] !== file) return;
    discEntries = entries;
    showDisc(file.name, gigabytes(file.size) + ' · ' + entries.length + ' disc files ready · click to change', 'ok');
  } catch (error) {
    if (disc.files[0] === file) showDisc(file.name, error.message, 'error');
  }
  refresh();
});

// A file dropped beside the target would open in this tab and end a running transfer.
for (const type of ['dragover', 'drop']) {
  window.addEventListener(type, (event) => {
    event.preventDefault();
    const accepts = drop.contains(event.target) && !disc.disabled;
    drop.classList.toggle('over', accepts && type === 'dragover');
    if (!accepts) {
      event.dataTransfer.dropEffect = 'none';
    } else if (type === 'drop' && event.dataTransfer.files.length) {
      disc.files = event.dataTransfer.files;
      disc.dispatchEvent(new Event('change'));
    }
  });
}
window.addEventListener('dragleave', (event) => {
  if (!event.relatedTarget || !drop.contains(event.relatedTarget)) drop.classList.remove('over');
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
    hasInstall = true;
  } catch (error) {
    if (error.name !== 'NotFoundError') throw error;
  }
  if (update && !hasInstall) throw new Error('Select the SD card root of an existing ProStreet NX install.');
  if (!update && hasInstall) throw new Error('This SD card already has ProStreet NX. Select Update.');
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
  const filename = update ? 'prostreet-nx-update.zip' : 'prostreet-nx-install.zip';
  let bytes = 0;
  let lastPaint = 0;
  finished = undefined;
  show(output);
  refresh();
  try {
    if (target === 'sd') {
      root = await window.showDirectoryPicker({ mode: 'readwrite' });
      await checkInstallFolder(root, update);
    } else if (filePicker) {
      sink = await saveFile(filename);
    }
    progress.removeAttribute('value');
    setTask('task-download', 'now', release.version);
    setTask('task-write', 'waiting');
    show(currentFile);
    cancellation.disabled = false;
    transfer.hidden = false;
    const build = await downloadBuild(release, signal);
    const entries = installEntries(build, discEntries, update);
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
    finished = { update, toCard: Boolean(root), filename };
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
