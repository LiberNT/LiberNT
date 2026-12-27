/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which driver files the kernel accepts, and what it reports about that
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winreg.h>
#include <winsvc.h>

#ifndef CODEINTEGRITY_OPTION_ENABLED
#define CODEINTEGRITY_OPTION_ENABLED 0x01
#endif
#ifndef CODEINTEGRITY_OPTION_TESTSIGN
#define CODEINTEGRITY_OPTION_TESTSIGN 0x02
#endif
#ifndef CODEINTEGRITY_OPTION_DEBUGMODE_ENABLED
#define CODEINTEGRITY_OPTION_DEBUGMODE_ENABLED 0x80
#endif

/* CI\DebugFlags: check drivers although a debugger is attached */
#define DEBUG_FLAGS_IGNORE_DEBUGGER 0x10

#define SERVICE_NAME L"LntDriverSignature"

static
PUCHAR
ReadDriver(
    _In_ PCWSTR Path,
    _Out_ PULONG Size)
{
    PUCHAR Image = NULL;
    HANDLE File;
    DWORD Read;

    *Size = 0;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return NULL;

    *Size = GetFileSize(File, NULL);
    if (*Size != INVALID_FILE_SIZE && *Size > sizeof(IMAGE_DOS_HEADER))
        Image = HeapAlloc(GetProcessHeap(), 0, *Size);
    if (Image && (!ReadFile(File, Image, *Size, &Read, NULL) || Read != *Size))
    {
        HeapFree(GetProcessHeap(), 0, Image);
        Image = NULL;
    }

    CloseHandle(File);
    return Image;
}

static
VOID
SetImageCheckSum(
    _Inout_updates_bytes_(Size) PUCHAR Image,
    _In_ ULONG Size)
{
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(Image);
    ULONG Sum = 0, Offset;

    Headers->OptionalHeader.CheckSum = 0;
    for (Offset = 0; Offset < Size; Offset += sizeof(USHORT))
    {
        Sum += Image[Offset] | (Offset + 1 < Size ? Image[Offset + 1] << 8 : 0);
        Sum = (Sum & 0xFFFF) + (Sum >> 16);
    }
    Headers->OptionalHeader.CheckSum = Sum + Size;
}

static
NTSTATUS
LoadDriverImage(
    _In_reads_bytes_(Size) const UCHAR *Image,
    _In_ ULONG Size,
    _In_ PCWSTR FileName)
{
    static const WCHAR KeyName[] = L"SYSTEM\\CurrentControlSet\\Services\\" SERVICE_NAME;
    UNICODE_STRING Service = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\" SERVICE_NAME);
    WCHAR Path[MAX_PATH], NtPath[MAX_PATH + 8];
    DWORD Written, Type = SERVICE_KERNEL_DRIVER, Start = SERVICE_DEMAND_START, Control = SERVICE_ERROR_IGNORE;
    NTSTATUS Status, UnloadStatus;
    HANDLE File;
    LONG Error;
    HKEY Key;
    BOOL Done;

    if (!GetTempPathW(RTL_NUMBER_OF(Path) - 32, Path))
        return STATUS_UNSUCCESSFUL;
    wcscat(Path, FileName);
    wcscpy(NtPath, L"\\??\\");
    wcscat(NtPath, Path);

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls could not be created, error %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return STATUS_UNSUCCESSFUL;
    Done = WriteFile(File, Image, Size, &Written, NULL) && Written == Size;
    CloseHandle(File);
    ok(Done, "%ls could not be written\n", Path);

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok_long(Error, ERROR_SUCCESS);
    if (Error != ERROR_SUCCESS)
    {
        DeleteFileW(Path);
        return STATUS_UNSUCCESSFUL;
    }
    RegSetValueExW(Key, L"Type", 0, REG_DWORD, (PBYTE)&Type, sizeof(Type));
    RegSetValueExW(Key, L"Start", 0, REG_DWORD, (PBYTE)&Start, sizeof(Start));
    RegSetValueExW(Key, L"ErrorControl", 0, REG_DWORD, (PBYTE)&Control, sizeof(Control));
    RegSetValueExW(Key, L"ImagePath", 0, REG_EXPAND_SZ, (PBYTE)NtPath, (DWORD)(wcslen(NtPath) + 1) * sizeof(WCHAR));

    Status = NtLoadDriver(&Service);
    if (NT_SUCCESS(Status))
    {
        UnloadStatus = NtUnloadDriver(&Service);
        ok(NT_SUCCESS(UnloadStatus) || UnloadStatus == STATUS_INVALID_DEVICE_REQUEST, "unload status 0x%08lx\n", UnloadStatus);
    }

    RegCloseKey(Key);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, KeyName);
    DeleteFileW(Path);
    return Status;
}

static
BOOLEAN
DebuggerIsIgnored(VOID)
{
    DWORD Flags = 0, Size = sizeof(Flags), Type = REG_NONE;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\CI", 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;
    if (RegQueryValueExW(Key, L"DebugFlags", NULL, &Type, (PBYTE)&Flags, &Size) != ERROR_SUCCESS || Type != REG_DWORD)
        Flags = 0;
    RegCloseKey(Key);
    return (Flags & DEBUG_FLAGS_IGNORE_DEBUGGER) != 0;
}

/* A layout is a DLL that the kernel loads for itself */
static
VOID
TestKeyboardLayout(VOID)
{
    static const WCHAR German[] = L"00000407";
    HMODULE User32 = LoadLibraryW(L"user32.dll");
    HKL (WINAPI *LoadLayout)(LPCWSTR, UINT);
    BOOL (WINAPI *UnloadLayout)(HKL);
    int (WINAPI *ListLayouts)(int, HKL *);
    HKL Layouts[32], Layout;
    int Count, Index;

    ok(User32 != NULL, "user32 is missing\n");
    if (!User32)
        return;
    LoadLayout = (PVOID)GetProcAddress(User32, "LoadKeyboardLayoutW");
    UnloadLayout = (PVOID)GetProcAddress(User32, "UnloadKeyboardLayout");
    ListLayouts = (PVOID)GetProcAddress(User32, "GetKeyboardLayoutList");

    Count = ListLayouts(RTL_NUMBER_OF(Layouts), Layouts);
    for (Index = 0; Index < Count; Index++)
    {
        if (LOWORD((ULONG_PTR)Layouts[Index]) == 0x407)
        {
            skip("The German layout is already loaded\n");
            return;
        }
    }

    Layout = LoadLayout(German, 0);
    ok(LOWORD((ULONG_PTR)Layout) == 0x407, "layout %p, error %lu\n", Layout, GetLastError());
    if (LOWORD((ULONG_PTR)Layout) == 0x407)
        UnloadLayout(Layout);
}

START_TEST(DriverLoadSignature)
{
    SYSTEM_KERNEL_DEBUGGER_INFORMATION Debugger;
    SYSTEM_CODEINTEGRITY_INFORMATION Integrity;
    NTSTATUS Status, Original, Changed;
    WCHAR Source[MAX_PATH];
    BOOLEAN Privilege, Attached, Enforced;
    ULONG Size, Options;
    PUCHAR Image;

    Status = RtlAdjustPrivilege(SE_LOAD_DRIVER_PRIVILEGE, TRUE, FALSE, &Privilege);
    if (!NT_SUCCESS(Status))
    {
        skip("No right to load drivers\n");
        return;
    }

    Integrity.Length = sizeof(Integrity);
    Integrity.CodeIntegrityOptions = 0;
    Status = NtQuerySystemInformation(SystemCodeIntegrityInformation, &Integrity, sizeof(Integrity), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    Options = Integrity.CodeIntegrityOptions;

    Status = NtQuerySystemInformation(SystemKernelDebuggerInformation, &Debugger, sizeof(Debugger), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    Attached = Debugger.KernelDebuggerEnabled && !Debugger.KernelDebuggerNotPresent;
    trace("options 0x%lx, debugger enabled %u, not present %u\n", Options, Debugger.KernelDebuggerEnabled, Debugger.KernelDebuggerNotPresent);

    ok(Options & CODEINTEGRITY_OPTION_ENABLED, "driver signatures are not enforced, options 0x%lx\n", Options);
    ok(!!(Options & CODEINTEGRITY_OPTION_DEBUGMODE_ENABLED) == Attached, "options 0x%lx with debugger attached %u\n", Options, Attached);
    Enforced = (Options & CODEINTEGRITY_OPTION_ENABLED) && (!Attached || DebuggerIsIgnored());

    GetSystemDirectoryW(Source, RTL_NUMBER_OF(Source) - 32);
    wcscat(Source, L"\\drivers\\null.sys");
    Image = ReadDriver(Source, &Size);
    ok(Image != NULL, "%ls could not be read\n", Source);
    if (Image)
    {
        Original = LoadDriverImage(Image, Size, L"lntsig1.sys");
        ok(Original != STATUS_INVALID_IMAGE_HASH, "an unchanged system driver was refused\n");

        /* A byte of the DOS stub: nothing runs it, but the signature covers it */
        ok(((PIMAGE_DOS_HEADER)Image)->e_lfanew > sizeof(IMAGE_DOS_HEADER), "no DOS stub\n");
        Image[sizeof(IMAGE_DOS_HEADER)] ^= 0xFF;
        SetImageCheckSum(Image, Size);
        Changed = LoadDriverImage(Image, Size, L"lntsig2.sys");
        trace("unchanged driver 0x%08lx, changed driver 0x%08lx\n", Original, Changed);
        ok_hex(Changed, Enforced ? STATUS_INVALID_IMAGE_HASH : Original);
        HeapFree(GetProcessHeap(), 0, Image);
    }

    TestKeyboardLayout();
    RtlAdjustPrivilege(SE_LOAD_DRIVER_PRIVILEGE, Privilege, FALSE, &Privilege);
}
