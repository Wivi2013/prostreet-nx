import argparse
import hashlib
import json
import posixpath
import shutil
import subprocess
import tarfile
from pathlib import Path, PurePosixPath


ROOT = Path(__file__).resolve().parents[1]


def git(repo, *args):
    return subprocess.check_output(["git", "-C", str(repo), *args])


def submodules(repo, revision, prefix=None):
    args = ["ls-tree", "-rz", "-r", revision]
    if prefix:
        args += ["--", prefix]
    result = []
    for entry in git(repo, *args).split(b"\0"):
        if not entry:
            continue
        metadata, name = entry.split(b"\t", 1)
        mode, kind, commit = metadata.split()
        if kind == b"commit":
            result.append((name.decode(), commit.decode()))
    return result


def materialized_blob(repo, revision, path):
    for _ in range(32):
        entry = git(repo, "ls-tree", "-z", revision, "--", path).split(b"\0")[0]
        if not entry:
            raise ValueError(f"Dangling link target: {path}")
        metadata, _ = entry.split(b"\t", 1)
        mode, kind, oid = metadata.split()
        if kind != b"blob":
            raise ValueError(f"Link to directory: {path}")
        data = git(repo, "cat-file", "blob", oid.decode())
        if mode != b"120000":
            return data
        path = posixpath.normpath(posixpath.join(posixpath.dirname(path), data.decode()))
        if path == ".." or path.startswith("../") or path.startswith("/"):
            raise ValueError(f"Link outside source snapshot: {path}")
    raise ValueError(f"Symlink cycle: {path}")


def repair_links(repo, revision, target, prefix=None):
    result = {"materialized": [], "unmaterialized": []}
    command = ["ls-tree", "-rz", "-r", revision]
    if prefix:
        command += ["--", prefix]
    for entry in git(repo, *command).split(b"\0"):
        if not entry:
            continue
        metadata, name = entry.split(b"\t", 1)
        mode, kind, oid = metadata.split()
        if mode != b"120000":
            continue
        path = name.decode()
        relative = PurePosixPath(path)
        if prefix:
            relative = relative.relative_to(prefix)
        destination = target.joinpath(*relative.parts)
        link_text = git(repo, "cat-file", "blob", oid.decode())
        try:
            data = materialized_blob(repo, revision, path)
        except ValueError as error:
            result["unmaterialized"].append({"path": str(relative), "reason": str(error)})
            continue
        existing = destination.read_bytes() if destination.is_file() else None
        if existing == link_text or existing is None:
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_bytes(data)
            result["materialized"].append(str(relative))
        elif existing != data:
            raise RuntimeError(f"Unexpected modified symlink materialization: {destination}")
    return result


def export(repo, revision, target, prefix=None):
    target = target.resolve()
    target.mkdir(parents=True, exist_ok=True)
    command = ["git", "-C", str(repo), "archive", revision]
    if prefix:
        command += [prefix]
    written = kept = links = 0
    proc = subprocess.Popen(command, stdout=subprocess.PIPE)
    try:
        with tarfile.open(fileobj=proc.stdout, mode="r|") as archive:
            for member in archive:
                name = PurePosixPath(member.name)
                if name.is_absolute() or ".." in name.parts:
                    raise RuntimeError(f"Unsafe archive path: {name}")
                if prefix:
                    name = name.relative_to(PurePosixPath(prefix))
                destination = target.joinpath(*name.parts)
                if not destination.resolve().is_relative_to(target):
                    raise RuntimeError(f"Archive escaped target: {name}")
                if member.isdir():
                    destination.mkdir(parents=True, exist_ok=True)
                    continue
                if destination.exists():
                    kept += 1
                    continue
                destination.parent.mkdir(parents=True, exist_ok=True)
                if member.issym():
                    destination.write_text(member.linkname, encoding="utf-8")
                    links += 1
                elif member.isfile():
                    with archive.extractfile(member) as source, destination.open("wb") as out:
                        shutil.copyfileobj(source, out)
                else:
                    raise RuntimeError(f"Unsupported archive member: {name}")
                written += 1
        while proc.stdout.read(65536):
            pass
        if proc.wait() != 0:
            raise RuntimeError(f"git archive failed for {repo} at {revision}")
    finally:
        proc.stdout.close()
        if proc.poll() is None:
            proc.kill()
            proc.wait()
    return {"written": written, "preserved": kept, "symlink_text_files": links}


def checkout(repository, pin, target, submodules=False, jobs=4):
    if not target.exists():
        target.mkdir(parents=True)
        subprocess.run(["git", "init", "-q", str(target)], check=True)
        git(target, "remote", "add", "origin", repository)
    if not (target / ".git").exists():
        raise SystemExit(f"Expected a Git checkout at {target}.")
    if subprocess.run(["git", "-C", str(target), "cat-file", "-e", f"{pin}^{{commit}}"],
                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode:
        git(target, "fetch", "--depth", "1", "origin", pin)
    git(target, "checkout", "--detach", pin)
    if submodules:
        git(target, "submodule", "update", "--init", "--recursive", "--depth", "1", "--jobs", str(jobs))


def prepare_mesa():
    config = json.loads((ROOT / "dependencies.json").read_text(encoding="utf-8"))["mesa"]
    target = ROOT / "third_party/mesa-switch"
    checkout(config["repository"], config["commit"], target)
    patch = ROOT / config["patch"]
    if hashlib.sha256(patch.read_bytes()).hexdigest() != config["patch_sha256"]:
        raise SystemExit("Mesa patch checksum mismatch.")
    if subprocess.run(["git", "-C", str(target), "apply", "--reverse", "--check", str(patch)],
                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode:
        git(target, "apply", "--check", str(patch))
        git(target, "apply", str(patch))
    print(target)


def main():
    parser = argparse.ArgumentParser(description="Restore the pinned build dependencies.")
    parser.add_argument("--cache", type=Path, help="Reuse a complete local checkout of the pinned SDK dependencies.")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--mesa", action="store_true", help="Fetch and patch mesa-switch instead of SDK dependencies.")
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive.")
    if args.mesa:
        if args.cache:
            parser.error("--cache is for SDK dependencies.")
        prepare_mesa()
        return
    config = json.loads((ROOT / "dependencies.json").read_text(encoding="utf-8"))
    config = config["sdk"]
    cache = args.cache.resolve() if args.cache else ROOT / "out/dependencies/rexglue"
    if not args.cache:
        checkout(config["repository"], config["commit"], cache, submodules=True, jobs=args.jobs)
    expected = {item["path"]: item["commit"] for item in config["submodules"]}
    resolved = {}

    def collect(repo, pin, prefix=None):
        source_members = submodules(repo, pin, "thirdparty" if prefix is None else None)
        for path, rev in source_members:
            full = str(PurePosixPath(prefix) / path) if prefix else path
            if expected.get(full) != rev:
                raise SystemExit(f"Unrecognized dependency pin for {full}.")
            child = repo / path
            if git(child, "cat-file", "-t", rev).strip() != b"commit":
                raise SystemExit(f"Missing dependency commit {rev} for {full}.")
            resolved[full] = (child, rev)
            collect(child, rev, full)

    collect(cache, config["commit"])
    if resolved.keys() != expected.keys():
        raise SystemExit("The checked-out submodules do not match the dependency list.")
    sdk = ROOT / "third_party/rexglue-sdk"
    export(cache, config["commit"], sdk / "thirdparty", "thirdparty")
    repair_links(cache, config["commit"], sdk / "thirdparty", "thirdparty")
    for full, (repo, pin) in resolved.items():
        destination = sdk / full
        export(repo, pin, destination)
        repair_links(repo, pin, destination)
    print(f"Restored {len(resolved)} pinned SDK libraries.")


if __name__ == "__main__":
    main()
