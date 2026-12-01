#!/usr/bin/env python3
"""The mutation check of the WS-Discovery parser's length handling.

Two single-line mutations of a COPY of discovery_core.h must each make the host test fail
(the tree is never touched; the copy lives in a temporary directory):

  envelope-check  the rule that a datagram is whole or it is nothing (the Envelope must close
                  inside the buffer) is switched off: a ProbeMatches cut inside its second
                  ProbeMatch would then feed the first device
  relates-length  the length equality of the RelatesTo compare is switched off: a RelatesTo
                  that has our MessageID as a prefix would then pass as ours

Run it under the machine lock on a shared host (it compiles):  python3 mutation_check.py
"""
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ENGINE = HERE.parent
MUTATIONS = [
    ("envelope-check",
     'if (SmbcXmlFind(Buf, Len, "Envelope", 0, &Tag, &Start, &End))\n        return -1;',
     'if (0 && SmbcXmlFind(Buf, Len, "Envelope", 0, &Tag, &Start, &End))\n        return -1;'),
    ("relates-length",
     "if (SmbcXmlText(Buf, Start, End, RelatesTo, sizeof(RelatesTo)) != strlen(MessageId))",
     "if (0)"),
]


def main():
    out = pathlib.Path(tempfile.mkdtemp(prefix="smbc-wsd-mutation-"))
    cc = os.environ.get("CC", "gcc")
    test_src = (HERE / "wsd_host_test.c").read_text().replace('"../discovery.c"', '"discovery.c"')
    caught = 0
    for name, old, new in MUTATIONS:
        shutil.copy(ENGINE / "discovery.c", out / "discovery.c")
        shutil.copy(ENGINE / "discovery_core.h", out / "discovery_core.h")
        (out / "wsd_host_test.c").write_text(test_src)
        header = out / "discovery_core.h"
        src = header.read_text()
        if src.count(old) != 1:
            print("MUTATION %s: the site is not in the header exactly once (%d)" % (name, src.count(old)))
            return 2
        header.write_text(src.replace(old, new))
        compile_cmd = [cc, "-g", "-O1", "-fsanitize=address", "-Wall", "-Wextra",
                       "-DSMBC_DISCOVERY_HOST", "-I" + str(out), str(out / "wsd_host_test.c"), "-o", str(out / "test")]
        build = subprocess.run(compile_cmd, capture_output=True, text=True)
        if build.returncode != 0:
            print("MUTATION %s: the mutated copy does not compile:" % name)
            print(build.stderr[-2000:])
            return 2
        run = subprocess.run([str(out / "test")], capture_output=True, text=True)
        fails = [line for line in run.stderr.splitlines() if line.startswith("FAIL")]
        if run.returncode == 0:
            print("MUTATION %s: NOT CAUGHT (the host test still passes)" % name)
            continue
        print("MUTATION %s: caught by %d failing checks, first: %s" % (name, len(fails), fails[0] if fails else run.stderr[:200]))
        caught += 1
    print("%d of %d mutations caught" % (caught, len(MUTATIONS)))
    shutil.rmtree(out, ignore_errors=True)
    return 0 if caught == len(MUTATIONS) else 1


if __name__ == "__main__":
    sys.exit(main())
