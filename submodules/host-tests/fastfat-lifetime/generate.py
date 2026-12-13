# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Extract the FastFAT create and close paths for the lifetime test
# COPYRIGHT:   Copyright 2026 LiberNT contributors
from pathlib import Path
import re
import sys


def definition(source, name):
    match = re.search(r"^(?:NTSTATUS|VOID|BOOLEAN)\n(?:NTAPI\n)?" + name +
                      r"\s*\([^;{}]*?\)\s*(?:/\*.*?\*/\s*)?\{.*?^\}\n", source, re.M | re.S)
    if not match:
        raise ValueError(f"missing definition of {name}")
    return match.group()


def generate(driver):
    def read(name):
        return (driver / name).read_text()
    # Run the real create guard and unwind around a synchronous close callback.
    create = read("create.c").split("\nFatOpenExistingFcb (", 1)[1]
    acquire = create.split("FcbAcquired = TRUE;", 1)[1].split("_SEH2_TRY", 1)[0]
    release = create.split("        if (DecrementFcbOpenInProgressCount)", 1)[1]
    release = release.split("        DebugTrace(-1", 1)[0]
    close = read("close.c")
    match = re.search(r"if \((\(\(NodeType\(Fcb\) == FAT_NTC_FCB\)[^;{}]*?)\) \{\s*ParentDcb = Fcb->ParentDcb;", close, re.S)
    if not match:
        raise ValueError("missing close deletion condition")
    share_check = definition(read("create.c"), "FatCheckShareAccess")
    return (share_check + "\nstatic int close_can_delete(PFCB Fcb) { return " + match[1] + "; }\n"
            "static void open_with_callback(PFCB *FcbPtr, PFILE_OBJECT FileObject, void (*callback)(PFCB)) {\n"
            "    PFCB Fcb = *FcbPtr; int FcbAcquired = TRUE, DecrementFcbOpenInProgressCount = FALSE;\n"
            + acquire + "    callback(Fcb);\n    if (DecrementFcbOpenInProgressCount)"
            + release + "}\n")


if __name__ == "__main__":
    driver, output = sys.argv[1:]
    Path(output).write_text(generate(Path(driver)))
