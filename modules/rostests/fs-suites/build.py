"""Build a standalone amd64 guest directory on Linux or Windows."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parent
MANIFEST = json.loads((ROOT / "manifest.json").read_text())


def run(*args):
    return subprocess.check_output(args, text=True).strip()


def acquire(cache):
    cache.mkdir(parents=True, exist_ok=True)
    for name, (url, digest) in MANIFEST["downloads"].items():
        path = cache / name
        if not path.exists():
            print("Downloading", url)
            download = path.with_suffix(".part")
            urllib.request.urlretrieve(url, download)
            if hashlib.sha256(download.read_bytes()).hexdigest() != digest:
                raise ValueError(f"Checksum mismatch for {url}")
            download.replace(path)
        if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
            raise ValueError(f"Checksum mismatch for {path}")
    for name, (url, commit) in MANIFEST["sources"].items():
        path = cache / name
        if not path.exists():
            with tempfile.TemporaryDirectory(dir=cache) as tmp:
                repo = Path(tmp) / name
                run("git", "init", "-q", repo)
                run("git", "-C", repo, "fetch", "--depth=1", url, commit)
                run("git", "-C", repo, "checkout", "-q", "--detach", commit)
                repo.rename(path)
        if (run("git", "-C", path, "rev-parse", "HEAD") != commit or
                run("git", "-C", path, "status", "--porcelain", "--ignored")):
            raise ValueError(f"Expected clean {path} at {commit}")


def compile_tools(cache, tmp, out, cc):
    fsx = cache / "secfs/fstools/src/fsx"
    source = (fsx / "fsx.c").read_text(encoding="utf-8")
    source = source.replace("getopt_long", "fsx_getopt_long").replace("_crt_signal_t", "__p_sig_fn_t")
    source = "".join(line.replace("defined(_WIN64)", "defined(_WIN32)")
                     if "defined(__linux__)" in line else line for line in source.splitlines(True))
    (tmp / "fsx.c").write_text(source, encoding="utf-8")
    (tmp / "random.h").write_text("long random(void);\n")
    run(cc, "-std=gnu11", "-include", "stddef.h", "-include", tmp / "random.h",
        "-I", fsx, "-O2", tmp / "fsx.c", *sorted((fsx / "win").glob("*.c")),
        ROOT / "errors.c", "-lntdll", "-o", out / "fsx.exe")
    win = cache / "winfstest/winfstest"
    code = (win / "winfstest.c").read_text(encoding="utf-8").replace("L#", "L###")
    (tmp / "w.c").write_text(code + "\nint _dowildcard = 0;\n", encoding="utf-8")
    lines = (win / "winerror.i").read_text().splitlines()
    with (tmp / "winerror.i").open("w") as header:
        for line in lines:
            if line.startswith("ERR(") and line.endswith("),"):
                print(f"#ifdef {line[4:-2]}\n{line}\n#endif", file=header)
            else:
                print(line, file=header)
    run(cc, "-O2", "-municode", "-DUNICODE", "-Dwcstoull=_wcstoui64",
        tmp / "w.c", "-ladvapi32", "-o", out / "winfstest.exe")


def stage(cache, out, seven):
    for archive, license_name in [("python.zip", "Python"), ("tests.zip", "WinFsp")]:
        with zipfile.ZipFile(cache / archive) as package:
            for entry in package.namelist():
                if entry.lower() == "license.txt":
                    (out / f"{license_name}-LICENSE.txt").write_bytes(package.read(entry))
                elif not entry.endswith(("-a64.exe", "-x86.exe")):
                    package.extract(entry, out)
    with (out / "winfsp-x64.dll").open("wb") as dll:
        subprocess.run([seven, "e", "-so", cache / "fsp.msi", "FILE.winfsp_x64.dll.x64"],
                       stdout=dll, check=True)
        if not dll.tell():
            raise ValueError("Missing WinFsp DLL in MSI")
    tests = cache / "winfstest/TestSuite"
    for name in ["t", "t-streams"]:
        shutil.copytree(tests / name, out / name)
    for script in tests.glob("*.py"):
        shutil.copyfile(script, out / script.name)
    for name in ["runner.py", "replace.py", "compare.py", "manifest.json", "README.md"]:
        shutil.copyfile(ROOT / name, out / name)
    (out / "run.cmd").write_bytes((ROOT / "run.cmd").read_text().replace("\n", "\r\n").encode())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=ROOT / ".cache")
    parser.add_argument("--dist", type=Path, default=ROOT / "dist")
    parser.add_argument("--zip", action="store_true")
    args = parser.parse_args()
    os.environ["CCACHE_DISABLE"] = "1"
    os.environ.setdefault("TMPDIR", str(ROOT))
    seven = shutil.which("7z") or shutil.which("7zz")
    cc = os.getenv("CC", "gcc" if os.name == "nt" else "x86_64-w64-mingw32-gcc")
    for program in ["git", cc, seven or "7z"]:
        if not shutil.which(program):
            raise ValueError(f"Install {program} and add it to PATH")
    if not run(cc, "-dumpmachine").startswith("x86_64-w64-mingw32"):
        raise ValueError("Set CC to an amd64 MinGW-w64 GCC executable")
    target = args.dist / "fs-suites"
    if target.exists():
        raise ValueError(f"Move the previous output {target} before rebuilding")
    acquire(args.cache)
    args.dist.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.dist) as temp:
        tmp = Path(temp)
        out = tmp / target.name
        out.mkdir()
        compile_tools(args.cache, tmp, out, cc)
        stage(args.cache, out, seven)
        hashes = {p.relative_to(out).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
                  for p in sorted(out.rglob("*")) if p.is_file()}
        (out / "hashes.json").write_text(json.dumps(hashes, indent=2))
        out.rename(target)
    if args.zip:
        shutil.make_archive(str(target), "zip", args.dist, target.name)
    print("Ready:", target.resolve())


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error))
