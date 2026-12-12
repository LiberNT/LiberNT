/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test LdrGetProcedureAddress on ordinals without an export
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define HOLE_ORDINAL 400
#define LAST_ORDINAL 500

START_TEST(LdrGetProcedureAddress)
{
    PIMAGE_EXPORT_DIRECTORY Exports;
    PULONG Functions;
    HMODULE Module;
    ANSI_STRING Name;
    PVOID Address;
    FARPROC Procedure;
    ULONG Size;
    NTSTATUS Status;

    Module = LoadLibraryW(L"ws2_32.dll");
    ok(Module != NULL, "LoadLibrary failed: %lu\n", GetLastError());
    if (!Module)
        return;

    Exports = RtlImageDirectoryEntryToData(Module, TRUE, IMAGE_DIRECTORY_ENTRY_EXPORT, &Size);
    ok(Exports != NULL, "No export directory\n");
    if (!Exports)
    {
        FreeLibrary(Module);
        return;
    }
    ok_long(Exports->Base, 1);
    ok_long(Exports->NumberOfFunctions, LAST_ORDINAL);
    if (Exports->Base != 1 || Exports->NumberOfFunctions != LAST_ORDINAL)
    {
        FreeLibrary(Module);
        return;
    }
    Functions = (PULONG)((PUCHAR)Module + Exports->AddressOfFunctions);
    ok(Functions[HOLE_ORDINAL - 1] == 0, "Ordinal %u has an export\n", HOLE_ORDINAL);
    ok(Functions[LAST_ORDINAL - 1] != 0, "Ordinal %u has no export\n", LAST_ORDINAL);

    Address = (PVOID)(ULONG_PTR)0x1234;
    Status = LdrGetProcedureAddress(Module, NULL, HOLE_ORDINAL, &Address);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Address == (PVOID)Module, "Unused ordinal resolved to %p, expected the module base %p\n", Address, Module);

    SetLastError(0xdeadbeef);
    Procedure = GetProcAddress(Module, (LPCSTR)(ULONG_PTR)(HOLE_ORDINAL));
    ok(Procedure == NULL, "GetProcAddress returned %p\n", Procedure);
    ok_err(ERROR_INVALID_ORDINAL);

    Address = NULL;
    Status = LdrGetProcedureAddress(Module, NULL, LAST_ORDINAL, &Address);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Address != NULL && Address != (PVOID)Module, "Last ordinal resolved to %p\n", Address);

    Address = (PVOID)(ULONG_PTR)0x1234;
    Status = LdrGetProcedureAddress(Module, NULL, LAST_ORDINAL + 1, &Address);
    ok_ntstatus(Status, STATUS_ORDINAL_NOT_FOUND);
    ok(Address == NULL, "Failed lookup left %p\n", Address);

    SetLastError(0xdeadbeef);
    Procedure = GetProcAddress(Module, (LPCSTR)(ULONG_PTR)(LAST_ORDINAL + 1));
    ok(Procedure == NULL, "GetProcAddress returned %p\n", Procedure);
    ok_err(ERROR_INVALID_ORDINAL);

    RtlInitAnsiString(&Name, "NoSuchExport");
    Address = (PVOID)(ULONG_PTR)0x1234;
    Status = LdrGetProcedureAddress(Module, &Name, 0, &Address);
    ok_ntstatus(Status, STATUS_ENTRYPOINT_NOT_FOUND);
    ok(Address == NULL, "Failed name lookup left %p\n", Address);

    Address = (PVOID)(ULONG_PTR)0x1234;
    Status = LdrGetProcedureAddress(Module, NULL, 0, &Address);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
    ok(Address == NULL, "Lookup without a name or an ordinal left %p\n", Address);

    Address = (PVOID)(ULONG_PTR)0x1234;
    Status = LdrGetProcedureAddress((PVOID)(ULONG_PTR)0x10000, NULL, 1, &Address);
    ok_ntstatus(Status, STATUS_DLL_NOT_FOUND);
    ok(Address == NULL, "Lookup in a module that is not loaded left %p\n", Address);

    FreeLibrary(Module);
}
