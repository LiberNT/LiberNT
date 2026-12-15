#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A GPU address is chosen and reserved in one request, so another thread cannot take it in between
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root)


def function(path, name):
    source = (root / path).read_text(encoding='utf-8').replace('\r\n', '\n')
    match = re.search(r'(?ms)^(?:static )?NTSTATUS\n(?:APIENTRY\n)?' + name + r'\([^;{]*\)\n\{\n.*?^\}\n', source)
    if match is None:
        sys.exit('FAIL %s not found in %s' % (name, path))
    return match.group(0)


fixture = r'''
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define _Inout_
#define APIENTRY
typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef uintptr_t ULONG_PTR;
typedef uint64_t ULONG64;
typedef uint8_t UCHAR, *PUCHAR;
typedef void VOID, *PVOID;
typedef size_t SIZE_T;
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_ACCESS_VIOLATION ((NTSTATUS)0xC0000005)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_CONFLICTING_ADDRESSES ((NTSTATUS)0xC0000018)
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184)
#define FIELD_OFFSET(Type, Field) offsetof(Type, Field)
#define IOCTL_DXGKRNL_PREPARERESERVEGPUVIRTUALADDRESS 1
#define IOCTL_D3DKMT_RESERVEGPUVIRTUALADDRESS 2

typedef struct
{
    ULONG hPagingQueue;
    ULONG64 BaseAddress, MinimumAddress, MaximumAddress, Size;
    ULONG ReservationType;
    ULONG64 DriverProtection, VirtualAddress, PagingFenceValue;
} D3DDDI_RESERVEGPUVIRTUALADDRESS;

#define SLOTS 64
#define GRANULE 0x10000ull
enum { FREE, MINE, OTHER };
static int Owner[SLOTS], OtherThread, ReadOnlyOutput;
static int Failures, Checks;
#define CHECK(c, ...) do { ++Checks; if (!(c)) { ++Failures; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static ULONG64 FindFree(ULONG64 Size)
{
    ULONG Count = (ULONG)(Size / GRANULE), Slot, Used;

    for (Slot = 1; Slot + Count <= SLOTS; ++Slot)
    {
        for (Used = 0; Used < Count && Owner[Slot + Used] == FREE; ++Used) ;
        if (Used == Count) return Slot * GRANULE;
    }
    return 0;
}

static NTSTATUS Claim(ULONG64 Address, ULONG64 Size, int Who)
{
    ULONG Slot = (ULONG)(Address / GRANULE), Count = (ULONG)(Size / GRANULE), i;

    for (i = 0; i < Count; ++i)
        if (Owner[Slot + i] != FREE) return STATUS_CONFLICTING_ADDRESSES;
    for (i = 0; i < Count; ++i) Owner[Slot + i] = Who;
    return STATUS_SUCCESS;
}

static NTSTATUS Request(ULONG Code, D3DDDI_RESERVEGPUVIRTUALADDRESS *Data, ULONG_PTR *Information)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG64 Address = Data->BaseAddress != 0 ? Data->BaseAddress : FindFree(Data->Size);

    if (Code == IOCTL_D3DKMT_RESERVEGPUVIRTUALADDRESS)
        Status = Claim(Address, Data->Size, MINE);
    if (NT_SUCCESS(Status))
    {
        Data->VirtualAddress = Address;
        Data->PagingFenceValue = 0;
        *Information = sizeof(*Data);
    }
    if (OtherThread)
        Claim(FindFree(Data->Size), Data->Size, OTHER);
    return Status;
}

static NTSTATUS WddmBridgeSendIoctlWithInformation(ULONG Code, PVOID In, ULONG InLength, PVOID Out, ULONG OutLength, ULONG_PTR *Information)
{
    CHECK(In == Out && InLength == sizeof(D3DDDI_RESERVEGPUVIRTUALADDRESS) && OutLength == InLength, "request buffers");
    return Request(Code, In, Information);
}

static NTSTATUS DxgkpInvokeDirectBufferedThunk(ULONG Code, PVOID Buffer, ULONG InLength, ULONG OutLength, ULONG_PTR *Information)
{
    CHECK(InLength == sizeof(D3DDDI_RESERVEGPUVIRTUALADDRESS) && OutLength == InLength, "request length");
    return Request(Code, Buffer, Information);
}

static NTSTATUS WddmBridgeSafeCopyFrom(PVOID To, const void *From, SIZE_T Size) { memcpy(To, From, Size); return STATUS_SUCCESS; }
static NTSTATUS WddmBridgeSafeProbeForWrite(PVOID Address, SIZE_T Size) { return STATUS_SUCCESS; }
static NTSTATUS WddmBridgeSafeCopyTo(PVOID To, const void *From, SIZE_T Size)
{
    if (ReadOnlyOutput) return STATUS_ACCESS_VIOLATION;
    memcpy(To, From, Size);
    return STATUS_SUCCESS;
}

''' + function('subsystems/win/win32k/drivers/wddm/d3dkmt_stubs.c', 'D3DKMTReserveGpuVirtualAddress') + '\n' \
    + function('drivers/directx/dxgkrnl/d3dkmt.c', 'DxgkpDirectReserveGpuVirtualAddress') + r'''
static int Count(int Who)
{
    int i, n = 0;

    for (i = 0; i < SLOTS; ++i) n += Owner[i] == Who;
    return n;
}

static void Run(const char *Name, NTSTATUS (*Reserve)(D3DDDI_RESERVEGPUVIRTUALADDRESS *))
{
    D3DDDI_RESERVEGPUVIRTUALADDRESS Data;
    NTSTATUS Status;
    int i;

    for (OtherThread = 0; OtherThread <= 1; ++OtherThread)
    {
        memset(Owner, 0, sizeof(Owner));
        for (i = 1; i <= 4; ++i)
        {
            memset(&Data, 0, sizeof(Data));
            Data.hPagingQueue = 1;
            Data.Size = 2 * GRANULE;
            Status = Reserve(&Data);
            CHECK(Status == STATUS_SUCCESS, "%s, other thread %d: reservation %d returned %#x", Name, OtherThread, i, (ULONG)Status);
            CHECK(Count(MINE) == 2 * i, "%s, other thread %d: %d blocks are reserved after %d reservations", Name, OtherThread, Count(MINE), i);
            CHECK(Data.VirtualAddress != 0 && Data.VirtualAddress < SLOTS * GRANULE && Owner[Data.VirtualAddress / GRANULE] == MINE,
                  "%s, other thread %d: address %#llx is not ours", Name, OtherThread, (unsigned long long)Data.VirtualAddress);
        }
    }

    OtherThread = 0;
    memset(Owner, 0, sizeof(Owner));
    memset(&Data, 0, sizeof(Data));
    Data.hPagingQueue = 1;
    Data.Size = GRANULE;
    Data.BaseAddress = 5 * GRANULE;
    Status = Reserve(&Data);
    CHECK(Status == STATUS_SUCCESS && Data.VirtualAddress == 5 * GRANULE, "%s: a chosen address returned %#x", Name, (ULONG)Status);
    Status = Reserve(&Data);
    CHECK(Status == STATUS_CONFLICTING_ADDRESSES && Count(MINE) == 1, "%s: a taken address returned %#x", Name, (ULONG)Status);
}

int main(void)
{
    D3DDDI_RESERVEGPUVIRTUALADDRESS Data;
    NTSTATUS Status;

    Run("win32k", D3DKMTReserveGpuVirtualAddress);
    Run("dxgkrnl", DxgkpDirectReserveGpuVirtualAddress);

    memset(Owner, 0, sizeof(Owner));
    memset(&Data, 0, sizeof(Data));
    Data.hPagingQueue = 1;
    Data.Size = GRANULE;
    ReadOnlyOutput = 1;
    Status = D3DKMTReserveGpuVirtualAddress(&Data);
    CHECK(Status == STATUS_ACCESS_VIOLATION, "a read-only result returned %#x", (ULONG)Status);
    CHECK(Count(MINE) == 0, "a read-only result left %d blocks reserved", Count(MINE));

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.c').write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Werror', '-o', str(path / 'test'), str(path / 'test.c')], check=True)
    sys.exit(subprocess.run([str(path / 'test')]).returncode)
