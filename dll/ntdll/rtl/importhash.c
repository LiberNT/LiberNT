/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hash of the names a program imports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <md5.h>
#define NDEBUG
#include <debug.h>

#define RTLP_IMPORT_HASH_REVISION 1

typedef struct _RTLP_IMPORT_NAME
{
    struct _RTLP_IMPORT_NAME *Next;
    struct _RTLP_IMPORT_NAME *Functions;
    PCSTR Name;
} RTLP_IMPORT_NAME, *PRTLP_IMPORT_NAME;

C_ASSERT(FIELD_OFFSET(RTLP_IMPORT_NAME, Next) == 0);

/* The order of names that differ only in case is part of the hash: a new one follows the first of them */
static
PRTLP_IMPORT_NAME
RtlpInsertImportName(
    _Inout_ PRTLP_IMPORT_NAME *Head,
    _In_ PCSTR Name)
{
    PRTLP_IMPORT_NAME Entry, *Link = Head;

    Entry = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Entry));
    if (Entry == NULL)
        return NULL;
    Entry->Name = Name;

    if (*Link != NULL && _stricmp(Name, (*Link)->Name) >= 0)
    {
        do
        {
            Link = &(*Link)->Next;
        } while (*Link != NULL && _stricmp(Name, (*Link)->Name) > 0);
    }
    Entry->Next = *Link;
    *Link = Entry;
    return Entry;
}

static
VOID
RtlpFreeImportNames(
    _In_opt_ PRTLP_IMPORT_NAME Head)
{
    PRTLP_IMPORT_NAME Entry, Function;

    while ((Entry = Head) != NULL)
    {
        Head = Entry->Next;
        while ((Function = Entry->Functions) != NULL)
        {
            Entry->Functions = Function->Next;
            RtlFreeHeap(RtlGetProcessHeap(), 0, Function);
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, Entry);
    }
}

static
NTSTATUS
RtlpCollectFunctionNames(
    _In_ PVOID Base,
    _In_ PIMAGE_NT_HEADERS Headers,
    _In_ ULONG ThunkRva,
    _Inout_ PRTLP_IMPORT_NAME Module)
{
    BOOLEAN Wide = Headers->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    ULONG Size = Wide ? sizeof(IMAGE_THUNK_DATA64) : sizeof(IMAGE_THUNK_DATA32);
    PIMAGE_IMPORT_BY_NAME Import;
    ULONGLONG Value;
    PVOID Thunk;

    for (; (Thunk = RtlImageRvaToVa(Headers, Base, ThunkRva, NULL)) != NULL; ThunkRva += Size)
    {
        Value = Wide ? *(ULONGLONG UNALIGNED *)Thunk : *(ULONG UNALIGNED *)Thunk;
        if (Value == 0)
            break;
        if (Wide ? IMAGE_SNAP_BY_ORDINAL64(Value) : IMAGE_SNAP_BY_ORDINAL32(Value))
            continue;

        Import = RtlImageRvaToVa(Headers, Base, (ULONG)Value, NULL);
        if (Import == NULL)
            break;
        if (RtlpInsertImportName(&Module->Functions, (PCSTR)Import->Name) == NULL)
            return STATUS_NO_MEMORY;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
RtlpCollectImportNames(
    _In_ PVOID Base,
    _In_ PIMAGE_NT_HEADERS Headers,
    _Inout_ PRTLP_IMPORT_NAME *Modules)
{
    PIMAGE_IMPORT_DESCRIPTOR Descriptor;
    PRTLP_IMPORT_NAME Module;
    NTSTATUS Status;
    ULONG Size;
    PCSTR Name;

    Descriptor = RtlImageDirectoryEntryToData(Base, FALSE, IMAGE_DIRECTORY_ENTRY_IMPORT, &Size);
    for (; Descriptor != NULL && Descriptor->Name != 0; Descriptor++)
    {
        Name = RtlImageRvaToVa(Headers, Base, Descriptor->Name, NULL);
        if (Name == NULL)
            break;
        Module = RtlpInsertImportName(Modules, Name);
        if (Module == NULL)
            return STATUS_NO_MEMORY;
        if (Descriptor->OriginalFirstThunk == 0)
            continue;
        Status = RtlpCollectFunctionNames(Base, Headers, Descriptor->OriginalFirstThunk, Module);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
RtlpHashImports(
    _In_ PVOID Base,
    _Out_writes_bytes_(RTL_FIELD_SIZE(MD5_CTX, digest)) PCHAR Hash)
{
    PRTLP_IMPORT_NAME Modules = NULL, Module, Function;
    PIMAGE_NT_HEADERS Headers;
    MD5_CTX Context;
    NTSTATUS Status;

    _SEH2_TRY
    {
        Headers = RtlImageNtHeader(Base);
        if (Headers == NULL)
            _SEH2_YIELD(return STATUS_RESOURCE_DATA_NOT_FOUND);

        Status = RtlpCollectImportNames(Base, Headers, &Modules);
        if (NT_SUCCESS(Status))
        {
            MD5Init(&Context);
            for (Module = Modules; Module != NULL; Module = Module->Next)
            {
                MD5Update(&Context, (const UCHAR *)Module->Name, (ULONG)strlen(Module->Name));
                for (Function = Module->Functions; Function != NULL; Function = Function->Next)
                    MD5Update(&Context, (const UCHAR *)Function->Name, (ULONG)strlen(Function->Name));
            }
            MD5Final(&Context);
            RtlCopyMemory(Hash, Context.digest, sizeof(Context.digest));
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    RtlpFreeImportNames(Modules);
    return Status;
}

NTSTATUS
NTAPI
RtlComputeImportTableHash(
    _In_ HANDLE hFile,
    _Out_ PCHAR Hash,
    _In_ ULONG ImportTableHashRevision)
{
    HANDLE Section;
    PVOID Base = NULL;
    SIZE_T Size = 0;
    NTSTATUS Status;

    if (ImportTableHashRevision != RTLP_IMPORT_HASH_REVISION)
        return STATUS_UNKNOWN_REVISION;

    Status = NtCreateSection(&Section, SECTION_MAP_READ, NULL, NULL, PAGE_READONLY, SEC_COMMIT, hFile);
    if (!NT_SUCCESS(Status))
        return STATUS_INVALID_HANDLE;

    Status = NtMapViewOfSection(Section, NtCurrentProcess(), &Base, 0, 0, NULL, &Size, ViewUnmap, 0, PAGE_READONLY);
    NtClose(Section);
    if (!NT_SUCCESS(Status))
        return Status;

    ASSERT(Base != NULL);
    Status = RtlpHashImports(Base, Hash);
    NtUnmapViewOfSection(NtCurrentProcess(), Base);
    return Status;
}
