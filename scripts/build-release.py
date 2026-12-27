#!/usr/bin/env python3
"""Build verified Linux and Windows standalone release archives for LitRealm."""

from __future__ import annotations

import argparse
import gzip
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path

RUNTIME_ICON_SIZES = (16, 32, 48, 64, 128, 256)
LINUX_PRESET = "linux-release"
WIN64_PRESET = "win64-release"
LINUX_BUILD_DIR = "cmake-build-linux-release"
WIN64_BUILD_DIR = "cmake-build-win64-release"
OUTPUT_ROOT_NAME = "cmake-build-releases"
PKGBUILD_TEMPLATE_REL = Path("packaging") / "arch" / "litrealm-bin" / "PKGBUILD.in"

VERSION_RE = re.compile(
    r"project\s*\(\s*LitRealm\b[^)]*\bVERSION\s+([0-9]+(?:\.[0-9]+)*)",
    re.DOTALL,
)
PLACEHOLDER_RE = re.compile(r"@LITREALM_[A-Z0-9_]+@")


class ReleaseError(RuntimeError):
    """Expected release check or build failure."""


def run_cmd(
    cmd: list[str],
    *,
    cwd: Path,
    capture: bool = False,
) -> subprocess.CompletedProcess[str]:
    result = subprocess.run(
        cmd,
        cwd=cwd,
        text=True,
        capture_output=capture,
        check=False,
    )
    if result.returncode != 0:
        details = ""
        if capture:
            stderr = (result.stderr or "").strip()
            stdout = (result.stdout or "").strip()
            details = f": {stderr or stdout}" if (stderr or stdout) else ""
        raise ReleaseError(f"command failed (exit {result.returncode}): {' '.join(cmd)}{details}")
    return result


def parse_cmake_version(cmake_lists: Path) -> str:
    if not cmake_lists.is_file():
        raise ReleaseError(f"missing {cmake_lists}")
    match = VERSION_RE.search(cmake_lists.read_text(encoding="utf-8"))
    if not match:
        raise ReleaseError(f"failed to parse LitRealm VERSION from {cmake_lists}")
    return match.group(1)


def check_git_clean(repo_root: Path) -> None:
    status = run_cmd(
        ["git", "status", "--porcelain", "--untracked-files=normal", "--ignore-submodules=none"],
        cwd=repo_root,
        capture=True,
    ).stdout.rstrip("\r\n")
    if status:
        lines = status.splitlines()
        preview = "\n".join(f"  {line}" for line in lines[:10])
        more = f"\n  ... and {len(lines) - 10} more" if len(lines) > 10 else ""
        raise ReleaseError(
            "working tree has uncommitted or untracked changes; commit or clean them first:\n"
            f"{preview}{more}"
        )


def check_head_tag(repo_root: Path) -> tuple[str, list[str]]:
    short_hash = run_cmd(
        ["git", "rev-parse", "--short", "HEAD"],
        cwd=repo_root,
        capture=True,
    ).stdout.strip()

    tags_raw = run_cmd(
        ["git", "tag", "--points-at", "HEAD"],
        cwd=repo_root,
        capture=True,
    ).stdout
    tags = [line.strip() for line in tags_raw.splitlines() if line.strip()]
    if not tags:
        raise ReleaseError(
            f"no git tag points at HEAD ({short_hash}); tag the release commit before running this script"
        )
    return short_hash, tags


def check_tools(skip_tests: bool) -> str:
    # Mirror CMakePresets.json and cmake/toolchain-mingw64.cmake tool lookup.
    requirements: list[tuple[str, ...]] = [
        ("git",),
        ("cmake",),
        ("ninja",),
        ("msgfmt",),
        ("7z",),
        ("x86_64-w64-mingw32-gcc-posix", "x86_64-w64-mingw32-gcc"),
        ("x86_64-w64-mingw32-g++-posix", "x86_64-w64-mingw32-g++"),
        ("x86_64-w64-mingw32-windres",),
    ]
    if not skip_tests:
        requirements.extend([("ctest",), ("wine", "wine64")])

    seven_zip: str | None = None
    missing: list[str] = []
    for candidates in requirements:
        resolved = next((path for name in candidates if (path := shutil.which(name)) is not None), None)
        if resolved is None:
            missing.append(" or ".join(candidates))
        elif candidates == ("7z",):
            seven_zip = resolved

    if missing or seven_zip is None:
        raise ReleaseError(f"missing required tool(s) in PATH: {', '.join(missing)}")
    return seven_zip


def expected_languages(repo_root: Path) -> list[str]:
    i18n_root = repo_root / "assets" / "i18n"
    langs = sorted(
        po.parent.parent.name
        for po in i18n_root.glob("*/LC_MESSAGES/litrealm.po")
        if po.is_file()
    )
    if not langs:
        raise ReleaseError(f"no translation catalogs found under {i18n_root}")
    return langs


def configure_and_build(
    repo_root: Path,
    preset: str,
    build_dir: Path,
    *,
    clean: bool,
    jobs: int,
) -> None:
    if clean and build_dir.exists():
        print(f"==> Removing {build_dir.relative_to(repo_root)} for clean build")
        shutil.rmtree(build_dir)

    print(f"==> Configuring {preset}")
    run_cmd(["cmake", "--preset", preset], cwd=repo_root)

    print(f"==> Building {preset} (-j {jobs})")
    run_cmd(["cmake", "--build", "--preset", preset, "--parallel", str(jobs)], cwd=repo_root)


def run_tests(repo_root: Path, preset: str) -> None:
    print(f"==> Running ctest for {preset}")
    run_cmd(["ctest", "--preset", preset, "--output-on-failure"], cwd=repo_root)


def verify_version_header(version_h: Path, expected_version: str, expected_hash: str) -> None:
    if not version_h.is_file():
        raise ReleaseError(f"missing generated version header: {version_h}")
    text = version_h.read_text(encoding="utf-8")

    expected_defines = {
        "LITREALM_VERSION": f'"{expected_version}"',
        "LITREALM_GIT_HASH": f'"{expected_hash}"',
        "LITREALM_GIT_DIRTY": "0",
        "LITREALM_GIT_REVISION": f'"{expected_hash}"',
    }
    for macro, value in expected_defines.items():
        if not re.search(rf"^#define\s+{macro}\s+{re.escape(value)}$", text, re.MULTILINE):
            raise ReleaseError(f"{version_h} does not define {macro} as {value}")

    time_match = re.search(r'^#define\s+LITREALM_BUILD_TIME\s+"([^"]*)"$', text, re.MULTILINE)
    if not time_match or not time_match.group(1):
        raise ReleaseError(f"{version_h} has an empty LITREALM_BUILD_TIME in Release build")


def verify_no_local_paths(binary: Path, repo_root: Path) -> None:
    if not binary.is_file():
        raise ReleaseError(f"missing release binary: {binary}")
    data = binary.read_bytes()
    path_str = str(repo_root)
    for encoding in ("utf-8", "utf-16-le"):
        count = data.count(path_str.encode(encoding))
        if count > 0:
            raise ReleaseError(
                f"{binary.name} embeds local repository path '{path_str}' ({encoding}) {count} time(s); "
                "check -ffile-prefix-map flags in CMakeLists.txt"
            )


def verify_compiled_translations(build_dir: Path, languages: list[str]) -> list[tuple[str, Path]]:
    compiled: list[tuple[str, Path]] = []
    missing: list[str] = []
    for lang in languages:
        mo_path = build_dir / "assets" / "i18n" / lang / "LC_MESSAGES" / "litrealm.mo"
        if not mo_path.is_file() or mo_path.stat().st_size == 0:
            missing.append(lang)
        else:
            compiled.append((lang, mo_path))
    if missing:
        raise ReleaseError(
            f"missing compiled .mo catalog(s) in {build_dir}: {', '.join(missing)}"
        )
    return compiled


def copy_file(src: Path, dst: Path, mode: int) -> None:
    if not src.is_file():
        raise ReleaseError(f"missing required release file: {src}")
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src, dst)
    os.chmod(dst, mode)


def stage_common_files(
    repo_root: Path,
    build_dir: Path,
    bundle_dir: Path,
    languages: list[str],
) -> None:
    copy_file(repo_root / "README.md", bundle_dir / "README.md", 0o644)
    copy_file(repo_root / "LICENSE.md", bundle_dir / "LICENSE.md", 0o644)
    for size in RUNTIME_ICON_SIZES:
        icon_name = f"LitRealm_{size}x{size}.png"
        copy_file(repo_root / "assets" / icon_name, bundle_dir / "assets" / icon_name, 0o644)
    for lang, mo_src in verify_compiled_translations(build_dir, languages):
        mo_dst = bundle_dir / "assets" / "i18n" / lang / "LC_MESSAGES" / "litrealm.mo"
        copy_file(mo_src, mo_dst, 0o644)


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as fh:
        while chunk := fh.read(1024 * 1024):
            digest.update(chunk)
    return digest.hexdigest()


def hash_bundle_files(root_dir: Path) -> dict[str, str]:
    return {
        path.relative_to(root_dir).as_posix(): sha256_file(path)
        for path in sorted(root_dir.rglob("*"))
        if path.is_file()
    }


def stage_linux_bundle(
    repo_root: Path,
    build_dir: Path,
    stage_root: Path,
    version: str,
    languages: list[str],
) -> tuple[Path, dict[str, str]]:
    bundle_dir = stage_root / f"LitRealm-{version}-linux-x86_64"
    copy_file(build_dir / "LitRealm", bundle_dir / "LitRealm", 0o755)
    copy_file(repo_root / "assets" / "LitRealm.desktop", bundle_dir / "assets" / "LitRealm.desktop", 0o644)
    stage_common_files(repo_root, build_dir, bundle_dir, languages)
    return bundle_dir, hash_bundle_files(bundle_dir)


def stage_windows_bundle(
    repo_root: Path,
    build_dir: Path,
    stage_root: Path,
    version: str,
    languages: list[str],
) -> tuple[Path, dict[str, str]]:
    bundle_dir = stage_root / f"LitRealm-{version}-windows-x86_64"
    copy_file(build_dir / "LitRealm.exe", bundle_dir / "LitRealm.exe", 0o755)
    copy_file(repo_root / "assets" / "LitRealm.ico", bundle_dir / "assets" / "LitRealm.ico", 0o644)
    stage_common_files(repo_root, build_dir, bundle_dir, languages)
    return bundle_dir, hash_bundle_files(bundle_dir)


def create_tar_gz(bundle_dir: Path, archive_path: Path) -> None:
    root_name = bundle_dir.name
    entries = [bundle_dir, *sorted(bundle_dir.rglob("*"))]

    def normalize(info: tarfile.TarInfo) -> tarfile.TarInfo:
        info.uid = 0
        info.gid = 0
        info.uname = "root"
        info.gname = "root"
        if info.isdir():
            info.mode = 0o755
        elif info.name == f"{root_name}/LitRealm":
            info.mode = 0o755
        else:
            info.mode = 0o644
        return info

    with tarfile.open(archive_path, mode="w:gz", compresslevel=9) as tf:
        for path in entries:
            arcname = path.relative_to(bundle_dir.parent).as_posix()
            tf.add(path, arcname=arcname, recursive=False, filter=normalize)


def create_7z(bundle_dir: Path, archive_path: Path, seven_zip: str) -> None:
    run_cmd(
        [seven_zip, "a", "-t7z", "-mx=9", str(archive_path), bundle_dir.name],
        cwd=bundle_dir.parent,
        capture=True,
    )


def verify_tar_gz(archive_path: Path, root_name: str, expected_hashes: dict[str, str]) -> None:
    found_hashes: dict[str, str] = {}
    binary_mode: int | None = None
    prefix = f"{root_name}/"

    with gzip.open(archive_path, mode="rb") as gz:
        with tarfile.open(fileobj=gz, mode="r|") as tf:
            for member in tf:
                if not member.isfile():
                    continue
                if not member.name.startswith(prefix):
                    raise ReleaseError(
                        f"unexpected path outside '{prefix}' in {archive_path.name}: {member.name}"
                    )
                rel = member.name[len(prefix):]
                if rel == "LitRealm":
                    binary_mode = member.mode & 0o777
                extracted = tf.extractfile(member)
                assert extracted is not None
                digest = hashlib.sha256()
                while chunk := extracted.read(1024 * 1024):
                    digest.update(chunk)
                found_hashes[rel] = digest.hexdigest()
        # Drain remaining padding to EOF so gzip verifies the trailing CRC-32 and ISIZE.
        while gz.read(1024 * 1024):
            pass

    if found_hashes != expected_hashes:
        raise ReleaseError(f"contents mismatch inside {archive_path.name}")
    if binary_mode != 0o755:
        raise ReleaseError(f"expected mode 0755 for LitRealm in {archive_path.name}, got {oct(binary_mode or 0)}")


def verify_7z(
    archive_path: Path,
    seven_zip: str,
    root_name: str,
    expected_hashes: dict[str, str],
    verify_dir: Path,
) -> None:
    run_cmd([seven_zip, "t", str(archive_path)], cwd=archive_path.parent, capture=True)
    run_cmd(
        [seven_zip, "x", "-y", f"-o{verify_dir}", str(archive_path)],
        cwd=archive_path.parent,
        capture=True,
    )
    unpacked_root = verify_dir / root_name
    if not unpacked_root.is_dir():
        raise ReleaseError(f"missing root directory '{root_name}' after extracting {archive_path.name}")
    if hash_bundle_files(unpacked_root) != expected_hashes:
        raise ReleaseError(f"contents mismatch inside {archive_path.name}")


def render_arch_pkgbuild(repo_root: Path, version: str, linux_sha256: str, output_path: Path) -> None:
    template_path = repo_root / PKGBUILD_TEMPLATE_REL
    if not template_path.is_file():
        raise ReleaseError(f"missing Arch PKGBUILD template: {template_path}")

    template = template_path.read_text(encoding="utf-8")
    for token in ("@LITREALM_VERSION@", "@LITREALM_LINUX_SHA256@"):
        if token not in template:
            raise ReleaseError(f"{template_path} is missing required placeholder {token}")

    rendered = (
        template.replace("@LITREALM_VERSION@", version)
        .replace("@LITREALM_LINUX_SHA256@", linux_sha256)
    )
    if match := PLACEHOLDER_RE.search(rendered):
        raise ReleaseError(f"unresolved placeholder {match.group(0)} in rendered PKGBUILD")

    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(rendered, encoding="utf-8")
    os.chmod(output_path, 0o644)

    if bash := shutil.which("bash"):
        run_cmd([bash, "-n", str(output_path)], cwd=output_path.parent, capture=True)


def package_releases(
    repo_root: Path,
    version: str,
    languages: list[str],
    seven_zip: str,
    *,
    linux_build_dir: Path,
    win64_build_dir: Path,
    output_root: Path,
) -> tuple[Path, list[tuple[Path, str]]]:
    version_dir = output_root / version
    version_dir.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix=f".staging-{version}-", dir=output_root) as tmp:
        tmp_path = Path(tmp)
        stage_dir = tmp_path / "stage"
        verify_dir = tmp_path / "verify"
        stage_dir.mkdir()
        verify_dir.mkdir()

        print("==> Staging standalone bundles")
        linux_bundle, linux_hashes = stage_linux_bundle(repo_root, linux_build_dir, stage_dir, version, languages)
        win64_bundle, win64_hashes = stage_windows_bundle(repo_root, win64_build_dir, stage_dir, version, languages)

        linux_archive_tmp = tmp_path / f"{linux_bundle.name}.tar.gz"
        win64_archive_tmp = tmp_path / f"{win64_bundle.name}.7z"

        print(f"==> Creating {linux_archive_tmp.name}")
        create_tar_gz(linux_bundle, linux_archive_tmp)

        print(f"==> Creating {win64_archive_tmp.name}")
        create_7z(win64_bundle, win64_archive_tmp, seven_zip)

        print("==> Verifying archive integrity and contents")
        verify_tar_gz(linux_archive_tmp, linux_bundle.name, linux_hashes)
        verify_7z(win64_archive_tmp, seven_zip, win64_bundle.name, win64_hashes, verify_dir)

        linux_sha256 = sha256_file(linux_archive_tmp)
        win64_sha256 = sha256_file(win64_archive_tmp)

        print("==> Generating Arch Linux PKGBUILD")
        pkgbuild_tmp = tmp_path / "PKGBUILD"
        render_arch_pkgbuild(repo_root, version, linux_sha256, pkgbuild_tmp)

        sums_tmp = tmp_path / "SHA256SUMS.txt"
        sums_tmp.write_text(
            f"{linux_sha256}  {linux_archive_tmp.name}\n{win64_sha256}  {win64_archive_tmp.name}\n",
            encoding="utf-8",
        )
        os.chmod(sums_tmp, 0o644)

        linux_archive = version_dir / linux_archive_tmp.name
        win64_archive = version_dir / win64_archive_tmp.name
        sums_path = version_dir / "SHA256SUMS.txt"
        pkgbuild_path = version_dir / "PKGBUILD"
        existing = [p.name for p in (linux_archive, win64_archive, sums_path, pkgbuild_path) if p.exists()]
        if existing:
            print(f"note: overwriting existing artifact(s) in {version_dir.relative_to(repo_root)}: {', '.join(existing)}")

        shutil.move(str(linux_archive_tmp), str(linux_archive))
        shutil.move(str(win64_archive_tmp), str(win64_archive))
        shutil.move(str(sums_tmp), str(sums_path))
        shutil.move(str(pkgbuild_tmp), str(pkgbuild_path))

    checksums: list[tuple[Path, str]] = [(linux_archive, linux_sha256), (win64_archive, win64_sha256)]
    return version_dir, checksums


def positive_int(value: str) -> int:
    try:
        parsed = int(value)
    except ValueError as exc:
        raise argparse.ArgumentTypeError(f"invalid integer value: {value!r}") from exc
    if parsed < 1:
        raise argparse.ArgumentTypeError("must be at least 1")
    return parsed


def parse_args(argv: list[str] | None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Verify clean tagged HEAD, build Linux and Windows Release binaries, and package GitHub release archives.",
    )
    parser.add_argument(
        "--clean",
        action="store_true",
        help="Remove cmake-build-linux-release and cmake-build-win64-release before configuring.",
    )
    parser.add_argument(
        "--skip-tests",
        action="store_true",
        help="Skip running ctest for Linux and Windows builds.",
    )
    parser.add_argument(
        "-j",
        "--jobs",
        type=positive_int,
        default=os.cpu_count() or 1,
        help="Parallel build jobs for cmake --build (default: CPU count).",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)

    repo_root = Path(__file__).resolve().parent.parent
    seven_zip = check_tools(skip_tests=args.skip_tests)
    check_git_clean(repo_root)
    short_hash, tags = check_head_tag(repo_root)
    version = parse_cmake_version(repo_root / "CMakeLists.txt")
    languages = expected_languages(repo_root)
    if not (repo_root / PKGBUILD_TEMPLATE_REL).is_file():
        raise ReleaseError(f"missing Arch PKGBUILD template: {repo_root / PKGBUILD_TEMPLATE_REL}")

    print(f"Release version : {version}")
    print(f"HEAD commit     : {short_hash}")
    print(f"HEAD tag(s)     : {', '.join(tags)}")
    print(f"UI translations : {len(languages)} catalog(s)")

    linux_build_dir = repo_root / LINUX_BUILD_DIR
    win64_build_dir = repo_root / WIN64_BUILD_DIR

    configure_and_build(repo_root, LINUX_PRESET, linux_build_dir, clean=args.clean, jobs=args.jobs)
    verify_version_header(repo_root / "src" / "version.h", version, short_hash)
    verify_no_local_paths(linux_build_dir / "LitRealm", repo_root)
    if not args.skip_tests:
        run_tests(repo_root, LINUX_PRESET)

    configure_and_build(repo_root, WIN64_PRESET, win64_build_dir, clean=args.clean, jobs=args.jobs)
    verify_version_header(repo_root / "src" / "version.h", version, short_hash)
    verify_no_local_paths(win64_build_dir / "LitRealm.exe", repo_root)
    if not args.skip_tests:
        run_tests(repo_root, WIN64_PRESET)

    output_dir, checksums = package_releases(
        repo_root,
        version,
        languages,
        seven_zip,
        linux_build_dir=linux_build_dir,
        win64_build_dir=win64_build_dir,
        output_root=repo_root / OUTPUT_ROOT_NAME,
    )

    print("\nRelease archives ready:")
    print(f"  Output directory: {output_dir.relative_to(repo_root)}")
    for archive, digest in checksums:
        size_mib = archive.stat().st_size / (1024 * 1024)
        print(f"  {archive.name} ({archive.stat().st_size} bytes, {size_mib:.2f} MiB)")
        print(f"    SHA-256: {digest}")
    print(f"  SHA256SUMS.txt: {(output_dir / 'SHA256SUMS.txt').relative_to(repo_root)}")
    print(f"  PKGBUILD      : {(output_dir / 'PKGBUILD').relative_to(repo_root)}")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except ReleaseError as exc:
        print(f"error: {exc}", file=sys.stderr)
        sys.exit(1)
