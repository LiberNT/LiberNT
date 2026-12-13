# PROJECT:     LiberNT graphics host tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Keep RPIQ DriverEntry reachable after the V3D miniport imports its mailbox transport
# COPYRIGHT:   Copyright 2026 LiberNT contributors
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--binary", type=Path, required=True)
parser.add_argument("--provider", type=Path, required=True)
parser.add_argument("--rpiq", type=Path, required=True)
parser.add_argument("--readobj", required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
imports = subprocess.check_output(
    [args.readobj, "--coff-imports", str(args.binary)], text=True
)
names = {name.lower() for name in re.findall(r"^\s+Name: (.+)$", imports, re.MULTILINE)}
source = (args.root / "ntos/io/iomgr/drvinit.c").read_text()
loader = source[source.index("NTSTATUS\nIopLoadServiceModule("):source.index("NTSTATUS\nLdrProcessDriverModule(")]
loader = loader[loader.index("    Status = MmLoadSystemImage(&ImagePath,"):]

fixture = r"""
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
typedef void *PVOID;
typedef int32_t NTSTATUS;
#define STATUS_SUCCESS 0
#define STATUS_IMAGE_ALREADY_LOADED ((NTSTATUS)0xc000010e)
#define NT_SUCCESS(s) ((s) >= 0)
#define TAG_IO 0
#define TAG_IO_DRIVER_NAME 1
#define TRUE 1
static unsigned Entries, Released;
static int AlreadyLoaded = IMPORTED_RPIQ;
static NTSTATUS MmLoadSystemImage(void *name, void *path, void *prefix, unsigned flags,
                                  void **module, void **base) {
    (void)name;
    assert(!path && !prefix && !flags);
    if (AlreadyLoaded) return STATUS_IMAGE_ALREADY_LOADED;
    AlreadyLoaded = 1; *module = *base = (void *)1;
    return STATUS_SUCCESS;
}
static void ExFreePoolWithTag(void *buffer, unsigned tag) { (void)buffer; (void)tag; }
static NTSTATUS IopInitializeDriverModule(void *module, void *service, void **driver,
                                         NTSTATUS *entry_status, int barrier) {
    (void)service; assert(module && barrier);
    ++Entries; *driver = (void *)2; *entry_status = STATUS_SUCCESS;
    return STATUS_SUCCESS;
}
static void MmUnloadSystemImage(void *module) { (void)module; assert(0); }
static void IopReleasePnpUnloadBarrier(void *driver) { assert(driver == (void *)2); ++Released; }
static NTSTATUS LoadRpiq(void **DriverObject) {
    struct { void *Buffer; } ImagePath = {0}, ServiceName = {0};
    PVOID ModuleObject = NULL, ImageBase = NULL, ServiceHandle = NULL;
    NTSTATUS Status, EntryStatus;
""" + loader + r"""
int main(void) {
    void *driver = NULL;
    assert(LoadRpiq(&driver) == STATUS_SUCCESS);
    assert(driver && Entries == 1 && Released == 1);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "mailbox-load-test"
    subprocess.run(
        [args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
         f"-DIMPORTED_RPIQ={int('rpiq.sys' in names)}", "-x", "c", "-", "-o", str(exe)],
        input=fixture, text=True, check=True,
    )
    subprocess.run([str(exe)], check=True)
assert args.provider.is_file(), f"Imported mailbox library is missing: {args.provider}"
assert args.provider.name.lower() in names
provider = subprocess.check_output(
    [args.readobj, "--coff-exports", "--coff-imports", "--file-headers", str(args.provider)],
    text=True,
)
assert re.search(r"AddressOfEntryPoint: 0x0\b", provider), "Mailbox library has a driver entry point"
assert "Name: DllInitialize" in provider and "Name: DllUnload" in provider
assert not re.search(r"Import \{\s+Name: rpiq\.sys\b", provider, re.IGNORECASE)
rpiq = subprocess.check_output([args.readobj, "--coff-imports", str(args.rpiq)], text=True)
assert re.search(rf"Import \{{\s+Name: {re.escape(args.provider.name)}\b", rpiq, re.IGNORECASE)
print("V3D mailbox dependency: RPIQ DriverEntry remains reachable")
