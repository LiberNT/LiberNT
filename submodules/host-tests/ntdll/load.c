/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Loading a module: its image, its entry, its exports and what is left of it when that fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "library.h"

#define ONE L"C:\\App\\one.dll"
#define SYSTEM_ONE SYSTEM_DIRECTORY L"\\one.dll"

static void Unload(PVOID Base)
{
    LdrUnloadDll(Base);
    CheckNothingLeft(0);
}

static void TestEntry(void)
{
    PLDR_DATA_TABLE_ENTRY Entry;
    PIMAGE Image;
    PVOID Base;

    Reset();
    Image = AddFile(ONE)->Image;
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS);
    Entry = EntryOf(Base);
    HOST_CHECK(Entry != NULL);
    HOST_CHECK(Entry->SizeOfImage == IMAGE_SIZE);
    HOST_CHECK(Entry->TimeDateStamp == Image->Nt.FileHeader.TimeDateStamp);
    HOST_CHECK(Entry->OriginalBase == Image->Nt.OptionalHeader.ImageBase);
    HOST_CHECK(Entry->EntryPoint == (PVOID)((PUCHAR)Base + ENTRY_RVA));
    HOST_CHECK(Entry->LoadReason == LoadReasonDynamicLoad);
    HOST_CHECK((Entry->Flags & (LDRP_IMAGE_DLL | LDRP_IN_LEGACY_LISTS | LDRP_LOAD_NOTIFICATIONS_SENT)) ==
               (LDRP_IMAGE_DLL | LDRP_IN_LEGACY_LISTS | LDRP_LOAD_NOTIFICATIONS_SENT));
    HOST_CHECK(!(Entry->Flags & (LDRP_REDIRECTED | LDRP_COR_IMAGE)));
    HOST_CHECK(!Entry->ProcessStaticImport);
    HOST_CHECK(World.ImportWalks == 1 && World.InitRuns == 1 && World.Notifications == 1);
    HOST_CHECK(World.Teb.NtTib.ArbitraryUserPointer == NULL);
    HOST_CHECK(World.Handles == 0 && World.Mapped == 1);
    HOST_CHECK(!World.Relocated && World.ProtectCalls == 0);
    HOST_CHECK(LdrpGetModuleLoadPath(Base) == NULL);
    HOST_CHECK(LdrpFindImageByAddress((PUCHAR)Base + 0x1234) == Entry);
    /* The base name is a part of the full name */
    HOST_CHECK(Entry->BaseDllName.Buffer == Entry->FullDllName.Buffer + 7);

    /* Another reference initializes nothing */
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS);
    HOST_CHECK(World.ImportWalks == 1 && World.InitRuns == 1 && World.Notifications == 1);
    LdrUnloadDll(Base);
    Unload(Base);

    /* The default path is no path of the module */
    HOST_CHECK(Load(LdrpDefaultPath.Buffer, L"one", &Base) == STATUS_SUCCESS);
    HOST_CHECK(LdrpGetModuleLoadPath(Base) == NULL);
    Unload(Base);
    HOST_CHECK(LdrpGetModuleLoadPath(BAD) == NULL);

    /* The caller wants the data of an image only */
    {
        ULONG Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE;

        HOST_CHECK(LoadWith(FALSE, NULL, &Characteristics, L"one", LoadReasonDynamicLoad, &Base) == STATUS_SUCCESS);
        Entry = EntryOf(Base);
        HOST_CHECK(!Entry->EntryPoint && !(Entry->Flags & LDRP_IMAGE_DLL));
        HOST_CHECK(World.ImportWalks == 2);
        Unload(Base);
    }

    /* A program, and a DLL without an entry point */
    Image->Nt.FileHeader.Characteristics &= ~IMAGE_FILE_DLL;
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS);
    HOST_CHECK(!EntryOf(Base)->EntryPoint && !(EntryOf(Base)->Flags & LDRP_IMAGE_DLL));
    Unload(Base);
    Image->Nt.FileHeader.Characteristics |= IMAGE_FILE_DLL;
    Image->Nt.OptionalHeader.AddressOfEntryPoint = 0;
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS);
    HOST_CHECK(!EntryOf(Base)->EntryPoint && (EntryOf(Base)->Flags & LDRP_IMAGE_DLL));
    Unload(Base);
}

static void TestKnownDll(void)
{
    PFAKE_FILE Known;
    PVOID Base;

    /* It comes before the search path, without a look at the files */
    Reset();
    AddFile(ONE);
    Known = AddFile(SYSTEM_ONE);
    Known->KnownDll = TRUE;
    HOST_CHECK(Load(NULL, L"ONE", &Base) == STATUS_SUCCESS);
    HOST_CHECK(FindView(Base)->File == Known && Known->Opens == 0 && World.Queries == 0);
    HOST_CHECK(IsText(&EntryOf(Base)->FullDllName, SYSTEM_ONE));
    Unload(Base);

    /* A path, a redirected name and a name in the activation context mean a file */
    HOST_CHECK(Load(NULL, ONE, &Base) == STATUS_SUCCESS && FindView(Base)->File != Known);
    Unload(Base);
    HOST_CHECK(LoadWith(TRUE, NULL, NULL, L"one.dll", LoadReasonDynamicLoad, &Base) == STATUS_SUCCESS);
    HOST_CHECK(FindView(Base)->File != Known && (EntryOf(Base)->Flags & LDRP_REDIRECTED));
    Unload(Base);
    World.ContextName = L"one.dll";
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS && FindView(Base)->File != Known);
    Unload(Base);
    World.ContextName = NULL;
    LdrpKnownDllObjectDirectory = NULL;
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS && FindView(Base)->File != Known);
    Unload(Base);
}

/* An image for another machine is passed over in the search path */
static void TestMachine(void)
{
    static const struct { PCWSTR Name; BOOLEAN First, Second, Known; ULONG Loaded; } Cases[] =
    {
        { L"one", TRUE, TRUE, FALSE, 1 },
        { L"one", TRUE, FALSE, FALSE, 0 },
        { L"C:\\App\\one.dll", TRUE, TRUE, FALSE, 0 },
        { L"one", TRUE, TRUE, TRUE, 0 },
    };
    PFAKE_FILE File;
    NTSTATUS Status;
    PVOID Base;
    ULONG i, Way;

    for (Way = 0; Way < 2; Way++)
    {
        for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
        {
            Reset();
            File = AddFile(Cases[i].Known ? SYSTEM_DIRECTORY L"\\one.dll" : ONE);
            File->KnownDll = Cases[i].Known;
            if (Way)
                File->MapStatus = STATUS_IMAGE_MACHINE_TYPE_MISMATCH;
            else
                File->Image->Nt.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
            if (Cases[i].Second)
                AddFile(Cases[i].Known ? ONE : SYSTEM_ONE);
            Status = Load(NULL, Cases[i].Name, &Base);
            HOST_CHECK_MSG(Status == (Cases[i].Loaded ? STATUS_SUCCESS : STATUS_INVALID_IMAGE_FORMAT), "way %u, case %u: %08x", Way, i, Status);
            HOST_CHECK(World.HardErrors == 0);
            if (Status == STATUS_SUCCESS)
            {
                HOST_CHECK(FindView(Base)->File == &World.Files[Cases[i].Loaded]);
                HOST_CHECK(IsText(&EntryOf(Base)->FullDllName, World.Files[Cases[i].Loaded].Path));
                Unload(Base);
            }
            CheckNothingLeft(0);
        }
    }

    /* One without code of its own is of use for its resources */
    Reset();
    File = AddFile(ONE);
    File->Image->Nt.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    File->HasCode = FALSE;
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS);
    HOST_CHECK(!EntryOf(Base)->EntryPoint && !(EntryOf(Base)->Flags & LDRP_IMAGE_DLL));
    HOST_CHECK(World.ImportWalks == 0);
    HOST_CHECK(!World.Relocated);
    Unload(Base);
}

static void TestCor(void)
{
    PIMAGE_COR20_HEADER Header;
    PFAKE_FILE File;
    PVOID Base;

    Reset();
    File = AddFile(ONE);
    File->Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR] =
        (IMAGE_DATA_DIRECTORY){ 0x2000, sizeof(IMAGE_COR20_HEADER) };
    Header = (PIMAGE_COR20_HEADER)((PUCHAR)File->Image + 0x2000);
    Header->cb = sizeof(*Header);
    Header->Flags = COMIMAGE_FLAGS_ILONLY;
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS);
    HOST_CHECK(!EntryOf(Base)->EntryPoint);
    HOST_CHECK((EntryOf(Base)->Flags & (LDRP_IMAGE_DLL | LDRP_COR_IMAGE)) == (LDRP_IMAGE_DLL | LDRP_COR_IMAGE));
    HOST_CHECK(World.ImportWalks == 0);
    Unload(Base);

    Header->Flags = 0;
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS);
    HOST_CHECK(EntryOf(Base)->EntryPoint && !(EntryOf(Base)->Flags & LDRP_COR_IMAGE));
    Unload(Base);
}

static void TestRelocation(void)
{
    static const ULONG Writable[] = { PAGE_READWRITE, PAGE_READWRITE, PAGE_READWRITE },
        Restored[] = { PAGE_EXECUTE_READ, PAGE_READONLY, PAGE_READONLY };
    PFAKE_FILE File;
    PVOID Base;

    Reset();
    File = AddFile(ONE);
    File->MapStatus = STATUS_IMAGE_NOT_AT_BASE;
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS);
    HOST_CHECK(World.Relocated && World.ProtectCalls == 6);
    HOST_CHECK(!memcmp(World.Protections, Writable, sizeof(Writable)) && !memcmp(World.Protections + 3, Restored, sizeof(Restored)));
    HOST_CHECK(World.Teb.NtTib.ArbitraryUserPointer == NULL);
    Unload(Base);

    /* No relocation data: fine, unless it was taken out */
    World.Relocated = FALSE;
    File->Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC] = (IMAGE_DATA_DIRECTORY){ 0, 0 };
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS && !World.Relocated);
    Unload(Base);
    File->Image->Nt.FileHeader.Characteristics |= IMAGE_FILE_RELOCS_STRIPPED;
    World.RelocateStatus = STATUS_CONFLICTING_ADDRESSES;
    Base = BAD;
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_CONFLICTING_ADDRESSES && World.Relocated && Base == BAD);
    CheckNothingLeft(0);
}

static NTSTATUS MapImport(PLDR_DATA_TABLE_ENTRY Importer, PLDR_DATA_TABLE_ENTRY *Entry)
{
    NTSTATUS Status = LdrpMapDll(NULL, NULL, L"two.dll", NULL, Importer, LoadReasonStaticDependency, FALSE, Entry);

    if (NT_SUCCESS(Status))
        InsertTailList(&World.Ldr.InInitializationOrderModuleList, &(*Entry)->InInitializationOrderLinks);
    return Status;
}

/* A missing import is reported to the user, a missing DLL of LoadLibrary is not */
static void TestStatic(void)
{
    PLDR_DATA_TABLE_ENTRY Entry, Importer;
    PVOID Base;
    ULONG InInit;

    for (InInit = 0; InInit < 2; InInit++)
    {
        Reset();
        LdrpInLdrInit = InInit != 0;
        HOST_CHECK(LoadWith(FALSE, L"C:\\None", NULL, L"none", LoadReasonStaticDependency, &Base) == STATUS_DLL_NOT_FOUND);
        HOST_CHECK(World.HardErrors == 1 && World.HardError == STATUS_DLL_NOT_FOUND);
        HOST_CHECK(SameText(World.HardErrorName, L"none.dll", 9) && SameText(World.HardErrorPath, L"C:\\None", 8));
        HOST_CHECK(LdrpFatalHardErrorCount == InInit);
        CheckNothingLeft(0);
    }

    /* What the program imports, directly or not, is a part of the program */
    Reset();
    AddFile(ONE);
    AddFile(L"C:\\App\\two.dll");
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS);
    Importer = EntryOf(Base);
    RtlEnterCriticalSection(&LdrpLoaderLock);
    HOST_CHECK(MapImport(Importer, &Entry) == STATUS_SUCCESS);
    HOST_CHECK(!Entry->ProcessStaticImport && Entry->LoadReason == LoadReasonStaticDependency);
    LdrpReferenceModule(Entry, FALSE);
    LdrUnloadDll(Entry->DllBase);
    World.Peb.ImageBaseAddress = Base;
    HOST_CHECK(MapImport(Importer, &Entry) == STATUS_SUCCESS);
    HOST_CHECK(Entry->ProcessStaticImport);
    LdrpReferenceModule(Entry, FALSE);
    LdrUnloadDll(Entry->DllBase);
    RtlLeaveCriticalSection(&LdrpLoaderLock);
    Unload(Base);
}

/* Each step can fail, and nothing stays behind */
static void TestFailures(void)
{
    static const struct { ULONG Step; NTSTATUS Status, Result; } Cases[] =
    {
        { 0, STATUS_ACCESS_DENIED, STATUS_ACCESS_DENIED },
        { 0, STATUS_OBJECT_NAME_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { 1, STATUS_INVALID_IMAGE_FORMAT, STATUS_INVALID_IMAGE_FORMAT },
        { 2, STATUS_NO_MEMORY, STATUS_NO_MEMORY },
        { 3, STATUS_INVALID_IMAGE_FORMAT, STATUS_INVALID_IMAGE_FORMAT },
        { 4, STATUS_INVALID_IMAGE_HASH, STATUS_INVALID_IMAGE_HASH },
        { 5, STATUS_ENTRYPOINT_NOT_FOUND, STATUS_ENTRYPOINT_NOT_FOUND },
        { 6, STATUS_DLL_INIT_FAILED, STATUS_DLL_INIT_FAILED },
    };
    PFAKE_FILE File;
    NTSTATUS Status;
    PVOID Base;
    ULONG i, Memory;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Reset();
        File = AddFile(ONE);
        switch (Cases[i].Step)
        {
            case 0: File->OpenStatus = Cases[i].Status; break;
            case 1: File->SectionStatus = Cases[i].Status; break;
            case 2: File->MapStatus = Cases[i].Status; break;
            case 3: File->ViewStatus = Cases[i].Status; break;
            case 4: World.LoadConfigStatus = Cases[i].Status; break;
            case 5: World.ImportStatus = Cases[i].Status; break;
            case 6: World.InitStatus = Cases[i].Status; break;
        }
        Base = BAD;
        Status = Load(L"C:\\App", L"one", &Base);
        HOST_CHECK_MSG(Status == Cases[i].Result && Base == BAD, "case %u: %08x", i, Status);
        HOST_CHECK(World.Teb.NtTib.ArbitraryUserPointer == NULL);
        HOST_CHECK(World.HardErrors == 0);
        CheckNothingLeft(0);
    }

    /* A broken image in the start of the process is reported */
    Reset();
    LdrpInLdrInit = TRUE;
    AddFile(ONE)->SectionStatus = STATUS_INVALID_IMAGE_FORMAT;
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_INVALID_IMAGE_FORMAT);
    HOST_CHECK(World.HardErrors == 1 && World.HardError == STATUS_INVALID_IMAGE_FORMAT && LdrpFatalHardErrorCount == 1);

    /* No image at all */
    Reset();
    AddFile(ONE)->Image->Dos.e_magic = 0;
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_INVALID_IMAGE_NOT_MZ);
    CheckNothingLeft(0);
    Reset();
    AddFile(ONE)->Image->Nt.Signature = 0;
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_INVALID_IMAGE_FORMAT);
    CheckNothingLeft(0);

    /* The memory ends at each allocation in turn; only the path for the forwarders can be done without */
    for (Memory = 1, Status = STATUS_NO_MEMORY; Status != STATUS_SUCCESS && Memory < 40; Memory++)
    {
        Reset();
        AddFile(L"C:\\App\\a directory with a name so long that the path of the file in it does not fit into the space"
                L"\\that every name has from the start\\one.dll");
        World.FailAfter = Memory;
        Status = Load(L"C:\\App\\a directory with a name so long that the path of the file in it does not fit into the space"
                      L"\\that every name has from the start", L"one", &Base);
        HOST_CHECK_MSG(Status == STATUS_NO_MEMORY || (Status == STATUS_SUCCESS && World.FailAfter >= 0), "allocation %u: %08x", Memory, Status);
        if (Status != STATUS_SUCCESS)
            CheckNothingLeft(0);
        else
            Unload(Base);
    }
    HOST_CHECK(Memory > 5 && Status == STATUS_SUCCESS);
}

static NTSTATUS Export(PVOID Base, PCSTR Name, ULONG Ordinal, PVOID *Address)
{
    ANSI_STRING Text;

    RtlInitAnsiString(&Text, Name);
    *Address = BAD;
    return LdrpGetProcedureAddress(Base, Name ? &Text : NULL, Ordinal, Address, TRUE, NULL, NULL, Base);
}

static void TestExports(void)
{
    static CHAR Long[0x10000];
    ANSI_STRING Text = { 0xFFFF, 0xFFFF, Long };
    PVOID Base, Address;
    ULONG Locks;
    LONG Blocks;

    Reset();
    AddFile(ONE);
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS);
    Blocks = World.Blocks;
    Locks = World.LoaderLocks;

    /* A module that is ready is looked at without the loader lock */
    HOST_CHECK(Export(Base, "Name", 0, &Address) == STATUS_SUCCESS && Address == (PVOID)((PUCHAR)Base + 0x1020));
    HOST_CHECK(Export(Base, NULL, 7, &Address) == STATUS_SUCCESS && World.ExportOrdinal == (IMAGE_ORDINAL_FLAG64 | 7));
    HOST_CHECK(World.LoaderLocks == Locks && World.LookupSnaps == 2 && World.CfgExports == 2);

    /* A forwarder needs it */
    World.SnapStatus = STATUS_RETRY;
    HOST_CHECK(Export(Base, NULL, 7, &Address) == STATUS_SUCCESS && Address == (PVOID)((PUCHAR)Base + 0x1020));
    HOST_CHECK(World.ExportOrdinal == (IMAGE_ORDINAL_FLAG64 | 7));
    HOST_CHECK(World.LoaderLocks == Locks + 1);
    World.SnapStatus = STATUS_ENTRYPOINT_NOT_FOUND;
    HOST_CHECK(Export(Base, "Name", 0, &Address) == STATUS_ENTRYPOINT_NOT_FOUND && Address == BAD);

    HOST_CHECK(Export(Base, NULL, 0, &Address) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Export(BAD, "Name", 0, &Address) == STATUS_DLL_NOT_FOUND);
    memset(Long, 'x', sizeof(Long));
    HOST_CHECK(LdrpGetProcedureAddress(Base, &Text, 0, &Address, TRUE, NULL, NULL, Base) == STATUS_NAME_TOO_LONG);
    Text.Length = 1000;
    World.SnapStatus = STATUS_SUCCESS;
    HOST_CHECK(LdrpGetProcedureAddress(Base, &Text, 0, &Address, TRUE, NULL, NULL, Base) == STATUS_SUCCESS);
    World.NoMemory = TRUE;
    HOST_CHECK(LdrpGetProcedureAddress(Base, &Text, 0, &Address, TRUE, NULL, NULL, Base) == STATUS_NO_MEMORY);
    World.NoMemory = FALSE;
    ((PIMAGE)Base)->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress = 0;
    HOST_CHECK(Export(Base, "Name", 0, &Address) == STATUS_PROCEDURE_NOT_FOUND);
    ((PIMAGE)Base)->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress = 0x3000;

    /* An address that is not there is no success */
    World.SnapRaises = TRUE;
    HOST_CHECK(Export(Base, "Name", 0, &Address) == STATUS_ACCESS_VIOLATION && Address == BAD);
    World.SnapRaises = FALSE;
    HOST_CHECK(LdrpLoaderLock.RecursionCount == 0);
    HOST_CHECK(World.Blocks == Blocks);
    Unload(Base);
}

#define EXPORTS 0x3000
#define NAMES 0x3100
#define ORDINALS 0x3200
#define FUNCTIONS 0x3300
#define TEXTS 0x3400

/* Beta is a forwarder, Delta has an ordinal without a function, Epsilon has none at all */
static PIMAGE_EXPORT_DIRECTORY MakeExports(PIMAGE *Image)
{
    static const PCSTR Names[] = { "Alpha", "Beta", "Delta", "Epsilon", "Zeta" };
    static const USHORT Ordinals[] = { 2, 0, 9, 3, 1 };
    static const ULONG Functions[] = { EXPORTS + 0x500, 0x1040, 0x1050, 0 };
    PIMAGE_EXPORT_DIRECTORY Exports;
    PUCHAR Base;
    ULONG i;

    Reset();
    *Image = AddFile(ONE)->Image;
    Base = (PUCHAR)*Image;
    (*Image)->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT] = (IMAGE_DATA_DIRECTORY){ EXPORTS, 0x800 };
    Exports = (PVOID)(Base + EXPORTS);
    memset(Exports, 0, sizeof(*Exports));
    Exports->Base = 1;
    Exports->NumberOfNames = RTL_NUMBER_OF(Names);
    Exports->NumberOfFunctions = RTL_NUMBER_OF(Functions);
    Exports->AddressOfNames = NAMES;
    Exports->AddressOfNameOrdinals = ORDINALS;
    Exports->AddressOfFunctions = FUNCTIONS;
    memcpy(Base + ORDINALS, Ordinals, sizeof(Ordinals));
    memcpy(Base + FUNCTIONS, Functions, sizeof(Functions));
    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        ((PULONG)(Base + NAMES))[i] = TEXTS + i * 16;
        strcpy((PSTR)Base + TEXTS + i * 16, Names[i]);
    }
    return Exports;
}

static void TestExportedRoutine(void)
{
    PIMAGE Image;
    PIMAGE_EXPORT_DIRECTORY Exports = MakeExports(&Image);
    PUCHAR Base = (PUCHAR)Image;

    HOST_CHECK(RtlFindExportedRoutineByName(Image, "Alpha") == Base + 0x1050);
    HOST_CHECK(RtlFindExportedRoutineByName(Image, "Zeta") == Base + 0x1040);
    HOST_CHECK(RtlFindExportedRoutineByName(Image, "Beta") == NULL);
    HOST_CHECK(RtlFindExportedRoutineByName(Image, "Delta") == NULL);
    HOST_CHECK(RtlFindExportedRoutineByName(Image, "Alph") == NULL && RtlFindExportedRoutineByName(Image, "Alphabet") == NULL);
    HOST_CHECK(RtlFindExportedRoutineByName(Image, "") == NULL && RtlFindExportedRoutineByName(Image, "zz") == NULL);

    /* The last name can end with the image */
    memcpy(Base + IMAGE_SIZE - 5, "Zeta", 5);
    ((PULONG)(Base + NAMES))[4] = IMAGE_SIZE - 5;
    HOST_CHECK(RtlFindExportedRoutineByName(Image, "Zeta") == Base + 0x1040);
    Exports->NumberOfNames = 0;
    HOST_CHECK(RtlFindExportedRoutineByName(Image, "Alpha") == NULL);
    Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT] = (IMAGE_DATA_DIRECTORY){ 0, 0 };
    HOST_CHECK(RtlFindExportedRoutineByName(Image, "Alpha") == NULL);
}

/* An offset that leads out of the image is not followed */
static void TestExportOffset(ULONG Case)
{
    PIMAGE Image;
    PIMAGE_EXPORT_DIRECTORY Exports = MakeExports(&Image);
    PUCHAR Base = (PUCHAR)Image;

    switch (Case)
    {
        case 0: Exports->AddressOfNames = 0x3FFFF000; break;
        case 1: Exports->AddressOfNameOrdinals = 0x3FFFF000; break;
        case 2: Exports->AddressOfFunctions = 0x3FFFF000; break;
        case 3: ((PULONG)(Base + NAMES))[0] = ((PULONG)(Base + NAMES))[2] = 0x3FFFF000; break;
        case 4: Exports->NumberOfNames = 0x40000000; break;
        case 5: Exports->AddressOfNames = IMAGE_SIZE - 4 * sizeof(ULONG); break;
        case 6: Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress = 0x3FFFF000; break;
    }
    HOST_CHECK_MSG(RtlFindExportedRoutineByName(Image, "Alpha") == NULL, "case %u", Case);
}
static void TestExportOffset0(void) { TestExportOffset(0); }
static void TestExportOffset1(void) { TestExportOffset(1); }
static void TestExportOffset2(void) { TestExportOffset(2); }
static void TestExportOffset3(void) { TestExportOffset(3); }
static void TestExportOffset4(void) { TestExportOffset(4); }
static void TestExportOffset5(void) { TestExportOffset(5); }
static void TestExportOffset6(void) { TestExportOffset(6); }

static ULONG Attached;
static BOOLEAN NTAPI Attach(PVOID Base, ULONG Reason, PVOID Context)
{
    Attached = Reason * 0x100 + (Context != NULL);
    return Reason == DLL_PROCESS_ATTACH;
}
static BOOLEAN NTAPI Fault(PVOID Base, ULONG Reason, PVOID Context)
{
    *(volatile ULONG *)BAD = 0;
    return TRUE;
}

static void TestCallbacks(void)
{
    LDRP_MODULE_ENTRY Module = { 0 };
    PLDR_DATA_TABLE_ENTRY Entry = &Module.Entry;
    PIMAGE_TLS_CALLBACK Callbacks[] = { (PIMAGE_TLS_CALLBACK)Attach, NULL };
    PIMAGE_TLS_DIRECTORY64 Tls;
    PFAKE_FILE File;
    BOOLEAN Completed;

    Reset();
    File = AddFile(ONE);
    File->Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS] = (IMAGE_DATA_DIRECTORY){ 0x2000, sizeof(*Tls) };
    Tls = (PIMAGE_TLS_DIRECTORY64)((PUCHAR)File->Image + 0x2000);
    Entry->DllBase = File->Image;

    HOST_CHECK(LdrpCallProcessCallbacks(Entry, DLL_PROCESS_ATTACH, BAD, &Completed) && Completed);
    Entry->EntryPoint = (PVOID)Attach;
    HOST_CHECK(LdrpCallProcessCallbacks(Entry, DLL_PROCESS_ATTACH, BAD, &Completed) && Completed && Attached == 0x101);
    HOST_CHECK(!LdrpCallProcessCallbacks(Entry, DLL_PROCESS_DETACH, NULL, &Completed) && Completed && Attached == 0);
    HOST_CHECK(!LdrpCallProcessCallbacks(Entry, DLL_PROCESS_DETACH, NULL, NULL));
    Entry->EntryPoint = (PVOID)Fault;
    HOST_CHECK(!LdrpCallProcessCallbacks(Entry, DLL_PROCESS_ATTACH, BAD, &Completed) && !Completed);

    /* The callbacks of the thread local storage come first, and their faults end there */
    Entry->EntryPoint = NULL;
    Entry->TlsIndex = 1;
    Attached = 0;
    HOST_CHECK(LdrpCallProcessCallbacks(Entry, DLL_THREAD_ATTACH, BAD, &Completed) && Completed && Attached == 0);
    Tls->AddressOfCallBacks = (ULONG_PTR)Callbacks;
    HOST_CHECK(LdrpCallProcessCallbacks(Entry, DLL_THREAD_ATTACH, BAD, &Completed) && Completed && Attached == 0x200);
    Tls->AddressOfCallBacks = (ULONG_PTR)BAD;
    HOST_CHECK(LdrpCallProcessCallbacks(Entry, DLL_THREAD_ATTACH, BAD, &Completed) && Completed);
}

static void TestLists(void)
{
    PLDR_DATA_TABLE_ENTRY First, Second, Found;
    PVOID Base, Other;

    Reset();
    AddFile(ONE);
    AddFile(L"C:\\App\\two.dll");
    LdrpLdrDatabaseIsSetup = FALSE;
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS && Load(NULL, L"two", &Other) == STATUS_SUCCESS);
    HOST_CHECK(World.InitRuns == 0 && LdrpCountUnprocessedEntries() == 2);
    First = EntryOf(Base);
    Second = EntryOf(Other);
    First->Flags |= LDRP_ENTRY_PROCESSED;
    HOST_CHECK(LdrpCountUnprocessedEntries() == 1);
    LdrpMarkInitializationScheduled(Second);
    HOST_CHECK(LdrpCountUnprocessedEntries() == 0);

    HOST_CHECK(LdrpCheckForLoadedDllHandle(Base, &Found) && Found == First && LdrpLoadedDllHandleCache == First);
    HOST_CHECK(!LdrpCheckForLoadedDllHandle(BAD, &Found));
    LdrUnloadDll(Base);
    HOST_CHECK(LdrpLoadedDllHandleCache == NULL && !LdrpCheckForLoadedDllHandle(Base, &Found));
    Unload(Other);

    HOST_CHECK(LdrpAllocateDataTableEntry(&World) == NULL);
    HOST_CHECK(LdrpFetchAddressOfEntryPoint(&World) == NULL);
}

static ULONG Told;

static VOID NTAPI DllLoaded(PLDR_DATA_TABLE_ENTRY Entry) { Told++; }

static void TestShims(void)
{
    UNICODE_STRING Image = RTL_CONSTANT_STRING(L"C:\\App\\app.exe");

    Reset();
    AddFile(L"C:\\App\\shims.dll")->Image->Nt.OptionalHeader.AddressOfEntryPoint = 0;
    LdrpInLdrInit = TRUE;

    /* An engine without its entry points is unloaded, and one that is not there does not matter */
    LdrpLoadShimEngine(L"none.dll", &Image, BAD);
    HOST_CHECK(!g_ShimsEnabled && !g_pShimEngineModule && World.Unloads == 0);
    World.SnapStatus = STATUS_ENTRYPOINT_NOT_FOUND;
    LdrpLoadShimEngine(L"shims.dll", &Image, BAD);
    HOST_CHECK(!g_ShimsEnabled && !g_pShimEngineModule && World.Unloads == 1);
    CheckNothingLeft(0);
    HOST_CHECK(World.HardErrors == 0);
}

static void TestShimCallback(void)
{
    PVOID Base;

    Reset();
    AddFile(ONE);
    g_ShimsEnabled = TRUE;
    g_pfnSE_DllLoaded = RtlEncodeSystemPointer(DllLoaded);
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS && Told == 1);
    HOST_CHECK(EntryOf(Base)->Flags & LDRP_SHIM_ENGINE_CALLOUT_SENT);
    HOST_CHECK(Load(NULL, L"one", &Base) == STATUS_SUCCESS && Told == 1);
    g_ShimsEnabled = FALSE;
    LdrUnloadDll(Base);
    Unload(Base);
}

int main(void)
{
    RUN(TestEntry);
    RUN(TestKnownDll);
    RUN(TestMachine);
    RUN(TestCor);
    RUN(TestRelocation);
    RUN(TestStatic);
    RUN(TestFailures);
    RUN(TestExports);
    RUN(TestExportedRoutine);
    RUN(TestExportOffset0);
    RUN(TestExportOffset1);
    RUN(TestExportOffset2);
    RUN(TestExportOffset3);
    RUN(TestExportOffset4);
    RUN(TestExportOffset5);
    RUN(TestExportOffset6);
    RUN(TestCallbacks);
    RUN(TestLists);
    RUN(TestShims);
    RUN(TestShimCallback);
    return HOST_CHECK_DONE();
}
