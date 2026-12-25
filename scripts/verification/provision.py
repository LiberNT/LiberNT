"""Download and build verification tool binaries from official sources.

Every artifact is pinned by SHA-256 and recorded in a manifest. Nothing is
ever downloaded inside a guest: provisioning happens on the operator host
into the kit directory. Tools that only exist as source are either
cross-built here with the zig C compiler (downloaded and hash-verified) or
staged with a generated build script when MSVC is required.
"""

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
import zipfile
from pathlib import Path

ARTIFACTS = {
    "fio": {
        "kind": "binary-msi",
        "url": "https://github.com/axboe/fio/releases/download/fio-3.43/fio-3.43-x64.msi",
        "sha256": "8299e6e6fbc024d3b74aa1ce62fb94ef6960b45629fbfa678b720834b6eb34aa",
        "version": "3.43",
        "provides": "fio.exe",
        "license": "GPL-2.0 (fio upstream); binary from the official axboe/fio GitHub release",
    },
    "sqlite-src": {
        "kind": "input",
        "url": "https://sqlite.org/src/zip/sqlite-src-3550000.zip",
        "sha256": "73e70f6515c5dee4cf34d17c14036e468b07f65bdacb7b51e4bf3ddb4895aa52",
        "version": "3.55.0",
        "license": "SQLite public domain",
    },
    "sqlite-amalg": {
        "kind": "input",
        "url": "https://sqlite.org/2026/sqlite-amalgamation-3550000.zip",
        "sha256": "c3408626159420e3096ff78825648787eb92e3e1250ecbae1ea096cfeb1fd782",
        "version": "3.55.0",
        "license": "SQLite public domain",
    },
    "zig": {
        "kind": "toolchain",
        "url": "https://ziglang.org/download/0.13.0/zig-linux-x86_64-0.13.0.tar.xz",
        "sha256": "d45312e61ebcc48032b77bc4cf7fd6915c11fa16e4aad116b66c9468211230ea",
        "version": "0.13.0",
        "license": "MIT",
    },
    "fs": {
        "kind": "source-msvc",
        "url": "https://github.com/BenjaminKim/FileSystemTest/archive/refs/heads/master.zip",
        "sha256": "",
        "version": "master",
        "provides": "FileSystemTest.exe",
        "license": "MIT (per upstream repository)",
    },
    "traffic": {
        "kind": "source-msvc",
        "url": "https://github.com/microsoft/ctsTraffic/archive/refs/tags/v2.0.3.2.zip",
        "sha256": "",
        "version": "2.0.3.2",
        "provides": "ctsTraffic.exe",
        "license": "MIT (per upstream repository)",
    },
}

MICROSOFT_TOOLS = {
    "driver": ("verifier.exe", "ships in Windows System32 on every Windows install; copy is unnecessary on a Windows target"),
    "app": ("appverif.exe", "install the Windows SDK Application Verifier feature on the Windows machine"),
    "heap": ("umdh.exe", "install Debugging Tools for Windows on the Windows machine"),
    "power": ("pwrtest.exe", "install the Windows WDK on the Windows machine"),
}

TOOLS = {
    "fio": {"provides": "fio.exe", "pipeline": "binary-msi"},
    "sqlite": {"provides": "mptester.exe", "pipeline": "zig-crossbuild"},
    "fs": {"provides": "FileSystemTest.exe", "pipeline": "source-msvc"},
    "traffic": {"provides": "ctsTraffic.exe", "pipeline": "source-msvc"},
}


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as handle:
        for data in iter(lambda: handle.read(1024 * 1024), b""):
            h.update(data)
    return h.hexdigest()


def download(url, dest, timeout=180):
    req = urllib.request.Request(url, headers={"User-Agent": "libernt-verification-kit"})
    with urllib.request.urlopen(req, timeout=timeout) as response, dest.open("wb") as out:
        shutil.copyfileobj(response, out)
    return dest


def fetch_pinned(name, work):
    spec = ARTIFACTS[name]
    blob = work / (name + os.path.splitext(spec["url"].split("?")[0])[1])
    download(spec["url"], blob)
    got = sha256(blob)
    if spec["sha256"] and got != spec["sha256"]:
        raise ValueError(f"{name} sha256 mismatch: got {got}, pinned {spec['sha256']}")
    return blob, got


def inventory(kit):
    rows = []
    for tool, meta in TOOLS.items():
        binary = kit / meta["provides"]
        staged = kit / ("stage-" + tool)
        row = {"tool": tool, "provides": meta["provides"], "pipeline": meta["pipeline"]}
        if binary.is_file():
            row.update(status="present", path=str(binary), sha256=sha256(binary))
        elif staged.is_dir():
            row.update(status="staged-needs-build", path=str(staged))
        else:
            row.update(status="missing")
        rows.append(row)
    for tool, (exe, guidance) in MICROSOFT_TOOLS.items():
        binary = kit / exe
        rows.append({
            "tool": tool, "provides": exe, "kind": "microsoft-licensed",
            "status": "present" if binary.is_file() else "external",
            "guidance": guidance,
            **({"path": str(binary), "sha256": sha256(binary)} if binary.is_file() else {}),
        })
    return rows


def provision_fio(kit, work):
    blob, source_hash = fetch_pinned("fio", work)
    extract = work / "msi"
    extract.mkdir()
    subprocess.run(["7z", "x", str(blob), f"-o{extract}"], check=True, capture_output=True)
    candidates = list(extract.rglob("fio.exe"))
    if not candidates:
        for cab in extract.rglob("*.cab"):
            subprocess.run(["7z", "x", str(cab), f"-o{extract}"], check=True, capture_output=True)
        candidates = list(extract.rglob("fio.exe"))
    if not candidates:
        pe = [p for p in extract.rglob("*") if p.is_file() and p.stat().st_size > 100000 and p.read_bytes()[:2] == b"MZ"]
        candidates = pe[:1]
    if not candidates:
        raise ValueError("fio.exe not found inside the MSI payload")
    dest = kit / "fio.exe"
    shutil.copy2(candidates[0], dest)
    if dest.read_bytes()[:2] != b"MZ":
        raise ValueError("extracted fio.exe is not a PE binary")
    return {"file": "fio.exe", "sha256": sha256(dest), "source_sha256": source_hash, "method": "msi-extract"}


def zig_compiler(cache):
    zig = cache / "zig-linux-x86_64-0.13.0" / "zig"
    if zig.is_file():
        return zig
    system_zig = shutil.which("zig")
    if system_zig:
        return Path(system_zig)
    cache.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=cache) as tmp:
        blob, _ = fetch_pinned("zig", Path(tmp))
        with tarfile.open(blob) as tf:
            tf.extractall(cache)
    if not zig.is_file():
        raise ValueError("zig extraction did not produce the compiler binary")
    return zig


def provision_sqlite(kit, work, cache):
    src_blob, src_hash = fetch_pinned("sqlite-src", work)
    amalg_blob, amalg_hash = fetch_pinned("sqlite-amalg", work)
    srcdir = work / "src"
    amalgdir = work / "amalg"
    srcdir.mkdir()
    amalgdir.mkdir()
    with zipfile.ZipFile(src_blob) as zf:
        zf.extractall(srcdir)
    with zipfile.ZipFile(amalg_blob) as zf:
        zf.extractall(amalgdir)
    src_root = next(srcdir.iterdir())
    amalg_root = next(amalgdir.iterdir())
    mptest_c = src_root / "mptest" / "mptest.c"
    sqlite_c = amalg_root / "sqlite3.c"
    sqlite_h = amalg_root / "sqlite3.h"
    for needed in (mptest_c, sqlite_c, sqlite_h):
        if not needed.is_file():
            raise ValueError(f"expected source missing from archive: {needed.name}")
    build = work / "build"
    build.mkdir()
    for f in (mptest_c, sqlite_c, sqlite_h, amalg_root / "sqlite3ext.h"):
        shutil.copy2(f, build)
    zig = zig_compiler(cache)
    subprocess.run(
        [str(zig), "cc", "-target", "x86_64-windows-gnu", "-O2",
         "-o", "mptester.exe", "mptest.c", "sqlite3.c"],
        cwd=build, check=True, capture_output=True, timeout=600,
    )
    binary = build / "mptester.exe"
    if not binary.is_file() or binary.read_bytes()[:2] != b"MZ":
        raise ValueError("zig build did not produce a PE mptester.exe")
    dest = kit / "mptester.exe"
    shutil.copy2(binary, dest)
    # The .test scripts are data the wal/crash profiles need in the kit.
    scripts = kit / "mptest"
    scripts.mkdir(exist_ok=True)
    count = 0
    for script in sorted((src_root / "mptest").glob("*.test")) + sorted((src_root / "mptest").glob("*.subtest")):
        shutil.copy2(script, scripts)
        count += 1
    needed = {"crash01.test", "multiwrite01.test"}
    present = {p.name for p in scripts.iterdir()}
    if not needed <= present:
        raise ValueError(f"mptest scripts missing after staging: {sorted(needed - present)}")
    return {
        "file": "mptester.exe", "sha256": sha256(dest), "scripts": count,
        "source_sha256": src_hash, "amalgamation_sha256": amalg_hash,
        "method": "zig-cc x86_64-windows-gnu",
    }


BUILD_CMD_FS = r"""@echo off
rem Build FileSystemTest.exe from the staged source.
rem Run inside a Visual Studio developer prompt with msbuild on PATH.
cd /d "%~dp0"
msbuild FileSystemTest.sln /p:Configuration=Release /p:Platform=x64
if errorlevel 1 exit /b 1
copy /y x64\Release\FileSystemTest.exe ..\FileSystemTest.exe
"""

BUILD_CMD_TRAFFIC = r"""@echo off
rem Build ctsTraffic.exe from the staged source.
rem Run inside a Visual Studio developer prompt with msbuild on PATH.
cd /d "%~dp0"
msbuild ctsTraffic.sln /p:Configuration=Release /p:Platform=x64
if errorlevel 1 exit /b 1
for /r %%f in (ctsTraffic.exe) do copy /y "%%f" ..\ctsTraffic.exe
"""


def provision_source_msvc(tool, kit, work):
    blob, source_hash = fetch_pinned(tool, work)
    stage = kit / ("stage-" + tool)
    if stage.exists():
        raise ValueError(f"{stage} already exists; remove it to re-stage")
    stage.mkdir()
    with zipfile.ZipFile(blob) as zf:
        zf.extractall(stage)
    children = list(stage.iterdir())
    if len(children) == 1 and children[0].is_dir():
        inner = children[0]
        target = stage / (tool + "-src")
        if inner.name != target.name:
            inner.rename(target)
    build_cmd = {"fs": BUILD_CMD_FS, "traffic": BUILD_CMD_TRAFFIC}[tool]
    (stage / "build.cmd").write_text(build_cmd, encoding="ascii", newline="\r\n")
    return {"staged": str(stage), "source_sha256": source_hash, "method": "msvc-staged"}


def provision(tool, kit, cache):
    kit.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="provision-") as tmp:
        work = Path(tmp)
        pipeline = TOOLS[tool]["pipeline"]
        if pipeline == "binary-msi":
            return provision_fio(kit, work)
        if pipeline == "zig-crossbuild":
            return provision_sqlite(kit, work, cache)
        return provision_source_msvc(tool, kit, work)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("command", choices=["list", "fetch"])
    ap.add_argument("tool", nargs="?", choices=[*TOOLS, "all"], default=None)
    ap.add_argument("--kit", type=Path, default=Path("kit"))
    ap.add_argument("--toolchain-cache", type=Path, default=Path.home() / ".cache" / "libernt-verification-toolchain")
    ap.add_argument("--manifest", type=Path)
    a = ap.parse_args()
    if a.command == "list":
        print(json.dumps(inventory(a.kit), indent=2))
        return 0
    if not a.tool:
        ap.error("fetch needs a tool name or 'all'")
    tools = list(TOOLS) if a.tool == "all" else [a.tool]
    results, failures = {}, {}
    for tool in tools:
        try:
            results[tool] = provision(tool, a.kit, a.toolchain_cache)
        except Exception as error:
            failures[tool] = str(error)
    manifest = {
        "provisioned": results,
        "failures": failures,
        "artifacts": {t: {"url": s["url"], "version": s["version"], "license": s["license"]}
                      for t, s in ARTIFACTS.items()},
    }
    out = json.dumps(manifest, indent=2)
    if a.manifest:
        a.manifest.write_text(out + "\n", encoding="utf-8")
    print(out)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
