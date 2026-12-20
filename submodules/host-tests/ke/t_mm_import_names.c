/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window manager's drivers may import the global drivers they are built against
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntimgbind.c"
#include <hostrt.h>

#define TEST_MAX_IMPORTS 12

typedef struct _TEST_IMAGE
{
    IMAGE_IMPORT_DESCRIPTOR Descriptors[TEST_MAX_IMPORTS + 1];
    CHAR Names[TEST_MAX_IMPORTS][64];
} TEST_IMAGE;

static TEST_IMAGE Image;

static NTSTATUS CheckImports(PCWSTR ImageName, const PCSTR *Modules, ULONG ModuleCount, PULONG Count)
{
    UNICODE_STRING Name;
    ULONG Index;

    HOST_CHECK(ModuleCount <= TEST_MAX_IMPORTS);
    RtlZeroMemory(&Image, sizeof(Image));
    for (Index = 0; Index < ModuleCount; Index++)
    {
        HOST_CHECK(strlen(Modules[Index]) < sizeof(Image.Names[Index]));
        strcpy(Image.Names[Index], Modules[Index]);
        Image.Descriptors[Index].Name = (ULONG)((PUCHAR)Image.Names[Index] - (PUCHAR)&Image);
        Image.Descriptors[Index].OriginalFirstThunk = 1;
    }
    RtlInitUnicodeString(&Name, ImageName);
    return MiCheckImportNames(&Image, Image.Descriptors, &Name, Count);
}

static VOID WindowManagerDrivers(VOID)
{
    static const PCSTR Win32k[] = { "ext-ms-win-core-win32k-dxgk-l1-1-0.dll", "ext-ms-win-core-win32k-flipmgr-l1-1-1.dll",
                                    "ext-ms-win-core-win32k-surfmgr-l1-1-1.dll", "ext-ms-win-core-win32k-tokenmgr-l1-1-0.dll",
                                    "ntoskrnl.exe", "watchdog.sys" };
    static const PCSTR Win32kBase[] = { "cng.sys", "dxgkrnl.sys", "ext-ms-win-core-win32k-dxgk-internal-l1-1-0.dll",
                                        "ext-ms-win-ntos-werkernel-l1-1-1.dll", "HAL.dll", "HIDPARSE.SYS", "msrpc.sys",
                                        "ntoskrnl.exe", "watchdog.sys", "WIN32K.SYS", "WppRecorder.sys" };
    static const PCSTR Win32kFull[] = { "cng.sys", "dxgkrnl.sys", "HAL.dll", "HIDPARSE.SYS", "msrpc.sys", "ntoskrnl.exe",
                                        "watchdog.sys", "win32kbase.sys", "WIN32K.SYS", "WppRecorder.sys" };
    static const PCSTR Cdd[] = { "ntoskrnl.exe", "watchdog.sys", "WIN32K.SYS" };
    ULONG Count;

    HOST_CHECK(CheckImports(L"win32k.sys", Win32k, RTL_NUMBER_OF(Win32k), &Count) == STATUS_SUCCESS);
    HOST_CHECK(Count == RTL_NUMBER_OF(Win32k));
    HOST_CHECK(CheckImports(L"win32kbase.sys", Win32kBase, RTL_NUMBER_OF(Win32kBase), &Count) == STATUS_SUCCESS);
    HOST_CHECK(Count == RTL_NUMBER_OF(Win32kBase));
    HOST_CHECK(CheckImports(L"win32kfull.sys", Win32kFull, RTL_NUMBER_OF(Win32kFull), &Count) == STATUS_SUCCESS);
    HOST_CHECK(Count == RTL_NUMBER_OF(Win32kFull));
    HOST_CHECK(CheckImports(L"cdd.dll", Cdd, RTL_NUMBER_OF(Cdd), &Count) == STATUS_SUCCESS);
    HOST_CHECK(Count == RTL_NUMBER_OF(Cdd));
}

static VOID UserModeDllRefused(VOID)
{
    static const PCSTR Modules[] = { "ntoskrnl.exe", "kernel32.dll" };
    ULONG Count;

    HOST_CHECK(CheckImports(L"bad.sys", Modules, RTL_NUMBER_OF(Modules), &Count) == STATUS_PROCEDURE_NOT_FOUND);
}

int main(void)
{
    WindowManagerDrivers();
    UserModeDllRefused();
    return HOST_CHECK_DONE();
}
