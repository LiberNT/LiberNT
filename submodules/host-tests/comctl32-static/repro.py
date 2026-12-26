# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Compare the lifetime of private Static windows on Windows and two versions of Comctl32 v6
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def helpers(root):
    source = root / "dll/win32/comctl32"
    header = (source / "comctl32.h").read_text(encoding="utf-8")
    end = header.index("} COMCTL32_SysColor;") + len("} COMCTL32_SysColor;")
    colors = header[header.rindex("typedef struct", 0, end):end]
    parts = [colors, "static COMCTL32_SysColor comctl32_color;"]
    code = (source / "commctrl.c").read_text(encoding="utf-8")
    for signature in ("void * WINAPI Alloc(", "void * WINAPI ReAlloc(", "BOOL WINAPI Free(",
                      "VOID\nCOMCTL32_RefreshSysColors(", "void COMCTL32_OpenThemeForWindow(",
                      "void COMCTL32_CloseThemeForWindow(", "LRESULT COMCTL32_ThemeChanged(",
                      "HRGN set_control_clipping("):
        begin = code.index(signature)
        parts.append("static " + code[begin:code.index("\n}", begin) + 2])
    return "\n".join(parts)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, default=Path.cwd())
    parser.add_argument("--base", default="origin/master")
    parser.add_argument("--candidate", type=Path)
    parser.add_argument("--cc", default="cl")
    args = parser.parse_args()
    root = args.root.resolve()
    path = "dll/win32/comctl32_v6/static.c"
    test = Path(__file__).with_name("test.c").resolve()
    base = subprocess.check_output(["git", "rev-parse", "--verify", "--end-of-options",
                                    args.base + "^{commit}"], cwd=root, text=True).strip()
    original = subprocess.check_output(["git", "show", base + ":" + path], cwd=root, text=True, encoding="utf-8")
    candidate = (args.candidate or root / path).read_text(encoding="utf-8")
    with tempfile.TemporaryDirectory(prefix="comctl32-static-") as directory:
        work = Path(directory)
        env = dict(os.environ, TMP=directory, TEMP=directory, TMPDIR=directory)

        def run(*command):
            subprocess.run(command, cwd=work, env=env, check=True)

        compiler = [args.cc, "/nologo", "/O2", "/W3", "/MT", "/I."]
        (work / "helpers.inc").write_text(helpers(root), encoding="utf-8")
        for variant, source in [("Before", original), ("After", candidate)]:
            begin = source.index("static void STATIC_PaintOwnerDrawfn(")
            end = source.index("void STATIC_Register(void)", begin)
            (work / "static.inc").write_text(source[begin:end], encoding="utf-8")
            run(*compiler, "/c", "/DPROVIDER=" + variant, test, "/Fo" + variant + ".obj")
        run(*compiler, "/WX", test, "Before.obj", "After.obj", "user32.lib", "gdi32.lib",
            "comctl32.lib", "uxtheme.lib", "/Fecheck.exe")
        run(work / "check.exe")


if __name__ == "__main__":
    main()
