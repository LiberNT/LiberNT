#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Whether an adapter names a user-mode driver is kept for one start, and only once the registry answered
# COPYRIGHT:   Copyright 2026 Eitan Hadar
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
source = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/d3dkmt.c').read_text().replace('\r\n', '\n')

functions = ''
for start, name in (('static NTSTATUS', 'DxgkpQueryRegistryValue'), ('static VOID', 'DxgkpFreeRegistryValue'),
                    ('static BOOLEAN', 'DxgkpIsAbsentStatus'), ('static NTSTATUS', 'DxgkpFindDriverStringValue'),
                    ('static NTSTATUS', 'DxgkpQueryDriverStringValue'), ('static NTSTATUS', 'DxgkpQueryAdapterOpenGlInfoDirect'),
                    ('BOOLEAN', 'DxgkAdapterHasUserModeDriver')):
    match = re.search(r'(?ms)^' + start + r'\n' + name + r'\([^;{]*?\)\n\{.*?^\}\n', source)
    if not match:
        raise RuntimeError(name + ' not found in d3dkmt.c')
    functions += match.group(0) + '\n'

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BOOLEAN, *PBOOLEAN, UCHAR;
typedef unsigned short WCHAR, *PWSTR;
typedef const WCHAR *PCWSTR;
typedef unsigned int ULONG, *PULONG;
typedef int LONG, NTSTATUS;
typedef long long LONG64;
typedef void VOID, *PVOID, *HANDLE, **PHANDLE;
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_opt_
#define _Out_
#define _Out_writes_(x)
#define _Outptr_
#define UNICODE_NULL 0
#define MAX_PATH 260
#define NUM_KMTUMDVERSIONS 4
#define REG_SZ 1
#define REG_EXPAND_SZ 2
#define REG_MULTI_SZ 7
#define TAG_DXGK_REGISTRY 0
#define ARRAYSIZE(x) (sizeof(x) / sizeof((x)[0]))
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_OBJECT_TYPE_MISMATCH ((NTSTATUS)0xC0000024)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define STATUS_OBJECT_PATH_NOT_FOUND ((NTSTATUS)0xC000003A)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define PAGED_CODE() ((void)0)
#define KeMemoryBarrier() __sync_synchronize()
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); Failures++; } } while (0)
#define ASSERT CHECK
#define InterlockedCompareExchange(p, v, c) __sync_val_compare_and_swap(p, c, v)
#define InterlockedExchange(p, v) __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST)
#define InterlockedCompareExchange64 InterlockedCompareExchange
#define InterlockedExchange64 InterlockedExchange
#define ReadULongAcquire(p) __atomic_load_n(p, __ATOMIC_ACQUIRE)
typedef struct { PCWSTR Buffer; } UNICODE_STRING;
typedef enum { KeyValuePartialInformation } KEY_VALUE_INFORMATION_CLASS;
typedef struct { ULONG TitleIndex, Type, DataLength; UCHAR Data[1]; } KEY_VALUE_PARTIAL_INFORMATION, *PKEY_VALUE_PARTIAL_INFORMATION;
typedef struct { BOOLEAN IsBasicRenderAdapter; } MINIPORT_CONTEXT;
typedef struct { WCHAR UmdOpenGlIcdFileName[MAX_PATH]; ULONG Version, Flags; } D3DKMT_OPENGLINFO;
typedef struct
{
    MINIPORT_CONTEXT *MiniportContext;
    ULONG AdapterStartGeneration;
    volatile LONG64 UserModeDriverState;
    D3DKMT_OPENGLINFO CachedOpenGlInfo[2];
    volatile LONG OpenGlInfoCached[2];
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { const WCHAR *UserMode, *OpenGl; NTSTATUS OpenStatus, QueryStatus; } KEY;

static int Failures;
static KEY Driver, Service;
static ULONG Queries, Allocations, FailedAllocation;

static int wcscmp_(const WCHAR *a, const WCHAR *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a - *b;
}
#define wcscmp wcscmp_
static void wcsncpy_(WCHAR *Target, const WCHAR *Source, size_t Count)
{
    while (Count--)
        *Target++ = *Source ? *Source++ : 0;
}
#define wcsncpy wcsncpy_
static NTSTATUS DxgkpQueryDriverDwordValue(PDXGKRNL_ADAPTER Adapter, PCWSTR Name, PULONG Value)
{
    (void)Adapter; (void)Name; (void)Value;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}
static void RtlInitUnicodeString(UNICODE_STRING *String, PCWSTR Source) { String->Buffer = Source; }
static NTSTATUS DxgkpOpenAdapterDriverKey(PDXGKRNL_ADAPTER Adapter, PHANDLE Key) { (void)Adapter; *Key = &Driver; return Driver.OpenStatus; }
static NTSTATUS DxgkpOpenMiniportServiceKey(PDXGKRNL_ADAPTER Adapter, PHANDLE Key) { (void)Adapter; *Key = &Service; return Service.OpenStatus; }
static void ZwClose(HANDLE Key) { (void)Key; }
static void ExFreePoolWithTag(PVOID Memory, ULONG Tag) { (void)Tag; free(Memory); }
static PVOID ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag)
{
    (void)Pool; (void)Tag;
    return ++Allocations == FailedAllocation ? NULL : malloc(Size);
}
#define PagedPool 0

static NTSTATUS ZwQueryValueKey(HANDLE Handle, UNICODE_STRING *Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Information,
                                ULONG Length, ULONG *Needed)
{
    PKEY_VALUE_PARTIAL_INFORMATION Value = Information;
    const KEY *Key = Handle;
    const WCHAR *Data = wcscmp(Name->Buffer, L"OpenGLDriverName") ? Key->UserMode : Key->OpenGl;
    ULONG Size = sizeof(WCHAR);

    (void)Class;
    Queries++;
    if (!NT_SUCCESS(Key->QueryStatus))
        return Key->QueryStatus;
    if (!Data)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    while (Data[Size / sizeof(WCHAR) - 1])
        Size += sizeof(WCHAR);
    *Needed = sizeof(*Value) + Size;
    if (Length < *Needed)
        return STATUS_BUFFER_TOO_SMALL;
    Value->Type = REG_SZ;
    Value->DataLength = Size;
    memcpy(Value->Data, Data, Size);
    return STATUS_SUCCESS;
}
''' + functions + r'''
static MINIPORT_CONTEXT Context;
static DXGKRNL_ADAPTER Adapter;

static void Reset(const WCHAR *UserMode, const WCHAR *OpenGl)
{
    memset(&Adapter, 0, sizeof(Adapter));
    Adapter.MiniportContext = &Context;
    Adapter.AdapterStartGeneration = 1;
    Context.IsBasicRenderAdapter = FALSE;
    memset(&Service, 0, sizeof(Service));
    memset(&Driver, 0, sizeof(Driver));
    Driver.UserMode = UserMode;
    Driver.OpenGl = OpenGl;
    Queries = Allocations = FailedAllocation = 0;
}

static void CheckKept(BOOLEAN Expected)
{
    ULONG Before;

    CHECK(DxgkAdapterHasUserModeDriver(&Adapter) == Expected);
    Before = Queries;
    CHECK(DxgkAdapterHasUserModeDriver(&Adapter) == Expected);
    CHECK(Queries == Before);
}

static void Report(const char *Case)
{
    static int Before;

    printf("%s: %s\n", Case, Failures == Before ? "ok" : "FAILED");
    Before = Failures;
}

/* One of the two keys can't be read at first, and the other one has no name */
static void CheckFailedKey(KEY *Key, NTSTATUS *Status)
{
    Reset(NULL, NULL);
    *Status = STATUS_ACCESS_DENIED;
    CHECK(!DxgkAdapterHasUserModeDriver(&Adapter));
    *Status = STATUS_SUCCESS;
    Key->UserMode = L"driver.dll";
    CheckKept(TRUE);
}

/* The caller looks for another renderer only when this adapter has no OpenGL driver name */
static void CheckOpenGlFallback(void)
{
    D3DKMT_OPENGLINFO Info;

    Reset(NULL, NULL);
    Service.OpenStatus = STATUS_INSUFFICIENT_RESOURCES;
    CHECK(DxgkpQueryAdapterOpenGlInfoDirect(&Adapter, FALSE, &Info) == STATUS_OBJECT_NAME_NOT_FOUND);
    CHECK(!DxgkAdapterHasUserModeDriver(&Adapter));
    Context.IsBasicRenderAdapter = TRUE;
    CHECK(DxgkpQueryAdapterOpenGlInfoDirect(&Adapter, FALSE, &Info) == STATUS_SUCCESS);
    CHECK(wcscmp(Info.UmdOpenGlIcdFileName, L"mesa_gallium.dll") == 0);

    Reset(NULL, NULL);
    Service.OpenStatus = STATUS_INSUFFICIENT_RESOURCES;
    CHECK(!DxgkAdapterHasUserModeDriver(&Adapter));
    Service.OpenStatus = STATUS_SUCCESS;
    Service.OpenGl = L"opengl.dll";
    CheckKept(TRUE);
    CHECK(DxgkpQueryAdapterOpenGlInfoDirect(&Adapter, FALSE, &Info) == STATUS_SUCCESS);
    CHECK(wcscmp(Info.UmdOpenGlIcdFileName, L"opengl.dll") == 0);
}

static void CheckMissingKey(NTSTATUS Status)
{
    Reset(NULL, NULL);
    Driver.OpenStatus = Status;
    CheckKept(FALSE);
    Reset(NULL, NULL);
    Service.OpenStatus = Status;
    CheckKept(FALSE);
    Reset(NULL, NULL);
    Driver.OpenStatus = Status;
    Service.UserMode = L"driver.dll";
    CheckKept(TRUE);
}

int main(void)
{
    Reset(L"driver.dll", NULL);
    CheckKept(TRUE);
    Reset(NULL, L"opengl.dll");
    CheckKept(TRUE);
    Reset(NULL, NULL);
    Service.UserMode = L"driver.dll";
    CheckKept(TRUE);
    Reset(NULL, NULL);
    CheckKept(FALSE);
    Reset(L"<>", NULL);
    CheckKept(FALSE);
    Reset(NULL, NULL);
    Context.IsBasicRenderAdapter = TRUE;
    CHECK(DxgkAdapterHasUserModeDriver(&Adapter));
    CHECK(Queries == 0);
    Report("names");

    Reset(NULL, L"opengl.dll");
    FailedAllocation = 1;
    CHECK(!DxgkAdapterHasUserModeDriver(&Adapter));
    CheckKept(TRUE);
    Report("first lookup out of memory");

    CheckFailedKey(&Service, &Service.OpenStatus);
    CheckFailedKey(&Service, &Service.QueryStatus);
    Report("service key fails first");
    CheckFailedKey(&Driver, &Driver.OpenStatus);
    CheckFailedKey(&Driver, &Driver.QueryStatus);
    Reset(NULL, NULL);
    Driver.OpenStatus = STATUS_ACCESS_DENIED;
    Service.UserMode = L"<>";
    CHECK(!DxgkAdapterHasUserModeDriver(&Adapter));
    Driver.OpenStatus = STATUS_SUCCESS;
    Driver.UserMode = L"driver.dll";
    CheckKept(TRUE);
    Report("driver key fails first");
    CheckOpenGlFallback();
    Report("OpenGL fallback");
    CheckMissingKey(STATUS_OBJECT_NAME_NOT_FOUND);
    CheckMissingKey(STATUS_OBJECT_PATH_NOT_FOUND);
    CheckMissingKey(STATUS_INVALID_DEVICE_REQUEST);
    CheckMissingKey(STATUS_INVALID_PARAMETER);
    Report("missing key");

    Reset(L"driver.dll", NULL);
    CheckKept(TRUE);
    Driver.UserMode = NULL;
    Adapter.AdapterStartGeneration++;
    CheckKept(FALSE);
    Driver.UserMode = L"driver.dll";
    Adapter.AdapterStartGeneration++;
    CheckKept(TRUE);
    Report("restart with another driver");
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    c_file = pathlib.Path(directory) / 'test.c'
    program = pathlib.Path(directory) / 'test'
    c_file.write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-fshort-wchar', '-Wall', '-Wno-unused-function', str(c_file), '-o',
                    str(program)], check=True)
    sys.exit(subprocess.run([str(program)]).returncode)
