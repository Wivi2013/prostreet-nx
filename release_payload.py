import argparse
from contextlib import ExitStack
from hashlib import sha256
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from io import BytesIO
import json
from pathlib import Path, PurePosixPath
from tempfile import TemporaryDirectory
from urllib.parse import urlsplit
import webbrowser
from zipfile import ZipFile


FILES = {
    "nfsps.nro": "nfsps.nro",
    "nfsps_shaders.nfsp": "shaders/nfsps_shaders.nfsp",
    "nfsps.toml": "nfsps.toml",
}
HEADERS = {
    "nfsps.nro": (16, b"NRO0"),
    "nfsps_shaders.nfsp": (0, b"NFSSPV\0\0"),
}


def directory_files(source):
    paths = {}
    for name, relative in FILES.items():
        path = source / relative
        paths[name] = path if path.is_file() else source / name
    return paths


def open_files(source, stack):
    if source.is_dir():
        return {name: stack.enter_context(path.open("rb"))
                for name, path in directory_files(source).items()}
    archive = stack.enter_context(ZipFile(source))
    members = {}
    for item in archive.infolist():
        name = PurePosixPath(item.filename.replace("\\", "/")).name.lower()
        if item.is_dir() or name not in FILES:
            continue
        if name in members:
            raise ValueError(f"Release archive contains more than one {name}.")
        members[name] = item
    missing = FILES.keys() - members.keys()
    if missing:
        raise ValueError("Release archive is missing " + ", ".join(sorted(missing)))
    return {name: stack.enter_context(archive.open(members[name])) for name in FILES}


def verify_header(name, stream):
    offset, magic = HEADERS.get(name, (0, b""))
    head = stream.read(max(1, offset + len(magic)))
    if not head or (magic and head[offset:] != magic):
        raise ValueError(f"Invalid header or empty release asset: {name}")
    return head


def manifest(version, identity, sizes):
    return (json.dumps({"version": version, "id": identity, "sizes": sizes}) + "\n").encode()


def stage(source, version, site):
    # Copy a three-file allowlist. No disc assets or save files go on the site.
    with ExitStack() as stack:
        streams = open_files(source, stack)
        heads = {name: verify_header(name, stream) for name, stream in streams.items()}
        site.mkdir(parents=True, exist_ok=True)
        temp = Path(stack.enter_context(TemporaryDirectory(dir=site)))
        build_hash = sha256()
        sizes = {}
        for name, stream in streams.items():
            file_hash = sha256()
            path = temp / name
            with path.open("wb") as out:
                out.write(heads[name])
                file_hash.update(heads[name])
                while chunk := stream.read(1024 * 1024):
                    out.write(chunk)
                    file_hash.update(chunk)
            build_hash.update(file_hash.digest())
            sizes[name] = path.stat().st_size
        identity = build_hash.hexdigest()[:20]
        payload = site / "payload" / identity
        payload.mkdir(parents=True, exist_ok=True)
        for name in FILES:
            (temp / name).replace(payload / name)
        (site / "payload.json").write_bytes(manifest(version, identity, sizes))


def preview(source, no_open):
    files = directory_files(source)
    sizes = {}
    signature = []
    for name, path in files.items():
        with path.open("rb") as stream:
            verify_header(name, stream)
        stat = path.stat()
        sizes[name] = stat.st_size
        signature.append((name, stat.st_size, stat.st_mtime_ns))
    identity = sha256(repr(signature).encode()).hexdigest()[:20]
    body = manifest("Local preview build", identity, sizes)
    assets = {f"/payload/{identity}/{name}": path for name, path in files.items()}
    site = Path(__file__).resolve().parent / "dist"

    class PreviewHandler(SimpleHTTPRequestHandler):
        def __init__(self, *args, **kwargs):
            super().__init__(*args, directory=site, **kwargs)

        def translate_path(self, path):
            asset = assets.get(urlsplit(path).path)
            return str(asset) if asset else super().translate_path(path)

        def send_head(self):
            if urlsplit(self.path).path == "/payload.json":
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.send_header("Cache-Control", "no-store")
                self.end_headers()
                return BytesIO(body)
            return super().send_head()

    with ThreadingHTTPServer(("127.0.0.1", 8317), PreviewHandler) as server:
        url = "http://127.0.0.1:8317/"
        print(f"ProStreet NX Installer: {url} (Ctrl+C stops the server)", flush=True)
        if not no_open:
            webbrowser.open(url)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    commands = parser.add_subparsers(dest="command", required=True)
    package = commands.add_parser("stage")
    package.add_argument("source", type=Path)
    package.add_argument("version")
    package.add_argument("site", type=Path)
    local = commands.add_parser("preview")
    local.add_argument("source", type=Path)
    local.add_argument("--no-open", action="store_true")
    args = parser.parse_args()
    if args.command == "stage":
        stage(args.source, args.version, args.site)
    else:
        preview(args.source, args.no_open)

