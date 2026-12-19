/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A session image binds the win32k modules it imports to the copies in its own session
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntimgbind.c"
#include <hostrt.h>

typedef struct _TEST_IMPORTER
{
    IMAGE_IMPORT_DESCRIPTOR Descriptors[2];
    IMAGE_THUNK_DATA Thunks[1];
    CHAR Name[16];
} TEST_IMPORTER;

typedef struct _TEST_MODULE
{
    IMAGE_EXPORT_DIRECTORY Exports;
} TEST_MODULE;

static TEST_IMPORTER Importer;
static TEST_MODULE ModuleImage;
static KLDR_DATA_TABLE_ENTRY Module;
static BOOLEAN ModuleLoaded, PlacedInSession;
static ULONG Loads, SessionLoads;

BOOLEAN NTAPI MmIsSessionAddress(PVOID Address)
{
    return Address == &Importer || Address == &ModuleImage;
}

PVOID NTAPI RtlImageDirectoryEntryToData(PVOID BaseAddress, BOOLEAN MappedAsImage, USHORT Directory, PULONG Size)
{
    HOST_CHECK(MappedAsImage);
    if (BaseAddress == &Importer && Directory == IMAGE_DIRECTORY_ENTRY_IMPORT)
    {
        *Size = sizeof(Importer.Descriptors);
        return Importer.Descriptors;
    }
    if (BaseAddress == &ModuleImage && Directory == IMAGE_DIRECTORY_ENTRY_EXPORT)
    {
        *Size = sizeof(ModuleImage.Exports);
        return &ModuleImage.Exports;
    }
    return NULL;
}

PKLDR_DATA_TABLE_ENTRY MiFindSystemImage(PCUNICODE_STRING Name, BOOLEAN MatchFullName)
{
    static const UNICODE_STRING Expected = RTL_CONSTANT_STRING(L"win32kbase.sys");
    HOST_CHECK(!MatchFullName);
    HOST_CHECK(RtlEqualUnicodeString(Name, &Expected, TRUE));
    return ModuleLoaded ? &Module : NULL;
}

BOOLEAN MiSessionHasImage(PEPROCESS Process, PVOID LdrEntry)
{
    (void)Process;
    HOST_CHECK(LdrEntry == &Module);
    return PlacedInSession;
}

NTSTATUS NTAPI MmLoadSystemImage(PUNICODE_STRING FileName, PUNICODE_STRING NamePrefix, PUNICODE_STRING LoadedName,
                                 ULONG Flags, PVOID *ModuleObject, PVOID *ImageBaseAddress)
{
    (void)FileName;
    HOST_CHECK(NamePrefix == NULL && LoadedName == NULL);
    Loads++;
    if (Flags != 0)
    {
        SessionLoads++;
        PlacedInSession = TRUE;
    }
    ModuleLoaded = TRUE;
    *ModuleObject = &Module;
    *ImageBaseAddress = Module.DllBase;
    return STATUS_SUCCESS;
}

PVOID MiCreateImportList(PKLDR_DATA_TABLE_ENTRY *Modules, ULONG Count)
{
    (void)Modules;
    HOST_CHECK(Count == 0);
    return MM_SYSLDR_NO_IMPORTS;
}

static VOID Reset(BOOLEAN LoadedElsewhere, BOOLEAN InThisSession)
{
    RtlZeroMemory(&Importer, sizeof(Importer));
    RtlZeroMemory(&ModuleImage, sizeof(ModuleImage));
    RtlZeroMemory(&Module, sizeof(Module));
    strcpy(Importer.Name, "win32kbase.sys");
    Importer.Descriptors[0].OriginalFirstThunk = (ULONG)FIELD_OFFSET(TEST_IMPORTER, Thunks);
    Importer.Descriptors[0].FirstThunk = (ULONG)FIELD_OFFSET(TEST_IMPORTER, Thunks);
    Importer.Descriptors[0].Name = (ULONG)FIELD_OFFSET(TEST_IMPORTER, Name);
    RtlInitUnicodeString(&Module.BaseDllName, L"win32kbase.sys");
    Module.DllBase = &ModuleImage;
    Module.LoadCount = 1;
    ModuleLoaded = LoadedElsewhere;
    PlacedInSession = InThisSession;
    Loads = SessionLoads = 0;
}

static NTSTATUS Bind(VOID)
{
    static const UNICODE_STRING ImageName = RTL_CONSTANT_STRING(L"win32k.sys");
    static const UNICODE_STRING Directory = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\");
    PVOID Imports = NULL;
    NTSTATUS Status = MiBindImports(&Importer, &ImageName, &Directory, &Imports);
    HOST_CHECK(Imports == MM_SYSLDR_NO_IMPORTS);
    return Status;
}

static VOID FirstSessionLoadsInSession(VOID)
{
    Reset(FALSE, FALSE);
    HOST_CHECK(NT_SUCCESS(Bind()));
    HOST_CHECK(Loads == 1);
    HOST_CHECK(SessionLoads == 1);
    HOST_CHECK(PlacedInSession);
}

static VOID SecondSessionGetsItsOwnCopy(VOID)
{
    Reset(TRUE, FALSE);
    HOST_CHECK(NT_SUCCESS(Bind()));
    HOST_CHECK(Loads == 1);
    HOST_CHECK(SessionLoads == 1);
    HOST_CHECK(PlacedInSession);
    HOST_CHECK(Module.LoadCount == 1);
}

static VOID SameSessionBindsInPlace(VOID)
{
    Reset(TRUE, TRUE);
    HOST_CHECK(NT_SUCCESS(Bind()));
    HOST_CHECK(Loads == 0);
    HOST_CHECK(Module.LoadCount == 1);
}

int main(void)
{
    FirstSessionLoadsInSession();
    SecondSessionGetsItsOwnCopy();
    SameSessionBindsInPlace();
    return HOST_CHECK_DONE();
}
