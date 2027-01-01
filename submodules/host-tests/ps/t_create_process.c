/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A process is made without going through a handle its creator can change, and a creator that is told of a
 *              failure is left with neither the process nor a handle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "threadhost.h"
#include <sys/mman.h>

#define ENTRY_POINT ((PVOID)(ULONG_PTR)0x401000)

LIST_ENTRY PsActiveProcessHead = { &PsActiveProcessHead, &PsActiveProcessHead };
EX_PUSH_LOCK PspActiveProcessLock;
PEPROCESS PsInitialSystemProcess;
HANDLE PspInitialSystemProcessHandle = SYSTEM_HANDLE;
KAFFINITY_EX KeActiveProcessors = { .Bitmap = { ALL_PROCESSORS } };
ULONG KiProcessorSetWords = 1;

static ULONG64 Token;
static PEB Peb;
static struct _PEB32 *Peb32 = (struct _PEB32 *)&Peb;
static KI_PROCESS_AFFINITY SystemAffinity;
static USHORT Machine;
static struct { SIZE_T TotalLength; PS_ATTRIBUTE Attributes[3]; } List;
static WCHAR ImageName[] = L"\\??\\C:\\a.exe";
static GROUP_AFFINITY Nowhere;
/* The processors the image asks for, those the process got, and how often both PEBs were written after that */
static KAFFINITY ImageMask, GivenMask;
static ULONG PebWrites;
static ULONG PolicyChecks;

typedef struct _OUTPUTS
{
    HANDLE Process;
    HANDLE Thread;
    PS_CREATE_INFO Info;
    SECTION_IMAGE_INFORMATION Image;
} OUTPUTS;

static OUTPUTS Local;
static PVOID Page;

NTSTATUS NTAPI
IoCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK IoStatus,
             PLARGE_INTEGER AllocationSize, ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG CreateOptions,
             PVOID EaBuffer, ULONG EaLength, CREATE_FILE_TYPE Type, PVOID Parameters, ULONG Options)
{
    *Handle = (HANDLE)(LONG_PTR)(LONG)(KERNEL_HANDLES + 4 * ImageKind);
    HOST_CHECK(MadeHandles[1][ImageKind].Value == NULL);
    MadeHandles[1][ImageKind] = (TEST_HANDLE){ *Handle, &ImageFile, IoFileObjectType, Access, TRUE };
    ObfReferenceObject(&ImageFile);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwCreateSection(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PLARGE_INTEGER MaximumSize, ULONG Protect,
                ULONG Allocation, HANDLE File)
{
    HOST_CHECK(File == MadeHandles[1][ImageKind].Value);
    ObfReferenceObject(&ImageSection);
    *Handle = AddHandle(&ImageSection, MmSectionObjectType, Access, TRUE);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
MmGetSectionImageInformation(PSECTION Section, PSECTION_IMAGE_INFORMATION Information)
{
    memset(Information, 0, sizeof(*Information));
    Information->TransferAddress = ENTRY_POINT;
    Information->Machine = Machine;
    return STATUS_SUCCESS;
}

PFILE_OBJECT NTAPI MmGetFileObjectForSection(PVOID Section) { return &ImageFile; }
PACCESS_TOKEN NTAPI PsReferencePrimaryToken(PEPROCESS Process) { return &Token; }
VOID NTAPI PsDereferencePrimaryToken(PACCESS_TOKEN Primary) { }
ULONG NTAPI SepQueryTokenFlags(PACCESS_TOKEN Primary) { return 0; }
VOID SepApplyDesktopAppPolicy(PTOKEN Primary, ULONG Policy) { PolicyChecks += (PVOID)Primary == &Token && Policy == 0; }
VOID NTAPI PspInheritQuota(PEPROCESS Process, PEPROCESS Parent) { }
VOID NTAPI ObInheritDeviceMap(PEPROCESS Parent, PEPROCESS Process) { }
NTSTATUS NTAPI PspInitializeProcessSecurity(PEPROCESS Process, PEPROCESS Parent) { return STATUS_SUCCESS; }
BOOLEAN NTAPI MmCreateProcessAddressSpace(ULONG MinWs, PEPROCESS Process, PULONG_PTR Table) { return TRUE; }
VOID NTAPI KeSetQuantumProcess(PKPROCESS Process, UCHAR Quantum) { }
VOID NTAPI DbgkCopyProcessDebugPort(PEPROCESS Process, PEPROCESS Parent) { }
NTSTATUS NTAPI PspMapSystemDll(PEPROCESS Process, PVOID *Base, BOOLEAN LargePages) { return STATUS_SUCCESS; }
NTSTATUS NTAPI PspMapApiSetSchema(PEPROCESS Process) { return STATUS_SUCCESS; }

VOID NTAPI
KeInitializeProcess(PKPROCESS Process, KPRIORITY Priority, const KAFFINITY *Affinity, PULONG_PTR Table, BOOLEAN Enable)
{
}

NTSTATUS NTAPI
MmCreateProcessCfgBitmap(PEPROCESS Process, PVOID Section, ULONGLONG Options)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
MmInitializeProcessAddressSpace(PEPROCESS Process, PEPROCESS Clone, PVOID Section, PULONG Flags, POBJECT_NAME_INFORMATION *Name)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ObInitProcess(PEPROCESS Parent, PEPROCESS Process, const HANDLE *HandleList, SIZE_T Count)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
MmCreatePeb(PEPROCESS Process, PINITIAL_PEB InitialPeb, PPEB *Base, PKAFFINITY ImageAffinity)
{
    *Base = &Peb;
    *ImageAffinity = ImageMask;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
MmCreatePeb32(PEPROCESS Process, PINITIAL_PEB InitialPeb, PSECTION_IMAGE_INFORMATION Information, struct _PEB32 **Base)
{
    *Base = Peb32;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
PspMapWow64SystemDll(PEPROCESS Process, PULONG ThreadStart)
{
    *ThreadStart = 0x77001000;
    return STATUS_SUCCESS;
}

VOID NTAPI
PspSetProcessAffinity(PEPROCESS Process, KAFFINITY Affinity)
{
    HOST_CHECK(Process->Peb == &Peb && Affinity == ImageMask && Affinity != 0);
    GivenMask = Affinity;
}

VOID NTAPI
PspUpdatePebAffinity(PEPROCESS Process)
{
    if (Process->Peb == NULL)
        return;
    HOST_CHECK(Process->Peb == &Peb && (Process->WoW64Process != NULL) == (Machine == IMAGE_FILE_MACHINE_I386));
    HOST_CHECK(GivenMask == ImageMask);
    PebWrites++;
}

struct _PEB32 *NTAPI PsGetProcessPeb32(PEPROCESS Process) { return Process->WoW64Process != NULL ? Peb32 : NULL; }
LOGICAL NTAPI PsIsProtectedProcess(PEPROCESS Process) { return FALSE; }

static void
Reset(void)
{
    if (Child.Process.WoW64Process != NULL)
        ExFreePoolWithTag(Child.Process.WoW64Process, TAG_WOW64_PROCESS);
    Child.Process.WoW64Process = NULL;
    ResetHost(PROCESS_QUERY_LIMITED_INFORMATION);
    InitializeListHead(&PsActiveProcessHead);
    Swapped = &MadeHandles[0][ProcessKind];
    Creator.Tcb.Teb = NULL;
    GivenMask = 0;
    PebWrites = 0;
    PolicyChecks = 0;
    memset(&Local, 0, sizeof(Local));
    if (mprotect(Page, PAGE_SIZE, PROT_READ | PROT_WRITE) != 0)
        HostFail("mprotect");
    memset(Page, 0, sizeof(OUTPUTS));
}

static void
AddAttribute(ULONG_PTR Attribute, PVOID Value, SIZE_T Size)
{
    ULONG Index = (ULONG)((List.TotalLength - sizeof(SIZE_T)) / sizeof(PS_ATTRIBUTE));

    List.Attributes[Index].Attribute = Attribute;
    List.Attributes[Index].Size = Size;
    List.Attributes[Index].ValuePtr = Value;
    List.TotalLength += sizeof(PS_ATTRIBUTE);
}

static NTSTATUS
CreateUser(ACCESS_MASK Access, OUTPUTS *ForProcess, OUTPUTS *ForThread, OUTPUTS *ForInfo, OUTPUTS *ForImage, PGROUP_AFFINITY Affinity)
{
    memset(&List, 0, sizeof(List));
    List.TotalLength = sizeof(SIZE_T);
    AddAttribute(PS_ATTRIBUTE_IMAGE_NAME, ImageName, sizeof(ImageName) - sizeof(WCHAR));
    AddAttribute(PS_ATTRIBUTE_IMAGE_INFO, &ForImage->Image, sizeof(ForImage->Image));
    if (Affinity != NULL)
        AddAttribute(PS_ATTRIBUTE_GROUP_AFFINITY, Affinity, sizeof(*Affinity));
    ForInfo->Info.Size = sizeof(ForInfo->Info);
    ForInfo->Info.State = PsCreateInitialState;
    return NtCreateUserProcess(&ForProcess->Process, &ForThread->Thread, Access, THREAD_ALL_ACCESS, NULL, NULL, 0, 0, NULL,
                               &ForInfo->Info, (PPS_ATTRIBUTE_LIST)&List);
}

/* What is left of a process: with a thread, its thread holds it; with handles, they do as well */
static void
CheckLeft(const char *What, BOOLEAN HasHandles, BOOLEAN HasThread)
{
    HOST_CHECK_MSG(OpenHandles(FALSE) + OpenHandles(TRUE) == (HasHandles ? 4 : 0), "%s: %u handles are open", What,
                   (unsigned)(OpenHandles(FALSE) + OpenHandles(TRUE)));
    HOST_CHECK_MSG(ChildReferences == HasHandles + HasThread && ThreadReferences == HasHandles + HasThread,
                   "%s: %d references on the process, %d on the thread", What, (int)ChildReferences, (int)ThreadReferences);
    HOST_CHECK_MSG(FileReferences == 1 + HasHandles && SectionReferences == 1 + HasHandles,
                   "%s: %d references on the file, %d on the section", What, (int)FileReferences, (int)SectionReferences);
    HOST_CHECK_MSG((ChildEnded != 0) == !HasHandles, "%s: the process is ended %u times", What, (unsigned)ChildEnded);
    HOST_CHECK(AccessStates == 0 && ProcessReferences == 0);
}

static void
Works(const char *What, ACCESS_MASK Access)
{
    BOOLEAN Kernel = ExGetPreviousMode() == KernelMode;
    ULONG Stacks = Machine == IMAGE_FILE_MACHINE_I386 ? 2 : 1;
    NTSTATUS Status;

    Reset();
    Status = CreateUser(Access, &Local, &Local, &Local, &Local, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: %#x", What, (unsigned)Status);
    CheckLeft(What, TRUE, TRUE);
    HOST_CHECK_MSG(PebWrites != 0 && GivenMask == ImageMask, "%s: the process has %#zx, the image wants %#zx", What,
                   (size_t)GivenMask, (size_t)ImageMask);
    HOST_CHECK_MSG(PolicyChecks == 1, "%s: the app policy is applied %u times", What, (unsigned)PolicyChecks);
    HOST_CHECK(Local.Process != NULL && Local.Process == MadeHandles[0][ProcessKind].Value);
    HOST_CHECK(Local.Thread != NULL && Local.Thread == MadeHandles[0][ThreadKind].Value);
    HOST_CHECK(MadeHandles[0][ProcessKind].Object == &Child.Process && MadeHandles[0][ProcessKind].Access == Access);
    HOST_CHECK(Local.Info.State == PsCreateSuccess && Local.Image.TransferAddress == ENTRY_POINT);
    HOST_CHECK(Local.Info.SuccessState.FileHandle == MadeHandles[Kernel][FileKind].Value);
    HOST_CHECK(Local.Info.SuccessState.SectionHandle == MadeHandles[Kernel][SectionKind].Value);
    HOST_CHECK(ProcessNotices == 1 && ThreadNotices == 1 && Readied == 1 && UserModeEntries == 1);
    HOST_CHECK_MSG(LiveRegions(&Child.Process) == Stacks && CpuAreaProcess == (Stacks == 2 ? &Child.Process : NULL),
                   "%s: %u stacks", What, (unsigned)LiveRegions(&Child.Process));
}

/* The program changes the handle it was given in the middle of the call: nothing of the call reaches the other process */
static void
CheckSwaps(void)
{
    ULONG Total, Swap;

    Works("before the changes", PROCESS_ALL_ACCESS);
    Total = Lookups;
    for (Swap = 0; Swap < Total; Swap++)
    {
        Reset();
        SwapAfter = Swap;
        CreateUser(PROCESS_ALL_ACCESS, &Local, &Local, &Local, &Local, NULL);
        HOST_CHECK_MSG(LiveRegions(&Second) == 0 && CpuAreaProcess != &Second,
                       "machine %#x, handle changed after %u lookups: %u stacks and %u processor states in the other process",
                       Machine, (unsigned)Swap, (unsigned)LiveRegions(&Second), CpuAreaProcess == &Second);
    }
}

static void
TakePage(void)
{
    if (mprotect(Page, PAGE_SIZE, PROT_NONE) != 0)
        HostFail("mprotect");
}

static void
Fails(const char *What, OUTPUTS *ForProcess, OUTPUTS *ForThread, OUTPUTS *ForInfo, OUTPUTS *ForImage)
{
    NTSTATUS Status;

    Reset();
    Meanwhile = TakePage;
    Status = CreateUser(PROCESS_ALL_ACCESS, ForProcess, ForThread, ForInfo, ForImage, NULL);
    Meanwhile = NULL;
    HOST_CHECK_MSG(Status == STATUS_ACCESS_VIOLATION && ChildStatus == Status, "%s: %#x, process ended with %#x", What,
                   (unsigned)Status, (unsigned)ChildStatus);
    CheckLeft(What, FALSE, TRUE);
}

static void
Refused(const char *What, NTSTATUS Notice, NTSTATUS Insert, NTSTATUS Open, PGROUP_AFFINITY Affinity, NTSTATUS Expected,
        BOOLEAN HasThread)
{
    NTSTATUS Status;

    Reset();
    NoticeStatus = Notice;
    InsertStatus = Insert;
    OpenStatus = Open;
    Status = CreateUser(PROCESS_ALL_ACCESS, &Local, &Local, &Local, &Local, Affinity);
    HOST_CHECK_MSG(Status == Expected && ChildStatus == Status, "%s: %#x, process ended with %#x", What, (unsigned)Status,
                   (unsigned)ChildStatus);
    HOST_CHECK_MSG(HandlesMade[0][ProcessKind] == 0, "%s: %u handles of the process are made", What,
                   (unsigned)HandlesMade[0][ProcessKind]);
    HOST_CHECK(Local.Process == NULL && Local.Thread == NULL && Local.Info.State == PsCreateInitialState);
    CheckLeft(What, FALSE, HasThread);
}

/* The older call has only the handle to return, and its creator keeps the process whether it can be written or not */
static void
CheckProcessEx(BOOLEAN Kernel)
{
    static const struct { const char *What; NTSTATUS Insert, Open; BOOLEAN Fault; } Cases[] =
    {
        { "process", STATUS_SUCCESS, STATUS_SUCCESS, FALSE },
        { "handle that cannot be written", STATUS_SUCCESS, STATUS_SUCCESS, TRUE },
        { "process that is not inserted", STATUS_ACCESS_DENIED, STATUS_SUCCESS, FALSE },
        { "process that is not opened", STATUS_SUCCESS, STATUS_INSUFFICIENT_RESOURCES, FALSE },
    };
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Section;
    NTSTATUS Status, Expected;
    ULONG i;

    InitializeObjectAttributes(&Attributes, NULL, OBJ_INHERIT, NULL, NULL);
    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        PHANDLE Handle = Cases[i].Fault ? Page : &Local.Process;
        BOOLEAN Made = NT_SUCCESS(Cases[i].Insert) && NT_SUCCESS(Cases[i].Open);

        if (Kernel && Cases[i].Fault)
            continue;
        Reset();
        ObfReferenceObject(&ImageSection);
        Section = AddHandle(&ImageSection, MmSectionObjectType, SECTION_ALL_ACCESS, FALSE);
        InsertStatus = Cases[i].Insert;
        OpenStatus = Cases[i].Open;
        AtLabel = Cases[i].Fault ? TakePage : NULL;
        Expected = Made ? STATUS_SUCCESS : !NT_SUCCESS(InsertStatus) ? InsertStatus : OpenStatus;
        Status = NtCreateProcessEx(Handle, PROCESS_ALL_ACCESS, &Attributes, NtCurrentProcess(), 0, Section, NULL, NULL, 0);
        AtLabel = NULL;
        HOST_CHECK_MSG(Status == Expected, "%s: %#x, not %#x", Cases[i].What, (unsigned)Status, (unsigned)Expected);
        HOST_CHECK(MadeHandles[0][ProcessKind].Object == (Made ? &Child.Process : NULL));
        HOST_CHECK(Cases[i].Fault || Local.Process == MadeHandles[0][ProcessKind].Value);
        HOST_CHECK_MSG(ChildReferences == Made && ChildEnded == !Made && AccessStates == 0 && OpenHandles(TRUE) == 0,
                       "%s: %d references, ended %u times", Cases[i].What, (int)ChildReferences, (unsigned)ChildEnded);
    }
}

int
main(void)
{
    static const USHORT Machines[] = { IMAGE_FILE_MACHINE_AMD64, IMAGE_FILE_MACHINE_I386 };
    ULONG i, Mode;

    Page = mmap(NULL, PAGE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (Page == MAP_FAILED)
        HostFail("mmap");
    KiAttachProcessAffinity(&System.Pcb, &SystemAffinity);
    PspProcessNotifyRoutineCount = PspThreadNotifyRoutineCount = 1;
    Nowhere.Group = 1;
    Nowhere.Mask = 1;

    for (i = 0; i < RTL_NUMBER_OF(Machines); i++)
    {
        Machine = Machines[i];
        for (Mode = KernelMode; Mode <= UserMode; Mode++)
        {
            Creator.Tcb.PreviousMode = (CHAR)Mode;
            Works("all access", PROCESS_ALL_ACCESS);
            ImageMask = 2;
            Works("an image that asks for processors", PROCESS_ALL_ACCESS);
            ImageMask = 0;
            Works("limited access", PROCESS_QUERY_LIMITED_INFORMATION);
            Refused("driver", STATUS_ACCESS_DENIED, STATUS_SUCCESS, STATUS_SUCCESS, NULL, STATUS_ACCESS_DENIED, TRUE);
            Refused("insertion", STATUS_SUCCESS, STATUS_NO_MEMORY, STATUS_SUCCESS, NULL, STATUS_NO_MEMORY, FALSE);
            Refused("handle", STATUS_SUCCESS, STATUS_SUCCESS, STATUS_INSUFFICIENT_RESOURCES, NULL,
                    STATUS_INSUFFICIENT_RESOURCES, TRUE);
            Refused("affinity", STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS, &Nowhere, STATUS_INVALID_PARAMETER, FALSE);
            CheckProcessEx(Mode == KernelMode);
        }
        CheckSwaps();
        Fails("process handle", Page, &Local, &Local, &Local);
        Fails("thread handle", &Local, Page, &Local, &Local);
        Fails("creation record", &Local, &Local, Page, &Local);
        Fails("image information", &Local, &Local, &Local, Page);
    }
    return HOST_CHECK_DONE();
}
