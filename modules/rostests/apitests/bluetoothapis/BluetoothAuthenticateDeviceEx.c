/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the BluetoothAuthenticateDeviceEx export surface and fresh-build import binding
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct _NAMED_EXPORT_INFO
{
    BOOL Present;
    BOOL Forwarder;
    CHAR ForwarderTarget[MAX_PATH];
} NAMED_EXPORT_INFO;

static
BOOL
GetNamedExportInfo(
    _In_ PCWSTR ModuleName,
    _In_ PCSTR ExportName,
    _Out_ NAMED_EXPORT_INFO *Info)
{
    PIMAGE_EXPORT_DIRECTORY Directory;
    WCHAR Path[MAX_PATH];
    PULONG Names, Functions;
    PUSHORT Ordinals;
    HMODULE Module;
    PUCHAR Base;
    ULONG Size, Index;
    BOOL Result = FALSE;

    ZeroMemory(Info, sizeof(*Info));
    if (!GetSystemDirectoryW(Path, ARRAYSIZE(Path)))
        return FALSE;
    if (FAILED(StringCchCatW(Path, ARRAYSIZE(Path), L"\\")) ||
        FAILED(StringCchCatW(Path, ARRAYSIZE(Path), ModuleName)))
    {
        return FALSE;
    }

    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_IMAGE_RESOURCE | LOAD_LIBRARY_AS_DATAFILE);
    if (!Module)
        return FALSE;

    Base = (PUCHAR)((ULONG_PTR)Module & ~(ULONG_PTR)3);
    Directory = RtlImageDirectoryEntryToData(Base, TRUE, IMAGE_DIRECTORY_ENTRY_EXPORT, &Size);
    if (Directory)
    {
        Names = (PULONG)(Base + Directory->AddressOfNames);
        Functions = (PULONG)(Base + Directory->AddressOfFunctions);
        Ordinals = (PUSHORT)(Base + Directory->AddressOfNameOrdinals);
        for (Index = 0; Index < Directory->NumberOfNames; Index++)
        {
            ULONG Rva, ExportRva;

            if (strcmp((PCSTR)(Base + Names[Index]), ExportName) != 0)
                continue;

            Info->Present = TRUE;
            Rva = Functions[Ordinals[Index]];
            ExportRva = (ULONG)((PUCHAR)Directory - Base);
            if (Rva >= ExportRva && Rva - ExportRva < Size)
            {
                Info->Forwarder = TRUE;
                lstrcpynA(Info->ForwarderTarget, (PCSTR)(Base + Rva), ARRAYSIZE(Info->ForwarderTarget));
            }
            break;
        }
        Result = TRUE;
    }

    FreeLibrary(Module);
    return Result;
}

static
BOOL
GetSiblingModulePath(
    _Out_writes_(MAX_PATH) PWSTR Path,
    _In_ PCWSTR FileName)
{
    PWSTR Separator;
    DWORD Length;

    Length = GetModuleFileNameW(NULL, Path, MAX_PATH);
    if (!Length || Length >= MAX_PATH)
        return FALSE;
    Separator = wcsrchr(Path, L'\\');
    if (!Separator)
        return FALSE;
    Separator[1] = L'\0';
    return SUCCEEDED(StringCchCatW(Path, MAX_PATH, FileName));
}

#define IMPORT_FROM_BLUETOOTHAPIS 0x1
#define IMPORT_FROM_BTHPROPS      0x2
#define IMPORT_FROM_OTHER         0x4

static
BOOL
GetNamedImportMask(
    _In_ PCWSTR ModulePath,
    _In_ PCSTR ImportName,
    _Out_ PULONG Mask)
{
    PIMAGE_IMPORT_DESCRIPTOR Descriptor;
    HMODULE Module;
    PUCHAR Base;
    ULONG Size;
    BOOL Result = FALSE;

    *Mask = 0;
    Module = LoadLibraryExW(ModulePath, NULL, LOAD_LIBRARY_AS_IMAGE_RESOURCE | LOAD_LIBRARY_AS_DATAFILE);
    if (!Module)
        return FALSE;

    Base = (PUCHAR)((ULONG_PTR)Module & ~(ULONG_PTR)3);
    Descriptor = RtlImageDirectoryEntryToData(Base, TRUE, IMAGE_DIRECTORY_ENTRY_IMPORT, &Size);
    if (Descriptor)
    {
        for (; Descriptor->Name != 0; Descriptor++)
        {
            PCSTR DllName = (PCSTR)(Base + Descriptor->Name);
            PIMAGE_THUNK_DATA Thunk;
            ULONG DllMask;

            if (!_stricmp(DllName, "bluetoothapis.dll"))
                DllMask = IMPORT_FROM_BLUETOOTHAPIS;
            else if (!_stricmp(DllName, "bthprops.cpl"))
                DllMask = IMPORT_FROM_BTHPROPS;
            else
                DllMask = IMPORT_FROM_OTHER;

            Thunk = (PIMAGE_THUNK_DATA)(Base +
                (Descriptor->OriginalFirstThunk ? Descriptor->OriginalFirstThunk : Descriptor->FirstThunk));
            for (; Thunk->u1.AddressOfData != 0; Thunk++)
            {
                PIMAGE_IMPORT_BY_NAME Import;

                if (IMAGE_SNAP_BY_ORDINAL(Thunk->u1.Ordinal))
                    continue;
                Import = (PIMAGE_IMPORT_BY_NAME)(Base + (ULONG_PTR)Thunk->u1.AddressOfData);
                if (strcmp((PCSTR)Import->Name, ImportName) == 0)
                    *Mask |= DllMask;
            }
        }
        Result = TRUE;
    }

    FreeLibrary(Module);
    return Result;
}

START_TEST(BluetoothAuthenticateDeviceEx)
{
    NAMED_EXPORT_INFO BtApisExport, BthPropsExport;
    WCHAR NewImportPath[MAX_PATH], OldImportPath[MAX_PATH];
    HMODULE BthProps;
    BOOL RunningOnLiberNT = is_reactos();
    BOOL Success;

    /* bthprops.cpl is the documented home of the authentication wizard API on Windows 11 */
    BthProps = LoadLibraryW(L"bthprops.cpl");
    ok(BthProps != NULL, "bthprops.cpl failed to load: %lu\n", GetLastError());
    if (BthProps)
    {
        FARPROC Fn = GetProcAddress(BthProps, "BluetoothAuthenticateDeviceEx");
        ok(Fn != NULL, "bthprops.cpl does not resolve BluetoothAuthenticateDeviceEx: %lu\n", GetLastError());
        FreeLibrary(BthProps);
    }

    Success = GetNamedExportInfo(L"bthprops.cpl", "BluetoothAuthenticateDeviceEx", &BthPropsExport);
    ok(Success, "cannot inspect the bthprops.cpl export table: %lu\n", GetLastError());
    if (Success)
    {
        ok(BthPropsExport.Present, "the bthprops.cpl export table lacks BluetoothAuthenticateDeviceEx\n");
        if (BthPropsExport.Present)
        {
            if (RunningOnLiberNT)
            {
                /* LiberNT implements the function inside bluetoothapis.dll and forwards to it */
                ok(BthPropsExport.Forwarder, "bthprops.cpl exports a local BluetoothAuthenticateDeviceEx implementation\n");
                if (BthPropsExport.Forwarder)
                    ok_str(BthPropsExport.ForwarderTarget, "bluetoothapis.BluetoothAuthenticateDeviceEx");
            }
            else
            {
                ok(!BthPropsExport.Forwarder, "Windows bthprops.cpl forwards BluetoothAuthenticateDeviceEx\n");
            }
        }
    }

    /* Windows 11 does not export the wizard API from bluetoothapis.dll at all. LiberNT keeps the
       implementation exported out of the import library, because its bthprops forwarder targets it. */
    Success = GetNamedExportInfo(L"bluetoothapis.dll", "BluetoothAuthenticateDeviceEx", &BtApisExport);
    ok(Success, "cannot inspect the bluetoothapis.dll export table: %lu\n", GetLastError());
    if (Success)
    {
        if (RunningOnLiberNT)
        {
            ok(BtApisExport.Present, "the bluetoothapis.dll implementation export is absent\n");
            if (BtApisExport.Present)
                ok(!BtApisExport.Forwarder, "bluetoothapis.dll forwards BluetoothAuthenticateDeviceEx instead of implementing it\n");
        }
        else
        {
            ok(!BtApisExport.Present, "Windows bluetoothapis.dll has BluetoothAuthenticateDeviceEx in its export table\n");
        }
    }

    /* A client linked with the fresh-build order (bluetoothapis ahead of bthprops) must bind
       bthprops.cpl, the only exporting module on Windows 11, so it loads there. */
    Success = GetSiblingModulePath(NewImportPath, L"bluetoothapis_btnewimport.dll");
    ok(Success, "cannot construct the rebuilt-client caller path\n");
    if (Success)
    {
        ULONG NewImportMask = 0;
        HMODULE NewImport;

        Success = GetNamedImportMask(NewImportPath, "BluetoothAuthenticateDeviceEx", &NewImportMask);
        ok(Success, "cannot inspect the rebuilt-client import table: %lu\n", GetLastError());
        if (Success)
        {
            ok(NewImportMask & IMPORT_FROM_BTHPROPS,
               "the rebuilt-client caller does not import BluetoothAuthenticateDeviceEx from bthprops.cpl\n");
            ok(!(NewImportMask & IMPORT_FROM_BLUETOOTHAPIS),
               "the rebuilt-client caller imports BluetoothAuthenticateDeviceEx from bluetoothapis.dll\n");
        }

        NewImport = LoadLibraryW(NewImportPath);
        ok(NewImport != NULL, "the rebuilt-client caller failed to load: %lu\n", GetLastError());
        if (NewImport)
            FreeLibrary(NewImport);
    }

    /* Binaries built against pre-change LiberNT import libraries import the function from
       bluetoothapis.dll by name. LiberNT keeps the implementation as a private binary export so
       those clients keep loading; Windows 11 never had that surface, so the fixture cannot load
       there. */
    Success = GetSiblingModulePath(OldImportPath, L"bluetoothapis_btoldimport.dll");
    ok(Success, "cannot construct the old-binding caller path\n");
    if (Success)
    {
        ULONG OldImportMask = 0;
        HMODULE OldImport;

        Success = GetNamedImportMask(OldImportPath, "BluetoothAuthenticateDeviceEx", &OldImportMask);
        ok(Success, "cannot inspect the old-binding caller import table: %lu\n", GetLastError());
        if (Success)
            ok(OldImportMask & IMPORT_FROM_BLUETOOTHAPIS,
               "the old-binding caller does not import BluetoothAuthenticateDeviceEx from bluetoothapis.dll\n");

        OldImport = LoadLibraryW(OldImportPath);
        if (RunningOnLiberNT)
        {
            ok(OldImport != NULL, "the old-binding caller fails to load on LiberNT: %lu\n", GetLastError());
            if (OldImport)
            {
                FARPROC Fn = GetProcAddress(OldImport, "BluetoothAuthenticateDeviceExOldImport");
                ok(Fn != NULL, "the old-binding caller thunk does not resolve: %lu\n", GetLastError());
                FreeLibrary(OldImport);
            }
        }
        else
        {
            ok(OldImport == NULL, "the old-binding caller loads on Windows, so the surface is not LiberNT-specific\n");
            if (OldImport)
                FreeLibrary(OldImport);
        }
    }
}
