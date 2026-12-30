"""Compile and run the kernel callback ABI and shadow/watchpoint tests on a Clang host."""
import os
from pathlib import Path
import subprocess
import tempfile

tests = Path(__file__).resolve().parent
runtime = tests.parents[3] / "ntos" / "ksan"
cc = os.environ.get("CC", "clang")

with tempfile.TemporaryDirectory(prefix="libernt-ksan-") as work:
    def compile(*args):
        subprocess.run([cc, "-O1", "-I", str(runtime), *args], cwd=work, check=True)

    Path(work, "probe.c").write_text("""
int ProbeRead(const int *address) { return *address; }
void ProbeWrite(int *address, int value) { *address = value; }
void ProbeCopy(void *target, const void *source, __SIZE_TYPE__ size)
{ __builtin_memcpy(target, source, size); }
""")
    compile("-Xclang=-fsanitize=kernel-address,thread", "-mllvm=-asan-stack=0",
            "-mllvm=-asan-globals=0", "-mllvm=-asan-instrumentation-with-call-threshold=0",
            "-mllvm=-asan-memory-access-callback-prefix=__ksan_",
            "-mllvm=-asan-kernel-mem-intrinsic-prefix=1", "-mllvm=-tsan-instrument-func-entry-exit=0",
            "-c", "probe.c", "-o", "probe.o")
    compile("-fdeclspec", "-Wno-ignored-attributes", str(runtime / "callbacks.c"),
            str(runtime / "shadow.c"), str(tests / "host.c"), "probe.o", "-o", "test")
    subprocess.run([str(Path(work, "test"))], cwd=work, check=True)
