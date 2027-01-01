/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Initializing the modules of a load, each one after the modules it imports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrstart.h>

#define NDEBUG
#include <debug.h>

extern PTEB LdrpTopLevelDllBeingLoadedTeb;

/* The modules whose turn it is in this load, in initialization order */
typedef struct _LDRP_ATTACH_LIST
{
    PLDR_DATA_TABLE_ENTRY *Entries;
    ULONG Count;
    BOOLEAN OuterPending;
    PLDR_DATA_TABLE_ENTRY Inline[16];
} LDRP_ATTACH_LIST, *PLDRP_ATTACH_LIST;

PLDR_DATA_TABLE_ENTRY LdrpCurrentDllInitializer;
NTSTATUS (WINAPI *Kernel32ProcessInitPostImportFunction)(VOID);

/* The DLLs that start with the process are given its initial context */
static PCONTEXT LdrpProcessInitContext;

/* The node is ready when all of its modules are */
static
VOID
LdrpPublishInitializedNode(
    _In_ PLDR_DDAG_NODE Node)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    PLIST_ENTRY Link;

    if (Node->State < LdrModulesMapping || Node->State == LdrModulesReadyToRun)
        return;
    for (Link = Node->Modules.Flink; Link != &Node->Modules; Link = Link->Flink)
    {
        LdrEntry = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, NodeModuleLink);
        if (!LdrpIsModuleReady(LdrEntry) ||
            (LdrEntry->Flags & (LDRP_IMAGE_DLL | LDRP_PROCESS_ATTACH_CALLED)) == LDRP_IMAGE_DLL)
        {
            return;
        }
    }
    WriteRelease((volatile LONG *)&Node->State, LdrModulesReadyToRun);
}

static
VOID
LdrpBreakOnDllLoad(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PPEB Peb = NtCurrentPeb();
    ULONG Break = 0;

    if (!Peb->BeingDebugged && !Peb->ReadImageFileExecOptions)
        return;
    if (!NT_SUCCESS(LdrQueryImageFileExecutionOptions(&LdrEntry->BaseDllName, L"BreakOnDllLoad", REG_DWORD, &Break,
                                                      sizeof(Break), NULL)) || Break == 0)
    {
        return;
    }
    if (ShowSnaps)
        DPRINT1("LDR: %wZ loaded, about to call its entry point %p\n", &LdrEntry->BaseDllName, LdrEntry->EntryPoint);
    DbgBreakPoint();
}

static
NTSTATUS
LdrpAttachModule(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _In_opt_ PCONTEXT Context)
{
    RTL_CALLER_ALLOCATED_ACTIVATION_CONTEXT_STACK_FRAME_EXTENDED Frame;
    PLDR_DATA_TABLE_ENTRY OuterInitializer = LdrpCurrentDllInitializer;
    BOOLEAN Completed = FALSE, Attached = FALSE;

    ASSERT(LdrpInLdrInit || LdrpOwnsLoaderLock());
    ASSERT((LdrEntry->Flags & (LDRP_IMAGE_DLL | LDRP_PROCESS_ATTACH_CALLED)) == LDRP_IMAGE_DLL);

    LdrpBreakOnDllLoad(LdrEntry);
    if (ShowSnaps)
        DPRINT1("LDR: Calling the entry point %p of %wZ\n", LdrEntry->EntryPoint, &LdrEntry->BaseDllName);

    RtlZeroMemory(&Frame, sizeof(Frame));
    Frame.Size = sizeof(Frame);
    Frame.Format = RTL_CALLER_ALLOCATED_ACTIVATION_CONTEXT_STACK_FRAME_FORMAT_WHISTLER;
    RtlActivateActivationContextUnsafeFast(&Frame, LdrEntry->EntryPointActivationContext);
    LdrpCurrentDllInitializer = LdrEntry;
    LdrEntry->DdagNode->State = LdrModulesInitializing;
    _SEH2_TRY
    {
        Attached = LdrpCallProcessCallbacks(LdrEntry, DLL_PROCESS_ATTACH, Context, &Completed);
    }
    _SEH2_FINALLY
    {
        RtlDeactivateActivationContextUnsafeFast(&Frame);
        LdrpCurrentDllInitializer = OuterInitializer;
    }
    _SEH2_END;

    /* Only a module whose entry point returned is told about its end */
    if (Completed)
        InterlockedOr((PLONG)&LdrEntry->Flags, LDRP_PROCESS_ATTACH_CALLED);
    if (Attached)
    {
        LdrpPublishInitializedNode(LdrEntry->DdagNode);
        return STATUS_SUCCESS;
    }

    InterlockedOr((PLONG)&LdrEntry->Flags, LDRP_PROCESS_ATTACH_FAILED);
    WriteRelease((volatile LONG *)&LdrEntry->DdagNode->State, LdrModulesInitError);
    DPRINT1("LDR: %wZ failed to initialize (%p)\n", &LdrEntry->BaseDllName, LdrEntry->EntryPoint);
    return STATUS_DLL_INIT_FAILED;
}

static
PCONTEXT
LdrpGetAttachContext(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    return LdrEntry->ProcessStaticImport ? LdrpProcessInitContext : NULL;
}

static
PLDR_DDAG_NODE
LdrpDependencyOfLink(
    _In_ PSINGLE_LIST_ENTRY Link)
{
    return CONTAINING_RECORD(Link, LDR_DEPENDENCY_RECORD, DependencyLink)->DependencyNode;
}

/* The graph can change when an entry point runs, so the caller gets a copy to free from the loader heap */
static
NTSTATUS
LdrpCollectImports(
    _In_ PLDR_DDAG_NODE Owner,
    _Outptr_result_buffer_maybenull_(*Count) PLDR_DATA_TABLE_ENTRY **Imports,
    _Out_ PULONG Count)
{
    PSINGLE_LIST_ENTRY Tail, Link;
    PLDR_DDAG_NODE Node;
    PLIST_ENTRY Module;
    ULONG Total = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    *Imports = NULL;
    *Count = 0;
    RtlAcquireSRWLockShared(&LdrpModuleDatatableLock);
    Tail = Owner->Dependencies.Tail;
    for (Link = Tail; Link != NULL; Link = Link->Next == Tail ? NULL : Link->Next)
    {
        Node = LdrpDependencyOfLink(Link);
        for (Module = Node->Modules.Flink; Module != &Node->Modules; Module = Module->Flink)
            Total++;
    }
    if (Total != 0)
    {
        *Imports = RtlAllocateHeap(LdrpHeap, 0, Total * sizeof(**Imports));
        if (*Imports == NULL)
            Status = STATUS_NO_MEMORY;
    }
    if (*Imports != NULL)
    {
        /* The list is a ring whose tail comes last */
        Link = Tail;
        do
        {
            Link = Link->Next;
            Node = LdrpDependencyOfLink(Link);
            for (Module = Node->Modules.Flink; Module != &Node->Modules; Module = Module->Flink)
                (*Imports)[(*Count)++] = CONTAINING_RECORD(Module, LDR_DATA_TABLE_ENTRY, NodeModuleLink);
        } while (Link != Tail);
    }
    RtlReleaseSRWLockShared(&LdrpModuleDatatableLock);
    return Status;
}

static
BOOLEAN
LdrpIsInAttachList(
    _In_ const LDRP_ATTACH_LIST *List,
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    ULONG i;

    for (i = 0; i < List->Count && List->Entries[i] != LdrEntry; i++);
    return i < List->Count;
}

static
NTSTATUS
LdrpAttachPendingImports(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _In_ const LDRP_ATTACH_LIST *List);

static
NTSTATUS
LdrpAttachPendingImport(
    _In_ PLDR_DATA_TABLE_ENTRY Import,
    _In_ const LDRP_ATTACH_LIST *List)
{
    NTSTATUS Status;

    if (!LdrpIsInitializationPending(Import) || LdrpIsInAttachList(List, Import))
        return STATUS_SUCCESS;
    WriteRelease((volatile LONG *)&Import->DdagNode->State, LdrModulesInitializing);
    Status = LdrpAttachPendingImports(Import, List);
    return NT_SUCCESS(Status) ? LdrpAttachModule(Import, LdrpGetAttachContext(Import)) : Status;
}

/* A load further out scheduled these imports; they go before the module that needs them now */
static
NTSTATUS
LdrpAttachPendingImports(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _In_ const LDRP_ATTACH_LIST *List)
{
    PLDR_DATA_TABLE_ENTRY *Imports;
    PLDRP_PENDING_IMPORT Pending;
    ULONG Count, i;
    NTSTATUS Status;

    Status = LdrpCollectImports(LdrEntry->DdagNode, &Imports, &Count);
    for (i = 0; i < Count && NT_SUCCESS(Status); i++)
        Status = LdrpAttachPendingImport(Imports[i], List);
    for (Pending = *LdrpPendingImports(LdrEntry); Pending != NULL && NT_SUCCESS(Status); Pending = Pending->Next)
        Status = LdrpAttachPendingImport(Pending->Target, List);
    if (Imports != NULL)
        RtlFreeHeap(LdrpHeap, 0, Imports);
    return Status;
}

static
NTSTATUS
LdrpAttachPendingNode(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _Inout_ PBOOLEAN Blocked);

static
NTSTATUS
LdrpAttachNodeImports(
    _In_ PLDR_DDAG_NODE Node,
    _Inout_ PBOOLEAN Blocked)
{
    PLDR_DATA_TABLE_ENTRY *Imports, Module;
    PLDRP_PENDING_IMPORT Pending;
    PLIST_ENTRY Link;
    ULONG Count, i;
    NTSTATUS Status;

    Status = LdrpCollectImports(Node, &Imports, &Count);
    for (i = 0; i < Count && NT_SUCCESS(Status); i++)
        Status = LdrpAttachPendingNode(Imports[i], Blocked);
    if (Imports != NULL)
        RtlFreeHeap(LdrpHeap, 0, Imports);

    for (Link = Node->Modules.Flink; Link != &Node->Modules && NT_SUCCESS(Status); Link = Link->Flink)
    {
        Module = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, NodeModuleLink);
        for (Pending = *LdrpPendingImports(Module); Pending != NULL && NT_SUCCESS(Status); Pending = Pending->Next)
            Status = LdrpAttachPendingNode(Pending->Target, Blocked);
    }
    return Status;
}

/* A module that depends on one whose process attach is running stays pending and sets Blocked */
static
NTSTATUS
LdrpAttachPendingNode(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _Inout_ PBOOLEAN Blocked)
{
    PLIST_ENTRY Head = &NtCurrentPeb()->Ldr->InInitializationOrderModuleList, Link;
    PLDR_DDAG_NODE Node = LdrEntry->DdagNode;
    PLDR_DATA_TABLE_ENTRY Module;
    BOOLEAN ImportsBlocked = FALSE;
    LDR_DDAG_STATE State;
    NTSTATUS Status;

    if (LdrEntry->Flags & LDRP_PROCESS_ATTACH_FAILED)
        return STATUS_DLL_INIT_FAILED;
    if (!LdrpIsInitializationPending(LdrEntry))
    {
        if (Node->State == LdrModulesInitializing)
            *Blocked = TRUE;
        return STATUS_SUCCESS;
    }

    State = Node->State;
    WriteRelease((volatile LONG *)&Node->State, LdrModulesInitializing);
    Status = LdrpAttachNodeImports(Node, &ImportsBlocked);
    if (!NT_SUCCESS(Status) || ImportsBlocked)
    {
        WriteRelease((volatile LONG *)&Node->State, State);
        if (ImportsBlocked)
            *Blocked = TRUE;
        return Status;
    }

    for (Link = Head->Flink; Link != Head && NT_SUCCESS(Status); Link = Link->Flink)
    {
        Module = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InInitializationOrderLinks);
        if (Module->DdagNode == Node &&
            (Module->Flags & (LDRP_IMAGE_DLL | LDRP_PROCESS_ATTACH_CALLED | LDRP_PROCESS_ATTACH_FAILED)) == LDRP_IMAGE_DLL)
        {
            Status = LdrpAttachModule(Module, LdrpGetAttachContext(Module));
        }
    }
    return Status;
}

NTSTATUS
LdrpInitializePendingModule(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    BOOLEAN Blocked = FALSE;

    ASSERT(LdrpInLdrInit || LdrpOwnsLoaderLock());
    return LdrpIsInitializationPending(LdrEntry) ? LdrpAttachPendingNode(LdrEntry, &Blocked) : STATUS_SUCCESS;
}

static
NTSTATUS
LdrpScheduleModules(
    _Out_ PLDRP_ATTACH_LIST List)
{
    PLIST_ENTRY Head = &NtCurrentPeb()->Ldr->InInitializationOrderModuleList, Link;
    ULONG Capacity = LdrpCountUnprocessedEntries();
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    NTSTATUS Status;

    List->Entries = List->Inline;
    List->Count = 0;
    List->OuterPending = FALSE;
    if (Capacity > RTL_NUMBER_OF(List->Inline))
    {
        List->Entries = RtlAllocateHeap(LdrpHeap, 0, Capacity * sizeof(*List->Entries));
        if (List->Entries == NULL)
            return STATUS_NO_MEMORY;
    }

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        LdrEntry = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InInitializationOrderLinks);
        /* The shim engine hides the imports of the process while it loads its shims */
        if (LdrpIsModuleReady(LdrEntry) || (LdrEntry->Flags & LDRP_ENTRY_PROCESSED))
        {
            List->OuterPending |= LdrpIsInitializationPending(LdrEntry);
            continue;
        }

        if (LdrpLdrDatabaseIsSetup && (LdrEntry->Flags & LDRP_IMAGE_DLL))
        {
            Status = LdrpHandleTlsData(LdrEntry);
            if (!NT_SUCCESS(Status))
            {
                DPRINT1("LDR: No thread local storage for %wZ, status 0x%08lx\n", &LdrEntry->BaseDllName, Status);
                return Status;
            }
        }
        LdrpInitSecurityCookie(LdrEntry);
        LdrpMarkInitializationScheduled(LdrEntry);
        if (LdrEntry->Flags & LDRP_IMAGE_DLL)
        {
            ASSERT(List->Count < Capacity);
            List->Entries[List->Count++] = LdrEntry;
        }
        else
        {
            LdrpPublishInitializedNode(LdrEntry->DdagNode);
        }
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
LdrpRunPostImportRoutine(VOID)
{
    NTSTATUS (WINAPI *Routine)(VOID) = Kernel32ProcessInitPostImportFunction;
    NTSTATUS Status = STATUS_SUCCESS;

    Kernel32ProcessInitPostImportFunction = NULL;
    if (Routine != NULL)
        Status = Routine();
    if (!NT_SUCCESS(Status))
        DPRINT1("LDR: The post-import routine of kernel32 failed with status 0x%08lx\n", Status);
    return Status;
}

static
NTSTATUS
LdrpAttachScheduledModules(
    _In_ const LDRP_ATTACH_LIST *List,
    _In_opt_ PCONTEXT Context)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG i;

    for (i = 0; i < List->Count && NT_SUCCESS(Status); i++)
    {
        LdrEntry = List->Entries[i];

        /* The entry point of an earlier module may have loaded and initialized this one */
        if (LdrEntry->Flags & LDRP_PROCESS_ATTACH_FAILED)
            return STATUS_DLL_INIT_FAILED;
        if (LdrEntry->Flags & LDRP_PROCESS_ATTACH_CALLED)
            continue;

        if (List->OuterPending)
            Status = LdrpAttachPendingImports(LdrEntry, List);
        if (NT_SUCCESS(Status))
            Status = LdrpAttachModule(LdrEntry, Context);
        LdrpFreePendingImports(LdrEntry);
    }
    return Status;
}

/* Context is that of the first thread when the process starts, and NULL for every later load */
NTSTATUS
NTAPI
LdrpRunInitializeRoutines(
    _In_opt_ PCONTEXT Context)
{
    PTEB OuterTeb = LdrpTopLevelDllBeingLoadedTeb;
    LDRP_ATTACH_LIST List;
    NTSTATUS Status;

    Status = LdrpScheduleModules(&List);
    if (NT_SUCCESS(Status) && Context != NULL)
        Status = LdrpRunPostImportRoutine();
    if (NT_SUCCESS(Status))
    {
        LdrpTopLevelDllBeingLoadedTeb = NtCurrentTeb();
        if (Context != NULL)
            LdrpProcessInitContext = Context;
        Status = LdrpAttachScheduledModules(&List, Context);
        if (Context != NULL)
        {
            if (NT_SUCCESS(Status))
            {
                WriteRelease((volatile LONG *)&LdrpImageEntry->DdagNode->State, LdrModulesReadyToRun);
                if (LdrpImageEntry->TlsIndex != 0)
                    LdrpNotifyModule(LdrpImageEntry, DLL_PROCESS_ATTACH);
            }
            LdrpProcessInitContext = NULL;
        }
        LdrpTopLevelDllBeingLoadedTeb = OuterTeb;
    }

    if (List.Entries != NULL && List.Entries != List.Inline)
        RtlFreeHeap(LdrpHeap, 0, List.Entries);
    return Status;
}
