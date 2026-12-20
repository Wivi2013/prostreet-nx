// LZX decompressor (Xbox 360 XEX "normal" compression), following libmspack lzxd.c as used by the
// port's runtime: window from the XEX header, no reset interval, 32 KB frames, no LZX DELTA.

const FRAME = 32768;
const NUM_CHARS = 256;
const MIN_MATCH = 2;
const POSITION_SLOTS = [30, 32, 34, 36, 38, 42, 50, 66, 98, 162, 290];
const MAIN_MAX = NUM_CHARS + 290 * 8;
const LENGTH_MAX = 249 + 1;
const EXTRA_BITS = new Uint8Array(290);
const POSITION_BASE = new Uint32Array(290);
for (let i = 0; i < 290; i++) {
  EXTRA_BITS[i] = i < 4 ? 0 : i < 36 ? (i >> 1) - 1 : 17;
  if (i) POSITION_BASE[i] = POSITION_BASE[i - 1] + (1 << EXTRA_BITS[i - 1]);
}

function fail(message) {
  throw new Error('The executable could not be decompressed (' + message + ').');
}

// Canonical Huffman lookup over 16 bits: table[code << (16 - length)...] = symbol.
function buildTable(lens, count, allowEmpty = false) {
  const table = new Uint16Array(1 << 16);
  let pos = 0;
  for (let length = 1; length <= 16; length++) {
    const fill = 1 << (16 - length);
    for (let symbol = 0; symbol < count; symbol++) {
      if (lens[symbol] !== length) continue;
      if (pos + fill > table.length) fail('overfull table');
      table.fill(symbol, pos, pos + fill);
      pos += fill;
    }
  }
  if (pos === table.length) return table;
  if (pos === 0 && allowEmpty) return null;
  return fail('incomplete table');
}

export function lzxDecompress(input, outputLength, windowSize) {
  const windowBits = Math.log2(windowSize);
  if (!Number.isInteger(windowBits) || windowBits < 15 || windowBits > 25) fail('window ' + windowSize);
  const numOffsets = POSITION_SLOTS[windowBits - 15] << 3;
  const out = new Uint8Array(outputLength);

  let ip = 0;
  let buffer = 0;
  let left = 0;
  const ensure = (n) => {
    while (left < n) {
      const word = (input[ip] ?? 0) | ((input[ip + 1] ?? 0) << 8);
      ip += 2;
      buffer = (buffer | (word << (16 - left))) >>> 0;
      left += 16;
    }
  };
  const remove = (n) => {
    buffer = (buffer << n) >>> 0;
    left -= n;
  };
  const read = (n) => {
    if (!n) return 0;
    ensure(n);
    const value = buffer >>> (32 - n);
    remove(n);
    return value;
  };
  const symbol = (table, lens) => {
    ensure(16);
    const value = table[buffer >>> 16];
    const length = lens[value];
    if (!length) fail('bad code');
    remove(length);
    return value;
  };

  const pretreeLens = new Uint8Array(20);
  const mainLens = new Uint8Array(MAIN_MAX);
  const lengthLens = new Uint8Array(LENGTH_MAX);
  const alignedLens = new Uint8Array(8);
  let mainTable;
  let lengthTable;
  let alignedTable;

  const readLengths = (lens, first, last) => {
    for (let x = 0; x < 20; x++) pretreeLens[x] = read(4);
    const pretree = buildTable(pretreeLens, 20);
    for (let x = first; x < last;) {
      let z = symbol(pretree, pretreeLens);
      if (z === 17) {
        for (let y = read(4) + 4; y > 0; y--) lens[x++] = 0;
      } else if (z === 18) {
        for (let y = read(5) + 20; y > 0; y--) lens[x++] = 0;
      } else if (z === 19) {
        let y = read(1) + 4;
        z = symbol(pretree, pretreeLens);
        z = lens[x] - z;
        if (z < 0) z += 17;
        for (; y > 0; y--) lens[x++] = z;
      } else {
        z = lens[x] - z;
        if (z < 0) z += 17;
        lens[x++] = z;
      }
    }
  };

  let R0 = 1;
  let R1 = 1;
  let R2 = 1;
  let headerRead = false;
  let intelFilesize = 0;
  let intelStarted = false;
  let blockType = 0;
  let blockLength = 0;
  let blockRemaining = 0;
  let pos = 0;  // output position == window position, unwrapped
  let frame = 0;
  let translated = null;

  while (pos < outputLength) {
    if (!headerRead) {
      let i = read(1);
      let j = 0;
      if (i) {
        i = read(16);
        j = read(16);
      }
      intelFilesize = ((i << 16) | j) | 0;
      headerRead = true;
    }
    const frameStart = pos;
    const frameSize = Math.min(FRAME, outputLength - pos);
    let todo = frameSize;
    while (todo > 0) {
      if (blockRemaining === 0) {
        if (blockType === 3 && (blockLength & 1)) ip++;
        blockType = read(3);
        const high = read(16);
        blockRemaining = blockLength = (high << 8) | read(8);
        if (blockType === 2) {
          for (let i = 0; i < 8; i++) alignedLens[i] = read(3);
          alignedTable = buildTable(alignedLens, 8);
        }
        if (blockType === 1 || blockType === 2) {
          readLengths(mainLens, 0, 256);
          readLengths(mainLens, 256, NUM_CHARS + numOffsets);
          mainTable = buildTable(mainLens, MAIN_MAX);
          if (mainLens[0xE8]) intelStarted = true;
          readLengths(lengthLens, 0, 249);
          lengthTable = buildTable(lengthLens, LENGTH_MAX, true);
        } else if (blockType === 3) {
          intelStarted = true;
          if (left === 0) ensure(16);
          left = 0;
          buffer = 0;
          const view = new DataView(input.buffer, input.byteOffset + ip, 12);
          R0 = view.getUint32(0, true);
          R1 = view.getUint32(4, true);
          R2 = view.getUint32(8, true);
          ip += 12;
        } else {
          fail('block type ' + blockType);
        }
      }

      let run = Math.min(blockRemaining, todo);
      todo -= run;
      blockRemaining -= run;

      if (blockType === 3) {
        if (ip + run > input.length) fail('truncated stored block');
        out.set(input.subarray(ip, ip + run), pos);
        ip += run;
        pos += run;
        run = 0;
      } else {
        while (run > 0) {
          let element = symbol(mainTable, mainLens);
          if (element < NUM_CHARS) {
            out[pos++] = element;
            run--;
            continue;
          }
          element -= NUM_CHARS;
          let length = element & 7;
          if (length === 7) {
            if (!lengthTable) fail('empty length tree');
            length += symbol(lengthTable, lengthLens);
          }
          length += MIN_MATCH;
          const slot = element >>> 3;
          let offset;
          if (slot === 0) {
            offset = R0;
          } else if (slot === 1) {
            offset = R1;
            R1 = R0;
            R0 = offset;
          } else if (slot === 2) {
            offset = R2;
            R2 = R0;
            R0 = offset;
          } else {
            const extra = EXTRA_BITS[slot];
            offset = POSITION_BASE[slot] - 2;
            if (extra >= 3 && blockType === 2) {
              if (extra > 3) offset += read(extra - 3) << 3;
              offset += symbol(alignedTable, alignedLens);
            } else if (extra) {
              offset += read(extra);
            }
            R2 = R1;
            R1 = R0;
            R0 = offset;
          }
          if ((pos % windowSize) + length > windowSize) fail('match ran over window wrap');
          if (offset > pos || offset > windowSize) fail('match offset beyond stream');
          if (pos + length > outputLength) fail('match beyond output');
          for (let k = 0; k < length; k++, pos++) out[pos] = out[pos - offset];
          run -= length;
        }
      }
      if (run < 0) {
        if (-run > blockRemaining) fail('overrun past block end');
        blockRemaining += run;
      }
    }
    if (pos - frameStart !== frameSize) fail('frame overrun');
    if (left > 0) ensure(16);
    if (left & 15) remove(left & 15);

    // E8 translation goes to a separate output: later matches copy from the untranslated window.
    const translate = intelStarted && intelFilesize && frame < 32768 && frameSize > 10;
    if (translate && !translated) {
      translated = new Uint8Array(outputLength);
      translated.set(out.subarray(0, frameStart));
    }
    if (translated) translated.set(out.subarray(frameStart, frameStart + frameSize), frameStart);
    if (translate) {
      const end = frameStart + frameSize - 10;
      let current = frameStart;
      for (let p = frameStart; p < end;) {
        if (translated[p++] !== 0xE8) {
          current++;
          continue;
        }
        const view = new DataView(translated.buffer, p, 4);
        const absolute = view.getInt32(0, true);
        if (absolute >= -current && absolute < intelFilesize) {
          view.setInt32(0, absolute >= 0 ? absolute - current : absolute + intelFilesize, true);
        }
        p += 4;
        current += 5;
      }
    }
    frame++;
  }
  return translated ?? out;
}
