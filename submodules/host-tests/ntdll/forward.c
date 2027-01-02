/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Imports, and exports that stand for one of another module
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define HOST_REAL_IMPORTS
#include "library.h"

#define FUNCTION_RVA 0x1020

/* The file exports Function as the first ordinal. With a forwarder it is the one of another module. */
static PFAKE_FILE AddDll(PCWSTR Path, PCSTR Forwarder)
{
    PFAKE_FILE File = AddFile(Path);
    PUCHAR Image = (PUCHAR)File->Image;
    PIMAGE_EXPORT_DIRECTORY Exports = (PVOID)(Image + 0x3000);

    File->Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].Size = 0x1000;
    Exports->Base = 1;
    Exports->NumberOfFunctions = Exports->NumberOfNames = 1;
    Exports->AddressOfFunctions = 0x3100;
    Exports->AddressOfNames = 0x3110;
    Exports->AddressOfNameOrdinals = 0x3120;
    *(PULONG)(Image + 0x3100) = Forwarder ? 0x3200 : FUNCTION_RVA;
    *(PULONG)(Image + 0x3110) = 0x3130;
    strcpy((PSTR)Image + 0x3130, "Function");
    if (Forwarder)
        strcpy((PSTR)Image + 0x3200, Forwarder);
    return File;
}

/* The image imports Function of this DLL */
static void AddImport(PFAKE_FILE File, PCSTR Dll)
{
    PUCHAR Image = (PUCHAR)File->Image;
    PIMAGE_IMPORT_DESCRIPTOR Descriptor = (PVOID)(Image + 0x2000);

    File->Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT] = (IMAGE_DATA_DIRECTORY){ 0x2000, 2 * sizeof(*Descriptor) };
    File->Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT] = (IMAGE_DATA_DIRECTORY){ 0x2110, 0x10 };
    Descriptor->OriginalFirstThunk = 0x2100;
    Descriptor->FirstThunk = 0x2110;
    Descriptor->Name = 0x2200;
    *(PULONG64)(Image + 0x2100) = *(PULONG64)(Image + 0x2110) = 0x2130;
    strcpy((PSTR)Image + 0x2132, "Function");
    strcpy((PSTR)Image + 0x2200, Dll);
}

static NTSTATUS LoadDll(PCWSTR SearchPath, PCWSTR Text, PVOID *Base)
{
    UNICODE_STRING DllName;

    *Base = NULL;
    RtlInitUnicodeString(&DllName, Text);
    return LdrLoadDll((PWSTR)SearchPath, NULL, &DllName, Base);
}

static NTSTATUS GetFunction(PVOID Base, PVOID *Address)
{
    ANSI_STRING Text = RTL_CONSTANT_STRING("Function");

    *Address = NULL;
    return LdrGetProcedureAddress(Base, &Text, 0, Address);
}

/* The file that has the function */
static PFAKE_FILE OwnerOf(PVOID Address)
{
    PFAKE_VIEW View = FindView((PUCHAR)Address - FUNCTION_RVA);

    return View ? View->File : NULL;
}

static void TestForwarders(void)
{
    static const struct
    {
        PCSTR Forwarder;
        PCWSTR Target, SearchPath;
        ULONG Context;
        BOOLEAN Private, Redirected;
    } Cases[] =
    {
        { "b.Function", L"C:\\App\\b.dll", NULL, 0, FALSE, FALSE },
        { "b.#1", L"C:\\App\\b.dll", NULL, 0, FALSE, FALSE },
        { "B.Function", L"C:\\Windows\\System32\\b.dll", NULL, 0, FALSE, FALSE },
        { "b.Function", L"C:\\First\\b.dll", L"C:\\First;C:\\App", 0, FALSE, FALSE },
        { "b.Function", L"C:\\None\\b.dll", NULL, 0, FALSE, FALSE },
        { "b.None", L"C:\\App\\b.dll", NULL, 0, FALSE, FALSE },
        { "b.#9", L"C:\\App\\b.dll", NULL, 0, FALSE, FALSE },
        { "api-ms-win-core-file-l1-2-1.Function", SYSTEM_DIRECTORY L"\\kernel32.dll", NULL, 0, FALSE, FALSE },
        { "b.Function", L"C:\\Windows\\winsxs\\amd64_b_1.0\\b.dll", NULL, 1, FALSE, TRUE },
        { "b.Function", L"C:\\App\\app.exe.Local\\b.dll", NULL, 1, TRUE, TRUE },
        { "b.Function", L"C:\\App\\b.dll", NULL, 0, TRUE, TRUE },
    };
    PVOID Base, Address, Again;
    PFAKE_FILE Target;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        BOOLEAN Missing = strstr(Cases[i].Forwarder, "None") || strchr(Cases[i].Forwarder, '9') || !wcsncmp(Cases[i].Target, L"C:\\None", 7);

        Reset();
        AddDll(L"C:\\App\\a.dll", Cases[i].Forwarder);
        Target = AddDll(Cases[i].Target, NULL);
        World.Parameters.Flags |= Cases[i].Private ? RTL_USER_PROCESS_PARAMETERS_PRIVATE_DLL_PATH : 0;
        if (Cases[i].Context)
            SetContext(L"b.dll", FALSE, L"C:\\Windows\\winsxs\\manifests\\amd64_b_1.0.manifest", L"amd64_b_1.0", NULL, 0);
        HOST_CHECK(LoadDll(Cases[i].SearchPath, L"a", &Base) == STATUS_SUCCESS && World.Mapped == 1);

        Status = GetFunction(Base, &Address);
        HOST_CHECK_MSG(Status == (Missing ? STATUS_ENTRYPOINT_NOT_FOUND : STATUS_SUCCESS), "case %u: %08x", i, Status);
        if (Status == STATUS_SUCCESS)
        {
            HOST_CHECK_MSG(OwnerOf(Address) == Target, "case %u: another module", i);
            HOST_CHECK(!(EntryOf((PUCHAR)Address - FUNCTION_RVA)->Flags & LDRP_REDIRECTED) == !Cases[i].Redirected);
            HOST_CHECK(GetFunction(Base, &Again) == STATUS_SUCCESS && Again == Address);
            HOST_CHECK(World.Mapped == 2 && EntryOf((PUCHAR)Address - FUNCTION_RVA)->DdagNode->LoadCount == 1);
        }
        else
        {
            /* A module that was searched can stay as long as the first one */
            HOST_CHECK_MSG(World.Mapped <= 2 && World.HardErrors == 0, "case %u: %d modules", i, World.Mapped);
        }

        /* The target goes with the module that led to it */
        HOST_CHECK(LdrUnloadDll(Base) == STATUS_SUCCESS);
        CheckNothingLeft(0);
        HOST_CHECK_MSG(World.ContextReleases == 0, "case %u: contexts left", i);
    }
}

static void TestChain(void)
{
    PVOID Base, Address;

    Reset();
    AddDll(L"C:\\App\\a.dll", "b.Function");
    AddDll(L"C:\\App\\b.dll", "c.#1");
    AddDll(L"C:\\App\\c.dll", NULL);
    HOST_CHECK(LoadDll(NULL, L"a", &Base) == STATUS_SUCCESS);
    HOST_CHECK(GetFunction(Base, &Address) == STATUS_SUCCESS && OwnerOf(Address) == &World.Files[2] && World.Mapped == 3);
    HOST_CHECK(LdrUnloadDll(Base) == STATUS_SUCCESS);
    CheckNothingLeft(0);
}

/* A target whose own name is long, or whose path is */
static void TestLongTarget(void)
{
    static const ULONG Lengths[] = { 100, 200, 240, 247, 248, 249, 250, 251 };
    WCHAR Path[512];
    CHAR Forwarder[512];
    PVOID Base, Address;
    NTSTATUS Status;
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        Reset();
        memcpy(Path, L"C:\\App\\", 7 * sizeof(WCHAR));
        for (j = 0; j < Lengths[i]; j++)
        {
            Path[7 + j] = L'n';
            Forwarder[j] = 'n';
        }
        memcpy(Path + 7 + j, L".dll", sizeof(L".dll"));
        strcpy(Forwarder + j, ".Function");
        AddDll(L"C:\\App\\a.dll", Forwarder);
        AddDll(Path, NULL);
        HOST_CHECK(LoadDll(NULL, L"a", &Base) == STATUS_SUCCESS);
        Status = GetFunction(Base, &Address);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && OwnerOf(Address) == &World.Files[1], "%u characters: %08x", Lengths[i], Status);
        HOST_CHECK(LdrUnloadDll(Base) == STATUS_SUCCESS);
        CheckNothingLeft(0);
    }
}

static void TestImports(void)
{
    static const struct { PCSTR Dll; PCWSTR Target; BOOLEAN Private, Redirected; NTSTATUS Status; } Cases[] =
    {
        { "b.dll", L"C:\\App\\b.dll", FALSE, FALSE, STATUS_SUCCESS },
        { "b", L"C:\\App\\b.dll", FALSE, FALSE, STATUS_SUCCESS },
        { "B.DLL", SYSTEM_DIRECTORY L"\\b.dll", FALSE, FALSE, STATUS_SUCCESS },
        { "b.dll", L"C:\\App\\app.exe.Local\\b.dll", TRUE, TRUE, STATUS_SUCCESS },
        { "api-ms-win-core-file-l1-2-1.dll", SYSTEM_DIRECTORY L"\\kernel32.dll", FALSE, FALSE, STATUS_SUCCESS },
        { "none.dll", L"C:\\App\\b.dll", FALSE, FALSE, STATUS_DLL_NOT_FOUND },
    };
    PFAKE_FILE Importer, Target;
    NTSTATUS Status;
    PVOID Base;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Reset();
        Importer = AddDll(L"C:\\App\\a.dll", NULL);
        AddImport(Importer, Cases[i].Dll);
        AddDll(Cases[i].Target, "c.Function");
        Target = AddDll(L"C:\\App\\c.dll", NULL);
        World.Parameters.Flags |= Cases[i].Private ? RTL_USER_PROCESS_PARAMETERS_PRIVATE_DLL_PATH : 0;

        Status = LoadDll(NULL, L"a", &Base);
        HOST_CHECK_MSG(Status == Cases[i].Status, "case %u: %08x", i, Status);
        if (Status == STATUS_SUCCESS)
        {
            HOST_CHECK_MSG(OwnerOf(*(PVOID *)((PUCHAR)Base + 0x2110)) == Target, "case %u: another function", i);
            HOST_CHECK(World.Mapped == 3);
            HOST_CHECK(LdrUnloadDll(Base) == STATUS_SUCCESS);
        }
        CheckNothingLeft(0);
    }
}

int main(void)
{
    RUN(TestForwarders);
    RUN(TestChain);
    RUN(TestLongTarget);
    RUN(TestImports);
    return HOST_CHECK_DONE();
}
