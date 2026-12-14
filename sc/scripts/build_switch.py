import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess

from stage_title_update import stage_update


ROOT = Path(__file__).resolve().parents[1]
SDK = ROOT / "third_party/rexglue-sdk"
SUPPORTED_XEX = "4f8b623a2a1ed06555b57da4e70411574ac962bce4b81bb100629ecc518275c2"
WINDOWS = os.name == "nt"


def run(*args):
    subprocess.run([str(arg) for arg in args], cwd=ROOT, check=True)


def executable(path):
    return path.with_suffix(".exe") if WINDOWS else path


def prepare_xex(source):
    destination = ROOT / "assets/default.xex"
    source = source.resolve() if source else destination
    if not source.is_file():
        raise SystemExit("Put the supported Xbox 360 default.xex in assets/ or pass --xex PATH.")
    if hashlib.sha256(source.read_bytes()).hexdigest() != SUPPORTED_XEX:
        raise SystemExit("The XEX does not match the supported US Xbox 360 retail executable.")
    if source != destination:
        if destination.exists():
            if hashlib.sha256(destination.read_bytes()).hexdigest() != SUPPORTED_XEX:
                raise SystemExit("assets/default.xex already exists and is a different executable.")
        else:
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, destination)


def prepare_title_update(source):
    # Code generation loads assets/default.xex with its sibling TU2 patch (0.0.2.11); the NRO embeds the
    # four title update files from out/romfs/update.
    update = ROOT / "out/romfs/update"
    stage_update(source.resolve() if source else Path(), update)
    patch = ROOT / "assets/default.xexp"
    if not patch.is_file() or patch.read_bytes() != (update / "default.xexp").read_bytes():
        shutil.copyfile(update / "default.xexp", patch)
    return update.parent


def build_recompiler(cmake, ninja_flags, jobs, cc, cxx):
    host = ROOT / "out/host"
    march = "-march=x86-64-v2" if WINDOWS else "-march=x86-64-v3"
    run(cmake, "-S", SDK, "-B", host, "-G", "Ninja", *ninja_flags, "-DCMAKE_BUILD_TYPE=Release",
        f"-DCMAKE_C_COMPILER={cc}", f"-DCMAKE_CXX_COMPILER={cxx}",
        f"-DCMAKE_C_FLAGS={march}", f"-DCMAKE_CXX_FLAGS={march}",
        "-DREXGLUE_BUILD_TESTS=OFF",
        f"-DREXGLUE_USE_D3D12={'ON' if WINDOWS else 'OFF'}",
        f"-DREXGLUE_USE_VULKAN={'OFF' if WINDOWS else 'ON'}")
    run(cmake, "--build", host, "--target", "rexglue", "--parallel", jobs)
    return executable(SDK / "out" / ("win-amd64" if WINDOWS else "linux-amd64") / "rexglue")


def main():
    parser = argparse.ArgumentParser(description="Generate and build ProStreet NX for Nintendo Switch.")
    parser.add_argument("--xex", type=Path)
    parser.add_argument("--tu", type=Path, help="Your Title Update 2 package.")
    parser.add_argument("--devkitpro", type=Path, default=os.environ.get("DEVKITPRO", "/opt/devkitpro"))
    parser.add_argument("--nvk", type=Path, default=os.environ.get("REXGLUE_SWITCH_NVK_SDK"))
    parser.add_argument("--rexglue", type=Path, help="Use an already built copy of the bundled host recompiler.")
    parser.add_argument("--cmake", default="cmake", help="Path to the host CMake executable.")
    parser.add_argument("--ninja", type=Path, help="Path to the host Ninja executable.")
    parser.add_argument("--cc", default="clang" if WINDOWS else "clang-20")
    parser.add_argument("--cxx", default="clang++" if WINDOWS else "clang++-20")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--lto", action="store_true")
    parser.add_argument("--configure-only", action="store_true")
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive.")
    cmake = shutil.which(args.cmake)
    if not cmake:
        parser.error("CMake is missing. Put it on PATH or pass --cmake.")
    if WINDOWS:
        capabilities = json.loads(subprocess.check_output([cmake, "-E", "capabilities"], text=True))
        if not any(generator["name"] == "NMake Makefiles" for generator in capabilities["generators"]):
            parser.error("Use native Windows CMake. The MSYS2 CMake cannot handle the Windows build paths.")
    ninja_flags = [f"-DCMAKE_MAKE_PROGRAM={args.ninja.resolve()}"] if args.ninja else []
    if not args.nvk or not (args.nvk.resolve() / "lib/libvulkan.a").is_file():
        parser.error("--nvk must point to the Switch NVK SDK directory containing lib/libvulkan.a.")
    kit = args.devkitpro.resolve()
    for path in ("devkitA64/bin/aarch64-none-elf-g++", "tools/bin/elf2nro", "tools/bin/nacptool"):
        if not executable(kit / path).is_file():
            parser.error(f"Required devkitPro program is missing: {executable(kit / path)}")
    if not (kit / "libnx/switch.specs").is_file():
        parser.error("devkitPro is missing libnx.")
    os.environ["DEVKITPRO"] = kit.as_posix()
    if not (SDK / "thirdparty/xxHash/xxhash.h").is_file():
        parser.error("Run scripts/fetch_dependencies.py first.")
    prepare_xex(args.xex)
    romfs = prepare_title_update(args.tu)
    recompiler = (args.rexglue.resolve() if args.rexglue else
                  build_recompiler(cmake, ninja_flags, args.jobs, args.cc, args.cxx))
    if not recompiler.is_file():
        parser.error(f"The host recompiler was not found: {recompiler}")
    run(recompiler, "codegen", ROOT / "nfsps_manifest.toml")
    build = ROOT / "out/switch"
    run(cmake, "-S", ROOT, "-B", build, "-G", "Ninja", *ninja_flags, "-DCMAKE_BUILD_TYPE=Release",
        f"-DCMAKE_TOOLCHAIN_FILE={ROOT / 'cmake/switch-devkitA64.cmake'}", f"-DDEVKITPRO={kit}",
        f"-DREXGLUE_SWITCH_NVK_SDK={args.nvk.resolve()}", "-DREXGLUE_BUILD_TESTS=OFF",
        f"-DNFSPS_TU2_ROMFS={romfs}", f"-DNFSPS_SWITCH_LTO={'ON' if args.lto else 'OFF'}")
    if not args.configure_only:
        run(cmake, "--build", build, "--target", "nfsps", "--parallel", args.jobs)
        print(build / "nfsps.nro")


if __name__ == "__main__":
    main()
