// Puts the game's own icon into the released NRO: the release ships without any game artwork.
// NRO layout: executable image (size at 0x18), then the ASET block {icon, NACP, RomFS}, offsets
// relative to the ASET start.

const ASET_HEADER = 0x38;

// 256x256 JPEG, the size the Homebrew Menu expects, from the XEX title image (64x64 PNG).
export async function iconJpeg(png) {
  const bitmap = await createImageBitmap(new Blob([png], { type: 'image/png' }));
  const canvas = new OffscreenCanvas(256, 256);
  const context = canvas.getContext('2d');
  context.imageSmoothingEnabled = true;
  context.imageSmoothingQuality = 'high';
  context.drawImage(bitmap, 0, 0, 256, 256);
  bitmap.close();
  const blob = await canvas.convertToBlob({ type: 'image/jpeg', quality: 0.92 });
  return new Uint8Array(await blob.arrayBuffer());
}

export const ICON_SIZE = 256;

// A player-chosen icon (PNG, JPEG or WebP): centre-cropped to a square and scaled to 256x256.
// Large images are halved step by step (512 -> 256), which keeps them sharp.
// Returns { jpeg, width, height, small, cropped }; small means it had to be scaled up.
export async function customIcon(file) {
  let bitmap;
  try {
    bitmap = await createImageBitmap(file);
  } catch {
    throw new Error(file.name + ' is not an image this browser can read. Use a PNG or JPEG.');
  }
  const { width, height } = bitmap;
  const side = Math.min(width, height);
  let source = new OffscreenCanvas(side, side);
  source.getContext('2d').drawImage(bitmap, (width - side) / 2, (height - side) / 2, side, side, 0, 0, side, side);
  bitmap.close();
  while (source.width >= ICON_SIZE * 2) {
    const half = new OffscreenCanvas(Math.max(ICON_SIZE, Math.round(source.width / 2)), Math.max(ICON_SIZE, Math.round(source.height / 2)));
    const context = half.getContext('2d');
    context.imageSmoothingQuality = 'high';
    context.drawImage(source, 0, 0, half.width, half.height);
    source = half;
  }
  const canvas = new OffscreenCanvas(ICON_SIZE, ICON_SIZE);
  const context = canvas.getContext('2d');
  context.fillStyle = '#000';  // JPEG has no transparency
  context.fillRect(0, 0, ICON_SIZE, ICON_SIZE);
  context.imageSmoothingQuality = 'high';
  context.drawImage(source, 0, 0, ICON_SIZE, ICON_SIZE);
  const blob = await canvas.convertToBlob({ type: 'image/jpeg', quality: 0.95 });
  return {
    jpeg: new Uint8Array(await blob.arrayBuffer()),
    width, height, small: side < ICON_SIZE, cropped: width !== height,
  };
}

async function bytes(blob, start, end) {
  return new Uint8Array(await blob.slice(start, end).arrayBuffer());
}

export async function withIcon(nro, jpeg) {
  const head = new DataView((await bytes(nro, 0, 0x20)).buffer);
  if (String.fromCharCode(...new Uint8Array(head.buffer, 16, 4)) !== 'NRO0') throw new Error('nfsps.nro is not an NRO.');
  const imageSize = head.getUint32(0x18, true);
  const aset = await bytes(nro, imageSize, imageSize + ASET_HEADER);
  const view = new DataView(aset.buffer);
  if (aset.length !== ASET_HEADER || String.fromCharCode(...aset.subarray(0, 4)) !== 'ASET') {
    throw new Error('nfsps.nro has no asset section.');
  }
  const part = (index) => {
    const offset = Number(view.getBigUint64(8 + index * 16, true));
    const size = Number(view.getBigUint64(16 + index * 16, true));
    if (size && imageSize + offset + size > nro.size) throw new Error('nfsps.nro has a damaged asset section.');
    return size ? nro.slice(imageSize + offset, imageSize + offset + size) : new Blob([]);
  };
  const nacp = part(1);
  const romfs = part(2);
  const header = new Uint8Array(ASET_HEADER);
  const out = new DataView(header.buffer);
  header.set(aset.subarray(0, 8));  // magic + version
  let offset = ASET_HEADER;
  [jpeg.length, nacp.size, romfs.size].forEach((size, index) => {
    out.setBigUint64(8 + index * 16, BigInt(size ? offset : 0), true);
    out.setBigUint64(16 + index * 16, BigInt(size), true);
    offset += size;
  });
  return new Blob([nro.slice(0, imageSize), header, jpeg, nacp, romfs]);
}
