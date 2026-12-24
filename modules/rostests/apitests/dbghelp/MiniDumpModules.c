/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the module records MiniDumpWriteDump writes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <dbghelp.h>
#include <wine/test.h>

typedef struct _MODULE_CASE
{
    const char *Name;
    HMODULE Module;
    const BYTE *CvRecord;
    ULONG CvSize;
    ULONG Offered;
    ULONG OfferedSize;
    BOOL OfferedMatch;
} MODULE_CASE;

typedef struct _MODULE_STATE
{
    MODULE_CASE Cases[4];
    ULONG Count;
    HMODULE Drop;
    MINIDUMP_CALLBACK_TYPE DropAt;
} MODULE_STATE;

static const BYTE *
FindCodeView(HMODULE Module, ULONG *Size)
{
    const BYTE *Base = (const BYTE *)Module;
    const IMAGE_DOS_HEADER *Dos = (const IMAGE_DOS_HEADER *)Base;
    const IMAGE_NT_HEADERS *Nt = (const IMAGE_NT_HEADERS *)(Base + Dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY *Directory = &Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    const IMAGE_DEBUG_DIRECTORY *Debug = (const IMAGE_DEBUG_DIRECTORY *)(Base + Directory->VirtualAddress);
    ULONG i;

    *Size = 0;
    if (Directory->VirtualAddress == 0) return NULL;
    for (i = 0; i < Directory->Size / sizeof(*Debug); i++)
    {
        if (Debug[i].Type == IMAGE_DEBUG_TYPE_CODEVIEW && Debug[i].AddressOfRawData != 0)
        {
            *Size = Debug[i].SizeOfData;
            return Base + Debug[i].AddressOfRawData;
        }
    }
    return NULL;
}

static MODULE_CASE *
FindCase(MODULE_STATE *State, ULONG64 Base)
{
    ULONG i;

    for (i = 0; i < State->Count; i++)
    {
        if ((ULONG_PTR)State->Cases[i].Module == Base) return &State->Cases[i];
    }
    return NULL;
}

static BOOL CALLBACK
RecordCallback(PVOID Parameter, PMINIDUMP_CALLBACK_INPUT Input, PMINIDUMP_CALLBACK_OUTPUT Output)
{
    MODULE_STATE *State = Parameter;
    MODULE_CASE *Case;

    if (Input->CallbackType == IncludeModuleCallback && State->DropAt == IncludeModuleCallback &&
        Input->IncludeModule.BaseOfImage == (ULONG_PTR)State->Drop)
    {
        Output->ModuleWriteFlags &= ~ModuleWriteCvRecord;
    }
    if (Input->CallbackType == ModuleCallback)
    {
        Case = FindCase(State, Input->Module.BaseOfImage);
        if (Case != NULL)
        {
            Case->Offered++;
            Case->OfferedSize = Input->Module.SizeOfCvRecord;
            Case->OfferedMatch = Input->Module.CvRecord != NULL &&
                                 Input->Module.SizeOfCvRecord == Case->CvSize &&
                                 memcmp(Input->Module.CvRecord, Case->CvRecord, Case->CvSize) == 0;
            if (Case->Module == State->Drop && State->DropAt == ModuleCallback)
                Output->ModuleWriteFlags &= ~ModuleWriteCvRecord;
        }
    }
    if (Input->CallbackType == IsProcessSnapshotCallback || Input->CallbackType == VmStartCallback ||
        Input->CallbackType == IoStartCallback || Input->CallbackType == WriteKernelMinidumpCallback ||
        Input->CallbackType == MemoryCallback || Input->CallbackType == RemoveMemoryCallback ||
        Input->CallbackType == CancelCallback)
    {
        return FALSE;
    }
    return TRUE;
}

static void
CheckModules(const BYTE *Base, MODULE_STATE *State)
{
    MINIDUMP_DIRECTORY *Directory;
    MINIDUMP_MODULE_LIST *List = NULL;
    MINIDUMP_MODULE *Module;
    MODULE_CASE *Case;
    ULONG Size, i, j;
    BOOL Found, Fetched, Written;

    ok(MiniDumpReadDumpStream((PVOID)Base, ModuleListStream, &Directory, (PVOID *)&List, &Size) && List,
       "The dump has no module list\n");
    if (List == NULL) return;

    for (i = 0; i < State->Count; i++)
    {
        Case = &State->Cases[i];
        Fetched = Case->Module != State->Drop || State->DropAt != IncludeModuleCallback;
        Written = Fetched && (Case->Module != State->Drop || State->DropAt != ModuleCallback);
        winetest_push_context("%s", Case->Name);
        ok(Case->Offered == 1, "The module was offered %lu times\n", Case->Offered);
        ok(Case->OfferedSize == (Fetched ? Case->CvSize : 0),
           "The callback got a %lu-byte CodeView record, the image has %lu\n", Case->OfferedSize, Case->CvSize);
        ok(!Fetched || Case->OfferedMatch, "The callback got another CodeView record than the image's\n");

        Found = FALSE;
        for (j = 0; j < List->NumberOfModules; j++)
        {
            Module = &List->Modules[j];
            if (Module->BaseOfImage != (ULONG_PTR)Case->Module) continue;
            Found = TRUE;
            ok(Module->CvRecord.DataSize == (Fetched ? Case->CvSize : 0),
               "The dump has a %u-byte CodeView record, the image has %lu\n", Module->CvRecord.DataSize, Case->CvSize);
            if (Written)
            {
                ok(Module->CvRecord.Rva != 0 && Module->CvRecord.DataSize == Case->CvSize &&
                   memcmp(Base + Module->CvRecord.Rva, Case->CvRecord, Case->CvSize) == 0,
                   "The dump has another CodeView record than the image's\n");
            }
            else
            {
                ok(Module->CvRecord.Rva == 0, "A refused CodeView record was written at %#lx\n", Module->CvRecord.Rva);
            }
            ok(Module->MiscRecord.DataSize == 0 && Module->MiscRecord.Rva == 0,
               "The dump has a %u-byte miscellaneous record at %#lx\n", Module->MiscRecord.DataSize,
               Module->MiscRecord.Rva);
            break;
        }
        ok(Found, "The module is missing from the dump\n");
        winetest_pop_context();
    }
}

static void
WriteModules(const char *Name, MODULE_STATE *State, const MODULE_CASE *Drop, MINIDUMP_CALLBACK_TYPE DropAt)
{
    MINIDUMP_CALLBACK_INFORMATION Callback = { RecordCallback, State };
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    HANDLE File, Mapping;
    PVOID Base;
    BOOL Result;
    ULONG i, Length;

    winetest_push_context("%s%s%s", Drop ? Drop->Name : "", Drop ? " " : "", Name);
    State->Drop = Drop ? Drop->Module : NULL;
    State->DropAt = DropAt;
    for (i = 0; i < State->Count; i++)
    {
        State->Cases[i].Offered = 0;
        State->Cases[i].OfferedSize = 0;
        State->Cases[i].OfferedMatch = FALSE;
    }

    Length = GetTempPathW(ARRAYSIZE(Directory), Directory);
    ok(Length != 0 && Length < ARRAYSIZE(Directory), "GetTempPathW returned %lu, error %lu\n", Length, GetLastError());
    if (Length == 0 || Length >= ARRAYSIZE(Directory))
    {
        winetest_pop_context();
        return;
    }
    Result = GetTempFileNameW(Directory, L"mdm", 0, Path) != 0;
    ok(Result, "GetTempFileNameW failed with %lu\n", GetLastError());
    if (!Result)
    {
        winetest_pop_context();
        return;
    }
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Path);
        winetest_pop_context();
        return;
    }

    Result = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), File, MiniDumpNormal, NULL, NULL, &Callback);
    ok(Result, "The dump failed with %#lx\n", GetLastError());
    if (Result)
    {
        Mapping = CreateFileMappingW(File, NULL, PAGE_READONLY, 0, 0, NULL);
        Base = Mapping ? MapViewOfFile(Mapping, FILE_MAP_READ, 0, 0, 0) : NULL;
        ok(Base != NULL, "The dump cannot be mapped, error %lu\n", GetLastError());
        if (Base)
        {
            CheckModules(Base, State);
            UnmapViewOfFile(Base);
        }
        if (Mapping) CloseHandle(Mapping);
    }
    CloseHandle(File);
    DeleteFileW(Path);
    winetest_pop_context();
}

START_TEST(MiniDumpModules)
{
    static const struct { const char *Name; const WCHAR *File; } Modules[] =
    {
        { "executable", NULL },
        { "ntdll", L"ntdll.dll" },
        { "kernel32", L"kernel32.dll" },
        { "dbghelp", L"dbghelp.dll" },
    };
    MODULE_STATE State = { 0 };
    MODULE_CASE *Case, *Refused;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Modules); i++)
    {
        Case = &State.Cases[State.Count];
        Case->Name = Modules[i].Name;
        Case->Module = Modules[i].File ? LoadLibraryW(Modules[i].File) : GetModuleHandleW(NULL);
        ok(Case->Module != NULL, "%s is not loaded, error %lu\n", Case->Name, GetLastError());
        if (Case->Module == NULL) continue;
        Case->CvRecord = FindCodeView(Case->Module, &Case->CvSize);
        if (Case->CvRecord == NULL || Case->CvSize == 0)
        {
            skip("%s has no CodeView record\n", Case->Name);
            continue;
        }
        State.Count++;
    }
    ok(State.Count != 0, "No module has a CodeView record\n");
    if (State.Count == 0) return;

    Refused = &State.Cases[0];
    for (i = 0; i < State.Count; i++)
    {
        if (strcmp(State.Cases[i].Name, "kernel32") == 0)
            Refused = &State.Cases[i];
    }

    WriteModules("all records", &State, NULL, ModuleCallback);
    WriteModules("record refused when included", &State, Refused, IncludeModuleCallback);
    /* A record the module callback refuses keeps its size but is not written */
    WriteModules("record refused when written", &State, Refused, ModuleCallback);
}
