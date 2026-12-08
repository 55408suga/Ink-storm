#!/usr/bin/env python3
"""Build, verify, and package the standalone Windows x64 portable archive for INKSTORM."""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path, PurePosixPath
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "dist" / "inkstorm-windows-x64.zip"
BUNDLE_DIR = "inkstorm-windows-x64"

FORBIDDEN_PARTS = {
    "AGENTS.md",
    "CLAUDE.md",
    "docs",
    "tests",
    "tools",
    ".github",
    ".coderabbit.yaml",
    ".agents",
    ".claude",
    "flake.nix",
    "flake.lock",
    ".envrc",
    "CMakeLists.txt",
    "CMakePresets.json",
    "play.sh",
}

ALLOWED_SYSTEM_DLLS = {
    "advapi32.dll",
    "gdi32.dll",
    "kernel32.dll",
    "msvcrt.dll",
    "ole32.dll",
    "opengl32.dll",
    "shell32.dll",
    "ucrtbase.dll",
    "user32.dll",
    "winmm.dll",
}

DLL_NAME_RE = re.compile(r"^\s*DLL Name:\s*(\S+)\s*$")


def tree_files(directory: Path) -> list[Path]:
    return sorted(
        path for path in directory.rglob("*") if not path.is_symlink() and path.is_file()
    )


def find_objdump(cc: str) -> str | None:
    if cc.endswith("-gcc"):
        candidate = cc[:-4] + "-objdump"
        found = shutil.which(candidate)
        if found:
            return found
    for name in ("x86_64-w64-mingw32-objdump", "objdump"):
        found = shutil.which(name)
        if found:
            return found
    return None


def verify_dll_imports(exe_path: Path, cc: str) -> list[str]:
    objdump = find_objdump(cc)
    if objdump is None:
        raise RuntimeError("objdump not found; cannot verify PE DLL imports")
    proc = subprocess.run(
        [objdump, "-p", str(exe_path)],
        check=True,
        capture_output=True,
        text=True,
    )
    dlls: list[str] = []
    for line in proc.stdout.splitlines():
        match = DLL_NAME_RE.match(line)
        if match:
            dlls.append(match.group(1))
    if not dlls:
        raise ValueError(f"No PE DLL imports found in {exe_path}")
    bad = [
        dll
        for dll in dlls
        if dll.lower() not in ALLOWED_SYSTEM_DLLS
        and not dll.lower().startswith("api-ms-win-crt-")
    ]
    if bad:
        raise ValueError(f"Non-system DLL dependencies found in {exe_path}: {', '.join(bad)}")
    return dlls


def build_exe(exe_path: Path, raylib_dir: Path, cc: str, ldflags: str) -> None:
    if not (raylib_dir / "include" / "raylib.h").is_file() or not (
        raylib_dir / "lib" / "libraylib.a"
    ).is_file():
        raise FileNotFoundError(
            f"Windows raylib 6.2 not found at '{raylib_dir}' "
            "(expected include/raylib.h and lib/libraylib.a)"
        )
    jobs = str(os.cpu_count() or 2)
    cmd = [
        "make",
        "-C",
        str(ROOT),
        "-f",
        "tools/win.mk",
        f"-j{jobs}",
        f"CC={cc}",
        f"RAYLIB_DIR={raylib_dir}",
        f"BUILD_DIR={exe_path.parent}",
        f"TARGET={exe_path}",
    ]
    if ldflags:
        cmd.append(f"LDFLAGS={ldflags}")
    subprocess.run(cmd, check=True)


def write_archive(archive_path: Path, exe_path: Path) -> None:
    assets = ROOT / "assets"
    asset_files = [path for path in tree_files(assets) if path.name != ".gitkeep"]

    with ZipFile(archive_path, "w", compression=ZIP_DEFLATED) as archive:
        archive.write(exe_path, f"{BUNDLE_DIR}/inkstorm.exe")
        archive.write(assets, f"{BUNDLE_DIR}/assets/")
        for path in asset_files:
            rel = path.relative_to(ROOT).as_posix()
            archive.write(path, f"{BUNDLE_DIR}/{rel}")
        archive.write(ROOT / "README.md", f"{BUNDLE_DIR}/README.md")


def verify_archive(archive_path: Path, run_smoke: bool) -> None:
    with ZipFile(archive_path) as archive:
        names = archive.namelist()
        if len(names) != len(set(names)):
            raise ValueError("Duplicate archive entries")
        expected_exe = f"{BUNDLE_DIR}/inkstorm.exe"
        if expected_exe not in names:
            raise ValueError(f"Missing {expected_exe} in archive")
        for name in names:
            path = PurePosixPath(name)
            if (
                path.is_absolute()
                or ".." in path.parts
                or FORBIDDEN_PARTS.intersection(path.parts)
                or path.parts[:2] == ("third_party", "unity")
            ):
                raise ValueError(f"Forbidden archive entry: {name}")
        print(f"Windows archive check: {len(names)} entries, no forbidden paths.", flush=True)
        if run_smoke:
            with tempfile.TemporaryDirectory(prefix="inkstorm-win-smoke-") as temp:
                archive.extractall(temp)
                extracted_exe = Path(temp) / BUNDLE_DIR / "inkstorm.exe"
                if sys.platform != "win32":
                    extracted_exe.chmod(0o755)
                proc = subprocess.run(
                    [str(extracted_exe), "--headless-smoke"],
                    cwd=temp,
                    stdin=subprocess.DEVNULL,
                    capture_output=True,
                    text=True,
                    check=True,
                )
                print(proc.stdout.strip(), flush=True)
                if "assets/fonts/ui_mincho.ttf found" not in proc.stdout:
                    raise RuntimeError("Extracted Windows bundle did not find bundled assets")


def parse_args(argv: list[str] | None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Build, verify, and package the standalone Windows x64 INKSTORM archive."
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=OUTPUT,
        help=f"Output zip path (default: {OUTPUT.relative_to(ROOT)})",
    )
    parser.add_argument(
        "--exe",
        type=Path,
        default=ROOT / "build" / "win64" / "inkstorm.exe",
        help="Path to inkstorm.exe (built unless --skip-build is set)",
    )
    parser.add_argument(
        "--raylib-dir",
        type=Path,
        default=Path(
            os.environ.get("WIN_RAYLIB_DIR")
            or (Path.home() / ".local" / "opt" / "raylib-6.2-win64")
        ),
        help="Windows raylib 6.2 install prefix",
    )
    parser.add_argument(
        "--cc",
        default=os.environ.get("WIN_CC", "x86_64-w64-mingw32-gcc"),
        help="MinGW-w64 C compiler",
    )
    parser.add_argument(
        "--ldflags",
        default=os.environ.get("WIN_LDFLAGS", ""),
        help="Extra LDFLAGS passed to tools/win.mk",
    )
    parser.add_argument(
        "--skip-build",
        action="store_true",
        help="Package an already-built --exe without running make",
    )
    parser.add_argument(
        "--run-smoke",
        action="store_true",
        help="Extract the archive and run inkstorm.exe --headless-smoke (Windows or WSL2)",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    exe_path = args.exe.expanduser().resolve()
    output_path = args.output.expanduser().resolve()
    raylib_dir = args.raylib_dir.expanduser().resolve()

    try:
        if not args.skip_build:
            build_exe(exe_path, raylib_dir, args.cc, args.ldflags)
        if not exe_path.is_file():
            raise FileNotFoundError(f"Executable not found: {exe_path}")

        dlls = verify_dll_imports(exe_path, args.cc)
        print(f"PE DLL imports verified (system DLLs only): {', '.join(dlls)}", flush=True)

        output_path.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix=".inkstorm-win-", dir=output_path.parent) as temp:
            archive_path = Path(temp) / output_path.name
            write_archive(archive_path, exe_path)
            verify_archive(archive_path, run_smoke=args.run_smoke or sys.platform == "win32")
            archive_path.replace(output_path)
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f"Windows packaging failed: {error}", file=sys.stderr)
        return 1

    print(f"Verified Windows archive: {output_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
