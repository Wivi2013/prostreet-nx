"""Extract the Title Update 2 files from your own TU2 package.

ProStreet NX is generated from the 0.0.2.11 executable (the base default.xex plus the TU2 default.xexp), and the
NRO embeds the four title update files in its RomFS. The STFS reader is the one ProStreet NX uses for DLC packages.
"""
from __future__ import annotations

import hashlib
import struct
from pathlib import Path
from tempfile import TemporaryDirectory

TU2_SHA256 = "da5848b5a5044dbaa33842c67c48ebf8d6cc69791259f319a33682ebc8886c0e"
MEMBERS = {
    "default.xexp": "f3a44d929f0c6db239d0d22f6f64260fc89e508cbccf67f2629ca156009846f6",
    "50BOOST.BIN": "2df7e23b8386f4111f91fb417d6aac42ca2bc61b3966a3000b318da6f1cf8102",
    "NAMES.HOO": "96b18aa72ef84533c621f1e813fced9ecab04faf82a51880057bac8d9318e184",
    "ZDIR.BIN": "7dc04dc3ee9d4de4538e27fbcbaffcbda52fec8dab37e644865a10ffbe5b8a06",
}
TITLE_ID = 0x45410822
CONTENT_TYPE_TITLE_UPDATE = 0x000B0000

BLOCK = 0x1000
HASHES_PER_TABLE = 0xAA
LEVEL_BASES = (0xAA, 0x70E4, 0x4AF768)


class StfsError(Exception):
    pass


class Stfs:
    def __init__(self, path: Path):
        self.path = path
        self.f = path.open("rb")
        h = self.f.read(0xB000)
        self.magic = h[:4]
        if self.magic not in (b"LIVE", b"PIRS", b"CON "):
            raise StfsError(f"{path.name}: not an STFS package (magic {self.magic!r})")
        self.header_size = struct.unpack(">I", h[0x340:0x344])[0]
        self.content_type = struct.unpack(">I", h[0x344:0x348])[0]
        self.title_id = struct.unpack(">I", h[0x360:0x364])[0]
        if h[0x3A9] != 0:
            raise StfsError(f"{path.name}: SVOD packages are not supported")
        vd = h[0x379:0x379 + 0x24]
        self.single_tables = bool(vd[2] & 1)
        self.tables_per_level = 1 if self.single_tables else 2
        self.ft_blocks = struct.unpack("<H", vd[3:5])[0]
        self.ft_start = int.from_bytes(vd[5:8], "little")
        self.total_blocks = struct.unpack(">I", vd[0x1C:0x20])[0]
        self.base = (self.header_size + BLOCK - 1) & ~(BLOCK - 1)
        self.display_name = h[0x411:0x411 + 0x100].decode("utf-16-be", "replace").split("\x00")[0]
        self.licenses = []
        for i in range(16):
            o = 0x22C + i * 16
            lic_id = h[o:o + 8]
            bits, flags = struct.unpack(">II", h[o + 8:o + 16])
            self.licenses.append((lic_id, bits, flags))
        self.files = self._read_file_table()

    # Data block index -> physical block index, skipping the interleaved hash tables.
    def backing_block(self, block: int) -> int:
        out = block
        for base in LEVEL_BASES:
            out += ((block + base) // base) * self.tables_per_level
            if block < base:
                break
        return out

    def block_offset(self, block: int) -> int:
        return self.base + self.backing_block(block) * BLOCK

    # Level-0 hash table holding the entry for a data block (physical block index).
    def hash_block(self, block: int) -> int:
        step0 = 0xAB if self.single_tables else 0xAC
        if block < HASHES_PER_TABLE:
            return 0
        num = (block // HASHES_PER_TABLE) * step0
        num += ((block // 0x70E4) + 1) * self.tables_per_level
        if block < 0x70E4:
            return num
        return num + self.tables_per_level

    def next_block(self, block: int) -> int:
        if not self.single_tables:
            raise StfsError(f"{self.path.name}: fragmented file in a two-table package is unsupported")
        off = self.base + self.hash_block(block) * BLOCK + (block % HASHES_PER_TABLE) * 0x18
        self.f.seek(off + 0x15)
        return int.from_bytes(self.f.read(3), "big")

    def read_block(self, block: int) -> bytes:
        self.f.seek(self.block_offset(block))
        return self.f.read(BLOCK)

    def blocks_of(self, start: int, count: int, contiguous: bool):
        block = start
        for i in range(count):
            yield block
            block = block + 1 if contiguous else self.next_block(block)

    def _read_file_table(self):
        raw = b"".join(self.read_block(b) for b in self.blocks_of(self.ft_start, self.ft_blocks, False))
        entries = []
        for i in range(0, len(raw), 0x40):
            e = raw[i:i + 0x40]
            flags = e[0x28]
            name_len = flags & 0x3F
            if name_len == 0:
                break
            entries.append({
                "index": len(entries),
                "name": e[:name_len].decode("ascii", "replace"),
                "dir": bool(flags & 0x80),
                "contiguous": bool(flags & 0x40),
                "blocks": int.from_bytes(e[0x29:0x2C], "little"),
                "start": int.from_bytes(e[0x2F:0x32], "little"),
                "parent": struct.unpack(">h", e[0x32:0x34])[0],
                "size": struct.unpack(">I", e[0x34:0x38])[0],
            })
        return entries

    def rel_path(self, entry) -> Path:
        parts = [entry["name"]]
        parent = entry["parent"]
        seen = 0
        while parent != -1:
            seen += 1
            if seen > 64 or parent >= len(self.files):
                raise StfsError(f"{self.path.name}: bad directory chain for {entry['name']}")
            p = self.files[parent]
            parts.append(p["name"])
            parent = p["parent"]
        return Path(*reversed(parts))

    def extract(self, entry, dest: Path):
        remaining = entry["size"]
        with dest.open("wb") as out:
            for b in self.blocks_of(entry["start"], entry["blocks"], entry["contiguous"]):
                if remaining <= 0:
                    break
                data = self.read_block(b)[:min(BLOCK, remaining)]
                out.write(data)
                remaining -= len(data)
        if remaining:
            raise StfsError(f"{self.path.name}: {entry['name']} short by {remaining} bytes")



def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def stage_update(package_path: Path, update_dir: Path) -> None:
    """Extract the four TU2 files from your own package into update_dir (embedded in the NRO RomFS)."""
    if all((update_dir / name).is_file() and sha256(update_dir / name) == digest
           for name, digest in MEMBERS.items()):
        return
    if not package_path.is_file():
        raise SystemExit("Pass --tu with your Title Update 2 package.")
    if sha256(package_path) != TU2_SHA256:
        raise SystemExit("--tu is not the supported ProStreet Title Update 2 package.")
    package = Stfs(package_path)
    try:
        if (package.title_id, package.content_type) != (TITLE_ID, CONTENT_TYPE_TITLE_UPDATE):
            raise SystemExit("--tu is not a ProStreet title update package.")
        update_dir.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(dir=update_dir) as scratch:
            found = {}
            for entry in package.files:
                name = entry["name"]
                if entry["dir"] or entry["parent"] != -1 or name not in MEMBERS or name in found:
                    raise SystemExit(f"Unexpected title update entry: {name}")
                extracted = Path(scratch) / name
                package.extract(entry, extracted)
                if sha256(extracted) != MEMBERS[name]:
                    raise SystemExit(f"{name} does not match the supported title update.")
                found[name] = extracted
            if found.keys() != MEMBERS.keys():
                raise SystemExit("Incomplete title update package.")
            for name, extracted in found.items():
                extracted.replace(update_dir / name)
    finally:
        package.f.close()
