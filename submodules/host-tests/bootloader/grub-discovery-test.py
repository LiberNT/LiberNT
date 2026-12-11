#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise UEFI GRUB discovery and chainloading on the discovered ESP
# COPYRIGHT:   Copyright 2026 ZorroDJ <ugo@mydsl.it>
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', default='cc')
args = parser.parse_args()
root = pathlib.Path(args.root)
source = (root / 'bootloader/bootmgr/main.c').read_text()
start = source.index('#define BM_GRUB_PATHS')
end = source.index('\nstatic\nBOOLEAN\nBmEndVolumePass', start)
discovery = source[start:end]
app = (root / 'bootloader/bootmgr/app.c').read_text()
firmware_branch = re.search(r'(?ms)^    if \(Entry->FirmwareDevice\).*?^    \}', app).group()
fixture = r'''
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <wchar.h>
typedef void *PVOID;
typedef const wchar_t *PCWSTR;
typedef unsigned short USHORT;
typedef unsigned ULONG;
typedef int BOOLEAN;
typedef enum { BmFoundLiberNT, BmFoundWindows, BmFoundLinux, BmFoundRemovable } BM_FOUND_SYSTEM;
#define _In_
#define TRUE 1
#define FALSE 0
#define RTL_NUMBER_OF(a) (sizeof(a)/sizeof((a)[0]))
#define IMAGE_FILE_MACHINE_I386 0x14c
#define IMAGE_FILE_MACHINE_AMD64 0x8664
#define IMAGE_FILE_MACHINE_THUMB 0x1c2
#define IMAGE_FILE_MACHINE_ARM64 0xaa64
#define IMAGE_FILE_MACHINE_RISCV64 0x5064
static BOOLEAN FwUefiFirmware = TRUE, AlreadyListed;
static USHORT FwApplicationMachine = IMAGE_FILE_MACHINE_AMD64;
static PVOID BmPassVolumes[8], BmKnownVolumes[8];
static ULONG BmPassCount, BmKnownCount;
static PCWSTR Files[8];
static unsigned FileCount, LinuxCount, WindowsCount, Starts;
static PVOID LinuxDevice;
static PCWSTR LinuxPath;
static BOOLEAN FwFileExists(PVOID d, PCWSTR path) {
    for (unsigned i = 0; i < FileCount; ++i)
        if (d == (PVOID)1 && !wcscmp(Files[i], path)) return TRUE;
    return FALSE;
}
static BOOLEAN BmVolumeIn(PVOID d, PVOID *v, ULONG n) { return FALSE; }
static BOOLEAN BmVolumeListed(PVOID d) { return AlreadyListed; }
static BOOLEAN FwIsUsbVolume(PVOID d) { return FALSE; }
static BOOLEAN FwIsBootVolume(PVOID d) { return TRUE; }
static PCWSTR FwGetSystemManagerPath(BOOLEAN w) {
    return w ? L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi" : L"\\EFI\\LiberNT\\Boot\\bootmgfw.efi";
}
static BOOLEAN FwIsLiberNTManager(PVOID d, PCWSTR p) { return !wcscmp(p, FwGetSystemManagerPath(FALSE)); }
static PCWSTR FwGetRemovableMediaPath(void) { return L"\\EFI\\BOOT\\BOOTX64.EFI"; }
static BOOLEAN BmAddFoundEntry(PVOID d, BOOLEAN u, BM_FOUND_SYSTEM s, PCWSTR p) {
    if (s == BmFoundLinux) { ++LinuxCount; LinuxDevice = d; LinuxPath = p; }
    if (s == BmFoundWindows) ++WindowsCount;
    return TRUE;
}
static BOOLEAN FwStartFirmwareApplication(PVOID d, PCWSTR p, PCWSTR o) {
    assert(d == LinuxDevice && !wcscmp(p, LinuxPath) && o == NULL);
    ++Starts;
    return TRUE;
}
#define FwPrint(...) ((void)0)
typedef struct { PVOID FirmwareDevice; PCWSTR FirmwarePath, FirmwareOptions; } ENTRY;
static BOOLEAN StartLinux(ENTRY *Entry) {
    BOOLEAN Started = FALSE;
FIRMWARE_BRANCH
    assert(0);
    return FALSE;
}
'''.replace('FIRMWARE_BRANCH', firmware_branch)
harness = r'''
int main(void) {
    assert(BmGetLinuxManagerPath((PVOID)1) == NULL);
    Files[0] = L"\\EFI\\BOOT\\BOOTX64.EFI";
    FileCount = 1;
    assert(BmGetLinuxManagerPath((PVOID)1) == NULL);
    Files[0] = L"\\EFI\\ubuntu\\shimx64.efi";
    assert(BmGetLinuxManagerPath((PVOID)1) == NULL);
    Files[1] = L"\\EFI\\ubuntu\\grubx64.efi";
    FileCount = 2;
    assert(!wcscmp(BmGetLinuxManagerPath((PVOID)1), Files[0]));
    assert(BmGetLinuxManagerPath((PVOID)2) == NULL);
    FwUefiFirmware = FALSE;
    assert(BmGetLinuxManagerPath((PVOID)1) == NULL);
    FwUefiFirmware = TRUE;
    FwApplicationMachine = IMAGE_FILE_MACHINE_ARM64;
    assert(BmGetLinuxManagerPath((PVOID)1) == NULL);
    FwApplicationMachine = IMAGE_FILE_MACHINE_AMD64;
    Files[2] = FwGetSystemManagerPath(TRUE);
    FileCount = 3;
    assert(BmExamineVolume((PVOID)1));
    assert(LinuxCount == 1 && WindowsCount == 1);
    ENTRY entry = { LinuxDevice, LinuxPath, NULL };
    assert(StartLinux(&entry) && Starts == 1);
    AlreadyListed = TRUE;
    assert(!BmExamineVolume((PVOID)1) && LinuxCount == 1);
    Files[0] = Files[1];
    FileCount = 1;
    assert(!wcscmp(BmGetLinuxManagerPath((PVOID)1), Files[0]));
    const USHORT machines[] = { IMAGE_FILE_MACHINE_I386, IMAGE_FILE_MACHINE_ARM64,
                               IMAGE_FILE_MACHINE_THUMB, IMAGE_FILE_MACHINE_RISCV64 };
    const PCWSTR loaders[] = { L"\\EFI\\debian\\grubia32.efi", L"\\EFI\\fedora\\grubaa64.efi",
                              L"\\EFI\\grub\\grubarm.efi", L"\\EFI\\arch\\grubriscv64.efi" };
    for (unsigned i = 0; i < RTL_NUMBER_OF(machines); ++i) {
        FwApplicationMachine = machines[i];
        Files[0] = loaders[i];
        assert(!wcscmp(BmGetLinuxManagerPath((PVOID)1), loaders[i]));
    }
    return 0;
}
'''
with tempfile.TemporaryDirectory() as directory:
    test = pathlib.Path(directory) / 'grub.c'
    binary = pathlib.Path(directory) / 'grub'
    test.write_text(fixture + discovery + harness)
    subprocess.run([args.cc, '-std=c11', '-Werror=implicit-function-declaration',
                    '-fsanitize=address,undefined', str(test), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print('PASS: GRUB/shim, absent/wrong-architecture loaders, shared ESP, duplicate scan, chainload target')
