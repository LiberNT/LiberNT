# PROJECT:     LiberNT graphics host tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Pin the Pi 4 V3D resource filter against the shipped BCM2711 device tree and its INF binding
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import struct
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
driver = args.root / "drivers/directx/rpi4v3d"

inf = (driver / "rpi4v3d.inf").read_text()
sections = {}
for match in re.finditer(r"^\[([^\]]+)\]\n((?:(?!\[).*\n?)*)", inf, re.M):
    sections[match.group(1).lower()] = [line.strip() for line in match.group(2).splitlines()
                                        if line.strip() and not line.startswith(";")]
models = sections["libernt.ntarm64"]
assert models == ["%Rpi4V3d.DeviceDesc%=Rpi4V3d_Install,ACPI\\BCM2850"], models
assert "LNTD0001" not in inf
assert "rpi4v3d_install.hw" not in sections and "rpi4v3d_install.filters" not in sections
assert "rpi4v3dflt" not in inf

blob = bytearray((args.root / "media/boot/rpi/bcm2711-rpi-4-b.dtb").read_bytes())
structure, strings = struct.unpack_from(">II", blob, 8)
position, path, status = structure, [], None
while True:
    token, = struct.unpack_from(">I", blob, position)
    position += 4
    if token == 1:
        end = blob.index(b"\0", position)
        path.append(blob[position:end].decode())
        position = (end + 4) & ~3
    elif token == 2:
        path.pop()
    elif token == 3:
        length, name = struct.unpack_from(">II", blob, position)
        position += 8
        name = blob[strings + name:blob.index(b"\0", strings + name)]
        if path[1:] == ["v3dbus", "v3d@7ec04000"] and name == b"status":
            status = (position, length)
        position = (position + length + 3) & ~3
    elif token == 9:
        break
assert status and blob[status[0]:status[0] + status[1]] == b"disabled\0"

fixture = r"""
#define _GNU_SOURCE
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define UNIT_TEST
#define NTAPI
#define __cdecl
#define _In_
#define _In_z_
#define _Out_
#define _Out_opt_
#define _Inout_
#define _Outptr_
#define _In_reads_(n)
#define _In_reads_bytes_(n)
#define _Printf_format_string_
typedef void VOID, *PVOID;
typedef char CHAR;
typedef const char *PCSTR;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN, *PBOOLEAN;
typedef unsigned short USHORT;
typedef int LONG, NTSTATUS;
typedef unsigned ULONG, *PULONG;
typedef long long LONGLONG;
typedef unsigned long long ULONG64, ULONGLONG, *PULONG64, *PULONGLONG;
typedef size_t SIZE_T;
typedef struct DEVICE_OBJECT *PDEVICE_OBJECT;
#define TRUE 1
#define FALSE 0
#define MAXULONG 0xffffffffu
#define MAXULONG64 0xffffffffffffffffull
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define NT_ASSERT assert
#define NT_SUCCESS(s) ((s) >= 0)
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define STATUS_SUCCESS 0
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_CONFIGURATION_ERROR ((NTSTATUS)0xC0000182)
enum { PagedPool = 1 };
enum { CmResourceTypeInterrupt = 2, CmResourceTypeMemory = 3 };
enum { CmResourceShareDeviceExclusive = 1 };
#define CM_RESOURCE_MEMORY_READ_WRITE 0
#define CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE 0
#define CM_RESOURCE_INTERRUPT_LATCHED 1
typedef union { struct { ULONG LowPart; LONG HighPart; }; LONGLONG QuadPart; } PHYSICAL_ADDRESS;
typedef struct {
    UCHAR Option, Type, ShareDisposition, Spare1;
    USHORT Flags, Spare2;
    union {
        struct { ULONG Length, Alignment; PHYSICAL_ADDRESS MinimumAddress, MaximumAddress; } Memory;
        struct { ULONG MinimumVector, MaximumVector; } Interrupt;
    } u;
} IO_RESOURCE_DESCRIPTOR, *PIO_RESOURCE_DESCRIPTOR;
typedef struct { USHORT Version, Revision; ULONG Count; IO_RESOURCE_DESCRIPTOR Descriptors[1]; } IO_RESOURCE_LIST;
typedef struct {
    ULONG ListSize, InterfaceType, BusNumber, SlotNumber, Reserved[3], AlternativeLists;
    IO_RESOURCE_LIST List[1];
} IO_RESOURCE_REQUIREMENTS_LIST, *PIO_RESOURCE_REQUIREMENTS_LIST;
static int fail_allocation;
static void *ExAllocatePoolZero(int pool, size_t size, ULONG tag) {
    assert(pool == PagedPool && tag == 'rD3V');
    return fail_allocation ? NULL : calloc(1, size);
}
static unsigned translations;
BOOLEAN NTAPI HalArm64TranslateDeviceTreeInterrupt(const CHAR *Compatible, ULONG CompatibleLength,
                                                   const ULONG *Cells, ULONG CellCount, PULONG Gsi, PBOOLEAN Edge) {
    ++translations;
    assert(CompatibleLength == sizeof("arm,gic-400") && !memcmp(Compatible, "arm,gic-400", CompatibleLength));
    assert(CellCount == 3 && Cells[0] == 0 && Cells[1] == 0x4a && Cells[2] == 4);
    *Gsi = 32 + Cells[1];
    *Edge = (Cells[2] & 3) != 0;
    return TRUE;
}
"""

harness = r"""
static unsigned char *load(const char *path, ULONG *size) {
    FILE *file = fopen(path, "rb");
    assert(file);
    fseek(file, 0, SEEK_END); *size = (ULONG)ftell(file); fseek(file, 0, SEEK_SET);
    unsigned char *data = malloc(*size);
    assert(data && fread(data, 1, *size, file) == *size);
    fclose(file);
    return data;
}
static void open_tree(FDT_DRIVER_TREE *tree, const char *path, ULONG64 address) {
    ULONG size, offset, length;
    memset(tree, 0, sizeof(*tree));
    tree->Blob = load(path, &size);
    assert(FdtOpen(tree->Blob, size, &tree->Fdt));
    tree->Node = FDT_NO_NODE;
    for (offset = FdtRootNode(&tree->Fdt); offset != FDT_NO_NODE; offset = FdtSkipToken(&tree->Fdt, offset)) {
        const VOID *list;
        ULONG64 base, bytes;
        if (FdtReadToken(&tree->Fdt, offset) != FDT_BEGIN_NODE) continue;
        list = FdtGetProperty(&tree->Fdt, offset, "compatible", &length);
        if (list && FdtStringListContains(list, length, V3D_RES_COMPATIBLE) &&
            FdtDriverReadReg(tree, offset, 0, &base, &bytes) && base == address) {
            assert(tree->Node == FDT_NO_NODE);
            tree->Node = offset;
        }
    }
    assert(tree->Node != FDT_NO_NODE);
}
static IO_RESOURCE_REQUIREMENTS_LIST *acpi_list(void) {
    static const struct { UCHAR type; ULONG64 base; ULONG length; } gpu0[] = {
        {CmResourceTypeMemory, 0xfec00000, 0x1000}, {CmResourceTypeInterrupt, 0x2a, 0},
        {CmResourceTypeMemory, 0xfe400000, 0x6000}, {CmResourceTypeMemory, 0xfe807000, 0x100},
        {CmResourceTypeMemory, 0xfe902000, 0x600}, {CmResourceTypeInterrupt, 0x4a, 0},
    };
    ULONG count = sizeof(gpu0) / sizeof(gpu0[0]);
    ULONG size = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors) + count * sizeof(IO_RESOURCE_DESCRIPTOR);
    IO_RESOURCE_REQUIREMENTS_LIST *list = calloc(1, size);
    list->ListSize = size; list->InterfaceType = 15; list->BusNumber = 0; list->SlotNumber = 7;
    list->AlternativeLists = 1; list->List[0].Version = list->List[0].Revision = 1; list->List[0].Count = count;
    for (ULONG i = 0; i < count; ++i) {
        IO_RESOURCE_DESCRIPTOR *d = &list->List[0].Descriptors[i];
        d->Type = gpu0[i].type;
        if (d->Type == CmResourceTypeMemory) {
            d->u.Memory.Length = gpu0[i].length;
            d->u.Memory.MinimumAddress.QuadPart = (LONGLONG)gpu0[i].base;
            d->u.Memory.MaximumAddress.QuadPart = (LONGLONG)(gpu0[i].base + gpu0[i].length - 1);
        } else {
            d->u.Interrupt.MinimumVector = d->u.Interrupt.MaximumVector = (ULONG)gpu0[i].base;
        }
    }
    return list;
}
static void check_memory(const IO_RESOURCE_DESCRIPTOR *d, ULONG64 base, ULONG length) {
    assert(d->Type == CmResourceTypeMemory && !d->Option && d->ShareDisposition == CmResourceShareDeviceExclusive);
    assert(d->Flags == CM_RESOURCE_MEMORY_READ_WRITE && d->u.Memory.Alignment == 1 && d->u.Memory.Length == length);
    assert((ULONG64)d->u.Memory.MinimumAddress.QuadPart == base);
    assert((ULONG64)d->u.Memory.MaximumAddress.QuadPart == base + length - 1);
}
int main(int argc, char **argv) {
    FDT_DRIVER_TREE tree;
    V3D_RESOURCES res;
    IO_RESOURCE_REQUIREMENTS_LIST *old = acpi_list(), *new = NULL;
    ULONG64 hub;

    assert(argc == 3);
    assert(V3dResFindHub(old, &hub) && hub == 0xfec00000);

    open_tree(&tree, argv[1], hub);
    memset(&res, 0xcc, sizeof(res));
    assert(V3dResRead(&tree, &res) == STATUS_NOT_FOUND && !translations);
    assert(!res.HubBase && !res.CoreBase && !res.Gsi);
    free(tree.Blob);

    open_tree(&tree, argv[2], hub);
    assert(V3dResRead(&tree, &res) == STATUS_SUCCESS && translations == 1);
    assert(res.HubBase == 0xfec00000 && res.HubLength == 0x4000);
    assert(res.CoreBase == 0xfec04000 && res.CoreLength == 0x4000);
    assert(res.Gsi == 0x6a && !res.EdgeTriggered);
    free(tree.Blob);

    fail_allocation = 1;
    new = (void *)1;
    assert(V3dResBuild(old, &res, &new) == STATUS_INSUFFICIENT_RESOURCES && !new);
    fail_allocation = 0;

    assert(V3dResBuild(old, &res, &new) == STATUS_SUCCESS && new);
    assert(new->ListSize == FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors) + 3 * sizeof(IO_RESOURCE_DESCRIPTOR));
    assert(new->InterfaceType == 15 && !new->BusNumber && new->SlotNumber == 7 && new->AlternativeLists == 1);
    assert(new->List[0].Version == 1 && new->List[0].Revision == 1 && new->List[0].Count == 3);
    check_memory(&new->List[0].Descriptors[0], 0xfec00000, 0x4000);
    check_memory(&new->List[0].Descriptors[1], 0xfec04000, 0x4000);
    const IO_RESOURCE_DESCRIPTOR *irq = &new->List[0].Descriptors[2];
    assert(irq->Type == CmResourceTypeInterrupt && !irq->Option && irq->ShareDisposition == CmResourceShareDeviceExclusive);
    assert(irq->Flags == CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE);
    assert(irq->u.Interrupt.MinimumVector == 0x6a && irq->u.Interrupt.MaximumVector == 0x6a);
    assert(V3dResFindHub(new, &hub) && hub == 0xfec00000);
    assert(old->List[0].Count == 6 && old->List[0].Descriptors[0].u.Memory.Length == 0x1000);
    free(new);

    old->AlternativeLists = 2;
    assert(!V3dResFindHub(old, &hub) && !hub);
    old->AlternativeLists = 1;
    old->List[0].Descriptors[0].Type = old->List[0].Descriptors[2].Type = old->List[0].Descriptors[3].Type =
        old->List[0].Descriptors[4].Type = CmResourceTypeInterrupt;
    assert(!V3dResFindHub(old, &hub));
    free(old);
    return 0;
}
"""

with tempfile.TemporaryDirectory() as temp:
    temp = Path(temp)
    disabled = temp / "disabled.dtb"
    enabled = temp / "enabled.dtb"
    disabled.write_bytes(blob)
    blob[status[0]:status[0] + status[1]] = b"okay\0\0\0\0\0"
    enabled.write_bytes(blob)
    source = fixture
    for name in ("sdk/lib/drivers/fdtdrv/fdtnode.c", "drivers/directx/rpi4v3d/v3dres.c"):
        source += f'#line 1 "{name}"\n' + (args.root / name).read_text()
    source += '#line 1 "harness"\n' + harness
    exe = temp / "resources-test"
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-multichar", "-Wno-unused-function",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-g",
                    "-I", str(args.root / "sdk/include"), "-I", str(driver),
                    "-x", "c", "-", "-o", str(exe)], input=source, text=True, check=True)
    subprocess.run([str(exe), str(disabled), str(enabled)], check=True)
print("v3d42 resources: pass")
