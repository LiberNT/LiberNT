/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A process with files, sections, known DLLs and an activation context around the loader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>

#include <ntdll.h>
#ifndef DECLSPEC_HOTPATCH
#define DECLSPEC_HOTPATCH
#endif
#include "submodules/host-tests/ntdll/units.h"
#include <hostcheck.h>

#define BAD ((PVOID)(ULONG_PTR)0x10)
#define MAX_FILES 16
#define MAX_VIEWS 64
/* The two low bits of a handle are the caller's */
#define FILE_HANDLES 0x1000
#define SECTION_HANDLES 0x2000
#define HANDLE_OF(First, Index) ((HANDLE)(ULONG_PTR)((First) + 4 * (Index)))
#define INDEX_OF(First, Handle) (((ULONG_PTR)(Handle) - (First)) / 4)
#define KNOWN_DLLS ((HANDLE)0x3000)
#define IMAGE_SIZE 0x5000
#define ENTRY_RVA 0x1010
#define SYSTEM_ROOT L"C:\\Windows"
#define SYSTEM_DIRECTORY L"C:\\Windows\\System32"

/* An image as it is in the file and in memory: the headers, code, data, exports and relocations, a page each */
typedef struct _IMAGE
{
    IMAGE_DOS_HEADER Dos;
    IMAGE_NT_HEADERS64 Nt;
    IMAGE_SECTION_HEADER Sections[4];
} IMAGE, *PIMAGE;

typedef struct _FAKE_FILE
{
    WCHAR *Path;
    PIMAGE Image;
    NTSTATUS QueryStatus, OpenStatus, SectionStatus, MapStatus, ViewStatus;
    BOOLEAN KnownDll, HasCode;
    ULONG Queries, Opens;
} FAKE_FILE, *PFAKE_FILE;

typedef struct _FAKE_VIEW
{
    PVOID Base;
    PFAKE_FILE File;
    BOOLEAN AsImage;
} FAKE_VIEW, *PFAKE_VIEW;

static struct
{
    PEB Peb;
    TEB Teb;
    PEB_LDR_DATA Ldr;
    RTL_USER_PROCESS_PARAMETERS Parameters;
    RTL_CRITICAL_SECTION PebLock;
    WCHAR CurrentDirectory[64];
    FAKE_FILE Files[MAX_FILES];
    ULONG FileCount;
    FAKE_VIEW Views[MAX_VIEWS];
    LONG Blocks, Handles, Mapped;
    ULONG LockedAllocations;
    BOOLEAN NoMemory;
    LONG FailAfter;
    ULONG Queries, HardErrors, LoaderLocks, PebLocks;
    NTSTATUS HardError, HardErrorStatus;
    WCHAR HardErrorName[64], HardErrorPath[64];
    ULONG ProtectCalls, Protections[16];
    BOOLEAN Relocated;
    NTSTATUS RelocateStatus, LoadConfigStatus, ImportStatus, InitStatus;
    ULONG InitRuns, Unloads, Notifications, ImportWalks;
    PVOID Unloaded;
    /* What happened to the modules, in order: a letter for the event and the first one of the module's name */
    CHAR Events[256];
    PVOID ActiveContext;
    NTSTATUS EnterStatus, LeaveStatus;
    ULONG FileSize;
    VOID (*Unloading)(PLDR_DATA_TABLE_ENTRY Entry);
    PCWSTR ContextName;
    ACTCTX_SECTION_KEYED_DATA ContextData;
    NTSTATUS ContextStatus;
    BOOLEAN ContextIsSystem;
    ULONG ContextReleases;
    WCHAR MappingName[64];
    PIMAGE_IMPORT_BY_NAME ExportName;
    ULONG64 ExportOrdinal;
    NTSTATUS SnapStatus;
    ULONG Snaps, LookupSnaps, CfgExports;
    BOOLEAN SnapRaises;
    /* The address of an export, NULL when there is none */
    PVOID (*FindExport)(PVOID Base, PCSTR Name);
    void (*WalkingImports)(PLDR_DATA_TABLE_ENTRY Entry);
    PLDR_DATA_TABLE_ENTRY Ranges[MAX_VIEWS];
} World;

#ifndef HOST_REAL_START
RTL_CRITICAL_SECTION LdrpLoaderLock;
RTL_SRWLOCK LdrpModuleDatatableLock;
BOOLEAN LdrpInLdrInit, ShowSnaps, LdrpLdrDatabaseIsSetup, LdrpShutdownInProgress;
PVOID LdrpHeap;
LIST_ENTRY LdrpHashTable[LDR_HASH_TABLE_ENTRIES];
UNICODE_STRING LdrpDefaultPath, LdrpKnownDllPath;
HANDLE LdrpKnownDllObjectDirectory, LdrpShutdownThreadId;
ULONG LdrpNumberOfProcessors = 1, LdrpFatalHardErrorCount;
PLDR_DATA_TABLE_ENTRY LdrpNtDllDataTableEntry, LdrpCurrentDllInitializer;
PUNICODE_STRING LdrpTopLevelDllBeingLoaded;
ULONG LdrpActiveUnloadCount;
#endif
PLDR_MANIFEST_PROBER_ROUTINE LdrpManifestProberRoutine;
#ifndef HOST_REAL_IMPORTS
PLDR_CREATE_ACTCTX_LANGUAGE_ROUTINE LdrpCreateActCtxLanguageW;
PLDR_RELEASE_ACTCTX_ROUTINE LdrpReleaseActCtxW;
#endif

#ifdef HOST_REAL_START
/* The thread that runs when it is not the first one */
static PTEB CurrentTeb;
static BOOLEAN CloseOther(HANDLE Handle);
#endif

ULONG64 __readgsqword(ULONG Offset)
{
    HOST_CHECK(Offset == 0x30 || Offset == 0x60);
#ifdef HOST_REAL_START
    if (Offset == 0x30 && CurrentTeb)
        return (ULONG64)(ULONG_PTR)CurrentTeb;
#endif
    return (ULONG64)(ULONG_PTR)(Offset == 0x30 ? (PVOID)&World.Teb : (PVOID)&World.Peb);
}

static void AddEvent(CHAR Event, PLDR_DATA_TABLE_ENTRY Entry)
{
    ULONG Used = strlen(World.Events);

    HOST_CHECK(Used + 4 < sizeof(World.Events));
    World.Events[Used] = Event;
    World.Events[Used + 1] = (CHAR)Entry->BaseDllName.Buffer[0];
    World.Events[Used + 2] = ' ';
}

/* MEMORY AND LOCKS **********************************************************/

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size)
{
    HOST_CHECK(Heap == LdrpHeap || Heap == World.Peb.ProcessHeap);
    World.LockedAllocations += LdrpModuleDatatableLock.Ptr != NULL;
    if (World.NoMemory || Size > 0x1000000 || (World.FailAfter && --World.FailAfter == 0))
        return NULL;
    World.Blocks++;
    /* What the caller does not clear itself is not zero */
    return Flags & HEAP_ZERO_MEMORY ? calloc(1, Size) : memset(malloc(Size), 0xCD, Size);
}
LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Block)
{
    HOST_CHECK(Heap == LdrpHeap || Heap == World.Peb.ProcessHeap);
    World.Blocks -= Block != NULL;
    free(Block);
    return TRUE;
}
VOID NTAPI RtlFreeUnicodeString(PUNICODE_STRING Text)
{
    if (Text->Buffer)
        RtlFreeHeap(World.Peb.ProcessHeap, 0, Text->Buffer);
    memset(Text, 0, sizeof(*Text));
}
NTSTATUS NTAPI RtlEnterCriticalSection(PRTL_CRITICAL_SECTION Lock)
{
    if (!NT_SUCCESS(World.EnterStatus))
        RtlRaiseStatus(World.EnterStatus);
    if (Lock == &LdrpLoaderLock)
        World.LoaderLocks++;
    if (Lock == &World.PebLock)
        World.PebLocks++;
    Lock->RecursionCount++;
    Lock->OwningThread = NtCurrentTeb()->ClientId.UniqueThread;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI RtlLeaveCriticalSection(PRTL_CRITICAL_SECTION Lock)
{
    if (!NT_SUCCESS(World.LeaveStatus))
        RtlRaiseStatus(World.LeaveStatus);
    HOST_CHECK(Lock->RecursionCount > 0);
    if (--Lock->RecursionCount == 0)
        Lock->OwningThread = NULL;
    return STATUS_SUCCESS;
}
LOGICAL NTAPI RtlTryEnterCriticalSection(PRTL_CRITICAL_SECTION Lock)
{
    if (Lock->OwningThread && Lock->OwningThread != NtCurrentTeb()->ClientId.UniqueThread)
        return FALSE;
    RtlEnterCriticalSection(Lock);
    return TRUE;
}
NTSTATUS NTAPI RtlInitializeCriticalSectionAndSpinCount(PRTL_CRITICAL_SECTION Lock, ULONG SpinCount)
{
    memset(Lock, 0, sizeof(*Lock));
    Lock->SpinCount = SpinCount;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI RtlInitializeCriticalSection(PRTL_CRITICAL_SECTION Lock)
{
    return RtlInitializeCriticalSectionAndSpinCount(Lock, 0);
}
NTSTATUS NTAPI RtlDeleteCriticalSection(PRTL_CRITICAL_SECTION Lock)
{
    memset(Lock, 0xEE, sizeof(*Lock));
    return STATUS_SUCCESS;
}
static void TakeTable(void)
{
    HOST_CHECK(LdrpModuleDatatableLock.Ptr == NULL);
    LdrpModuleDatatableLock.Ptr = (PVOID)1;
}
static void LeaveTable(void)
{
    HOST_CHECK(LdrpModuleDatatableLock.Ptr != NULL);
    LdrpModuleDatatableLock.Ptr = NULL;
}
VOID NTAPI RtlAcquireSRWLockExclusive(PRTL_SRWLOCK Lock) { TakeTable(); }
VOID NTAPI RtlAcquireSRWLockShared(PRTL_SRWLOCK Lock) { TakeTable(); }
VOID NTAPI RtlReleaseSRWLockExclusive(PRTL_SRWLOCK Lock) { LeaveTable(); }
VOID NTAPI RtlReleaseSRWLockShared(PRTL_SRWLOCK Lock) { LeaveTable(); }
#ifndef HOST_REAL_START
VOID NTAPI LdrpEnsureLoaderLockIsHeld(VOID) { HOST_CHECK(LdrpInLdrInit || LdrpOwnsLoaderLock()); }
#endif

/* PATHS *********************************************************************/

/* The current code asks the runtime library for full paths only; the files it opens are named by itself */
#ifndef HOST_REAL_PATHS
static BOOL IsSlash(WCHAR Character) { return Character == L'\\' || Character == L'/'; }

RTL_PATH_TYPE NTAPI RtlDetermineDosPathNameType_U(PCWSTR Path)
{
    if (IsSlash(Path[0]))
    {
        if (!IsSlash(Path[1]))
            return RtlPathTypeRooted;
        if (Path[2] != L'.' && Path[2] != L'?')
            return RtlPathTypeUncAbsolute;
        if (IsSlash(Path[3]))
            return RtlPathTypeLocalDevice;
        return Path[3] ? RtlPathTypeUncAbsolute : RtlPathTypeRootLocalDevice;
    }
    if (!Path[0] || Path[1] != L':')
        return RtlPathTypeRelative;
    return IsSlash(Path[2]) ? RtlPathTypeDriveAbsolute : RtlPathTypeDriveRelative;
}

/* 0 for a path that no string can hold, else the bytes without the null, or with it when they do not fit */
ULONG NTAPI RtlGetFullPathName_U(PCWSTR Path, ULONG Size, PWSTR Buffer, PWSTR *FilePart)
{
    static WCHAR Text[0x20000];
    RTL_PATH_TYPE Type = RtlDetermineDosPathNameType_U(Path);
    ULONG Root, Length = 0, Part;
    PCWSTR End = Path;
    BOOLEAN Blank;

    for (; *End; End++);
    Blank = End != Path && End[-1] == L' ';
    for (; End != Path && End[-1] == L' '; End--);
    if (End == Path)
        return 0;
    if (Type == RtlPathTypeRelative)
        for (; World.CurrentDirectory[Length]; Length++) Text[Length] = World.CurrentDirectory[Length];
    else if (Type == RtlPathTypeRooted)
        for (; Length < 2; Length++) Text[Length] = World.CurrentDirectory[Length];
    else if (Type == RtlPathTypeUncAbsolute || Type == RtlPathTypeLocalDevice)
        for (; Length < (Type == RtlPathTypeLocalDevice ? 4 : 2); Length++, Path++) Text[Length] = IsSlash(*Path) ? L'\\' : *Path;
    Root = Type == RtlPathTypeUncAbsolute || Type == RtlPathTypeLocalDevice ? 4 : 3;

    while (Path < End)
    {
        for (; IsSlash(*Path); Path++);
        for (Part = 0; Path + Part < End && !IsSlash(Path[Part]); Part++);
        if (Part == 2 && Path[0] == L'.' && Path[1] == L'.')
        {
            for (; Length > Root && Text[Length - 1] != L'\\'; Length--);
            if (Length > Root)
                Length--;
        }
        else if (Part && !(Part == 1 && Path[0] == L'.'))
        {
            if (Length && Text[Length - 1] != L'\\')
                Text[Length++] = L'\\';
            for (; Part; Part--) Text[Length++] = *Path++;
        }
        Path += Part;
    }
    if (Length == 2)
        Text[Length++] = L'\\';
    Text[Length] = 0;
    if (Length * sizeof(WCHAR) > UNICODE_STRING_MAX_BYTES - 2 * sizeof(WCHAR))
        return 0;
    if ((Length + 1) * sizeof(WCHAR) > Size)
        return (Length + 1) * sizeof(WCHAR);

    /* The real one takes the first blank at the end along instead of a null, and then looks for the end of the text */
    if (Blank && (Length + 1) * sizeof(WCHAR) == Size)
        HOST_CHECK_MSG(Buffer[Length + 1] == 0, "a path of %u characters is read on behind its buffer", Length);
    memcpy(Buffer, Text, (Length + 1) * sizeof(WCHAR));
    return Length * sizeof(WCHAR);
}
#endif

/* FILES *********************************************************************/

static BOOL SameText(PCWSTR First, PCWSTR Second, ULONG Characters)
{
    for (; Characters && RtlUpcaseUnicodeChar(*First) == RtlUpcaseUnicodeChar(*Second); Characters--, First++, Second++);
    return !Characters;
}
static ULONG Characters(PCWSTR Text)
{
    ULONG Length = 0;

    while (Text[Length]) Length++;
    return Length;
}
static BOOL IsText(PCUNICODE_STRING Text, PCWSTR Expected)
{
    ULONG Length = Characters(Expected);

    return Text->Length == Length * sizeof(WCHAR) && SameText(Text->Buffer, Expected, Length);
}

static PFAKE_FILE FindFile(POBJECT_ATTRIBUTES Attributes, PNTSTATUS Status)
{
    static const UNICODE_STRING Devices = RTL_CONSTANT_STRING(L"\\??\\");
    PCUNICODE_STRING Name = Attributes->ObjectName;
    ULONG i, Length;

    /* The file system may call back into the loader */
    HOST_CHECK(LdrpModuleDatatableLock.Ptr == NULL);
    HOST_CHECK(Attributes->Attributes == OBJ_CASE_INSENSITIVE);
    HOST_CHECK(Name->Buffer[Name->Length / sizeof(WCHAR)] == 0);
    *Status = STATUS_OBJECT_PATH_SYNTAX_BAD;
    if (!RtlPrefixUnicodeString(&Devices, Name, FALSE))
        return NULL;
    *Status = STATUS_OBJECT_NAME_NOT_FOUND;
    Length = Name->Length / sizeof(WCHAR) - 4;
    for (i = 0; i < World.FileCount; i++)
    {
        if (Characters(World.Files[i].Path) == Length && SameText(World.Files[i].Path, Name->Buffer + 4, Length))
        {
            *Status = STATUS_SUCCESS;
            return &World.Files[i];
        }
    }
    return NULL;
}
NTSTATUS NTAPI NtQueryAttributesFile(POBJECT_ATTRIBUTES Attributes, PFILE_BASIC_INFORMATION Information)
{
    NTSTATUS Status;
    PFAKE_FILE File = FindFile(Attributes, &Status);

    World.Queries++;
    if (!File)
        return Status;
    File->Queries++;
    return File->QueryStatus;
}
NTSTATUS NTAPI NtOpenFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Iosb,
                          ULONG Share, ULONG Options)
{
    NTSTATUS Status;
    PFAKE_FILE File = FindFile(Attributes, &Status);

    HOST_CHECK((Share & (FILE_SHARE_READ | FILE_SHARE_DELETE)) == (FILE_SHARE_READ | FILE_SHARE_DELETE));
    if (!File)
        return Status;
    File->Opens++;
    if (!NT_SUCCESS(File->OpenStatus))
        return File->OpenStatus;
    World.Handles++;
    *Handle = HANDLE_OF(FILE_HANDLES, File - World.Files);
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtClose(HANDLE Handle)
{
#ifdef HOST_REAL_START
    if (CloseOther(Handle))
        return STATUS_SUCCESS;
#endif
    HOST_CHECK((ULONG_PTR)Handle >= FILE_HANDLES && (ULONG_PTR)Handle < SECTION_HANDLES + 8 * MAX_FILES);
    World.Handles--;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtCreateSection(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PLARGE_INTEGER Size,
                               ULONG Protection, ULONG Allocation, HANDLE File)
{
    PFAKE_FILE Source = &World.Files[INDEX_OF(FILE_HANDLES, File)];

    HOST_CHECK(Protection == PAGE_EXECUTE);
    if (!NT_SUCCESS(Source->SectionStatus))
        return Source->SectionStatus;
    if (Allocation == SEC_IMAGE && Source->Image->Dos.e_magic != IMAGE_DOS_SIGNATURE)
        return STATUS_INVALID_IMAGE_NOT_MZ;
    World.Handles++;
    *Handle = HANDLE_OF(SECTION_HANDLES, (Source - World.Files) + (Allocation == SEC_IMAGE ? 0 : MAX_FILES));
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtOpenSection(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    PCWSTR Name;
    ULONG i;

    HOST_CHECK(Attributes->RootDirectory == KNOWN_DLLS);
    /* That is the directory itself */
    if (!Attributes->ObjectName->Length)
        return STATUS_OBJECT_TYPE_MISMATCH;
    for (i = 0; i < World.FileCount; i++)
    {
        Name = World.Files[i].Path + Characters(SYSTEM_DIRECTORY) + 1;
        if (World.Files[i].KnownDll && IsText(Attributes->ObjectName, Name))
        {
            World.Handles++;
            *Handle = HANDLE_OF(SECTION_HANDLES, i);
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}
NTSTATUS NTAPI NtQuerySection(HANDLE Section, SECTION_INFORMATION_CLASS Class, PVOID Buffer, SIZE_T Size, PSIZE_T Length)
{
    PFAKE_FILE File = &World.Files[INDEX_OF(SECTION_HANDLES, Section)];

    HOST_CHECK(Class == SectionImageInformation && Size == sizeof(SECTION_IMAGE_INFORMATION));
    memset(Buffer, 0, Size);
    ((PSECTION_IMAGE_INFORMATION)Buffer)->ImageContainsCode = File->HasCode;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI ZwQuerySection(HANDLE Section, SECTION_INFORMATION_CLASS Class, PVOID Buffer, SIZE_T Size, PSIZE_T Length)
{
    return NtQuerySection(Section, Class, Buffer, Size, Length);
}
NTSTATUS NTAPI NtMapViewOfSection(HANDLE Section, HANDLE Process, PVOID *Base, ULONG_PTR ZeroBits, SIZE_T CommitSize,
                                  PLARGE_INTEGER Offset, PSIZE_T ViewSize, SECTION_INHERIT Inherit, ULONG Type, ULONG Protection)
{
    ULONG_PTR Index = INDEX_OF(SECTION_HANDLES, Section);
    BOOLEAN AsImage = Index < MAX_FILES;
    PFAKE_FILE File = &World.Files[Index % MAX_FILES];
    PCWSTR Name = World.Teb.NtTib.ArbitraryUserPointer;
    ULONG i;

    HOST_CHECK(LdrpModuleDatatableLock.Ptr == NULL);
    if (AsImage)
    {
        for (i = 0; Name && Name[i] && i < RTL_NUMBER_OF(World.MappingName) - 1; i++) World.MappingName[i] = Name[i];
        World.MappingName[i] = 0;
    }
    if (AsImage && !NT_SUCCESS(File->MapStatus))
        return File->MapStatus;
    for (i = 0; World.Views[i].Base; i++);
    HOST_CHECK(i < MAX_VIEWS);
    World.Views[i].Base = mmap(NULL, IMAGE_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    World.Views[i].File = File;
    World.Views[i].AsImage = AsImage;
    memcpy(World.Views[i].Base, File->Image, IMAGE_SIZE);
    World.Mapped++;
    *Base = World.Views[i].Base;
    *ViewSize = IMAGE_SIZE;
    return AsImage ? File->MapStatus : STATUS_SUCCESS;
}
static PFAKE_VIEW FindView(PVOID Base)
{
    ULONG i;

    for (i = 0; i < MAX_VIEWS; i++)
    {
        if (Base && World.Views[i].Base == Base)
            return &World.Views[i];
    }
    return NULL;
}
NTSTATUS NTAPI NtUnmapViewOfSection(HANDLE Process, PVOID Base)
{
    PFAKE_VIEW View = FindView(Base);

    HOST_CHECK(View != NULL);
    if (!View)
        return STATUS_NOT_MAPPED_VIEW;
    munmap(View->Base, IMAGE_SIZE);
    View->Base = NULL;
    World.Mapped--;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtAreMappedFilesTheSame(PVOID First, PVOID Second)
{
    PFAKE_VIEW FirstView = FindView(First), SecondView = FindView(Second);

    return FirstView && SecondView && FirstView->File->Image == SecondView->File->Image ? STATUS_SUCCESS : STATUS_NOT_SAME_DEVICE;
}
NTSTATUS NTAPI NtQueryInformationFile(HANDLE File, PIO_STATUS_BLOCK Iosb, PVOID Buffer, ULONG Size, FILE_INFORMATION_CLASS Class)
{
    HOST_CHECK(Class == FileStandardInformation && Size == sizeof(FILE_STANDARD_INFORMATION));
    memset(Buffer, 0, Size);
    ((PFILE_STANDARD_INFORMATION)Buffer)->EndOfFile.QuadPart = World.FileSize;
    return World.Files[INDEX_OF(FILE_HANDLES, File)].QueryStatus;
}
static NTSTATUS RaiseHardError(NTSTATUS Error, ULONG Count, ULONG Mask, PULONG_PTR Parameters)
{
    PUNICODE_STRING Name = Mask & 1 ? (PUNICODE_STRING)Parameters[0] : NULL, Path = Mask & 2 ? (PUNICODE_STRING)Parameters[1] : NULL;

    HOST_CHECK(!(Mask >> Count));
    World.HardErrorStatus = Mask & 1 ? STATUS_SUCCESS : (NTSTATUS)Parameters[0];

    World.HardErrors++;
    World.HardError = Error;
    memset(World.HardErrorName, 0, sizeof(World.HardErrorName));
    memset(World.HardErrorPath, 0, sizeof(World.HardErrorPath));
    if (Name)
        memcpy(World.HardErrorName, Name->Buffer, min(Name->Length, sizeof(World.HardErrorName) - sizeof(WCHAR)));
    if (Path)
        memcpy(World.HardErrorPath, Path->Buffer, min(Path->Length, sizeof(World.HardErrorPath) - sizeof(WCHAR)));
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtRaiseHardError(NTSTATUS Error, ULONG Count, ULONG Mask, PULONG_PTR Parameters, ULONG Options, PULONG Response)
{
    return RaiseHardError(Error, Count, Mask, Parameters);
}
NTSTATUS NTAPI ZwRaiseHardError(NTSTATUS Error, ULONG Count, ULONG Mask, PULONG_PTR Parameters, ULONG Options, PULONG Response)
{
    return RaiseHardError(Error, Count, Mask, Parameters);
}
NTSTATUS NTAPI ZwProtectVirtualMemory(HANDLE Process, PVOID *Base, PSIZE_T Size, ULONG Protection, PULONG Old)
{
    if (World.ProtectCalls < RTL_NUMBER_OF(World.Protections))
        World.Protections[World.ProtectCalls] = Protection;
    World.ProtectCalls++;
    *Old = PAGE_READONLY;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI ZwFlushInstructionCache(HANDLE Process, PVOID Base, ULONG Size) { return STATUS_SUCCESS; }

/* IMAGES ********************************************************************/

NTSTATUS NTAPI RtlpImageNtHeaderEx(ULONG Flags, PVOID Base, ULONG64 Size, PIMAGE_NT_HEADERS *Headers)
{
    PIMAGE Image = Base;

    if (!Headers)
        return STATUS_INVALID_PARAMETER;
    if (Image->Dos.e_magic != IMAGE_DOS_SIGNATURE || Image->Nt.Signature != IMAGE_NT_SIGNATURE)
        return STATUS_INVALID_IMAGE_FORMAT;
    *Headers = (PIMAGE_NT_HEADERS)&Image->Nt;
    return STATUS_SUCCESS;
}
PIMAGE_NT_HEADERS NTAPI RtlImageNtHeader(PVOID Base)
{
    PIMAGE_NT_HEADERS Headers = NULL;

    RtlpImageNtHeaderEx(0, Base, 0, &Headers);
    return Headers;
}
PVOID NTAPI RtlImageDirectoryEntryToData(PVOID Base, BOOLEAN MappedAsImage, USHORT Entry, PULONG Size)
{
    PIMAGE_NT_HEADERS64 Headers = (PIMAGE_NT_HEADERS64)RtlImageNtHeader(Base);
    PIMAGE_DATA_DIRECTORY Directory;

    if (!Headers)
        return NULL;
    Directory = Headers->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC ?
        &((PIMAGE_NT_HEADERS32)Headers)->OptionalHeader.DataDirectory[Entry] : &Headers->OptionalHeader.DataDirectory[Entry];
    *Size = Directory->Size;
    return Directory->VirtualAddress ? (PUCHAR)Base + Directory->VirtualAddress : NULL;
}
PVOID NTAPI RtlImageRvaToVa(PIMAGE_NT_HEADERS Headers, PVOID Base, ULONG Rva, PIMAGE_SECTION_HEADER *Section)
{
    /* The headers of a section can lead out of the file */
    return Rva < 0x40000000 ? (PUCHAR)Base + Rva : NULL;
}
/* The sum of a file: all its words with the carries added again, without the field itself, and the length */
static void SetCheckSum(PIMAGE Image)
{
    PUSHORT Words = (PUSHORT)Image, Field = (PUSHORT)&Image->Nt.OptionalHeader.CheckSum;
    ULONG Sum = 0, i;

    HOST_CHECK(World.FileSize % sizeof(USHORT) == 0);
    for (i = 0; i < World.FileSize / sizeof(USHORT); i++)
    {
        Sum += &Words[i] == Field || &Words[i] == Field + 1 ? 0 : Words[i];
        Sum = (USHORT)Sum + (Sum >> 16);
    }
    Image->Nt.OptionalHeader.CheckSum = Sum + World.FileSize;
}
PIMAGE_BASE_RELOCATION NTAPI LdrProcessRelocationBlockLongLong(ULONG_PTR Address, ULONG Count, PUSHORT TypeOffset, LONGLONG Delta)
{
    return (PVOID)(Address + Count + TypeOffset[0] + Delta);
}
ULONG NTAPI LdrRelocateImageWithBias(PVOID Base, LONGLONG Bias, PCCH Loader, ULONG Success, ULONG Conflict, ULONG Invalid)
{
    World.Relocated = TRUE;
    return World.RelocateStatus;
}

PVOID NTAPI RtlEncodeSystemPointer(PVOID Pointer) { return (PVOID)((ULONG_PTR)Pointer ^ 0x5A5A); }
PVOID NTAPI RtlDecodeSystemPointer(PVOID Pointer) { return (PVOID)((ULONG_PTR)Pointer ^ 0x5A5A); }

/* The rest of the loader */
static PLDR_DATA_TABLE_ENTRY *RangeOf(PLDR_DATA_TABLE_ENTRY Entry)
{
    ULONG i;

    HOST_CHECK(LdrpModuleDatatableLock.Ptr != NULL);
    for (i = 0; i < MAX_VIEWS - 1 && World.Ranges[i] != Entry; i++);
    HOST_CHECK(World.Ranges[i] == Entry);
    return &World.Ranges[i];
}
VOID LdrpInsertImageRange(PLDR_DATA_TABLE_ENTRY Entry) { *RangeOf(NULL) = Entry; }
VOID LdrpRemoveImageRange(PLDR_DATA_TABLE_ENTRY Entry) { *RangeOf(Entry) = NULL; }
PLDR_DATA_TABLE_ENTRY LdrpFindImageByAddress(PVOID Address)
{
    ULONG i;

    for (i = 0; i < MAX_VIEWS; i++)
    {
        if (World.Ranges[i] && (ULONG_PTR)Address - (ULONG_PTR)World.Ranges[i]->DllBase < World.Ranges[i]->SizeOfImage)
            return World.Ranges[i];
    }
    return NULL;
}
BOOLEAN NTAPI LdrpEntry(PVOID Base, ULONG Reason, PVOID Context) { return TRUE; }
NTSTATUS LdrpArchApplyImageView(PVOID Base)
{
    return FindView(Base)->File->ViewStatus;
}
VOID LdrpArchUnregisterScp(PLDR_DATA_TABLE_ENTRY Entry) { }
VOID LdrpArchSnapExport(PVOID ExportBase, PVOID ImportBase, PULONG_PTR Function) { }
#ifndef HOST_REAL_START
VOID NTAPI LdrpReleaseTlsData(PLDR_DATA_TABLE_ENTRY Entry) { AddEvent('t', Entry); }
#endif
VOID NTAPI AVrfDllUnloadNotification(PLDR_DATA_TABLE_ENTRY Entry) { AddEvent('v', Entry); }
VOID NTAPI LdrpRecordUnloadEvent(PLDR_DATA_TABLE_ENTRY Entry)
{
    World.Unloads++;
    World.Unloaded = Entry->DllBase;
    AddEvent('r', Entry);
}
BOOLEAN NTAPI LdrpUnloadAlternateResourceModule(PVOID Base)
{
    strcat(World.Events, "a ");
    return FALSE;
}
BOOLEAN NTAPI LdrpFlushAlternateResourceModules(VOID)
{
    strcat(World.Events, "f ");
    return TRUE;
}
PRTL_ACTIVATION_CONTEXT_STACK_FRAME FASTCALL
RtlActivateActivationContextUnsafeFast(PRTL_CALLER_ALLOCATED_ACTIVATION_CONTEXT_STACK_FRAME_EXTENDED Frame, PVOID Context)
{
    HOST_CHECK(World.ActiveContext == NULL && Frame->Size == sizeof(*Frame));
    HOST_CHECK(Frame->Format == RTL_CALLER_ALLOCATED_ACTIVATION_CONTEXT_STACK_FRAME_FORMAT_WHISTLER);
    World.ActiveContext = Context;
    return NULL;
}
VOID FASTCALL RtlDeactivateActivationContextUnsafeFast(PRTL_CALLER_ALLOCATED_ACTIVATION_CONTEXT_STACK_FRAME_EXTENDED Frame)
{
    World.ActiveContext = NULL;
}
VOID LdrpGuardInvalidateModuleCache(VOID) { }
#ifndef HOST_REAL_START
VOID NTAPI LdrpValidateImageForMp(PLDR_DATA_TABLE_ENTRY Entry) { }
#endif
NTSTATUS NTAPI LdrpProcessLoadConfig(PLDR_DATA_TABLE_ENTRY Entry) { return World.LoadConfigStatus; }
VOID NTAPI LdrpSendDllNotifications(PLDR_DATA_TABLE_ENTRY Entry, ULONG Reason)
{
    World.Notifications += Reason == LDR_DLL_NOTIFICATION_REASON_LOADED;
    AddEvent(Reason == LDR_DLL_NOTIFICATION_REASON_LOADED ? 'l' : 'u', Entry);
    if (Reason == LDR_DLL_NOTIFICATION_REASON_UNLOADED && World.Unloading)
        World.Unloading(Entry);
}
#ifdef HOST_REAL_IMPORTS
NTSTATUS NTAPI RtlGetActiveActivationContext(PVOID *Context)
{
    *Context = NULL;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI NtProtectVirtualMemory(HANDLE Process, PVOID *Base, PSIZE_T Size, ULONG Protection, PULONG Old)
{
    return ZwProtectVirtualMemory(Process, Base, Size, Protection, Old);
}
NTSTATUS LdrpEnableAddressTakenImports(PLDR_DATA_TABLE_ENTRY Entry) { return STATUS_SUCCESS; }
#else
NTSTATUS NTAPI LdrpWalkImportDescriptor(LPWSTR DllPath, PLDR_DATA_TABLE_ENTRY Entry)
{
    World.ImportWalks++;
    if (World.WalkingImports)
        World.WalkingImports(Entry);
    return World.ImportStatus;
}
#endif
#ifndef HOST_REAL_START
NTSTATUS NTAPI LdrpRunInitializeRoutines(PCONTEXT Context)
{
    PLIST_ENTRY Head = &World.Ldr.InInitializationOrderModuleList, Link;
    PLDR_DATA_TABLE_ENTRY Entry;

    World.InitRuns++;
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InInitializationOrderLinks);
        LdrpMarkInitializationScheduled(Entry);
        if (Entry->DdagNode->State > LdrModulesUnloading)
            Entry->DdagNode->State = LdrModulesReadyToRun;
    }
    return World.InitStatus;
}
NTSTATUS LdrpInitializePendingModule(PLDR_DATA_TABLE_ENTRY Entry) { return World.InitStatus; }
#endif
NTSTATUS LdrpEnableCfgExport(PVOID Address)
{
    World.CfgExports++;
    return STATUS_SUCCESS;
}
#ifndef HOST_REAL_IMPORTS
NTSTATUS NTAPI LdrpSnapThunk(PVOID ExportBase, PVOID ImportBase, PIMAGE_THUNK_DATA Original, PIMAGE_THUNK_DATA Thunk,
                             PIMAGE_EXPORT_DIRECTORY Exports, ULONG Size, BOOLEAN Static, LPSTR DllName, PWSTR DllPath,
                             BOOLEAN LookupOnly, PLDR_DATA_TABLE_ENTRY StaticImporter, PVOID ForwarderOwner)
{
    World.Snaps++;
    World.LookupSnaps += LookupOnly;
    World.ExportOrdinal = Original->u1.Ordinal;
    if (World.SnapRaises)
        *(volatile ULONG *)BAD = 0;
    if (LookupOnly && World.SnapStatus == STATUS_RETRY)
    {
        Thunk->u1.Function = 0xDEAD;
        return STATUS_RETRY;
    }
    if (World.SnapStatus != STATUS_SUCCESS && World.SnapStatus != STATUS_RETRY)
        return World.SnapStatus;
    if (World.FindExport)
    {
        Thunk->u1.Function = (ULONG_PTR)World.FindExport(ExportBase, (PCSTR)((PIMAGE_IMPORT_BY_NAME)((PUCHAR)ImportBase + Original->u1.AddressOfData))->Name);
        return Thunk->u1.Function ? STATUS_SUCCESS : STATUS_ENTRYPOINT_NOT_FOUND;
    }
    Thunk->u1.Function = (ULONG_PTR)ExportBase + 0x1020;
    return STATUS_SUCCESS;
}
#endif

/* NAMES *********************************************************************/

NTSTATUS NTAPI RtlHashUnicodeString(PCUNICODE_STRING Text, BOOLEAN CaseInsensitive, ULONG Algorithm, PULONG Hash)
{
    ULONG i;

    for (*Hash = 0, i = 0; i < Text->Length / sizeof(WCHAR); i++)
        *Hash = *Hash * 65599 + RtlUpcaseUnicodeChar(Text->Buffer[i]);
    return STATUS_SUCCESS;
}
static NTSTATUS FindInContext(BOOLEAN System, PCUNICODE_STRING Name, PACTCTX_SECTION_KEYED_DATA Data)
{
    if (!NT_SUCCESS(World.ContextStatus) || !World.ContextName || World.ContextIsSystem != System || !IsText(Name, World.ContextName))
        return NT_SUCCESS(World.ContextStatus) ? STATUS_SXS_KEY_NOT_FOUND : World.ContextStatus;
    if (Data)
    {
        World.ContextReleases--;
        *Data = World.ContextData;
        Data->hActCtx = (HANDLE)0xAC;
    }
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI RtlFindActivationContextSectionString(ULONG Flags, const GUID *Extension, ULONG Section, PCUNICODE_STRING Name, PVOID Data)
{
    HOST_CHECK(Section == ACTIVATION_CONTEXT_SECTION_DLL_REDIRECTION);
    return FindInContext(FALSE, Name, Data);
}
NTSTATUS RtlpFindSystemDllRedirection(PCUNICODE_STRING Name, PACTCTX_SECTION_KEYED_DATA Data)
{
    return FindInContext(TRUE, Name, Data);
}
VOID NTAPI RtlReleaseActivationContext(HANDLE Context)
{
    World.ContextReleases += Context == (HANDLE)0xAC;
}
/* Each character stands for itself; the null has to fit too */
NTSTATUS NTAPI RtlUnicodeStringToAnsiString(PANSI_STRING Target, PCUNICODE_STRING Source, BOOLEAN Allocate)
{
    ULONG Length = Source->Length / sizeof(WCHAR), i;

    HOST_CHECK(!Allocate);
    Target->Length = min(Length, Target->MaximumLength - 1);
    for (i = 0; i < Target->Length; i++) Target->Buffer[i] = (CHAR)Source->Buffer[i];
    Target->Buffer[i] = 0;
    return i < Length ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}
NTSTATUS NTAPI RtlAnsiStringToUnicodeString(PUNICODE_STRING Target, PCANSI_STRING Source, BOOLEAN Allocate)
{
    ULONG i;

    if (Allocate)
    {
        Target->MaximumLength = (Source->Length + 1) * sizeof(WCHAR);
        Target->Buffer = RtlAllocateHeap(World.Peb.ProcessHeap, 0, Target->MaximumLength);
        if (!Target->Buffer)
            return STATUS_NO_MEMORY;
    }
    if ((Source->Length + 1) * sizeof(WCHAR) > Target->MaximumLength)
        return STATUS_BUFFER_OVERFLOW;
    for (i = 0; i < Source->Length; i++) Target->Buffer[i] = (UCHAR)Source->Buffer[i];
    Target->Buffer[i] = 0;
    Target->Length = Source->Length * sizeof(WCHAR);
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI RtlDuplicateUnicodeString(ULONG Flags, PCUNICODE_STRING Source, PUNICODE_STRING Target)
{
    HOST_CHECK(Flags == (RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE | RTL_DUPLICATE_UNICODE_STRING_ALLOCATE_NULL_STRING));
    if (Source->Length + sizeof(WCHAR) > MAXUSHORT)
        return STATUS_NAME_TOO_LONG;
    Target->Length = Source->Length;
    Target->MaximumLength = Source->Length + sizeof(WCHAR);
    Target->Buffer = RtlAllocateHeap(World.Peb.ProcessHeap, 0, Target->MaximumLength);
    if (!Target->Buffer)
        return STATUS_NO_MEMORY;
    memcpy(Target->Buffer, Source->Buffer, Source->Length);
    Target->Buffer[Source->Length / sizeof(WCHAR)] = 0;
    return STATUS_SUCCESS;
}
BOOLEAN NTAPI RtlCreateUnicodeStringFromAsciiz(PUNICODE_STRING Target, PCSTR Source)
{
    ANSI_STRING Text;

    RtlInitAnsiString(&Text, Source);
    return NT_SUCCESS(RtlAnsiStringToUnicodeString(Target, &Text, TRUE));
}
/* The only variable is R */
NTSTATUS NTAPI RtlExpandEnvironmentStrings_U(PWSTR Environment, PUNICODE_STRING Source, PUNICODE_STRING Target, PULONG Length)
{
    static const WCHAR Value[] = L"C:\\Env";
    WCHAR Text[512];
    ULONG i, j, Used = 0;

    for (i = 0; i < Source->Length / sizeof(WCHAR); i++)
    {
        if (Source->Buffer[i] == L'%')
        {
            for (j = 0; Value[j]; j++) Text[Used++] = Value[j];
            i += 2;
        }
        else
            Text[Used++] = Source->Buffer[i];
    }
    Text[Used++] = 0;
    if (Length)
        *Length = Used * sizeof(WCHAR);
    if (Used * sizeof(WCHAR) > Target->MaximumLength)
        return STATUS_BUFFER_TOO_SMALL;
    memcpy(Target->Buffer, Text, Used * sizeof(WCHAR));
    Target->Length = (Used - 1) * sizeof(WCHAR);
    return STATUS_SUCCESS;
}
#ifndef HOST_REAL_PATHS
BOOLEAN NTAPI RtlDoesFileExists_UStr(PUNICODE_STRING Path)
{
    ULONG i;

    for (i = 0; i < World.FileCount && !IsText(Path, World.Files[i].Path); i++);
    World.Queries++;
    return i < World.FileCount && (World.Files[i].QueryStatus == STATUS_SUCCESS ||
           World.Files[i].QueryStatus == STATUS_SHARING_VIOLATION || World.Files[i].QueryStatus == STATUS_ACCESS_DENIED);
}
BOOLEAN NTAPI RtlDoesFileExists_U(PCWSTR Path)
{
    UNICODE_STRING Name;

    return NT_SUCCESS(RtlInitUnicodeStringEx(&Name, Path)) && RtlDoesFileExists_UStr(&Name);
}
NTSTATUS NTAPI RtlDosPathNameToNtPathName_U_WithStatus(PCWSTR Path, PUNICODE_STRING NtName, PCWSTR *FilePart, PRTL_RELATIVE_NAME_U Relative)
{
    static WCHAR Text[0x8000];
    ULONG Length = RtlGetFullPathName_U(Path, sizeof(Text), Text, NULL), Skip;

    HOST_CHECK(!FilePart && !Relative);
    if (!Length || Length >= sizeof(Text))
        return Length ? STATUS_NAME_TOO_LONG : STATUS_OBJECT_NAME_INVALID;
    Skip = Text[0] == L'\\' ? 4 * sizeof(WCHAR) : 0;
    NtName->Length = 4 * sizeof(WCHAR) + Length - Skip;
    NtName->MaximumLength = NtName->Length + sizeof(WCHAR);
    NtName->Buffer = RtlAllocateHeap(World.Peb.ProcessHeap, 0, NtName->MaximumLength);
    if (!NtName->Buffer)
        return STATUS_NO_MEMORY;
    memcpy(NtName->Buffer, L"\\??\\", 4 * sizeof(WCHAR));
    memcpy(NtName->Buffer + 4, (PUCHAR)Text + Skip, Length - Skip + sizeof(WCHAR));
    return STATUS_SUCCESS;
}
#endif

/* SET-UP ********************************************************************/

/* What belongs to the files, and goes with them */
static PVOID Owned[2 * MAX_FILES];

static void FreeFiles(void)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Owned); i++)
    {
        free(Owned[i]);
        Owned[i] = NULL;
    }
}

static WCHAR *CopyText(PCWSTR Text)
{
    SIZE_T Size = (Characters(Text) + 1) * sizeof(WCHAR);

    return memcpy(malloc(Size), Text, Size);
}

static PIMAGE NewImage(ULONG Stamp)
{
    static const ULONG Characteristics[] = {
        IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ, IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE, IMAGE_SCN_MEM_READ, IMAGE_SCN_MEM_READ };
    PIMAGE Image = calloc(1, IMAGE_SIZE);
    ULONG i;

    Image->Dos.e_magic = IMAGE_DOS_SIGNATURE;
    Image->Dos.e_lfanew = FIELD_OFFSET(IMAGE, Nt);
    Image->Nt.Signature = IMAGE_NT_SIGNATURE;
    Image->Nt.FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64;
    Image->Nt.FileHeader.NumberOfSections = RTL_NUMBER_OF(Image->Sections);
    Image->Nt.FileHeader.TimeDateStamp = Stamp;
    Image->Nt.FileHeader.SizeOfOptionalHeader = sizeof(Image->Nt.OptionalHeader);
    Image->Nt.FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL;
    Image->Nt.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    Image->Nt.OptionalHeader.AddressOfEntryPoint = ENTRY_RVA;
    Image->Nt.OptionalHeader.ImageBase = 0x180000000;
    Image->Nt.OptionalHeader.SizeOfImage = IMAGE_SIZE;
    Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT] = (IMAGE_DATA_DIRECTORY){ 0x3000, 0x100 };
    Image->Nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC] = (IMAGE_DATA_DIRECTORY){ 0x4000, 0x10 };
    for (i = 0; i < RTL_NUMBER_OF(Image->Sections); i++)
    {
        Image->Sections[i].VirtualAddress = (i + 1) * 0x1000;
        Image->Sections[i].SizeOfRawData = 0x1000;
        Image->Sections[i].Characteristics = Characteristics[i];
    }
    return Image;
}

static PFAKE_FILE AddFile(PCWSTR Path)
{
    PFAKE_FILE File = &World.Files[World.FileCount++];

    HOST_CHECK(World.FileCount <= MAX_FILES);
    memset(File, 0, sizeof(*File));
    Owned[World.FileCount - 1] = File->Path = CopyText(Path);
    Owned[MAX_FILES + World.FileCount - 1] = File->Image = NewImage(World.FileCount);
    File->HasCode = TRUE;
    return File;
}

static void Reset(void)
{
    static WCHAR DefaultPath[] = L"C:\\App;" SYSTEM_DIRECTORY;
    static PIMAGE Program;
    ULONG i;

    for (i = 0; i < MAX_VIEWS; i++)
    {
        if (World.Views[i].Base)
            munmap(World.Views[i].Base, IMAGE_SIZE);
    }
    FreeFiles();
    memset(&World, 0, sizeof(World));
    memset(&LdrpLoaderLock, 0, sizeof(LdrpLoaderLock));
    LdrpModuleDatatableLock.Ptr = NULL;

    World.Teb.NtTib.Self = &World.Teb.NtTib;
    World.Teb.ProcessEnvironmentBlock = &World.Peb;
    World.Teb.ClientId.UniqueThread = (HANDLE)0x44;
    World.Teb.RealClientId = World.Teb.ClientId;
    RtlInitEmptyUnicodeString(&World.Teb.StaticUnicodeString, World.Teb.StaticUnicodeBuffer, sizeof(World.Teb.StaticUnicodeBuffer));
    World.Peb.Ldr = &World.Ldr;
    World.Peb.ProcessHeap = (PVOID)0x4EA0;
    World.Peb.ProcessParameters = &World.Parameters;
    World.Peb.FastPebLock = &World.PebLock;
    World.Peb.LoaderLock = &LdrpLoaderLock;
    World.Peb.OSMajorVersion = 10;
    if (!Program)
        Program = NewImage(0);
    Program->Nt.OptionalHeader.MajorSubsystemVersion = 10;
    World.Peb.ImageBaseAddress = Program;
    LdrpHeap = World.Peb.ProcessHeap;
    InitializeListHead(&World.Ldr.InLoadOrderModuleList);
    InitializeListHead(&World.Ldr.InMemoryOrderModuleList);
    InitializeListHead(&World.Ldr.InInitializationOrderModuleList);
    for (i = 0; i < LDR_HASH_TABLE_ENTRIES; i++)
        InitializeListHead(&LdrpHashTable[i]);
    memcpy(World.CurrentDirectory, L"C:\\Work\\", sizeof(L"C:\\Work\\"));
    RtlInitUnicodeString(&World.Parameters.CurrentDirectory.DosPath, World.CurrentDirectory);
    RtlInitUnicodeString(&World.Parameters.ImagePathName, L"C:\\App\\app.exe");
    World.Parameters.Flags = RTL_USER_PROCESS_PARAMETERS_NORMALIZED;
    memcpy(SharedUserData->NtSystemRoot, SYSTEM_ROOT, sizeof(SYSTEM_ROOT));

    RtlInitUnicodeString(&LdrpDefaultPath, DefaultPath);
    RtlInitUnicodeString(&LdrpKnownDllPath, SYSTEM_DIRECTORY);
    LdrpKnownDllObjectDirectory = KNOWN_DLLS;
    LdrpLoadedDllHandleCache = LdrpGetModuleHandleCache = LdrpNtDllDataTableEntry = NULL;
    LdrpInLdrInit = FALSE;
    LdrpLdrDatabaseIsSetup = TRUE;
    LdrpShutdownInProgress = FALSE;
    LdrpFatalHardErrorCount = 0;
    LdrpActiveUnloadCount = 0;
    LdrpTopLevelDllBeingLoaded = NULL;
    LdrpManifestProberRoutine = NULL;
    LdrpCreateActCtxLanguageW = NULL;
    LdrpReleaseActCtxW = NULL;
    g_ShimsEnabled = FALSE;
}

/* The data of an activation context section, with room for names behind the structures */
static struct
{
    ACTIVATION_CONTEXT_DATA_DLL_REDIRECTION Redirection;
    ACTIVATION_CONTEXT_DATA_DLL_REDIRECTION_PATH_SEGMENT Segments[2];
    ACTIVATION_CONTEXT_DATA_ASSEMBLY_INFORMATION Assembly;
    WCHAR Texts[4][400];
} Section;

static ULONG SetText(ULONG Index, PCWSTR Text)
{
    ULONG Length = Characters(Text);

    memcpy(Section.Texts[Index], Text, (Length + 1) * sizeof(WCHAR));
    return Length * sizeof(WCHAR);
}

/* Name is redirected by the context of the program, or by the system default one */
static void SetContext(PCWSTR Name, BOOLEAN System, PCWSTR Manifest, PCWSTR Directory, PCWSTR LoadFrom, ULONG Flags)
{
    memset(&Section, 0, sizeof(Section));
    Section.Redirection.Size = sizeof(Section.Redirection);
    Section.Redirection.Flags = Flags;
    Section.Assembly.Size = sizeof(Section.Assembly);
    if (Manifest)
        Section.Assembly.ManifestPathLength = SetText(0, Manifest);
    Section.Assembly.ManifestPathOffset = FIELD_OFFSET(typeof(Section), Texts[0]);
    if (Directory)
        Section.Assembly.AssemblyDirectoryNameLength = SetText(1, Directory);
    Section.Assembly.AssemblyDirectoryNameOffset = FIELD_OFFSET(typeof(Section), Texts[1]);
    if (LoadFrom)
    {
        Section.Redirection.PathSegmentCount = 1;
        Section.Redirection.PathSegmentOffset = FIELD_OFFSET(typeof(Section), Segments);
        Section.Segments[0].Length = SetText(2, LoadFrom);
        Section.Segments[0].Offset = FIELD_OFFSET(typeof(Section), Texts[2]);
        Section.Redirection.TotalPathLength = Section.Segments[0].Length;
    }
    World.ContextName = Name;
    World.ContextIsSystem = System;
    World.ContextData.cbSize = sizeof(World.ContextData);
    World.ContextData.ulDataFormatVersion = 1;
    World.ContextData.lpData = &Section.Redirection;
    World.ContextData.ulLength = sizeof(Section.Redirection);
    World.ContextData.lpSectionBase = &Section;
    World.ContextData.ulSectionTotalLength = sizeof(Section);
    World.ContextData.AssemblyMetadata.lpInformation = &Section.Assembly;
    World.ContextData.AssemblyMetadata.lpSectionBase = &Section;
    World.ContextData.AssemblyMetadata.ulSectionLength = sizeof(Section);
}

static PLDR_DATA_TABLE_ENTRY EntryOf(PVOID Base)
{
    PLDR_DATA_TABLE_ENTRY Entry;

    return Base && LdrpCheckForLoadedDllHandle(Base, &Entry) ? Entry : NULL;
}

/* Loads with the loader lock held, as LdrLoadDll does */
static NTSTATUS LoadWith(BOOLEAN Redirected, PCWSTR SearchPath, PULONG Characteristics, PCWSTR Name,
                         LDR_DLL_LOAD_REASON Reason, PVOID *Base)
{
    UNICODE_STRING DllName;
    NTSTATUS Status;

    RtlInitUnicodeString(&DllName, Name);
    RtlEnterCriticalSection(&LdrpLoaderLock);
    Status = LdrpLoadDll(Redirected, (PWSTR)SearchPath, Characteristics, &DllName, Base, TRUE, Reason, NULL);
    RtlLeaveCriticalSection(&LdrpLoaderLock);
    return Status;
}
static NTSTATUS Load(PCWSTR SearchPath, PCWSTR Name, PVOID *Base)
{
    return LoadWith(FALSE, SearchPath, NULL, Name, LoadReasonDynamicLoad, Base);
}

/* Nothing of a call that failed is left */
static void CheckNothingLeft(LONG Blocks)
{
    HOST_CHECK(World.Blocks == Blocks);
    HOST_CHECK(World.Handles == 0);
    HOST_CHECK(World.Mapped == 0);
    HOST_CHECK(IsListEmpty(&World.Ldr.InLoadOrderModuleList));
    HOST_CHECK(IsListEmpty(&World.Ldr.InMemoryOrderModuleList));
    HOST_CHECK(IsListEmpty(&World.Ldr.InInitializationOrderModuleList));
    HOST_CHECK(LdrpLoaderLock.RecursionCount == 0);
    HOST_CHECK(LdrpModuleDatatableLock.Ptr == NULL);
}

/* There when the test runs with leak detection: the case leaves without the check that comes at the end of a process */
extern int __lsan_do_recoverable_leak_check(void) __attribute__((weak));

/* A case that ends early counts as one failure and does not keep the next ones from running */
static void RunCase(PCSTR Name, void (*Case)(void))
{
    static unsigned int *Shared;
    int Status;
    pid_t Child;

    if (!Shared)
        Shared = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    Shared[0] = Shared[1] = 0;
    fflush(NULL);
    Child = fork();
    if (!Child)
    {
        HostChecks = HostCheckFailures = 0;
        Case();
        FreeFiles();
        if (__lsan_do_recoverable_leak_check)
            HOST_CHECK_MSG(__lsan_do_recoverable_leak_check() == 0, "%s leaks", Name);
        Shared[0] = HostChecks;
        Shared[1] = HostCheckFailures;
        fflush(NULL);
        _exit(0);
    }
    waitpid(Child, &Status, 0);
    HostChecks += Shared[0];
    HostCheckFailures += Shared[1];
    if (!WIFEXITED(Status) || WEXITSTATUS(Status))
    {
        HostChecks++;
        HostCheckFailures++;
        fprintf(stderr, "check failed: %s ended early with status %#x\n", Name, Status);
    }
}
#define RUN(Case) RunCase(#Case, Case)
