/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Thread local storage of the modules: a vector for each thread with a block for each module
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrstart.h>

#define NDEBUG
#include <debug.h>

#define LDRP_TLS_SPARE_BLOCKS 8
#define LDRP_TLS_MINIMUM_ALIGNMENT 16
/* The IMAGE_SCN_ALIGN_ codes: 1 for one byte, and one more for each power of two */
#define LDRP_TLS_ALIGNMENT_CODE(Characteristics) (((Characteristics) >> 20) & 0xF)

/* The TEB points to Blocks */
typedef struct _LDRP_TLS_VECTOR
{
    ULONG Length;
    struct _LDRP_TLS_VECTOR *Previous;
    PVOID Blocks[ANYSIZE_ARRAY];
} LDRP_TLS_VECTOR, *PLDRP_TLS_VECTOR;

typedef struct _LDRP_TLS_MODULE
{
    LIST_ENTRY Links;
    PVOID DllBase;
    ULONG Index;
    IMAGE_TLS_DIRECTORY Directory;
} LDRP_TLS_MODULE, *PLDRP_TLS_MODULE;

/* All of this belongs to the owner of the loader lock. Threads have no vector while the length is 0. After that only
   those have none that did not start yet or have ended. */
static LIST_ENTRY LdrpTlsModules = { &LdrpTlsModules, &LdrpTlsModules };
static ULONG LdrpTlsVectorLength;
static BOOLEAN LdrpTlsIsSetup;

/* The heap block is remembered in front of the aligned one */
static
PVOID
LdrpAllocateTlsBlock(
    _In_ const LDRP_TLS_MODULE *Module)
{
    const IMAGE_TLS_DIRECTORY *Directory = &Module->Directory;
    SIZE_T DataSize = (SIZE_T)(Directory->EndAddressOfRawData - Directory->StartAddressOfRawData);
    ULONG AlignmentCode = LDRP_TLS_ALIGNMENT_CODE(Directory->Characteristics);
    SIZE_T Alignment = AlignmentCode != 0 ? (SIZE_T)1 << (AlignmentCode - 1) : 1;
    PUCHAR Memory;
    PVOID Block;

    Alignment = max(Alignment, LDRP_TLS_MINIMUM_ALIGNMENT);
    Memory = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, DataSize + Directory->SizeOfZeroFill + Alignment);
    if (Memory == NULL)
        return NULL;

    Block = (PVOID)(((ULONG_PTR)Memory + Alignment) & ~(ULONG_PTR)(Alignment - 1));
    ((PVOID *)Block)[-1] = Memory;
    RtlCopyMemory(Block, (PVOID)(ULONG_PTR)Directory->StartAddressOfRawData, DataSize);
    return Block;
}

static
VOID
LdrpFreeTlsBlock(
    _In_opt_ PVOID Block)
{
    if (Block != NULL)
        RtlFreeHeap(RtlGetProcessHeap(), 0, ((PVOID *)Block)[-1]);
}

static
PLDRP_TLS_VECTOR
LdrpAllocateTlsVector(VOID)
{
    PLDRP_TLS_VECTOR Vector;

    Vector = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY,
                             FIELD_OFFSET(LDRP_TLS_VECTOR, Blocks) + LdrpTlsVectorLength * sizeof(PVOID));
    if (Vector != NULL)
        Vector->Length = LdrpTlsVectorLength;
    return Vector;
}

/* The vectors this one replaced share its blocks */
static
VOID
LdrpFreeTlsVector(
    _In_ PLDRP_TLS_VECTOR Vector)
{
    PLDRP_TLS_VECTOR Previous;
    ULONG i;

    for (i = 0; i < Vector->Length; i++)
        LdrpFreeTlsBlock(Vector->Blocks[i]);
    for (; Vector != NULL; Vector = Previous)
    {
        Previous = Vector->Previous;
        RtlFreeHeap(RtlGetProcessHeap(), 0, Vector);
    }
}

NTSTATUS
NTAPI
LdrpAllocateTls(VOID)
{
    PTEB Thread = NtCurrentTeb();
    PLDRP_TLS_VECTOR Vector;
    PLDRP_TLS_MODULE Module;
    PLIST_ENTRY Link;

    /* The first module gives every thread a vector, and later ones keep it complete */
    if (LdrpTlsVectorLength == 0 || Thread->ThreadLocalStoragePointer != NULL)
        return STATUS_SUCCESS;

    Vector = LdrpAllocateTlsVector();
    if (Vector == NULL)
        return STATUS_NO_MEMORY;
    for (Link = LdrpTlsModules.Flink; Link != &LdrpTlsModules; Link = Link->Flink)
    {
        Module = CONTAINING_RECORD(Link, LDRP_TLS_MODULE, Links);
        Vector->Blocks[Module->Index] = LdrpAllocateTlsBlock(Module);
        if (Vector->Blocks[Module->Index] == NULL)
        {
            LdrpFreeTlsVector(Vector);
            return STATUS_NO_MEMORY;
        }
    }

    Thread->ThreadLocalStoragePointer = (PVOID)Vector->Blocks;
    return STATUS_SUCCESS;
}

/* A thread that gets a TLS module later must not find the vector that is freed here */
VOID
NTAPI
LdrpFreeTls(VOID)
{
    PTEB Teb = NtCurrentTeb();
    PVOID Blocks = (PVOID)Teb->ThreadLocalStoragePointer;

    Teb->ThreadLocalStoragePointer = NULL;
    if (Blocks != NULL)
        LdrpFreeTlsVector(CONTAINING_RECORD(Blocks, LDRP_TLS_VECTOR, Blocks));
}

/*
 * Gives a running thread its block of a new module. FALSE: there is no memory for it.
 * The thread may be reading its vector, so a longer one takes the place of the old one, which stays until the thread
 * ends. The TEB is gone when something else has ended the thread.
 */
static
BOOLEAN
LdrpSetThreadTlsBlock(
    _In_ PTEB Teb,
    _In_ const LDRP_TLS_MODULE *Module,
    _In_ BOOLEAN IsFirst)
{
    PLDRP_TLS_VECTOR Vector = NULL, Longer;
    PVOID Blocks, Block, Found = Teb;

    _SEH2_TRY
    {
        Blocks = (PVOID)Teb->ThreadLocalStoragePointer;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return TRUE);
    }
    _SEH2_END;
    if (Blocks == NULL && !IsFirst)
        return TRUE;

    Block = LdrpAllocateTlsBlock(Module);
    if (Block == NULL)
        return FALSE;

    if (Blocks != NULL)
        Vector = CONTAINING_RECORD(Blocks, LDRP_TLS_VECTOR, Blocks);
    if (Vector != NULL && Module->Index < Vector->Length)
    {
        /* What was there belonged to a module that is unloaded */
        LdrpFreeTlsBlock(InterlockedExchangePointer(&Vector->Blocks[Module->Index], Block));
        return TRUE;
    }

    Longer = LdrpAllocateTlsVector();
    if (Longer == NULL)
    {
        LdrpFreeTlsBlock(Block);
        return FALSE;
    }
    if (Vector != NULL)
        RtlCopyMemory(Longer->Blocks, Vector->Blocks, Vector->Length * sizeof(PVOID));
    Longer->Blocks[Module->Index] = Block;
    Longer->Previous = Vector;

    _SEH2_TRY
    {
        Found = InterlockedCompareExchangePointer((PVOID volatile *)&Teb->ThreadLocalStoragePointer, Longer->Blocks, Blocks);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Found = Teb;
    }
    _SEH2_END;
    if (Found != Blocks)
    {
        LdrpFreeTlsBlock(Block);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Longer);
    }
    return TRUE;
}

/* The threads are those of the process, whoever the caller impersonates */
static
HANDLE
LdrpStopImpersonating(VOID)
{
    HANDLE Token, NoToken = NULL;

    if (!NT_SUCCESS(NtOpenThreadToken(NtCurrentThread(), TOKEN_IMPERSONATE, TRUE, &Token)))
        return NULL;
    if (!NT_SUCCESS(NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &NoToken, sizeof(NoToken))))
    {
        NtClose(Token);
        return NULL;
    }
    return Token;
}

static
VOID
LdrpImpersonateAgain(
    _In_opt_ HANDLE Token)
{
    if (Token == NULL)
        return;
    NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &Token, sizeof(Token));
    NtClose(Token);
}

static
NTSTATUS
LdrpSetTlsBlocks(
    _In_ const LDRP_TLS_MODULE *Module,
    _In_ BOOLEAN IsFirst)
{
    THREAD_BASIC_INFORMATION Information;
    HANDLE Thread = NULL, Next, Token;
    BOOLEAN Done;

    Done = LdrpSetThreadTlsBlock(NtCurrentTeb(), Module, IsFirst);
    Token = LdrpStopImpersonating();
    while (Done && NT_SUCCESS(NtGetNextThread(NtCurrentProcess(), Thread, THREAD_QUERY_INFORMATION, 0, 0, &Next)))
    {
        if (Thread != NULL)
            NtClose(Thread);
        Thread = Next;
        if (NT_SUCCESS(NtQueryInformationThread(Thread, ThreadBasicInformation, &Information, sizeof(Information), NULL)) &&
            Information.ExitStatus == STATUS_PENDING && Information.TebBaseAddress != NULL &&
            Information.TebBaseAddress != (PVOID)NtCurrentTeb())
        {
            Done = LdrpSetThreadTlsBlock(Information.TebBaseAddress, Module, IsFirst);
        }
    }
    if (Thread != NULL)
        NtClose(Thread);
    LdrpImpersonateAgain(Token);
    return Done ? STATUS_SUCCESS : STATUS_NO_MEMORY;
}

static
PIMAGE_TLS_DIRECTORY
LdrpFindTlsDirectory(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PIMAGE_NT_HEADERS NtHeaders = RtlImageNtHeader(LdrEntry->DllBase);
    ULONG Size;

    if (NtHeaders == NULL || NtHeaders->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR_MAGIC)
        return NULL;
    return RtlImageDirectoryEntryToData(LdrEntry->DllBase, TRUE, IMAGE_DIRECTORY_ENTRY_TLS, &Size);
}

static
BOOLEAN
LdrpIsTlsDirectoryValid(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _In_ const IMAGE_TLS_DIRECTORY *Directory)
{
    if (!LdrpIsRangeInImage(LdrEntry, (ULONG_PTR)Directory, sizeof(*Directory)) ||
        !LdrpIsRangeInImage(LdrEntry, (ULONG_PTR)Directory->AddressOfIndex, sizeof(ULONG)) ||
        Directory->EndAddressOfRawData < Directory->StartAddressOfRawData || Directory->SizeOfZeroFill > MAXLONG)
    {
        return FALSE;
    }
    return Directory->EndAddressOfRawData == Directory->StartAddressOfRawData ||
           LdrpIsRangeInImage(LdrEntry, (ULONG_PTR)Directory->StartAddressOfRawData,
                         (SIZE_T)(Directory->EndAddressOfRawData - Directory->StartAddressOfRawData));
}

/* The lowest index no loaded module has */
static
ULONG
LdrpFindFreeTlsIndex(VOID)
{
    PLIST_ENTRY Link = LdrpTlsModules.Flink;
    ULONG Index = 0;

    while (Link != &LdrpTlsModules)
    {
        if (CONTAINING_RECORD(Link, LDRP_TLS_MODULE, Links)->Index == Index)
        {
            Index++;
            Link = LdrpTlsModules.Flink;
        }
        else
        {
            Link = Link->Flink;
        }
    }
    return Index;
}

/* The module reads its index only when every thread has a block for it */
NTSTATUS
NTAPI
LdrpHandleTlsData(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PIMAGE_TLS_DIRECTORY Directory;
    PLDRP_TLS_MODULE Module;
    BOOLEAN IsFirst = LdrpTlsVectorLength == 0;
    NTSTATUS Status;

    if (LdrEntry->TlsIndex != 0)
        return STATUS_SUCCESS;
    Directory = LdrpFindTlsDirectory(LdrEntry);
    if (Directory == NULL)
        return STATUS_SUCCESS;
    if (!LdrpIsTlsDirectoryValid(LdrEntry, Directory))
        return STATUS_INVALID_IMAGE_FORMAT;

    Module = RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(*Module));
    if (Module == NULL)
        return STATUS_NO_MEMORY;
    Module->DllBase = LdrEntry->DllBase;
    Module->Directory = *Directory;
    Module->Index = LdrpFindFreeTlsIndex();
    InsertTailList(&LdrpTlsModules, &Module->Links);
    if (Module->Index >= LdrpTlsVectorLength)
        LdrpTlsVectorLength = Module->Index + LDRP_TLS_SPARE_BLOCKS;

    Status = LdrpTlsIsSetup ? LdrpSetTlsBlocks(Module, IsFirst) : STATUS_SUCCESS;
    if (!NT_SUCCESS(Status))
    {
        if (IsFirst)
            LdrpTlsVectorLength = 0;
        RemoveEntryList(&Module->Links);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Module);
        return Status;
    }

    LdrEntry->TlsIndex = MAXUSHORT;
    InterlockedExchange((PLONG)(ULONG_PTR)Directory->AddressOfIndex, Module->Index);
    if (ShowSnaps)
        DPRINT1("LDR: %wZ has the TLS index %lu\n", &LdrEntry->BaseDllName, Module->Index);
    return STATUS_SUCCESS;
}

/* The blocks stay with their threads until another module gets the index */
VOID
NTAPI
LdrpReleaseTlsData(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PLDRP_TLS_MODULE Module;
    PLIST_ENTRY Link;

    if (LdrEntry->TlsIndex == 0)
        return;
    LdrEntry->TlsIndex = 0;
    for (Link = LdrpTlsModules.Flink; Link != &LdrpTlsModules; Link = Link->Flink)
    {
        Module = CONTAINING_RECORD(Link, LDRP_TLS_MODULE, Links);
        if (Module->DllBase == LdrEntry->DllBase)
        {
            RemoveEntryList(&Module->Links);
            RtlFreeHeap(RtlGetProcessHeap(), 0, Module);
            return;
        }
    }
}

/* The image comes first in load order and gets index 0 */
NTSTATUS
NTAPI
LdrpInitializeTls(VOID)
{
    PLIST_ENTRY Head = &NtCurrentPeb()->Ldr->InLoadOrderModuleList, Link;
    NTSTATUS Status;

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        Status = LdrpHandleTlsData(CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks));
        if (!NT_SUCCESS(Status))
            return Status;
    }
    LdrpTlsIsSetup = TRUE;
    return LdrpAllocateTls();
}
