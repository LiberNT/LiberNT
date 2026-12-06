/*
 * PROJECT:     ReactOS NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/nt/ntsection.c
 * PURPOSE:     NT section and view mapping interfaces
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/nt/mint.h>
#include <libernt/cfgscp.h>

#define MI_HEADER_BUFFER_SIZE (64 * 1024)
#define MI_IMAGE64_RELOCATION_WINDOW 0x800000000ULL
#define MI_IMAGE64_RELOCATION_TOP_ALIGN 0x40000000ULL
#define MI_IMAGE32_RELOCATION_LOWEST 0x50000000ULL
#define MI_IMAGE32_RELOCATION_HIGHEST 0x77FFFFFFULL
#define MI_IMAGE32_EXECUTABLE_RANGE 0x1000000ULL
#define MI_IMAGE32_BIAS_SLOTS 256

POBJECT_TYPE MmSectionObjectType;

#define MI_CONTROL_LOCKS 64

typedef struct _MI_IMAGE_BUILD
{
    LIST_ENTRY Links;
    PSECTION_OBJECT_POINTERS Pointers;
    KEVENT Done;
    LONG References;
} MI_IMAGE_BUILD, *PMI_IMAGE_BUILD;

static MI_RWLOCK MiControlLocks[MI_CONTROL_LOCKS];
static LIST_ENTRY MiImageBuilds[MI_CONTROL_LOCKS];
static MI_MUTEX MiImageWindowLock;
static MI_IMAGE_WINDOW MiImageWindows[8];
static ULONG MiImageWindowCount;
static LONG MiImage32Bias = -1;
static LONG64 MiBasedSectionCursor;

static GENERIC_MAPPING MiSectionMapping =
{
    STANDARD_RIGHTS_READ | SECTION_MAP_READ | SECTION_QUERY,
    STANDARD_RIGHTS_WRITE | SECTION_MAP_WRITE,
    STANDARD_RIGHTS_EXECUTE | SECTION_MAP_EXECUTE,
    SECTION_ALL_ACCESS
};

NTSTATUS
MiPagingIo(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _In_ PVOID Buffer,
    _In_ BOOLEAN Write,
    _Out_ PULONG Transferred)
{
    UCHAR Storage[sizeof(MDL) + sizeof(PFN_NUMBER) * (MI_HEADER_BUFFER_SIZE / PAGE_SIZE + 1)];
    PMDL Mdl = (PMDL)Storage;
    ULONG Pages = ADDRESS_AND_SIZE_TO_SPAN_PAGES(Buffer, Length);
    PPFN_NUMBER Frames;
    ULONG i;

    *Transferred = 0;
    ASSERT(Pages <= MI_HEADER_BUFFER_SIZE / PAGE_SIZE + 1);

    MmInitializeMdl(Mdl, Buffer, Length);
    Mdl->Process = NULL;
    Frames = MmGetMdlPfnArray(Mdl);

    for (i = 0; i < Pages; i++)
    {
        ULONG64 Physical = MiGetPhysicalAddress(&MiSystem.SystemSpace,
                                                (ULONG64)(ULONG_PTR)PAGE_ALIGN(Buffer) + (ULONG64)i * PAGE_SIZE);

        if (Physical == 0)
            return STATUS_INVALID_PARAMETER;

        Frames[i] = (PFN_NUMBER)(Physical >> PAGE_SHIFT);
    }

    Mdl->MdlFlags |= MDL_PAGES_LOCKED | MDL_MAPPED_TO_SYSTEM_VA;
    Mdl->MappedSystemVa = Buffer;

    if (!Write)
        Mdl->MdlFlags |= MDL_IO_PAGE_READ;

    return MiSubmitPagingMdl(FileObject, Mdl, Offset, Write, Transferred);
}

static
VOID
MiFreeControlArea(
    _Inout_ PMI_CONTROL_AREA Control)
{
    if (Control->ImageWindow != NULL)
        MiImageWindowRelease(Control->ImageWindow, Control->ImageWindowBase, Control->ImageWindowSize);

    if (Control->FileObject != NULL)
        ObDereferenceObject(Control->FileObject);

    ExFreePoolWithTag(Control, 'aCmM');
}

static
ULONG
MiControlIndexFor(
    _In_ PSECTION_OBJECT_POINTERS Pointers)
{
    ULONG_PTR Value = (ULONG_PTR)Pointers >> 4;

    return (ULONG)((Value ^ (Value >> 6) ^ (Value >> 12)) & (MI_CONTROL_LOCKS - 1));
}

static
PMI_RWLOCK
MiControlLockFor(
    _In_ PSECTION_OBJECT_POINTERS Pointers)
{
    return &MiControlLocks[MiControlIndexFor(Pointers)];
}

static
PMI_IMAGE_BUILD
MiFindImageBuild(
    _In_ PSECTION_OBJECT_POINTERS Pointers)
{
    PLIST_ENTRY Head = &MiImageBuilds[MiControlIndexFor(Pointers)];
    PLIST_ENTRY Entry;

    for (Entry = Head->Flink; Entry != Head; Entry = Entry->Flink)
    {
        PMI_IMAGE_BUILD Build = CONTAINING_RECORD(Entry, MI_IMAGE_BUILD, Links);

        if (Build->Pointers == Pointers)
            return Build;
    }

    return NULL;
}

static
VOID
MiDereferenceImageBuild(
    _Inout_ PMI_IMAGE_BUILD Build)
{
    if (InterlockedDecrement(&Build->References) == 0)
        ExFreePoolWithTag(Build, 'bImM');
}

static
VOID
MiControlRelease(
    _In_opt_ PVOID Context)
{
    PMI_CONTROL_AREA Control = Context;

    if (Control->FileObject != NULL && Control->FileObject->SectionObjectPointer != NULL)
    {
        PSECTION_OBJECT_POINTERS Pointers = Control->FileObject->SectionObjectPointer;
        PMI_RWLOCK ControlLock = MiControlLockFor(Pointers);

        MI_RW_ACQUIRE_EXCLUSIVE(ControlLock);
        if (Control->Image && Pointers->ImageSectionObject == Control)
            Pointers->ImageSectionObject = NULL;
        else if (!Control->Image && Pointers->DataSectionObject == Control)
            Pointers->DataSectionObject = NULL;
        MI_RW_RELEASE_EXCLUSIVE(ControlLock);
    }

    MiFreeControlArea(Control);
}

static const ACCESS_MASK MiSectionAccessForProtection[8] =
{
    SECTION_MAP_READ,
    SECTION_MAP_READ,
    SECTION_MAP_EXECUTE,
    SECTION_MAP_EXECUTE | SECTION_MAP_READ,
    SECTION_MAP_WRITE,
    SECTION_MAP_READ,
    SECTION_MAP_EXECUTE | SECTION_MAP_WRITE,
    SECTION_MAP_EXECUTE | SECTION_MAP_READ
};

static
VOID
MiNormalizeImageHeaderPage(
    _Inout_ PUCHAR Page)
{
    PIMAGE_DOS_HEADER DosHeader = (PIMAGE_DOS_HEADER)Page;
    PIMAGE_SECTION_HEADER SectionHeader;
    PIMAGE_NT_HEADERS NtHeaders;
    ULONG64 First;
    USHORT Count;
    USHORT i;

    if (DosHeader->e_magic != IMAGE_DOS_SIGNATURE || DosHeader->e_lfanew <= 0 ||
        (ULONG)DosHeader->e_lfanew > PAGE_SIZE - FIELD_OFFSET(IMAGE_NT_HEADERS, OptionalHeader))
    {
        return;
    }

    NtHeaders = (PIMAGE_NT_HEADERS)(Page + DosHeader->e_lfanew);
    if (NtHeaders->Signature != IMAGE_NT_SIGNATURE)
        return;

    First = (ULONG64)DosHeader->e_lfanew + FIELD_OFFSET(IMAGE_NT_HEADERS, OptionalHeader) +
            NtHeaders->FileHeader.SizeOfOptionalHeader;
    Count = NtHeaders->FileHeader.NumberOfSections;
    SectionHeader = (PIMAGE_SECTION_HEADER)(Page + First);

    for (i = 0; i < Count && First + ((ULONG64)i + 1) * sizeof(IMAGE_SECTION_HEADER) <= PAGE_SIZE; i++)
    {
        if (SectionHeader[i].SizeOfRawData == 0)
            SectionHeader[i].PointerToRawData = 0;
    }
}

static
NTSTATUS
MiControlImageRead(
    _In_opt_ PVOID Context,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _Out_ PVOID Buffer)
{
    NTSTATUS Status = MiControlRead(Context, Offset, Length, Buffer);

    if (NT_SUCCESS(Status) && Offset == 0)
        MiNormalizeImageHeaderPage(Buffer);

    return Status;
}

/* Called only by the modified page writer threads, which run with no top-level
 * IRP of their own. */
static
NTSTATUS
MiControlAcquireForModWrite(
    _In_opt_ PVOID Context,
    _In_ ULONG64 EndingOffset,
    _Out_ PVOID *Token)
{
    PMI_CONTROL_AREA Control = Context;
    LARGE_INTEGER End;
    NTSTATUS Status;

    *Token = NULL;
    End.QuadPart = (LONGLONG)EndingOffset;
    KeEnterCriticalRegion();
    Status = FsRtlAcquireFileForModWriteEx(Control->FileObject, &End, (PERESOURCE *)Token);
    if (!NT_SUCCESS(Status))
    {
        KeLeaveCriticalRegion();
        return Status;
    }

    /* The file system then knows the write comes from the modified writer. */
    ASSERT(IoGetTopLevelIrp() == NULL);
    IoSetTopLevelIrp((PIRP)FSRTL_MOD_WRITE_TOP_LEVEL_IRP);
    return STATUS_SUCCESS;
}

static
VOID
MiControlReleaseForModWrite(
    _In_opt_ PVOID Context,
    _In_opt_ PVOID Token)
{
    PMI_CONTROL_AREA Control = Context;

    IoSetTopLevelIrp(NULL);
    if (Token != NULL)
        FsRtlReleaseFileForModWrite(Control->FileObject, (PERESOURCE)Token);
    KeLeaveCriticalRegion();
}

static
NTSTATUS
MiControlAcquireForFlush(
    _In_opt_ PVOID Context)
{
    PMI_CONTROL_AREA Control = Context;

    return FsRtlAcquireFileForCcFlushEx(Control->FileObject);
}

static
VOID
MiControlReleaseForFlush(
    _In_opt_ PVOID Context)
{
    PMI_CONTROL_AREA Control = Context;

    FsRtlReleaseFileForCcFlush(Control->FileObject);
}

static MI_FILE_OPS MiControlFileOps =
{
    .Read = MiControlRead,
    .Write = MiControlWrite,
    .Release = MiControlRelease,
    .WriteFrames = MiControlWriteFrames,
    .ReadAsync = MiControlReadAsync,
    .WholePageReads = TRUE,
    .ReadPages = MiControlReadPages,
    .AcquireForModWrite = MiControlAcquireForModWrite,
    .ReleaseForModWrite = MiControlReleaseForModWrite,
    .AcquireForFlush = MiControlAcquireForFlush,
    .ReleaseForFlush = MiControlReleaseForFlush
};
static MI_FILE_OPS MiControlImageOps =
{
    .Read = MiControlImageRead,
    .Write = MiControlWrite,
    .Release = MiControlRelease,
    .WriteFrames = MiControlWriteFrames,
    .ReadAsync = MiControlReadAsync,
    .ReadPages = MiControlReadPages,
    .AcquireForModWrite = MiControlAcquireForModWrite,
    .ReleaseForModWrite = MiControlReleaseForModWrite,
    .AcquireForFlush = MiControlAcquireForFlush,
    .ReleaseForFlush = MiControlReleaseForFlush
};
static MI_FILE_OPS MiControlAnonymousOps = { .Release = MiControlRelease };

VOID
MiDereferenceControlArea(
    _Inout_ PMI_CONTROL_AREA Control)
{
    MiSegmentDereference(Control->Segment);
}

static
BOOLEAN
MiLookupControlArea(
    _In_ PSECTION_OBJECT_POINTERS Pointers,
    _In_ BOOLEAN Image,
    _Out_ PMI_CONTROL_AREA *ControlOut)
{
    PMI_CONTROL_AREA Control = Image ? Pointers->ImageSectionObject : Pointers->DataSectionObject;

    *ControlOut = NULL;

    if (Control == NULL)
        return TRUE;

    if (!MiSegmentTryReference(Control->Segment))
        return FALSE;

    *ControlOut = Control;
    return TRUE;
}

static
VOID
MiWaitForControlTeardown(VOID)
{
    LARGE_INTEGER Delay;

    Delay.QuadPart = -10000;
    KeDelayExecutionThread(KernelMode, FALSE, &Delay);
}

PMI_CONTROL_AREA
MiReferenceDataControlArea(
    _In_ PSECTION_OBJECT_POINTERS Pointers)
{
    PMI_RWLOCK ControlLock = MiControlLockFor(Pointers);
    PMI_CONTROL_AREA Control;

    MI_RW_ACQUIRE_SHARED(ControlLock);
    MiLookupControlArea(Pointers, FALSE, &Control);
    MI_RW_RELEASE_SHARED(ControlLock);

    return Control;
}

NTSTATUS
NTAPI
SeGetCachedSigningLevel(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PULONG Flags,
    _Out_ PSE_SIGNING_LEVEL SigningLevel,
    _Out_opt_ PUCHAR Thumbprint,
    _Inout_opt_ PULONG ThumbprintSize,
    _Out_opt_ PULONG ThumbprintAlgorithm)
{
    PSECTION_OBJECT_POINTERS Pointers;
    PMI_RWLOCK ControlLock;
    PMI_CONTROL_AREA Control;
    LONG SigningState;

    PAGED_CODE();

    if (FileObject == NULL || Flags == NULL || SigningLevel == NULL)
        return STATUS_INVALID_PARAMETER;

    Pointers = FileObject->SectionObjectPointer;
    if (Pointers == NULL || Thumbprint != NULL || ThumbprintSize != NULL || ThumbprintAlgorithm != NULL)
        return STATUS_NOT_FOUND;

    ControlLock = MiControlLockFor(Pointers);
    MI_RW_ACQUIRE_SHARED(ControlLock);
    Control = Pointers->ImageSectionObject;
    SigningState = Control != NULL ? ReadAcquire(&Control->SigningState) : MiImageSigningUnknown;
    MI_RW_RELEASE_SHARED(ControlLock);

    if (SigningState != MiImageSigningBuildCatalog && SigningState != MiImageSigningObservedBuildCatalog)
        return STATUS_NOT_FOUND;

    *Flags = 0x100;
    *SigningLevel = SE_SIGNING_LEVEL_WINDOWS;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
NtGetCachedSigningLevel(
    _In_ HANDLE File,
    _Out_ PULONG Flags,
    _Out_ PSE_SIGNING_LEVEL SigningLevel,
    _Out_writes_bytes_to_opt_(*ThumbprintSize, *ThumbprintSize) PUCHAR Thumbprint,
    _Inout_opt_ PULONG ThumbprintSize,
    _Out_opt_ PULONG ThumbprintAlgorithm)
{
    KPROCESSOR_MODE AccessMode = ExGetPreviousMode();
    PFILE_OBJECT FileObject = NULL;
    ULONG FlagsValue = 0, SizeValue = 0, AlgorithmValue = 0;
    SE_SIGNING_LEVEL LevelValue = SE_SIGNING_LEVEL_UNCHECKED;
    NTSTATUS Status;

    PAGED_CODE();

    if (Flags == NULL || SigningLevel == NULL)
        return STATUS_ACCESS_VIOLATION;
    if (Thumbprint != NULL && ThumbprintSize == NULL)
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (AccessMode != KernelMode)
        {
            ProbeForWrite(Flags, sizeof(*Flags), TYPE_ALIGNMENT(ULONG));
            ProbeForWrite(SigningLevel, sizeof(*SigningLevel), TYPE_ALIGNMENT(SE_SIGNING_LEVEL));
            if (ThumbprintSize != NULL)
                ProbeForWrite(ThumbprintSize, sizeof(*ThumbprintSize), TYPE_ALIGNMENT(ULONG));
            if (ThumbprintAlgorithm != NULL)
                ProbeForWrite(ThumbprintAlgorithm, sizeof(*ThumbprintAlgorithm), TYPE_ALIGNMENT(ULONG));
        }

        if (Thumbprint != NULL)
            SizeValue = *ThumbprintSize;
        if (AccessMode != KernelMode && Thumbprint != NULL)
            ProbeForWrite(Thumbprint, SizeValue, TYPE_ALIGNMENT(UCHAR));

        Status = ObReferenceObjectByHandle(File, FILE_READ_DATA, IoFileObjectType,
                                           AccessMode, (PVOID *)&FileObject, NULL);
        if (NT_SUCCESS(Status))
        {
            Status = SeGetCachedSigningLevel(FileObject, &FlagsValue, &LevelValue, Thumbprint,
                                              Thumbprint != NULL ? &SizeValue : NULL,
                                              Thumbprint != NULL && ThumbprintAlgorithm != NULL ? &AlgorithmValue : NULL);
            if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_TOO_SMALL)
            {
                *Flags = FlagsValue;
                *SigningLevel = LevelValue;
                if (ThumbprintSize != NULL)
                    *ThumbprintSize = SizeValue;
                if (NT_SUCCESS(Status) && Thumbprint != NULL && ThumbprintAlgorithm != NULL)
                    *ThumbprintAlgorithm = AlgorithmValue;
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (FileObject != NULL)
        ObDereferenceObject(FileObject);
    return Status;
}

static
PMI_CONTROL_AREA
MiAllocateControlArea(
    _In_opt_ PFILE_OBJECT FileObject,
    _In_ BOOLEAN Image)
{
    PMI_CONTROL_AREA Control = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Control), 'aCmM');

    if (Control == NULL)
        return NULL;

    RtlZeroMemory(Control, sizeof(*Control));
    Control->Image = Image;

    if (FileObject != NULL)
    {
        ObReferenceObject(FileObject);
        Control->FileObject = FileObject;
    }

    return Control;
}

NTSTATUS
MiCreateDataControlArea(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG64 Size,
    _Out_ PMI_CONTROL_AREA *ControlOut)
{
    PSECTION_OBJECT_POINTERS Pointers = FileObject->SectionObjectPointer;
    PMI_RWLOCK ControlLock;
    PMI_CONTROL_AREA Control;
    NTSTATUS Status;

    *ControlOut = NULL;

    if (Pointers == NULL)
        return STATUS_INVALID_FILE_FOR_SECTION;

    Control = MiReferenceDataControlArea(Pointers);
    if (Control != NULL)
        goto Referenced;

    ControlLock = MiControlLockFor(Pointers);

    MI_RW_ACQUIRE_EXCLUSIVE(ControlLock);

    while (!MiLookupControlArea(Pointers, FALSE, &Control))
    {
        MI_RW_RELEASE_EXCLUSIVE(ControlLock);
        MiWaitForControlTeardown();
        MI_RW_ACQUIRE_EXCLUSIVE(ControlLock);
    }

    if (Control != NULL)
    {
        MI_RW_RELEASE_EXCLUSIVE(ControlLock);
        goto Referenced;
    }

    Control = MiAllocateControlArea(FileObject, FALSE);
    if (Control == NULL)
    {
        MI_RW_RELEASE_EXCLUSIVE(ControlLock);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = MiSegmentCreate(&MiSystem, MiSegmentDataFile, Size, MI_PROT_EXECUTE_READWRITE, &MiControlFileOps,
                             Control, NULL, 0, &Control->Segment);
    if (!NT_SUCCESS(Status))
    {
        MI_RW_RELEASE_EXCLUSIVE(ControlLock);
        MiFreeControlArea(Control);
        return Status;
    }

    Pointers->DataSectionObject = Control;
    MI_RW_RELEASE_EXCLUSIVE(ControlLock);

    *ControlOut = Control;
    return STATUS_SUCCESS;

Referenced:
    Status = MiSegmentExtend(Control->Segment, Size);
    if (!NT_SUCCESS(Status))
    {
        MiDereferenceControlArea(Control);
        return Status;
    }
    *ControlOut = Control;
    return STATUS_SUCCESS;
}

static
ULONG
MiImageSectionProtection(
    _In_ ULONG Characteristics)
{
    BOOLEAN Execute = (BOOLEAN)((Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0);

    if (Characteristics & IMAGE_SCN_MEM_WRITE)
        return Execute ? MI_PROT_EXECUTE_READWRITE : MI_PROT_READWRITE;

    if (Characteristics & IMAGE_SCN_MEM_READ)
        return Execute ? MI_PROT_EXECUTE_READ : MI_PROT_READONLY;

    return Execute ? MI_PROT_EXECUTE : MI_PROT_NOACCESS;
}

static
BOOLEAN
MiIsImageMachine64Bit(
    _In_ USHORT Machine)
{
    return (BOOLEAN)(Machine == IMAGE_FILE_MACHINE_AMD64 ||
                     Machine == IMAGE_FILE_MACHINE_ARM64 ||
                     Machine == IMAGE_FILE_MACHINE_ARM64EC ||
                     Machine == IMAGE_FILE_MACHINE_RISCV64 ||
                     Machine == IMAGE_FILE_MACHINE_IA64 ||
                     Machine == IMAGE_FILE_MACHINE_ALPHA64);
}

static
BOOLEAN
MiIsImageMachine32Bit(
    _In_ USHORT Machine)
{
    return (BOOLEAN)(Machine == IMAGE_FILE_MACHINE_I386 ||
                     Machine == IMAGE_FILE_MACHINE_ARMV7 ||
                     Machine == IMAGE_FILE_MACHINE_ARM ||
                     Machine == IMAGE_FILE_MACHINE_THUMB ||
                     Machine == IMAGE_FILE_MACHINE_POWERPC);
}

static
VOID
MiReadImageClrFlags(
    _In_ PMI_CONTROL_AREA Control,
    _In_ BOOLEAN Image64,
    _In_ PIMAGE_SECTION_HEADER SectionHeader,
    _In_ USHORT SectionCount,
    _In_ ULONG ClrAddress,
    _In_ ULONG SizeOfHeaders,
    _In_ ULONG64 FileSize,
    _Inout_ PSECTION_IMAGE_INFORMATION Information)
{
    ULONG64 FileOffset = ClrAddress;
    BOOLEAN Found = (BOOLEAN)(ClrAddress < SizeOfHeaders);
    ULONG64 ReadOffset;
    ULONG Transferred;
    PUCHAR Buffer;
    ULONG Flags;
    USHORT i;

    if (!Found)
    {
        for (i = 0; i < SectionCount; i++)
        {
            ULONG Size = max(SectionHeader[i].Misc.VirtualSize, SectionHeader[i].SizeOfRawData);

            if (ClrAddress >= SectionHeader[i].VirtualAddress &&
                ClrAddress - SectionHeader[i].VirtualAddress < Size)
            {
                if (ClrAddress - SectionHeader[i].VirtualAddress >= SectionHeader[i].SizeOfRawData)
                    return;

                FileOffset = (ULONG64)SectionHeader[i].PointerToRawData + (ClrAddress - SectionHeader[i].VirtualAddress);
                Found = TRUE;
                break;
            }
        }
    }

    if (!Found || FileOffset + sizeof(IMAGE_COR20_HEADER) > FileSize)
        return;

    Buffer = ExAllocatePoolWithTag(NonPagedPool, 2 * 512, 'cImM');
    if (Buffer == NULL)
        return;

    ReadOffset = FileOffset & ~511ULL;
    RtlZeroMemory(Buffer, 2 * 512);
    if (NT_SUCCESS(MiPagingIo(Control->FileObject, ReadOffset, 2 * 512, Buffer, FALSE, &Transferred)) &&
        FileOffset - ReadOffset + sizeof(IMAGE_COR20_HEADER) <= Transferred)
    {
        IMAGE_COR20_HEADER CorHeader;

        RtlCopyMemory(&CorHeader, Buffer + (FileOffset - ReadOffset), sizeof(CorHeader));
        Flags = CorHeader.Flags;
        if ((Flags & COMIMAGE_FLAGS_ILONLY) &&
            (CorHeader.MajorRuntimeVersion > 2 ||
             (CorHeader.MajorRuntimeVersion == 2 && CorHeader.MinorRuntimeVersion >= 5)))
        {
            Information->ComPlusILOnly = 1;
            if (!Image64 && !(Flags & COMIMAGE_FLAGS_32BITREQUIRED))
                Information->ComPlusNativeReady = 1;
        }
    }

    ExFreePoolWithTag(Buffer, 'cImM');
}

static
NTSTATUS
MiImageRelocationBytes(
    _Inout_ PMI_CONTROL_AREA Control,
    _Inout_ PUCHAR *Pages,
    _In_ ULONG64 Address,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_ BOOLEAN Write)
{
    ULONG Done = 0;

    if (Address > Control->ImageSize || Length > Control->ImageSize - Address)
        return STATUS_INVALID_IMAGE_FORMAT;

    while (Done < Length)
    {
        ULONG Page = (ULONG)((Address + Done) >> PAGE_SHIFT);
        ULONG Offset = (ULONG)((Address + Done) & (PAGE_SIZE - 1));
        ULONG Bytes = min(Length - Done, PAGE_SIZE - Offset);
        NTSTATUS Status;

        if (Pages[Page] == NULL)
        {
            Pages[Page] = ExAllocatePoolWithTag(PagedPool, PAGE_SIZE, 'rImM');
            if (Pages[Page] == NULL)
                return STATUS_INSUFFICIENT_RESOURCES;
            (VOID)MiSegmentFaultIn(Control->Segment, Page, MI_MAX_FILE_IO_PAGES - 1);
            Status = MiReadImageSegment(Control->Segment, (ULONG64)Page << PAGE_SHIFT, Pages[Page], PAGE_SIZE);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        if (Write)
            RtlCopyMemory(Pages[Page] + Offset, (PUCHAR)Buffer + Done, Bytes);
        else
            RtlCopyMemory((PUCHAR)Buffer + Done, Pages[Page] + Offset, Bytes);
        Done += Bytes;
    }
    return STATUS_SUCCESS;
}

static
PMI_IMAGE_WINDOW
MiImageWindowFor(
    _In_ ULONG64 Lowest,
    _In_ ULONG64 Highest)
{
    PMI_IMAGE_WINDOW Window = NULL;
    ULONG Index;

    MI_MUTEX_ACQUIRE(&MiImageWindowLock);
    for (Index = 0; Index < MiImageWindowCount; Index++)
    {
        if (MiImageWindows[Index].Lowest == Lowest && MiImageWindows[Index].Highest == Highest)
        {
            Window = &MiImageWindows[Index];
            break;
        }
    }
    if (Window == NULL && MiImageWindowCount < RTL_NUMBER_OF(MiImageWindows))
    {
        Window = &MiImageWindows[MiImageWindowCount];
        MiImageWindowInitialize(Window, Lowest, Highest);
        MiImageWindowCount++;
    }
    MI_MUTEX_RELEASE(&MiImageWindowLock);

    return Window;
}

/* A MOVW/MOVT pair (PE/COFF IMAGE_REL_BASED_ARM_MOV32, IMAGE_REL_BASED_THUMB_MOV32) moved by Delta. */
static
BOOLEAN
MiRelocateArmMov32(
    _In_ BOOLEAN Thumb,
    _Inout_ PULONGLONG Pair,
    _In_ ULONG Delta)
{
    ULONG Movw = (ULONG)*Pair;
    ULONG Movt = (ULONG)(*Pair >> 32);
    ULONG Low, High, Value;

    if (Thumb)
    {
        if (((Movw & 0xFBF0) != 0xF240) || ((Movt & 0xFBF0) != 0xF2C0))
            return FALSE;
        Low = ((Movw & 0xF) << 12) | (((Movw >> 10) & 1) << 11) | (((Movw >> 28) & 7) << 8) | ((Movw >> 16) & 0xFF);
        High = ((Movt & 0xF) << 12) | (((Movt >> 10) & 1) << 11) | (((Movt >> 28) & 7) << 8) | ((Movt >> 16) & 0xFF);
        Value = ((High << 16) | Low) + Delta;
        Low = Value & 0xFFFF;
        High = Value >> 16;
        Movw = (Movw & ~0x70FF040FUL) | ((Low >> 12) & 0xF) | (((Low >> 11) & 1) << 10) |
               (((Low >> 8) & 7) << 28) | ((Low & 0xFF) << 16);
        Movt = (Movt & ~0x70FF040FUL) | ((High >> 12) & 0xF) | (((High >> 11) & 1) << 10) |
               (((High >> 8) & 7) << 28) | ((High & 0xFF) << 16);
    }
    else
    {
        if (((Movw & 0x0FF00000) != 0x03000000) || ((Movt & 0x0FF00000) != 0x03400000))
            return FALSE;
        Low = ((Movw >> 4) & 0xF000) | (Movw & 0xFFF);
        High = ((Movt >> 4) & 0xF000) | (Movt & 0xFFF);
        Value = ((High << 16) | Low) + Delta;
        Low = Value & 0xFFFF;
        High = Value >> 16;
        Movw = (Movw & ~0x000F0FFFUL) | ((Low & 0xF000) << 4) | (Low & 0xFFF);
        Movt = (Movt & ~0x000F0FFFUL) | ((High & 0xF000) << 4) | (High & 0xFFF);
    }

    *Pair = ((ULONGLONG)Movt << 32) | Movw;
    return TRUE;
}

static
NTSTATUS
MiRelocateImageControlArea(
    _Inout_ PMI_CONTROL_AREA Control,
    _In_ ULONG HeaderOffset,
    _In_opt_ PIMAGE_DATA_DIRECTORY Directory)
{
    PSECTION_IMAGE_INFORMATION Information = &Control->ImageInformation;
    ULONG PageCount = (ULONG)(Control->ImageSize >> PAGE_SHIFT);
    ULONG64 OldBase = (ULONG64)(ULONG_PTR)Control->BasedAddress;
    ULONG64 WindowSize = Control->ImageSize + (Control->CfgScp ? PAGE_SIZE : 0);
    ULONG64 Highest = (ULONG64)(ULONG_PTR)MM_HIGHEST_VAD_ADDRESS;
    ULONG64 Lowest = 0;
    ULONG64 Slots, Base, Delta;
    PMI_IMAGE_WINDOW Window = NULL;
    BOOLEAN Executable = FALSE;
    BOOLEAN TopDown = FALSE;
    BOOLEAN Reserved = FALSE;
    BOOLEAN Applied = FALSE;
    LONG Bias, Previous;
    ULONG Seed, Page, Position = 0;
    PUCHAR Relocations = NULL;
    PUCHAR *Pages = NULL;
    ULONG Length = Directory ? Directory->Size : 0;
    BOOLEAN Invalid = FALSE;
    BOOLEAN Unsupported = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!Information->ImageDynamicallyRelocated)
        return STATUS_SUCCESS;
    if (!Control->Image64)
    {
        if (!(Information->ImageCharacteristics & IMAGE_FILE_DLL) && OldBase >= MI_ALLOCATION_GRANULARITY &&
            OldBase + Control->ImageSize + MI_IMAGE32_EXECUTABLE_RANGE <= MI_IMAGE32_RELOCATION_LOWEST)
        {
            Executable = TRUE;
            Lowest = OldBase & ~(ULONG64)(MI_ALLOCATION_GRANULARITY - 1);
            Highest = Lowest + Control->ImageSize + MI_IMAGE32_EXECUTABLE_RANGE - 1;
        }
        else if (!(Information->ImageCharacteristics & IMAGE_FILE_LARGE_ADDRESS_AWARE) &&
            Highest >= MI_IMAGE32_RELOCATION_HIGHEST &&
            Control->ImageSize < MI_IMAGE32_RELOCATION_HIGHEST - MI_IMAGE32_RELOCATION_LOWEST - MI_ALLOCATION_GRANULARITY)
        {
            Highest = MI_IMAGE32_RELOCATION_HIGHEST;
            Lowest = MI_IMAGE32_RELOCATION_LOWEST;
            TopDown = TRUE;
        }
        else
        {
            Highest = min(Highest, (Information->ImageCharacteristics & IMAGE_FILE_LARGE_ADDRESS_AWARE) ? MAXULONG : MAXLONG);
            Lowest = ((Highest + 1) / 2) & ~(ULONG64)(MI_ALLOCATION_GRANULARITY - 1);
            if (Control->ImageSize >= Highest - Lowest - MI_ALLOCATION_GRANULARITY)
                Lowest = 0;
        }
    }
    else if (Highest >= MI_IMAGE64_RELOCATION_WINDOW + MI_IMAGE64_RELOCATION_TOP_ALIGN &&
             Control->ImageSize < MI_IMAGE64_RELOCATION_WINDOW - MI_ALLOCATION_GRANULARITY)
    {
        Highest = ((Highest + 1) & ~(MI_IMAGE64_RELOCATION_TOP_ALIGN - 1)) - 1;
        Lowest = Highest + 1 - MI_IMAGE64_RELOCATION_WINDOW;
    }
    if (WindowSize >= Highest - Lowest - MI_ALLOCATION_GRANULARITY)
        return STATUS_NO_MEMORY;

    Slots = (Highest - Lowest - WindowSize) / MI_ALLOCATION_GRANULARITY;
    Seed = KeQueryPerformanceCounter(NULL).LowPart ^ (ULONG)KeQueryInterruptTime() ^ (ULONG)(ULONG_PTR)Control;
    Base = Lowest + ((ULONG64)RtlRandomEx(&Seed) % Slots + 1) * MI_ALLOCATION_GRANULARITY;
    if (Base == OldBase)
        Base = Lowest + ((Base - Lowest) / MI_ALLOCATION_GRANULARITY % Slots + 1) * MI_ALLOCATION_GRANULARITY;
    if (!Executable)
        Window = MiImageWindowFor(Lowest, Highest);
    if (Window != NULL && TopDown)
    {
        Bias = (LONG)(RtlRandomEx(&Seed) % MI_IMAGE32_BIAS_SLOTS);
        Previous = InterlockedCompareExchange(&MiImage32Bias, Bias, -1);
        if (Previous >= 0)
            Bias = Previous;
        Reserved = MiImageWindowReserveTopDown(Window, WindowSize, Window->SlotCount - (ULONG64)Bias, &Base);
    }
    else if (Window != NULL)
        Reserved = MiImageWindowReserve(Window, WindowSize, (Base - Lowest) / MI_ALLOCATION_GRANULARITY, &Base);
    Delta = Base - OldBase;

    if (Length != 0)
    {
        if (Directory->VirtualAddress > Control->ImageSize || Length > Control->ImageSize - Directory->VirtualAddress)
        {
            Invalid = TRUE;
            goto Done;
        }
        Relocations = ExAllocatePoolWithTag(PagedPool, Length, 'rImM');
        if (Relocations == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Done;
        }
        Status = MiReadImageSegment(Control->Segment, Directory->VirtualAddress, Relocations, Length);
        if (!NT_SUCCESS(Status))
        {
            Invalid = (BOOLEAN)(Status == STATUS_INVALID_PARAMETER || Status == STATUS_ACCESS_VIOLATION);
            goto Done;
        }
    }

    Pages = ExAllocatePoolWithTag(PagedPool, (SIZE_T)PageCount * sizeof(*Pages), 'rImM');
    if (Pages == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlZeroMemory(Pages, (SIZE_T)PageCount * sizeof(*Pages));

    while (Position < Length)
    {
        IMAGE_BASE_RELOCATION Block;
        ULONG EntryPosition;

        if (Length - Position < sizeof(Block))
        {
            Invalid = TRUE;
            goto Done;
        }
        RtlCopyMemory(&Block, Relocations + Position, sizeof(Block));
        if (Block.SizeOfBlock < sizeof(Block) || Block.SizeOfBlock > Length - Position ||
            (Block.SizeOfBlock & (sizeof(USHORT) - 1)) || Block.VirtualAddress >= Control->ImageSize)
        {
            Invalid = TRUE;
            goto Done;
        }
        EntryPosition = sizeof(Block);
        while (EntryPosition < Block.SizeOfBlock)
        {
            USHORT Entry;
            USHORT Type;
            SHORT Adjustment = 0;
            ULONG Bytes;
            ULONG64 Address;
            ULONGLONG Value = 0;

            RtlCopyMemory(&Entry, Relocations + Position + EntryPosition, sizeof(Entry));
            EntryPosition += sizeof(Entry);
            Type = Entry >> 12;
            Address = (ULONG64)Block.VirtualAddress + (Entry & 0xFFF);
            switch (Type)
            {
                case IMAGE_REL_BASED_ABSOLUTE:
                    continue;
                case IMAGE_REL_BASED_HIGH:
                case IMAGE_REL_BASED_LOW:
                    Bytes = sizeof(USHORT);
                    break;
                case IMAGE_REL_BASED_HIGHADJ:
                    if (Block.SizeOfBlock - EntryPosition < sizeof(Adjustment))
                    {
                        Invalid = TRUE;
                        goto Done;
                    }
                    RtlCopyMemory(&Adjustment, Relocations + Position + EntryPosition, sizeof(Adjustment));
                    EntryPosition += sizeof(Adjustment);
                    Bytes = sizeof(USHORT);
                    break;
                case IMAGE_REL_BASED_HIGHLOW:
                    Bytes = sizeof(ULONG);
                    break;
                case IMAGE_REL_BASED_DIR64:
                    Bytes = sizeof(ULONGLONG);
                    break;
                case IMAGE_REL_BASED_ARM_MOV32:
                case IMAGE_REL_BASED_THUMB_MOV32:
                    if (Information->Machine != IMAGE_FILE_MACHINE_ARMNT)
                    {
                        Unsupported = TRUE;
                        goto Done;
                    }
                    Bytes = 2 * sizeof(ULONG);
                    break;
                default:
                    Unsupported = TRUE;
                    goto Done;
            }
            Status = MiImageRelocationBytes(Control, Pages, Address, &Value, Bytes, FALSE);
            if (!NT_SUCCESS(Status))
            {
                Invalid = (BOOLEAN)(Status == STATUS_INVALID_IMAGE_FORMAT || Status == STATUS_ACCESS_VIOLATION);
                goto Done;
            }
            if (Type == IMAGE_REL_BASED_ARM_MOV32 || Type == IMAGE_REL_BASED_THUMB_MOV32)
            {
                if (!MiRelocateArmMov32(Type == IMAGE_REL_BASED_THUMB_MOV32, &Value, (ULONG)Delta))
                {
                    Invalid = TRUE;
                    goto Done;
                }
            }
            else if (Type == IMAGE_REL_BASED_HIGH)
                Value = ((Value << 16) + Delta) >> 16;
            else if (Type == IMAGE_REL_BASED_LOW)
                Value += (USHORT)Delta;
            else if (Type == IMAGE_REL_BASED_HIGHADJ)
                Value = ((Value << 16) + (LONGLONG)Adjustment + Delta + 0x8000) >> 16;
            else
                Value += Delta;
            Status = MiImageRelocationBytes(Control, Pages, Address, &Value, Bytes, TRUE);
            if (!NT_SUCCESS(Status))
                goto Done;
        }
        Position += Block.SizeOfBlock;
    }

    Status = MiImageRelocationBytes(Control, Pages,
                                     HeaderOffset + (Control->Image64
                                         ? FIELD_OFFSET(IMAGE_NT_HEADERS64, OptionalHeader.ImageBase)
                                         : FIELD_OFFSET(IMAGE_NT_HEADERS32, OptionalHeader.ImageBase)),
                                     &Base, Control->Image64 ? sizeof(ULONGLONG) : sizeof(ULONG), TRUE);
    if (!NT_SUCCESS(Status))
        goto Done;
    Status = MiReplaceImagePages(Control->Segment, Pages, PageCount);
    if (NT_SUCCESS(Status))
    {
        Control->BasedAddress = (PVOID)(ULONG_PTR)Base;
        Information->TransferAddress = (PVOID)((ULONG_PTR)Information->TransferAddress + (ULONG_PTR)Delta);
        Applied = TRUE;
    }

Done:
    if (Reserved && Applied)
    {
        Control->ImageWindow = Window;
        Control->ImageWindowBase = Base;
        Control->ImageWindowSize = WindowSize;
    }
    else if (Reserved)
    {
        MiImageWindowRelease(Window, Base, WindowSize);
    }
    if (Pages != NULL)
    {
        for (Page = 0; Page < PageCount; Page++)
            if (Pages[Page] != NULL)
                ExFreePoolWithTag(Pages[Page], 'rImM');
        ExFreePoolWithTag(Pages, 'rImM');
    }
    if (Relocations != NULL)
        ExFreePoolWithTag(Relocations, 'rImM');
    if (Invalid || Unsupported)
    {
        Information->ImageDynamicallyRelocated = FALSE;
        Status = (Invalid && Information->Machine == IMAGE_FILE_MACHINE_ARM64)
            ? STATUS_INVALID_IMAGE_FORMAT : STATUS_SUCCESS;
    }
    return Status;
}

static
NTSTATUS
MiImageNeedsLowAddress(
    _Inout_ PMI_CONTROL_AREA Control,
    _Out_ PBOOLEAN LowAddress)
{
    IMAGE_DOS_HEADER Dos;
    IMAGE_NT_HEADERS32 Headers;
    NTSTATUS Status;

    *LowAddress = Control->ImageInformation.ImageContainsCode;
    if (*LowAddress)
        return STATUS_SUCCESS;
    Status = MiReadImageSegment(Control->Segment, 0, &Dos, sizeof(Dos));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = MiReadImageSegment(Control->Segment, (ULONG)Dos.e_lfanew, &Headers, sizeof(Headers));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Headers.FileHeader.SizeOfOptionalHeader >=
        FIELD_OFFSET(IMAGE_OPTIONAL_HEADER32, DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC + 1]) &&
        Headers.OptionalHeader.NumberOfRvaAndSizes > IMAGE_DIRECTORY_ENTRY_BASERELOC)
    {
        *LowAddress = (BOOLEAN)(Headers.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress != 0 &&
                                Headers.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size != 0);
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
MiReplaceImageHeader(
    _Inout_ PMI_CONTROL_AREA Control,
    _In_reads_bytes_(SizeOfHeaders) PUCHAR Header,
    _In_ ULONG SizeOfHeaders)
{
    ULONG PageCount = (ULONG)(Control->ImageSize >> PAGE_SHIFT);
    ULONG HeaderPages = BYTES_TO_PAGES(SizeOfHeaders);
    NTSTATUS Status = STATUS_SUCCESS;
    PUCHAR *Pages;
    ULONG Page;

    Pages = ExAllocatePoolWithTag(NonPagedPool, PageCount * sizeof(PUCHAR), 'rImM');
    if (Pages == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Pages, PageCount * sizeof(PUCHAR));

    for (Page = 0; Page < HeaderPages && Page < PageCount; Page++)
    {
        ULONG Offset = Page << PAGE_SHIFT;
        ULONG Bytes = min(SizeOfHeaders - Offset, PAGE_SIZE);

        Pages[Page] = ExAllocatePoolWithTag(NonPagedPool, PAGE_SIZE, 'rImM');
        if (Pages[Page] == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        RtlZeroMemory(Pages[Page], PAGE_SIZE);
        RtlCopyMemory(Pages[Page], Header + Offset, Bytes);
    }

    if (NT_SUCCESS(Status))
        Status = MiReplaceImagePages(Control->Segment, Pages, PageCount);

    for (Page = 0; Page < HeaderPages && Page < PageCount; Page++)
        if (Pages[Page] != NULL)
            ExFreePoolWithTag(Pages[Page], 'rImM');
    ExFreePoolWithTag(Pages, 'rImM');
    return Status;
}

static
NTSTATUS
MiValidateImageFunctionOverrides(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG Size)
{
    IMAGE_FUNCTION_OVERRIDE_HEADER Header;
    IMAGE_FUNCTION_OVERRIDE_DYNAMIC_RELOCATION Record;
    IMAGE_BDD_INFO Bdd;
    ULONG Remaining;
    NTSTATUS Status;

    if (Size < sizeof(Header))
        return STATUS_INVALID_IMAGE_FORMAT;
    Status = MiReadImageSegment(Segment, Offset, &Header, sizeof(Header));
    if (!NT_SUCCESS(Status))
        return Status;
    Offset += sizeof(Header);
    Size -= sizeof(Header);
    Remaining = Header.FuncOverrideSize;
    if (Remaining < sizeof(Record) || Remaining > Size || Size - Remaining < sizeof(Bdd))
        return STATUS_INVALID_IMAGE_FORMAT;

    Status = MiReadImageSegment(Segment, Offset + Remaining, &Bdd, sizeof(Bdd));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Bdd.BDDSize > Size - Remaining - sizeof(Bdd) ||
        (Bdd.Version == 1 && (!Bdd.BDDSize || Bdd.BDDSize % sizeof(IMAGE_BDD_DYNAMIC_RELOCATION))))
        return STATUS_INVALID_IMAGE_FORMAT;

    while (Remaining)
    {
        if (Remaining < sizeof(Record))
            return STATUS_INVALID_IMAGE_FORMAT;
        Status = MiReadImageSegment(Segment, Offset, &Record, sizeof(Record));
        if (!NT_SUCCESS(Status))
            return Status;
        Remaining -= sizeof(Record);
        if (!Record.RvaSize || Record.RvaSize % sizeof(ULONG) || Record.RvaSize > Remaining ||
            Record.BaseRelocSize <= sizeof(IMAGE_BASE_RELOCATION) || Record.BaseRelocSize % sizeof(ULONG) ||
            Record.BaseRelocSize > Remaining - Record.RvaSize)
            return STATUS_INVALID_IMAGE_FORMAT;
        Remaining -= Record.RvaSize + Record.BaseRelocSize;
        Offset += sizeof(Record) + (ULONG64)Record.RvaSize + Record.BaseRelocSize;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
MiValidateImageDynamicRelocations(
    _In_ PMI_CONTROL_AREA Control,
    _In_ const IMAGE_DATA_DIRECTORY *Directory,
    _In_reads_(SectionCount) const IMAGE_SECTION_HEADER *Sections,
    _In_ USHORT SectionCount,
    _Out_ PBOOLEAN HasOverrides)
{
    IMAGE_LOAD_CONFIG_DIRECTORY64 Config;
    IMAGE_DYNAMIC_RELOCATION_TABLE Table;
    IMAGE_DYNAMIC_RELOCATION64 Entry;
    const ULONG Bytes = RTL_SIZEOF_THROUGH_FIELD(IMAGE_LOAD_CONFIG_DIRECTORY64, DynamicValueRelocTableSection);
    const IMAGE_SECTION_HEADER *Section;
    ULONG64 Offset;
    ULONG Remaining;
    NTSTATUS Status;

    *HasOverrides = FALSE;
    if (Directory->Size < Bytes || !Directory->VirtualAddress || Directory->VirtualAddress > Control->ImageSize ||
        Bytes > Control->ImageSize - Directory->VirtualAddress)
        return STATUS_SUCCESS;
    Status = MiReadImageSegment(Control->Segment, Directory->VirtualAddress, &Config, Bytes);
    if (!NT_SUCCESS(Status) || !Config.DynamicValueRelocTableSection)
        return Status;
    if (Config.DynamicValueRelocTableSection > SectionCount)
        return STATUS_INVALID_IMAGE_FORMAT;
    Section = &Sections[Config.DynamicValueRelocTableSection - 1];
    if (Config.DynamicValueRelocTableOffset > Section->SizeOfRawData ||
        sizeof(Table) > Section->SizeOfRawData - Config.DynamicValueRelocTableOffset)
        return STATUS_SUCCESS;
    Offset = (ULONG64)Section->VirtualAddress + Config.DynamicValueRelocTableOffset;
    if (Offset > Control->ImageSize || sizeof(Table) > Control->ImageSize - Offset)
        return STATUS_SUCCESS;
    Status = MiReadImageSegment(Control->Segment, Offset, &Table, sizeof(Table));
    if (!NT_SUCCESS(Status) || Table.Version != 1)
        return Status;
    Offset += sizeof(Table);
    Remaining = Table.Size;
    if (Remaining > Control->ImageSize - Offset)
        return STATUS_INVALID_IMAGE_FORMAT;

    while (Remaining)
    {
        if (Remaining < sizeof(Entry))
            return STATUS_INVALID_IMAGE_FORMAT;
        Status = MiReadImageSegment(Control->Segment, Offset, &Entry, sizeof(Entry));
        if (!NT_SUCCESS(Status))
            return Status;
        Offset += sizeof(Entry);
        Remaining -= sizeof(Entry);
        if (!Entry.BaseRelocSize || Entry.BaseRelocSize > Remaining)
            return STATUS_INVALID_IMAGE_FORMAT;
        if (Entry.Symbol == IMAGE_DYNAMIC_RELOCATION_FUNCTION_OVERRIDE)
        {
            Status = MiValidateImageFunctionOverrides(Control->Segment, Offset, Entry.BaseRelocSize);
            if (!NT_SUCCESS(Status))
                return Status;
            *HasOverrides = TRUE;
        }
        Offset += Entry.BaseRelocSize;
        Remaining -= Entry.BaseRelocSize;
    }
    return STATUS_SUCCESS;
}

#ifdef _M_AMD64
extern const UCHAR MiAmd64CfgTemplate[], MiAmd64CfgBitmapAddress[], MiAmd64CfgExportSuppression[], MiAmd64CfgTemplateEnd[];
extern const UCHAR MiAmd64CfgDispatchBound[];

static VOID
MiBuildAmd64CfgPage(PVOID Page, ULONG64 Bitmap, BOOLEAN ExportSuppression)
{
    const ULONG *Rvas = (const ULONG *)MiAmd64CfgTemplate;
    PUCHAR Bytes = Page;
    SIZE_T Size = (ULONG_PTR)MiAmd64CfgTemplateEnd - (ULONG_PTR)MiAmd64CfgTemplate;
    SIZE_T Offset = (ULONG_PTR)MiAmd64CfgBitmapAddress - (ULONG_PTR)MiAmd64CfgTemplate;

    ASSERT(Size <= PAGE_SIZE && Offset + sizeof(Bitmap) <= Size);
    RtlFillMemory(Bytes, PAGE_SIZE, 0xcc);
    RtlCopyMemory(Bytes, MiAmd64CfgTemplate, Size);
    RtlCopyMemory(Bytes + Offset, &Bitmap, sizeof(Bitmap));
    Bytes[(ULONG_PTR)MiAmd64CfgExportSuppression - (ULONG_PTR)MiAmd64CfgTemplate] = ExportSuppression;
    if (!Bitmap)
    {
        /* Uninstrumented images share one immutable page across all process policies.
         * The kernel supplies the current binding before the normal check resumes. */
        static const UCHAR Bind[] = {0x0f, 0x0b}; /* ud2 */
        ULONG Index;
        for (Index = 0; Index < 4; ++Index)
            RtlCopyMemory(Bytes + Rvas[Index], Bind, sizeof(Bind));
    }
}

BOOLEAN
MmBindSharedCfgPage(PKTRAP_FRAME TrapFrame)
{
    const LDRP_SCP_CFG_HEADER *Header = (const LDRP_SCP_CFG_HEADER *)MiAmd64CfgTemplate;
    ULONG Offset = (ULONG)(TrapFrame->Rip & (PAGE_SIZE - 1));
    SIZE_T BindingSize = (ULONG_PTR)MiAmd64CfgDispatchBound - (ULONG_PTR)MiAmd64CfgTemplate - Header->CfgDispatchRva;
    PMI_ADDRESS_SPACE Space;
    PMI_VAD Vad;
    BOOLEAN Bound = FALSE;

    if (Offset != Header->CfgDispatchRva && Offset != Header->CfgDispatchESRva &&
        Offset != Header->CfgCheckRva && Offset != Header->CfgCheckESRva)
        return FALSE;
    if (KeGetCurrentIrql() > APC_LEVEL || MI_PROCESS_OF(PsGetCurrentProcess()) == NULL)
        return FALSE;
    Space = MiSpaceOfProcess(PsGetCurrentProcess());
    MI_RW_ACQUIRE_SHARED(&Space->Lock);
    Vad = MiVadLocate(Space, TrapFrame->Rip);
    if (Vad && Vad->CfgScp && Vad->CfgNeutral && Vad->CfgPage && Vad->Segment &&
        Vad->Node.EndingVpn == (TrapFrame->Rip >> PAGE_SHIFT) &&
        Vad->Segment->BuildCfgPage == MiBuildAmd64CfgPage)
    {
        /* Only the kernel-generated entry in this read-only executable view traps here.
         * R10 and the continuation come exclusively from the locked address space and template. */
        TrapFrame->R10 = Space->CfgBitmap ? Space->CfgBitmap->Node.StartingVpn << PAGE_SHIFT : 0;
        if (Space->CfgExportSuppression)
        {
            if (Offset == Header->CfgDispatchRva)
                Offset = Header->CfgDispatchESRva;
            else if (Offset == Header->CfgCheckRva)
                Offset = Header->CfgCheckESRva;
        }
        TrapFrame->Rip = (TrapFrame->Rip & ~(ULONG64)(PAGE_SIZE - 1)) + Offset + BindingSize;
        Bound = TRUE;
    }
    MI_RW_RELEASE_SHARED(&Space->Lock);
    return Bound;
}

static NTSTATUS
MiCaptureImageGuardTargets(PMI_CONTROL_AREA Control, const IMAGE_DATA_DIRECTORY *Directory)
{
    IMAGE_LOAD_CONFIG_DIRECTORY64 Config;
    const ULONG Bytes = RTL_SIZEOF_THROUGH_FIELD(IMAGE_LOAD_CONFIG_DIRECTORY64, GuardFlags);
    PMI_SEGMENT Segment = Control->Segment;
    ULONG64 Offset, Count, Length, Preferred = (ULONG_PTR)Control->BasedAddress;
    ULONG Stride, Previous = 0, Index;
    NTSTATUS Status;

    C_ASSERT(MI_CFG_FID_SUPPRESSED == IMAGE_GUARD_FLAG_FID_SUPPRESSED);
    C_ASSERT(MI_CFG_EXPORT_SUPPRESSED == IMAGE_GUARD_FLAG_EXPORT_SUPPRESSED);
    if (!(Control->ImageInformation.DllCharacteristics & IMAGE_DLLCHARACTERISTICS_GUARD_CF) ||
        !Directory->VirtualAddress || Directory->Size < Bytes)
        return STATUS_SUCCESS;
    if (Directory->VirtualAddress > Control->ImageSize || Bytes > Control->ImageSize - Directory->VirtualAddress)
        return STATUS_INVALID_IMAGE_FORMAT;
    Status = MiReadImageSegment(Segment, Directory->VirtualAddress, &Config, Bytes);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Config.Size < Bytes || !(Config.GuardFlags & IMAGE_GUARD_CF_INSTRUMENTED))
        return STATUS_SUCCESS;
    Segment->CfgInstrumented = TRUE;
    Segment->CfgExportSuppression = (BOOLEAN)((Config.GuardFlags & IMAGE_GUARD_CF_ENABLE_EXPORT_SUPPRESSION) != 0);
    Count = Config.GuardCFFunctionCount;
    if (!Count)
        return STATUS_SUCCESS;
    if (!(Config.GuardFlags & IMAGE_GUARD_CF_FUNCTION_TABLE_PRESENT) || Config.GuardCFFunctionTable < Preferred)
        return STATUS_INVALID_IMAGE_FORMAT;
    Stride = sizeof(ULONG) + ((Config.GuardFlags & IMAGE_GUARD_CF_FUNCTION_TABLE_SIZE_MASK) >>
                              IMAGE_GUARD_CF_FUNCTION_TABLE_SIZE_SHIFT);
    Offset = Config.GuardCFFunctionTable - Preferred;
    if (Offset > Control->ImageSize || Count > (Control->ImageSize - Offset) / Stride || Count > MAXULONG / Stride)
        return STATUS_INVALID_IMAGE_FORMAT;
    Length = Count * Stride;
    Segment->CfgEntries = MI_ALLOCATE((SIZE_T)Length);
    if (!Segment->CfgEntries)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = MiReadImageSegment(Segment, Offset, Segment->CfgEntries, (ULONG)Length);
    if (!NT_SUCCESS(Status))
        return Status;
    for (Index = 0; Index < Count; ++Index)
    {
        ULONG Rva;
        RtlCopyMemory(&Rva, Segment->CfgEntries + (SIZE_T)Index * Stride, sizeof(Rva));
        if (Rva >= Control->ImageSize || (Index && Rva < Previous))
            return STATUS_INVALID_IMAGE_FORMAT;
        Previous = Rva;
    }
    Segment->CfgEntrySize = (UCHAR)Stride;
    Segment->CfgEntryCount = (ULONG)Count;
    return STATUS_SUCCESS;
}

static NTSTATUS
MiReadImageHotpatchFlag(PMI_CONTROL_AREA Control, const IMAGE_DATA_DIRECTORY *Directory)
{
    IMAGE_DEBUG_DIRECTORY Entry;
    ULONG64 Offset = Directory->VirtualAddress;
    ULONG Left = Directory->Size;
    NTSTATUS Status;

    if (!Offset || Offset > Control->ImageSize || Left > Control->ImageSize - Offset)
        return STATUS_SUCCESS;
    for (; Left >= sizeof(Entry); Offset += sizeof(Entry), Left -= sizeof(Entry))
    {
        USHORT Flags;
        Status = MiReadImageSegment(Control->Segment, Offset, &Entry, sizeof(Entry));
        if (!NT_SUCCESS(Status))
            return Status;
        if (Entry.Type != IMAGE_DEBUG_TYPE_EX_DLLCHARACTERISTICS || Entry.SizeOfData < sizeof(Flags) ||
            !Entry.AddressOfRawData || Entry.AddressOfRawData > Control->ImageSize - sizeof(Flags))
            continue;
        Status = MiReadImageSegment(Control->Segment, Entry.AddressOfRawData, &Flags, sizeof(Flags));
        if (!NT_SUCCESS(Status))
            return Status;
        if (Flags & IMAGE_DLLCHARACTERISTICS_EX_HOTPATCH_COMPATIBLE)
        {
            Control->CfgScp = TRUE;
            break;
        }
    }
    return STATUS_SUCCESS;
}
#endif

static
NTSTATUS
MiBuildImageControlArea(
    _Inout_ PMI_CONTROL_AREA Control,
    _In_ ULONG64 FileSize)
{
    PIMAGE_DATA_DIRECTORY DataDirectory = NULL;
    PIMAGE_DATA_DIRECTORY ClrDirectory = NULL;
    ULONG DataDirectoryCount = 0;
    BOOLEAN HasRelocations = FALSE;
    MI_FILE_OPS ImageOps = MiControlImageOps;
    PSECTION_IMAGE_INFORMATION Information = &Control->ImageInformation;
    PIMAGE_SECTION_HEADER SectionHeader;
    PIMAGE_NT_HEADERS NtHeaders;
    PIMAGE_DOS_HEADER DosHeader;
    PMI_SEGMENT_LAYOUT Layout = NULL;
    ULONG LayoutCount = 0;
    ULONG SectionAlignment, FileAlignment, SizeOfHeaders, SizeOfImage;
    ULONG HeaderBytes = (ULONG)min(FileSize, (ULONG64)MI_HEADER_BUFFER_SIZE);
    BOOLEAN HeaderFromData = FALSE;
    PMI_CONTROL_AREA Data;
    ULONG Transferred;
    NTSTATUS Status;
    PUCHAR Buffer;
    USHORT i;

    Buffer = ExAllocatePoolWithTag(NonPagedPool, MI_HEADER_BUFFER_SIZE, 'hImM');
    if (Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Buffer, MI_HEADER_BUFFER_SIZE);
    Status = MiPagingIo(Control->FileObject, 0, ROUND_UP(HeaderBytes, 512), Buffer, FALSE, &Transferred);
    if (!NT_SUCCESS(Status))
        goto Done;

    Data = MiReferenceDataControlArea(Control->FileObject->SectionObjectPointer);
    if (Data != NULL)
    {
        HeaderFromData = MiSegmentCopyResident(Data->Segment, Buffer, HeaderBytes);
        MiDereferenceControlArea(Data);
    }

    Status = STATUS_INVALID_IMAGE_FORMAT;
    DosHeader = (PIMAGE_DOS_HEADER)Buffer;

    if (HeaderBytes < sizeof(IMAGE_DOS_HEADER) || DosHeader->e_magic != IMAGE_DOS_SIGNATURE)
    {
        Status = STATUS_INVALID_IMAGE_NOT_MZ;
        goto Done;
    }

    if (DosHeader->e_lfanew <= 0 ||
        (ULONG)DosHeader->e_lfanew + sizeof(IMAGE_NT_HEADERS64) > HeaderBytes)
    {
        Status = STATUS_INVALID_IMAGE_PROTECT;
        goto Done;
    }

    NtHeaders = (PIMAGE_NT_HEADERS)(Buffer + DosHeader->e_lfanew);
    if (NtHeaders->Signature != IMAGE_NT_SIGNATURE)
    {
        PIMAGE_OS2_HEADER Os2Header = (PIMAGE_OS2_HEADER)NtHeaders;

        if (Os2Header->ne_magic != IMAGE_OS2_SIGNATURE)
            Status = STATUS_INVALID_IMAGE_PROTECT;
        else if (Os2Header->ne_exetyp == 2)
            Status = STATUS_INVALID_IMAGE_WIN_16;
        else if (Os2Header->ne_exetyp == 5)
            Status = STATUS_INVALID_IMAGE_PROTECT;
        else
            Status = STATUS_INVALID_IMAGE_NE_FORMAT;
        goto Done;
    }

    RtlZeroMemory(Information, sizeof(*Information));

    if (NtHeaders->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC && sizeof(ULONG_PTR) < sizeof(ULONG64))
    {
        Status = STATUS_INVALID_IMAGE_WIN_64;
        goto Done;
    }

    if ((NtHeaders->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
         MiIsImageMachine32Bit(NtHeaders->FileHeader.Machine)) ||
        (NtHeaders->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC &&
         MiIsImageMachine64Bit(NtHeaders->FileHeader.Machine)) ||
        (!MiIsImageMachine64Bit(NtHeaders->FileHeader.Machine) &&
         !MiIsImageMachine32Bit(NtHeaders->FileHeader.Machine)))
    {
        goto Done;
    }

    if (NtHeaders->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC)
    {
        PIMAGE_OPTIONAL_HEADER64 Optional = &((PIMAGE_NT_HEADERS64)NtHeaders)->OptionalHeader;

        Control->Image64 = TRUE;
        Control->BasedAddress = (PVOID)(ULONG_PTR)Optional->ImageBase;
        SectionAlignment = Optional->SectionAlignment;
        FileAlignment = Optional->FileAlignment;
        SizeOfHeaders = Optional->SizeOfHeaders;
        SizeOfImage = Optional->SizeOfImage;
        Information->MaximumStackSize = (SIZE_T)Optional->SizeOfStackReserve;
        Information->CommittedStackSize = (SIZE_T)Optional->SizeOfStackCommit;
        Information->SubSystemType = Optional->Subsystem;
        Information->SubSystemMinorVersion = Optional->MinorSubsystemVersion;
        Information->SubSystemMajorVersion = Optional->MajorSubsystemVersion;
        Information->DllCharacteristics = Optional->DllCharacteristics;
        Information->CheckSum = Optional->CheckSum;
        Information->TransferAddress = (PVOID)((ULONG_PTR)Optional->ImageBase + Optional->AddressOfEntryPoint);
        Information->ImageContainsCode = (BOOLEAN)(Optional->SizeOfCode != 0 || Optional->AddressOfEntryPoint != 0 ||
                                                   (Optional->SectionAlignment & (PAGE_SIZE - 1)) != 0);
        DataDirectory = Optional->DataDirectory;
        if (NtHeaders->FileHeader.SizeOfOptionalHeader > FIELD_OFFSET(IMAGE_OPTIONAL_HEADER64, DataDirectory))
            DataDirectoryCount = min(Optional->NumberOfRvaAndSizes,
                                     (ULONG)((NtHeaders->FileHeader.SizeOfOptionalHeader -
                                              FIELD_OFFSET(IMAGE_OPTIONAL_HEADER64, DataDirectory)) /
                                             sizeof(IMAGE_DATA_DIRECTORY)));
    }
    else if (NtHeaders->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC)
    {
        PIMAGE_OPTIONAL_HEADER32 Optional = &((PIMAGE_NT_HEADERS32)NtHeaders)->OptionalHeader;

        Control->BasedAddress = (PVOID)(ULONG_PTR)Optional->ImageBase;
        SectionAlignment = Optional->SectionAlignment;
        FileAlignment = Optional->FileAlignment;
        SizeOfHeaders = Optional->SizeOfHeaders;
        SizeOfImage = Optional->SizeOfImage;
        Information->MaximumStackSize = Optional->SizeOfStackReserve;
        Information->CommittedStackSize = Optional->SizeOfStackCommit;
        Information->SubSystemType = Optional->Subsystem;
        Information->SubSystemMinorVersion = Optional->MinorSubsystemVersion;
        Information->SubSystemMajorVersion = Optional->MajorSubsystemVersion;
        Information->DllCharacteristics = Optional->DllCharacteristics;
        Information->CheckSum = Optional->CheckSum;
        Information->TransferAddress = (PVOID)((ULONG_PTR)Optional->ImageBase + Optional->AddressOfEntryPoint);
        Information->ImageContainsCode = (BOOLEAN)(Optional->SizeOfCode != 0 || Optional->AddressOfEntryPoint != 0 ||
                                                   (Optional->SectionAlignment & (PAGE_SIZE - 1)) != 0);
        DataDirectory = Optional->DataDirectory;
        if (NtHeaders->FileHeader.SizeOfOptionalHeader > FIELD_OFFSET(IMAGE_OPTIONAL_HEADER32, DataDirectory))
            DataDirectoryCount = min(Optional->NumberOfRvaAndSizes,
                                     (ULONG)((NtHeaders->FileHeader.SizeOfOptionalHeader -
                                              FIELD_OFFSET(IMAGE_OPTIONAL_HEADER32, DataDirectory)) /
                                             sizeof(IMAGE_DATA_DIRECTORY)));
    }
    else
    {
        goto Done;
    }

    if (NtHeaders->FileHeader.Machine == IMAGE_FILE_MACHINE_ARM64 &&
        ((Information->DllCharacteristics & (IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE | IMAGE_DLLCHARACTERISTICS_NX_COMPAT)) !=
         (IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE | IMAGE_DLLCHARACTERISTICS_NX_COMPAT) ||
         (NtHeaders->FileHeader.Characteristics & IMAGE_FILE_RELOCS_STRIPPED)))
    {
        goto Done;
    }

    Information->ImageCharacteristics = NtHeaders->FileHeader.Characteristics;
    Information->Machine = NtHeaders->FileHeader.Machine;
    Information->ImageFileSize = (ULONG)FileSize;

    if (SizeOfImage == 0 || SectionAlignment == 0 || FileAlignment == 0 ||
        (SectionAlignment & (SectionAlignment - 1)) || (FileAlignment & (FileAlignment - 1)) ||
        SectionAlignment < FileAlignment)
    {
        goto Done;
    }

    Control->ImageSize = ROUND_TO_PAGES(SizeOfImage);

    SectionHeader = IMAGE_FIRST_SECTION(NtHeaders);
    if ((PUCHAR)(SectionHeader + NtHeaders->FileHeader.NumberOfSections) > Buffer + HeaderBytes)
    {
        Status = STATUS_INVALID_IMAGE_PROTECT;
        goto Done;
    }

    for (i = 0; i < NtHeaders->FileHeader.NumberOfSections; i++)
    {
        if (SectionHeader[i].Characteristics & IMAGE_SCN_MEM_EXECUTE)
            Information->ImageContainsCode = TRUE;
    }

    if (DataDirectoryCount > IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR &&
        DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR].VirtualAddress &&
        DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR].Size)
    {
        ClrDirectory = &DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR];
    }

    if (DataDirectoryCount > IMAGE_DIRECTORY_ENTRY_BASERELOC &&
        DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress &&
        DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size &&
        !(NtHeaders->FileHeader.Characteristics & IMAGE_FILE_RELOCS_STRIPPED))
    {
        HasRelocations = TRUE;
    }

    Information->LoaderFlags = (ClrDirectory != NULL);
    if (ClrDirectory != NULL)
    {
        MiReadImageClrFlags(Control,
                            Control->Image64,
                            SectionHeader,
                            NtHeaders->FileHeader.NumberOfSections,
                            ClrDirectory->VirtualAddress,
                            SizeOfHeaders,
                            FileSize,
                            Information);
    }

    Layout = ExAllocatePoolWithTag(NonPagedPool,
                                   (NtHeaders->FileHeader.NumberOfSections + 1) * sizeof(MI_SEGMENT_LAYOUT), 'lImM');
    if (Layout == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    if (SectionAlignment < PAGE_SIZE || (FileAlignment & 511))
    {
        Information->ImageMappedFlat = 1;
        Layout[0].FirstPage = 0;
        Layout[0].PageCount = Control->ImageSize >> PAGE_SHIFT;
        Layout[0].FileOffset = 0;
        Layout[0].FileBytes = min(FileSize, Control->ImageSize);
        Layout[0].Protection = MI_PROT_EXECUTE_READWRITE;
        LayoutCount = 1;
    }
    else
    {
        Layout[0].FirstPage = 0;
        Layout[0].PageCount = BYTES_TO_PAGES(SizeOfHeaders);
        Layout[0].FileOffset = 0;
        Layout[0].FileBytes = min((ULONG64)SizeOfHeaders, FileSize);
        Layout[0].Protection = MI_PROT_READONLY;
        LayoutCount = 1;

        for (i = 0; i < NtHeaders->FileHeader.NumberOfSections; i++)
        {
            ULONG VirtualSize = SectionHeader[i].Misc.VirtualSize ? SectionHeader[i].Misc.VirtualSize
                                                                   : SectionHeader[i].SizeOfRawData;
            ULONG64 RawOffset = SectionHeader[i].PointerToRawData & ~511ULL;
            ULONG64 RawBytes = ((ULONG64)SectionHeader[i].SizeOfRawData + (SectionHeader[i].PointerToRawData & 511) + 511) & ~511ULL;
            PMI_SEGMENT_LAYOUT Entry = &Layout[LayoutCount];

            if ((ULONG64)SectionHeader[i].PointerToRawData + SectionHeader[i].SizeOfRawData > MAXULONG)
            {
                Status = STATUS_INVALID_IMAGE_FORMAT;
                goto Done;
            }

            if (VirtualSize == 0)
                continue;

            if ((SectionHeader[i].VirtualAddress & (PAGE_SIZE - 1)) ||
                (ULONG64)SectionHeader[i].VirtualAddress + VirtualSize > Control->ImageSize)
            {
                Status = STATUS_INVALID_IMAGE_FORMAT;
                goto Done;
            }

            if (SectionHeader[i].PointerToRawData == 0 ||
                (SectionHeader[i].Characteristics & IMAGE_SCN_CNT_UNINITIALIZED_DATA))
            {
                RawBytes = (SectionHeader[i].PointerToRawData == 0) ? 0 : RawBytes;
            }

            if (RawBytes > ROUND_TO_PAGES(VirtualSize))
                RawBytes = ROUND_TO_PAGES(VirtualSize);

            if (RawOffset >= FileSize)
                RawBytes = 0;
            else if (RawOffset + RawBytes > FileSize)
                RawBytes = FileSize - RawOffset;

            Entry->FirstPage = SectionHeader[i].VirtualAddress >> PAGE_SHIFT;
            Entry->PageCount = BYTES_TO_PAGES(VirtualSize);
            Entry->FileOffset = RawOffset;
            Entry->FileBytes = RawBytes;
            Entry->Protection = MiImageSectionProtection(SectionHeader[i].Characteristics);
            LayoutCount++;
        }
    }

    if (!Information->ImageMappedFlat &&
        (Information->DllCharacteristics & IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE) &&
        !(Information->ImageCharacteristics & IMAGE_FILE_RELOCS_STRIPPED) &&
        (HasRelocations || Information->ImageContainsCode) &&
        ClrDirectory == NULL)
    {
        Information->ImageDynamicallyRelocated = 1;
    }

    ImageOps.Release = NULL;
    Status = MiSegmentCreate(&MiSystem, MiSegmentImage, Control->ImageSize, MI_PROT_EXECUTE_READ, &ImageOps,
                             Control, Layout, LayoutCount, &Control->Segment);
    if (NT_SUCCESS(Status) && HeaderFromData && !Information->ImageMappedFlat && SizeOfHeaders <= HeaderBytes)
    {
        Status = MiReplaceImageHeader(Control, Buffer, SizeOfHeaders);
        if (!NT_SUCCESS(Status))
        {
            MiSegmentDereferenceAndClose(Control->Segment);
            Control->Segment = NULL;
        }
    }
    if (NT_SUCCESS(Status))
    {
#ifdef _M_AMD64
        if (Information->Machine == IMAGE_FILE_MACHINE_AMD64)
        {
            Control->Segment->BuildCfgPage = MiBuildAmd64CfgPage;
            if (DataDirectoryCount > IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG)
                Status = MiCaptureImageGuardTargets(Control, &DataDirectory[IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG]);
        }
#endif
        if (NT_SUCCESS(Status) && HasRelocations && Information->ImageDynamicallyRelocated &&
            Information->Machine == IMAGE_FILE_MACHINE_AMD64 && DataDirectoryCount > IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG)
        {
            BOOLEAN HasOverrides;
            Status = MiValidateImageDynamicRelocations(Control, &DataDirectory[IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG],
                                                       SectionHeader, NtHeaders->FileHeader.NumberOfSections,
                                                       &HasOverrides);
#ifdef _M_AMD64
            if (NT_SUCCESS(Status) && HasOverrides)
                Status = MiReadImageHotpatchFlag(Control, &DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG]);
#endif
        }
        if (NT_SUCCESS(Status))
            Status = MiRelocateImageControlArea(Control, DosHeader->e_lfanew,
                                                HasRelocations ? &DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC] : NULL);
        if (NT_SUCCESS(Status))
            Control->Segment->FileOps.Release = MiControlRelease;
        else
        {
            MiSegmentDereferenceAndClose(Control->Segment);
            Control->Segment = NULL;
        }
    }

Done:
    if (Layout != NULL)
        ExFreePoolWithTag(Layout, 'lImM');

    ExFreePoolWithTag(Buffer, 'hImM');
    return Status;
}

static
NTSTATUS
MiCreateImageControlArea(
    _In_ PFILE_OBJECT FileObject,
    _In_ BOOLEAN SystemDll,
    _Out_ PMI_CONTROL_AREA *ControlOut)
{
    PSECTION_OBJECT_POINTERS Pointers = FileObject->SectionObjectPointer;
    PMI_RWLOCK ControlLock;
    PMI_CONTROL_AREA Control;
    PMI_CONTROL_AREA Existing = NULL;
    PMI_IMAGE_BUILD Build;
    LARGE_INTEGER FileSize;
    NTSTATUS Status;

    *ControlOut = NULL;

    if (Pointers == NULL)
        return STATUS_INVALID_FILE_FOR_SECTION;

    ControlLock = MiControlLockFor(Pointers);

    Status = FsRtlGetFileSize(FileObject, &FileSize);
    if (!NT_SUCCESS(Status))
        return Status;

    if (FileSize.QuadPart == 0)
        return STATUS_INVALID_FILE_FOR_SECTION;

    if (Pointers->SharedCacheMap != NULL || Pointers->DataSectionObject != NULL)
    {
        IO_STATUS_BLOCK IoStatus;

        CcFlushCache(Pointers, NULL, 0, &IoStatus);
        if (!NT_SUCCESS(IoStatus.Status))
            return IoStatus.Status;
    }

    MI_RW_ACQUIRE_EXCLUSIVE(ControlLock);

    for (;;)
    {
        while (!MiLookupControlArea(Pointers, TRUE, &Control))
        {
            MI_RW_RELEASE_EXCLUSIVE(ControlLock);
            MiWaitForControlTeardown();
            MI_RW_ACQUIRE_EXCLUSIVE(ControlLock);
        }

        if (Control != NULL)
        {
            MI_RW_RELEASE_EXCLUSIVE(ControlLock);
            *ControlOut = Control;
            return STATUS_SUCCESS;
        }

        Build = MiFindImageBuild(Pointers);
        if (Build == NULL)
            break;

        InterlockedIncrement(&Build->References);
        MI_RW_RELEASE_EXCLUSIVE(ControlLock);
        KeWaitForSingleObject(&Build->Done, Executive, KernelMode, FALSE, NULL);
        MiDereferenceImageBuild(Build);
        MI_RW_ACQUIRE_EXCLUSIVE(ControlLock);
    }

    Build = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Build), 'bImM');
    if (Build == NULL)
    {
        MI_RW_RELEASE_EXCLUSIVE(ControlLock);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Build->Pointers = Pointers;
    Build->References = 1;
    KeInitializeEvent(&Build->Done, NotificationEvent, FALSE);
    InsertTailList(&MiImageBuilds[MiControlIndexFor(Pointers)], &Build->Links);
    MI_RW_RELEASE_EXCLUSIVE(ControlLock);

    Control = MiAllocateControlArea(FileObject, TRUE);
    if (Control != NULL)
        Control->CfgScp = SystemDll;
    Status = (Control != NULL) ? MiBuildImageControlArea(Control, (ULONG64)FileSize.QuadPart)
                               : STATUS_INSUFFICIENT_RESOURCES;

    MI_RW_ACQUIRE_EXCLUSIVE(ControlLock);

    if (NT_SUCCESS(Status))
    {
        while (!MiLookupControlArea(Pointers, TRUE, &Existing))
        {
            MI_RW_RELEASE_EXCLUSIVE(ControlLock);
            MiWaitForControlTeardown();
            MI_RW_ACQUIRE_EXCLUSIVE(ControlLock);
        }

        if (Existing == NULL)
            Pointers->ImageSectionObject = Control;
    }

    RemoveEntryList(&Build->Links);
    MI_RW_RELEASE_EXCLUSIVE(ControlLock);
    KeSetEvent(&Build->Done, IO_NO_INCREMENT, FALSE);
    MiDereferenceImageBuild(Build);

    if (!NT_SUCCESS(Status))
    {
        if (Control != NULL)
            MiFreeControlArea(Control);
        return Status;
    }

    if (Existing != NULL)
    {
        MiSegmentDereferenceAndClose(Control->Segment);
        *ControlOut = Existing;
        return STATUS_SUCCESS;
    }

    *ControlOut = Control;
    return STATUS_SUCCESS;
}

static
NTSTATUS
MiCreateImageControlAreaWaiting(
    _In_ PFILE_OBJECT FileObject,
    _In_ BOOLEAN SystemDll,
    _Out_ PMI_CONTROL_AREA *ControlOut)
{
    ULONG Attempts = 0;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    do
    {
        Status = MiCreateImageControlArea(FileObject, SystemDll, ControlOut);
        ASSERT(NT_SUCCESS(Status) || *ControlOut == NULL);
    } while (Status == STATUS_NO_MEMORY && NT_SUCCESS(MiWaitForMemory(Status, &Attempts)));

    return Status;
}

static
VOID
NTAPI
MiDeleteSection(
    _In_ PVOID ObjectBody)
{
    PMI_SECTION_OBJECT Section = ObjectBody;

    if (Section->Control == NULL)
        return;

    if (Section->Control->Physical)
    {
        ExFreePoolWithTag(Section->Control, 'aCmM');
    }
    else
    {
        if (!Section->Control->Image && Section->Control->FileObject != NULL && !Section->DataScan)
            MiAdjustSegmentCount(&Section->Control->Segment->SectionObjects, -1);
        MiDereferenceControlArea(Section->Control);
    }
}

CODE_SEG("INIT")
NTSTATUS
NTAPI
MmCreatePhysicalMemorySection(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\PhysicalMemory");
    OBJECT_ATTRIBUTES ObjectAttributes;
    PMI_SECTION_OBJECT Section;
    PMI_CONTROL_AREA Control;
    NTSTATUS Status;
    HANDLE Handle;

    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_PERMANENT | OBJ_KERNEL_EXCLUSIVE, NULL, NULL);

    Status = ObCreateObject(KernelMode, MmSectionObjectType, &ObjectAttributes, KernelMode, NULL,
                            sizeof(MI_SECTION_OBJECT), 0, 0, (PVOID *)&Section);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(Section, sizeof(*Section));

    Control = MiAllocateControlArea(NULL, FALSE);
    if (Control == NULL)
    {
        ObDereferenceObject(Section);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Control->Physical = TRUE;
    Section->Control = Control;
    Section->SizeOfSection.QuadPart = (LONGLONG)((ULONG64)(MmHighestPhysicalPage + 1) << PAGE_SHIFT);
    Section->InitialProtection = PAGE_EXECUTE_READWRITE;
    Section->Protection = MI_PROT_EXECUTE_READWRITE;
    Section->AllocationAttributes = 0;

    Status = ObInsertObject(Section, NULL, SECTION_ALL_ACCESS, 0, NULL, &Handle);
    if (!NT_SUCCESS(Status))
        return Status;

    ObCloseHandle(Handle, KernelMode);
    return STATUS_SUCCESS;
}

static
NTSTATUS
MiAllocateBasedAddress(
    _In_ ULONG64 Size,
    _Out_ PVOID *BasedAddress)
{
    ULONG64 Top = (((ULONG64)(ULONG_PTR)MM_HIGHEST_VAD_ADDRESS + 1) / 2) & ~(ULONG64)(MI_ALLOCATION_GRANULARITY - 1);
    ULONG64 Length;

    if (Size == 0 || Size > Top - MI_ALLOCATION_GRANULARITY)
        return STATUS_NO_MEMORY;

    Length = (Size + MI_ALLOCATION_GRANULARITY - 1) & ~(ULONG64)(MI_ALLOCATION_GRANULARITY - 1);

    for (;;)
    {
        LONG64 Old = InterlockedCompareExchange64(&MiBasedSectionCursor, 0, 0);
        ULONG64 Current = (Old != 0) ? (ULONG64)Old : Top;

        if (Length > Current - MI_ALLOCATION_GRANULARITY)
            return STATUS_NO_MEMORY;

        if (InterlockedCompareExchange64(&MiBasedSectionCursor, (LONG64)(Current - Length), Old) == Old)
        {
            *BasedAddress = (PVOID)(ULONG_PTR)(Current - Length);
            return STATUS_SUCCESS;
        }
    }
}

NTSTATUS
MiSectionInitialize(VOID)
{
    OBJECT_TYPE_INITIALIZER Initializer;
    UNICODE_STRING Name;
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < MI_CONTROL_LOCKS; Index++)
    {
        MI_RW_INIT(&MiControlLocks[Index]);
        InitializeListHead(&MiImageBuilds[Index]);
    }
    MI_MUTEX_INIT(&MiImageWindowLock);

    RtlZeroMemory(&Initializer, sizeof(Initializer));
    RtlInitUnicodeString(&Name, L"Section");
    Initializer.Length = sizeof(Initializer);
    Initializer.ObjectTypeCode = MI_NT_SECTION_TYPE_CODE;
    Initializer.DefaultPagedPoolCharge = MI_NT_SECTION_PAGED_CHARGE;
    Initializer.PoolType = PagedPool;
    Initializer.UseDefaultObject = TRUE;
    Initializer.GenericMapping = MiSectionMapping;
    Initializer.DeleteProcedure = MiDeleteSection;
    Initializer.ValidAccessMask = SECTION_ALL_ACCESS;
    Initializer.InvalidAttributes = OBJ_OPENLINK;

    Status = ObCreateObjectType(&Name, &Initializer, NULL, &MmSectionObjectType);
    if (!NT_SUCCESS(Status))
        return Status;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
MiCreateSectionWithMode(
    _Out_ PVOID *SectionObject,
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_ BOOLEAN DataScan,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _Inout_ PLARGE_INTEGER MaximumSize,
    _In_ ULONG SectionPageProtection,
    _In_ ULONG AllocationAttributes,
    _In_opt_ HANDLE FileHandle,
    _In_opt_ PFILE_OBJECT FileObject)
{
    PFILE_OBJECT File = FileObject;
    PMI_CONTROL_AREA Control = NULL;
    PMI_SECTION_OBJECT Section;
    PVOID BasedAddress = NULL;
    BOOLEAN FileReferenced = FALSE;
    ULONG64 Size = 0;
    ULONG Protection;
    ULONG FragmentationPass = 0;
    NTSTATUS Status;

    if (!(AllocationAttributes & (SEC_COMMIT | SEC_RESERVE | SEC_IMAGE)))
        return STATUS_INVALID_PARAMETER_6;

    if ((AllocationAttributes & (SEC_COMMIT | SEC_RESERVE)) == (SEC_COMMIT | SEC_RESERVE))
        return STATUS_INVALID_PARAMETER_6;

    /* SEC_IMAGE_NO_EXECUTE is SEC_IMAGE | SEC_NOCACHE */
    if ((AllocationAttributes & SEC_IMAGE) && (AllocationAttributes & (SEC_COMMIT | SEC_RESERVE)))
        return STATUS_INVALID_PARAMETER_6;

    if (AllocationAttributes & SEC_LARGE_PAGES)
    {
        ULONG64 LargePageMinimum = MiSystem.Arch->LargePageSize;

        if (!MiSystem.Arch->SupportsLargePages || LargePageMinimum == 0)
            return STATUS_NOT_SUPPORTED;

        if (!(AllocationAttributes & SEC_COMMIT) || FileHandle != NULL || FileObject != NULL || MaximumSize == NULL)
            return STATUS_INVALID_PARAMETER_6;

        if (MaximumSize->QuadPart <= 0 || (MaximumSize->QuadPart % LargePageMinimum) != 0)
            return STATUS_INVALID_PARAMETER_4;

        if (!SeSinglePrivilegeCheck(SeLockMemoryPrivilege, PreviousMode))
            return STATUS_PRIVILEGE_NOT_HELD;
    }

    if (!(AllocationAttributes & SEC_IMAGE))
        Size = (ULONG64)MaximumSize->QuadPart;

    if (!MiProtectionFromWin32(SectionPageProtection, &Protection) || !MI_PROT_IS_ACCESSIBLE(Protection))
        return STATUS_INVALID_PAGE_PROTECTION;

    if (AllocationAttributes & SEC_PARTITION_OWNER_HANDLE)
    {
        if (FileHandle != (HANDLE)(LONG_PTR)MEMORY_CURRENT_PARTITION_HANDLE &&
            FileHandle != (HANDLE)(LONG_PTR)MEMORY_SYSTEM_PARTITION_HANDLE)
        {
            /* TODO: sections owned by a partition other than the system partition */
            return STATUS_NOT_SUPPORTED;
        }

        FileHandle = NULL;
    }

    if (File != NULL && (AllocationAttributes & SEC_IMAGE))
        return STATUS_INVALID_PARAMETER_6;

    if (File == NULL && FileHandle == NULL && (AllocationAttributes & SEC_IMAGE))
        return STATUS_INVALID_FILE_FOR_SECTION;

    if (File == NULL && FileHandle != NULL)
    {
        static const ACCESS_MASK FileAccessForProtection[8] =
        {
            FILE_READ_DATA,
            FILE_READ_DATA,
            FILE_EXECUTE,
            FILE_EXECUTE | FILE_READ_DATA,
            FILE_WRITE_DATA | FILE_READ_DATA,
            FILE_READ_DATA,
            FILE_EXECUTE | FILE_WRITE_DATA | FILE_READ_DATA,
            FILE_EXECUTE | FILE_READ_DATA
        };
        ACCESS_MASK FileAccess = FileAccessForProtection[Protection & MI_PROT_ACCESS_MASK];

        Status = ObReferenceObjectByHandle(FileHandle, FileAccess, IoFileObjectType, PreviousMode, (PVOID *)&File,
                                           NULL);
        if (!NT_SUCCESS(Status))
            return Status;

        FileReferenced = TRUE;
    }

    if (File != NULL && File->SectionObjectPointer == NULL)
    {
        if (FileReferenced)
            ObDereferenceObject(File);

        return STATUS_INVALID_FILE_FOR_SECTION;
    }

    if (File == NULL)
    {
        ULONG64 SizeLimit = ((ULONG64)MmSizeOfPagedPoolInBytes / sizeof(MI_PTE)) << PAGE_SHIFT;
        ULONG SegmentProtection = MI_PROT_EXECUTE_READWRITE;

        if (AllocationAttributes & SEC_NOCACHE)
        {
            Protection |= MI_PROT_NOCACHE;
            SegmentProtection |= MI_PROT_NOCACHE;
        }
        else if (AllocationAttributes & SEC_WRITECOMBINE)
        {
            Protection |= MI_PROT_WRITECOMBINE;
            SegmentProtection |= MI_PROT_WRITECOMBINE;
        }

        if (Size == 0)
            return STATUS_INVALID_PARAMETER_4;

        if (Size > MI_NT_MAXIMUM_PAGEFILE_SECTION_SIZE)
            return STATUS_SECTION_TOO_BIG;

        if ((AllocationAttributes & SEC_RESERVE) && Size > SizeLimit)
            return STATUS_INSUFFICIENT_RESOURCES;

        Size = (Size + PAGE_SIZE - 1) & ~((ULONG64)PAGE_SIZE - 1);

        Control = MiAllocateControlArea(NULL, FALSE);
        if (Control == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        Status = (AllocationAttributes & SEC_LARGE_PAGES)
            ? MiSegmentCreateLarge(&MiSystem, Size, Protection, &MiControlAnonymousOps, Control, &Control->Segment)
            : (AllocationAttributes & SEC_RESERVE)
            ? MiSegmentCreateReserved(&MiSystem, Size, SegmentProtection, &MiControlAnonymousOps, Control,
                                      &Control->Segment)
            : MiSegmentCreate(&MiSystem, MiSegmentPageFileBacked, Size, SegmentProtection,
                               &MiControlAnonymousOps, Control, NULL, 0, &Control->Segment);
        while (Status == STATUS_NO_MEMORY && (AllocationAttributes & SEC_LARGE_PAGES) &&
               MiRelieveFragmentation(&MiSystem, &MiProcessManager, &FragmentationPass))
        {
            Status = MiSegmentCreateLarge(&MiSystem, Size, Protection, &MiControlAnonymousOps, Control,
                                          &Control->Segment);
        }
        if (!NT_SUCCESS(Status))
        {
            MiFreeControlArea(Control);
            return Status;
        }
    }
    else if (AllocationAttributes & SEC_IMAGE)
    {
        BOOLEAN SystemDll = (BOOLEAN)(IMAGE_FILE_MACHINE_NATIVE == IMAGE_FILE_MACHINE_AMD64 &&
                                      SectionObject == &PspSystemDllSection);
        /* Include the native system DLL's supplemental page in its ASLR reservation. */
        Status = MiCreateImageControlAreaWaiting(File, SystemDll, &Control);
        if (NT_SUCCESS(Status))
        {
            Status = MiValidateImageSigningPolicy(File, &Control->SigningState);
            if (!NT_SUCCESS(Status))
                MiDereferenceControlArea(Control);
            else if (SystemDll)
                Control->Segment->CfgSystemDll = TRUE;
        }
        if (NT_SUCCESS(Status))
        {
            Size = (MaximumSize != NULL && MaximumSize->QuadPart != 0) ? (ULONG64)MaximumSize->QuadPart
                                                                      : Control->ImageSize;
            if (Size > (ULONG64)ROUND_TO_PAGES(Control->ImageSize))
            {
                MiDereferenceControlArea(Control);
                Status = STATUS_SECTION_TOO_BIG;
            }
            else if (!(AllocationAttributes & SEC_NOCACHE))
            {
                MiCacheImageBuildCatalog(File, &Control->SigningState);
            }
        }
    }
    else
    {
        LARGE_INTEGER FileSize;

        Status = FsRtlGetFileSize(File, &FileSize);

        if (NT_SUCCESS(Status) && Size == 0)
        {
            Size = (ULONG64)FileSize.QuadPart;
            if (Size == 0)
                Status = STATUS_MAPPED_FILE_SIZE_ZERO;
        }
        else if (NT_SUCCESS(Status) && Size > (ULONG64)FileSize.QuadPart)
        {
            if (!MI_PROT_IS_WRITABLE(Protection) || ((Size - 1) >> PAGE_SHIFT) >= MI_MAXIMUM_SEGMENT_PAGES)
            {
                Status = STATUS_SECTION_TOO_BIG;
            }
            else
            {
                FILE_END_OF_FILE_INFORMATION EndOfFile;

                EndOfFile.EndOfFile.QuadPart = (LONGLONG)Size;
                Status = IoSetInformation(File, FileEndOfFileInformation, sizeof(EndOfFile), &EndOfFile);
            }
        }

        if (NT_SUCCESS(Status))
            Status = MiCreateDataControlArea(File, Size, &Control);
    }

    if (FileReferenced)
        ObDereferenceObject(File);

    if (!NT_SUCCESS(Status))
        return Status;

    if ((AllocationAttributes & SEC_BASED) && !Control->Image)
    {
        Status = MiAllocateBasedAddress(Size, &BasedAddress);
        if (!NT_SUCCESS(Status))
        {
            MiDereferenceControlArea(Control);
            return Status;
        }
    }

    Status = ObCreateObject(PreviousMode, MmSectionObjectType, ObjectAttributes, PreviousMode, NULL,
                            sizeof(MI_SECTION_OBJECT), 0, 0, (PVOID *)&Section);
    if (!NT_SUCCESS(Status))
    {
        MiDereferenceControlArea(Control);
        return Status;
    }

    RtlZeroMemory(Section, sizeof(*Section));
    Section->Control = Control;
    Section->DataScan = DataScan;
    if (!Control->Image && Control->FileObject != NULL && !DataScan)
        MiAdjustSegmentCount(&Control->Segment->SectionObjects, 1);
    Section->SizeOfSection.QuadPart = (LONGLONG)Size;
    Section->InitialProtection = SectionPageProtection;
    Section->Protection = Protection;
    Section->AllocationAttributes = AllocationAttributes;
    Section->BasedAddress = BasedAddress;

    *SectionObject = Section;
    UNREFERENCED_PARAMETER(DesiredAccess);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
MmCreateSection(
    _Out_ PVOID *SectionObject,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _Inout_ PLARGE_INTEGER MaximumSize,
    _In_ ULONG SectionPageProtection,
    _In_ ULONG AllocationAttributes,
    _In_opt_ HANDLE FileHandle,
    _In_opt_ PFILE_OBJECT FileObject)
{
    /* Whatever the thread was doing before, what this caller passes is the kernel's own */
    return MiCreateSectionWithMode(SectionObject, KernelMode, FALSE, DesiredAccess, ObjectAttributes,
                                   MaximumSize, SectionPageProtection, AllocationAttributes, FileHandle, FileObject);
}

/*
 * The same, for a scanner that only reads the file: the file stays free to be
 * renamed, overwritten or deleted while such a section is open.
 */
NTSTATUS
NTAPI
MmCreateSectionForDataScan(
    _Out_ PVOID *SectionObject,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _Inout_ PLARGE_INTEGER MaximumSize,
    _In_ ULONG SectionPageProtection,
    _In_ ULONG AllocationAttributes,
    _In_ PFILE_OBJECT FileObject)
{
    return MiCreateSectionWithMode(SectionObject, KernelMode, TRUE, DesiredAccess, ObjectAttributes,
                                   MaximumSize, SectionPageProtection, AllocationAttributes, NULL, FileObject);
}

BOOLEAN
MiFrameIsRam(
    _In_ ULONG64 Frame)
{
    ULONG i;

    if (MmPhysicalMemoryBlock == NULL)
        return FALSE;

    for (i = 0; i < MmPhysicalMemoryBlock->NumberOfRuns; i++)
    {
        if (Frame >= MmPhysicalMemoryBlock->Run[i].BasePage &&
            Frame < MmPhysicalMemoryBlock->Run[i].BasePage + MmPhysicalMemoryBlock->Run[i].PageCount)
        {
            return TRUE;
        }
    }

    return FALSE;
}

static
NTSTATUS
MiMapPhysicalView(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _Inout_ PVOID *BaseAddress,
    _Inout_opt_ PLARGE_INTEGER SectionOffset,
    _Inout_ PSIZE_T ViewSize,
    _In_ ULONG Protection,
    _In_ ULONG Win32Protect)
{
    ULONG64 Physical = (SectionOffset != NULL) ? (ULONG64)SectionOffset->QuadPart : 0;
    ULONG64 Delta = Physical & (PAGE_SIZE - 1);
    ULONG64 Size = ROUND_TO_PAGES((ULONG64)*ViewSize + Delta);
    ULONG64 Base = (ULONG64)(ULONG_PTR)PAGE_ALIGN(*BaseAddress);
    ULONG64 FirstFrame = Physical >> PAGE_SHIFT;
    ULONG LeafFlags = 0;
    PMI_FRAME_NUMBER Frames;
    NTSTATUS Status;
    ULONG Count;
    ULONG i;

    if (Space->IsSystem)
        return STATUS_NOT_SUPPORTED;

    if (*ViewSize == 0 || Size > MAXULONG)
        return STATUS_INVALID_VIEW_SIZE;

    Count = (ULONG)(Size >> PAGE_SHIFT);

    if (!MiFrameIsRam(FirstFrame))
        LeafFlags = MI_LEAF_DEVICE;
    else if (Win32Protect & PAGE_NOCACHE)
        LeafFlags = MI_LEAF_NOCACHE;
    else if (Win32Protect & PAGE_WRITECOMBINE)
        LeafFlags = MI_LEAF_WRITECOMBINE;

    Frames = ExAllocatePoolWithTag(NonPagedPool, (SIZE_T)Count * sizeof(*Frames), 'hPmM');
    if (Frames == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    for (i = 0; i < Count; i++)
        Frames[i] = (MI_FRAME_NUMBER)(FirstFrame + i);

    Status = MiMapFramesUser(Space, Frames, Count, MI_PROT_WITHOUT_CACHE(Protection), LeafFlags, FALSE, &Base);
    ExFreePoolWithTag(Frames, 'hPmM');

    if (!NT_SUCCESS(Status))
        return Status;

    *BaseAddress = (PVOID)(ULONG_PTR)Base;
    *ViewSize = (SIZE_T)Size;

    if (SectionOffset != NULL)
        SectionOffset->QuadPart = (LONGLONG)(Physical - Delta);

    return STATUS_SUCCESS;
}

static
NTSTATUS
MiMapSectionView(
    _In_ PMI_SECTION_OBJECT Section,
    _Inout_ PMI_ADDRESS_SPACE Space,
    _Inout_ PVOID *BaseAddress,
    _In_ ULONG_PTR ZeroBits,
    _Inout_opt_ PLARGE_INTEGER SectionOffset,
    _Inout_ PSIZE_T ViewSize,
    _In_ ULONG AllocationType,
    _In_ ULONG Win32Protect,
    _In_ BOOLEAN Inherit,
    _In_ ULONG64 LowestAddress,
    _In_ ULONG64 HighestEndingAddress)
{
    PMI_CONTROL_AREA Control = Section->Control;
    ULONG64 Offset = (SectionOffset != NULL) ? (ULONG64)SectionOffset->QuadPart : 0;
    ULONG64 Base = (ULONG64)(ULONG_PTR)*BaseAddress;
    ULONG64 Size = *ViewSize;
    ULONG64 Highest = ~0ULL;
    ULONG Attempts = 0;
    ULONG Protection;
    NTSTATUS Status;
    BOOLEAN NoExecute = (BOOLEAN)(Control->Image && (Section->AllocationAttributes & SEC_NOCACHE));
    BOOLEAN CfgScp = (BOOLEAN)(Control->Image && Control->Segment->BuildCfgPage && !NoExecute && !Space->IsSystem &&
                               (Control->CfgScp || (PspSystemDllSection &&
                                Control == ((PMI_SECTION_OBJECT)PspSystemDllSection)->Control)));

    if (!MiAllocationProtectionFromWin32(Win32Protect, &Protection))
    {
        return STATUS_INVALID_PAGE_PROTECTION;
    }

    if (Control->Physical)
        return MiMapPhysicalView(Space, BaseAddress, SectionOffset, ViewSize, Protection, Win32Protect);

    if (AllocationType & MEM_LARGE_PAGES)
    {
        if (Control->Segment->LargeFrames == NULL)
            return STATUS_INVALID_PARAMETER_9;
        if (((Base | Offset | Size) & (MiSystem.Arch->LargePageSize - 1)) != 0)
            return STATUS_MAPPED_ALIGNMENT;
    }

    if (Protection != MI_PROT_NOACCESS && !MiProtApplyCache(&Protection, MI_PROT_CACHE(Control->Segment->Protection)))
        return STATUS_INVALID_PAGE_PROTECTION;

    if (!Space->IsSystem)
    {
        Highest = (ULONG64)(ULONG_PTR)MM_HIGHEST_VAD_ADDRESS;

        if (ZeroBits != 0 && ZeroBits < 32)
            Highest = min(Highest, ~0ULL >> (ZeroBits + 32));
        else if (ZeroBits >= 32)
        {
            ULONG64 Mask = ZeroBits;
            ULONG Shift;

            for (Shift = 1; Shift < sizeof(Mask) * 8; Shift <<= 1)
                Mask |= Mask >> Shift;

            Highest = min(Highest, Mask);
        }

        if (HighestEndingAddress != 0)
            Highest = min(Highest, HighestEndingAddress);
    }

    if (Control->Image)
    {
        ULONG64 SectionSize = ROUND_TO_PAGES((ULONG64)Section->SizeOfSection.QuadPart);

        if (Offset != 0)
            return STATUS_INVALID_PARAMETER_6;

        if (Size == 0)
        {
            Size = SectionSize;
        }
        else
        {
            if (Size > ~0ULL - (PAGE_SIZE - 1))
                return STATUS_INVALID_VIEW_SIZE;

            Size = ROUND_TO_PAGES(Size);
            if (Size > SectionSize)
                return STATUS_INVALID_VIEW_SIZE;
        }

        if (Size < Control->ImageSize)
            CfgScp = FALSE;

        if (Base == 0 && !Space->IsSystem)
        {
            if (!Control->Image64)
            {
                BOOLEAN LowAddress;

                Status = MiImageNeedsLowAddress(Control, &LowAddress);
                if (!NT_SUCCESS(Status))
                    return Status;
                if (LowAddress)
                    Highest = min(Highest, MAXULONG);
            }
            Base = (ULONG64)(ULONG_PTR)Control->BasedAddress & ~(MI_ALLOCATION_GRANULARITY - 1);
        }
    }
    else
    {
        ULONG64 Delta = Offset & (((AllocationType & MEM_REPLACE_PLACEHOLDER) ? PAGE_SIZE : Space->Granularity) - 1);
        ULONG64 SectionSize = (ULONG64)Section->SizeOfSection.QuadPart;

        if (Offset >= SectionSize || Size > ~0ULL - Offset ||
            (!(AllocationType & MEM_RESERVE) && Size > SectionSize - Offset))
            return STATUS_INVALID_VIEW_SIZE;

        Offset -= Delta;

        if (Base == 0 && !Space->IsSystem && Section->BasedAddress != NULL)
            Base = (ULONG64)(ULONG_PTR)Section->BasedAddress + Offset;

        if (Size == 0)
            Size = SectionSize - Offset;
        else
            Size += Delta;

        if (Size > ~0ULL - (PAGE_SIZE - 1))
            return STATUS_INVALID_VIEW_SIZE;
    }

    Base &= ~(((AllocationType & (MEM_REPLACE_PLACEHOLDER | MEM_DOS_LIM)) ? PAGE_SIZE : Space->Granularity) - 1);

    for (;;)
    {
        ULONG64 TryBase = Base;
        ULONG64 TrySize = Size;

        Status = MiMapViewBounded(Space, Control->Segment, &TryBase, Offset, &TrySize,
                                  Protection | ((Win32Protect & PAGE_TARGETS_INVALID) ? MI_PROT_CFG_NO_UPDATE : 0),
                                  (AllocationType & (MEM_TOP_DOWN | MEM_RESERVE | MEM_LARGE_PAGES)) |
                                  ((AllocationType & MEM_REPLACE_PLACEHOLDER) ? MI_MEM_REPLACE_PLACEHOLDER : 0) |
                                  ((AllocationType & MEM_DOS_LIM) ? MI_MEM_PAGE_GRANULAR : 0) |
                                  (NoExecute ? MI_MEM_NO_EXECUTE_IMAGE : 0) | (CfgScp ? MI_MEM_CFG_SCP : 0),
                                  LowestAddress, Highest, Control->Image ? 0 : Section->Protection, Inherit);

        if (NT_SUCCESS(Status))
        {
            Base = TryBase;
            Size = TrySize;
            break;
        }

        if (Status == STATUS_CONFLICTING_ADDRESSES && Control->Image && *BaseAddress == NULL && Base != 0)
        {
            Base = 0;
            continue;
        }

        if (Status == STATUS_NO_MEMORY && Space->IsSystem && CcUnmapIdleViews((SIZE_T)Size) != 0)
            continue;

        if (Status != STATUS_NO_MEMORY || !NT_SUCCESS(MiWaitForMemory(Status, &Attempts)))
            break;
    }

    if (!NT_SUCCESS(Status))
        return Status;

    *BaseAddress = (PVOID)(ULONG_PTR)Base;
    *ViewSize = (SIZE_T)Size;

    if (SectionOffset != NULL)
        SectionOffset->QuadPart = (LONGLONG)Offset;

    if (Control->Image && !Space->IsSystem &&
        Base != ((ULONG64)(ULONG_PTR)Control->BasedAddress & ~(MI_ALLOCATION_GRANULARITY - 1)))
    {
        return STATUS_IMAGE_NOT_AT_BASE;
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
MiMapViewOfSectionInProcess(
    _In_ PVOID SectionObject,
    _In_ PEPROCESS Process,
    _Inout_ PVOID *BaseAddress,
    _In_ ULONG_PTR ZeroBits,
    _In_ SIZE_T CommitSize,
    _Inout_opt_ PLARGE_INTEGER SectionOffset,
    _Inout_ PSIZE_T ViewSize,
    _In_ SECTION_INHERIT InheritDisposition,
    _In_ ULONG AllocationType,
    _In_ ULONG Protect,
    _In_ ULONG64 LowestAddress,
    _In_ ULONG64 HighestEndingAddress)
{
    PMI_SECTION_OBJECT Section = SectionObject;
    BOOLEAN Attached = FALSE;
    KAPC_STATE ApcState;
    NTSTATUS Status;

    if (InheritDisposition != ViewShare && InheritDisposition != ViewUnmap)
        return STATUS_INVALID_PARAMETER;

    if (MI_PROCESS_OF(Process) == NULL)
        return STATUS_PROCESS_IS_TERMINATING;

    if (CommitSize != 0 && !Section->Control->Image && Section->Control->Segment != NULL &&
        Section->Control->Segment->Reserved)
    {
        Status = MiSegmentCommitPages(Section->Control->Segment,
                                      (SectionOffset != NULL) ? ((ULONG64)SectionOffset->QuadPart >> PAGE_SHIFT) : 0,
                                      ((ULONG64)CommitSize + PAGE_SIZE - 1) >> PAGE_SHIFT);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if (Process != PsGetCurrentProcess())
    {
        KeStackAttachProcess(&Process->Pcb, &ApcState);
        Attached = TRUE;
    }

    Status = MiMapSectionView(Section, MiSpaceOfProcess(Process), BaseAddress, ZeroBits, SectionOffset, ViewSize,
                              AllocationType, Protect, (BOOLEAN)(InheritDisposition == ViewShare), LowestAddress,
                              HighestEndingAddress);

    if (NT_SUCCESS(Status) && !(AllocationType & MEM_REPLACE_PLACEHOLDER))
    {
        Process->VirtualSize += *ViewSize;
        if (Process->VirtualSize > Process->PeakVirtualSize)
            Process->PeakVirtualSize = Process->VirtualSize;
    }

    if (Attached)
        KeUnstackDetachProcess(&ApcState);

    return Status;
}

NTSTATUS
NTAPI
MmMapViewOfSection(
    _In_ PVOID SectionObject,
    _In_ PEPROCESS Process,
    _Inout_ PVOID *BaseAddress,
    _In_ ULONG_PTR ZeroBits,
    _In_ SIZE_T CommitSize,
    _Inout_opt_ PLARGE_INTEGER SectionOffset,
    _Inout_ PSIZE_T ViewSize,
    _In_ SECTION_INHERIT InheritDisposition,
    _In_ ULONG AllocationType,
    _In_ ULONG Protect)
{
    return MiMapViewOfSectionInProcess(SectionObject, Process, BaseAddress, ZeroBits, CommitSize, SectionOffset,
                                       ViewSize, InheritDisposition, AllocationType, Protect, 0, 0);
}

static
NTSTATUS
MiUnmapProcessView(
    _In_ PEPROCESS Process,
    _In_ PVOID BaseAddress,
    _In_ BOOLEAN PreservePlaceholder)
{
    BOOLEAN Attached = FALSE;
    KAPC_STATE ApcState;
    NTSTATUS Status;

    if (MI_PROCESS_OF(Process) == NULL)
        return STATUS_PROCESS_IS_TERMINATING;

    if (Process != PsGetCurrentProcess())
    {
        KeStackAttachProcess(&Process->Pcb, &ApcState);
        Attached = TRUE;
    }

    Status = MiUnmapViewEx(MiSpaceOfProcess(Process), (ULONG64)(ULONG_PTR)BaseAddress, PreservePlaceholder);
    if (Status == STATUS_NOT_MAPPED_VIEW && !PreservePlaceholder)
        Status = MiUnmapFramesUser(MiSpaceOfProcess(Process), (ULONG64)(ULONG_PTR)PAGE_ALIGN(BaseAddress), FALSE);

    if (Attached)
        KeUnstackDetachProcess(&ApcState);

    return Status;
}

NTSTATUS
NTAPI
MmUnmapViewOfSection(
    _In_ PEPROCESS Process,
    _In_ PVOID BaseAddress)
{
    return MiUnmapProcessView(Process, BaseAddress, FALSE);
}

NTSTATUS
NTAPI
MmMapViewInSystemSpaceEx(
    _In_ PVOID SectionObject,
    _Outptr_result_bytebuffer_(*ViewSize) PVOID *MappedBase,
    _Inout_ PSIZE_T ViewSize,
    _Inout_ PLARGE_INTEGER SectionOffset,
    _In_ ULONG_PTR Flags)
{
    PMI_SECTION_OBJECT Section = SectionObject;

    UNREFERENCED_PARAMETER(Flags);

    *MappedBase = NULL;
    return MiMapSectionView(Section, &MiSystem.SystemSpace, MappedBase, 0, SectionOffset, ViewSize, 0,
                            MI_PROT_IS_WRITABLE(Section->Protection) ? PAGE_READWRITE : PAGE_READONLY, FALSE, 0, 0);
}

NTSTATUS
NTAPI
MmMapViewInSystemSpace(
    _In_ PVOID SectionObject,
    _Outptr_result_bytebuffer_(*ViewSize) PVOID *MappedBase,
    _Inout_ PSIZE_T ViewSize)
{
    LARGE_INTEGER Offset;

    Offset.QuadPart = 0;
    return MmMapViewInSystemSpaceEx(SectionObject, MappedBase, ViewSize, &Offset, 0);
}

NTSTATUS
NTAPI
MmUnmapViewInSystemSpace(
    _In_ PVOID MappedBase)
{
    return MiUnmapView(&MiSystem.SystemSpace, (ULONG64)(ULONG_PTR)MappedBase);
}

NTSTATUS
NTAPI
MmpMapViewInSessionSpaceEx(
    _In_ PVOID Section,
    _Out_ PVOID *MappedBase,
    _Inout_ PSIZE_T ViewSize,
    _Inout_ PLARGE_INTEGER SectionOffset,
    _In_ ULONG_PTR Flags)
{
    if (Flags != 0)
        return STATUS_NOT_SUPPORTED;

    return MmMapViewInSystemSpaceEx(Section, MappedBase, ViewSize, SectionOffset, 0);
}

NTSTATUS
NTAPI
MmMapViewInSessionSpace(
    _In_ PVOID Section,
    _Outptr_result_bytebuffer_(*ViewSize) PVOID *MappedBase,
    _Inout_ PSIZE_T ViewSize)
{
    return MmMapViewInSystemSpace(Section, MappedBase, ViewSize);
}

NTSTATUS
NTAPI
MmUnmapViewInSessionSpace(
    _In_ PVOID MappedBase)
{
    return MmUnmapViewInSystemSpace(MappedBase);
}

NTSTATUS
NTAPI
MmCommitSessionMappedView(
    _In_ PVOID MappedBase,
    _In_ SIZE_T ViewSize)
{
    UNREFERENCED_PARAMETER(MappedBase);
    UNREFERENCED_PARAMETER(ViewSize);
    return STATUS_SUCCESS;
}

PFILE_OBJECT
NTAPI
MmGetFileObjectForSection(
    _In_ PVOID SectionObject)
{
    PMI_SECTION_OBJECT Section = SectionObject;

    return Section->Control->FileObject;
}

PVOID
NTAPI
MmGetImageBaseForSection(
    _In_ PVOID SectionObject)
{
    PMI_SECTION_OBJECT Section = SectionObject;

    return Section->Control->BasedAddress;
}

NTSTATUS
NTAPI
MmGetFileNameForFileObject(
    _In_ PFILE_OBJECT FileObject,
    _Out_ POBJECT_NAME_INFORMATION *ModuleName)
{
    POBJECT_NAME_INFORMATION Information;
    ULONG Length = 1024;
    NTSTATUS Status;

    *ModuleName = NULL;

    Information = ExAllocatePoolWithTag(PagedPool, Length, 'nFmM');
    if (Information == NULL)
        return STATUS_NO_MEMORY;

    Status = ObQueryNameString(FileObject, Information, Length, &Length);
    if (Status == STATUS_INFO_LENGTH_MISMATCH)
    {
        ExFreePoolWithTag(Information, 'nFmM');
        Information = ExAllocatePoolWithTag(PagedPool, Length, 'nFmM');
        if (Information == NULL)
            return STATUS_NO_MEMORY;

        Status = ObQueryNameString(FileObject, Information, Length, &Length);
    }

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Information, 'nFmM');
        return Status;
    }

    *ModuleName = Information;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
MmGetFileNameForSection(
    _In_ PVOID SectionObject,
    _Out_ POBJECT_NAME_INFORMATION *ModuleName)
{
    PMI_SECTION_OBJECT Section = SectionObject;

    if (Section->Control->FileObject == NULL)
        return STATUS_SECTION_NOT_IMAGE;

    return MmGetFileNameForFileObject(Section->Control->FileObject, ModuleName);
}

static
PMI_CONTROL_AREA
MiReferenceControlForAddress(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ PVOID Address,
    _Out_opt_ PBOOLEAN SectionView)
{
    PMI_CONTROL_AREA Control = NULL;
    BOOLEAN Mapped;
    PMI_VAD Vad;

    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);

    Vad = MiVadLocate(Space, (ULONG64)(ULONG_PTR)Address);
    Mapped = (BOOLEAN)(Vad != NULL && (Vad->Type == MiVadMapped || Vad->Type == MiVadImage));
    if (Mapped &&
        (Vad->Segment->FileOps.Read == MiControlRead || Vad->Segment->FileOps.Read == MiControlImageRead))
    {
        Control = Vad->Segment->FileContext;
        MiSegmentReference(Vad->Segment);
    }
    if (SectionView != NULL)
        *SectionView = Mapped;

    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
    return Control;
}

NTSTATUS
NTAPI
MmGetFileNameForAddress(
    _In_ PVOID Address,
    _Out_ PUNICODE_STRING ModuleName)
{
    POBJECT_NAME_INFORMATION Information;
    PMI_CONTROL_AREA Control;
    BOOLEAN SectionView;
    NTSTATUS Status;

    Control = MiReferenceControlForAddress(MiSpaceForAddress(Address), Address, &SectionView);
    if (Control == NULL)
        return SectionView ? STATUS_FILE_INVALID : STATUS_INVALID_ADDRESS;

    Status = MmGetFileNameForFileObject(Control->FileObject, &Information);
    MiDereferenceControlArea(Control);

    if (!NT_SUCCESS(Status))
        return Status;

    ModuleName->Length = Information->Name.Length;
    ModuleName->MaximumLength = Information->Name.MaximumLength;
    ModuleName->Buffer = ExAllocatePoolWithTag(PagedPool, ModuleName->MaximumLength, 'nFmM');

    if (ModuleName->Buffer == NULL)
        Status = STATUS_NO_MEMORY;
    else
        RtlCopyMemory(ModuleName->Buffer, Information->Name.Buffer, Information->Name.Length);

    ExFreePoolWithTag(Information, 'nFmM');
    return Status;
}

NTSTATUS
MiQuerySectionName(
    _In_ HANDLE ProcessHandle,
    _In_ PVOID BaseAddress,
    _Out_ PVOID MemoryInformation,
    _In_ SIZE_T MemoryInformationLength,
    _Out_opt_ PSIZE_T ReturnLength)
{
    PMEMORY_SECTION_NAME SectionName = MemoryInformation;
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    UNICODE_STRING ModuleName;
    KAPC_STATE ApcState;
    PEPROCESS Process;
    NTSTATUS Status;

    Status = MiReferenceProcessHandleForQuery(ProcessHandle, PreviousMode, &Process);
    if (!NT_SUCCESS(Status))
        return Status;

    KeStackAttachProcess(&Process->Pcb, &ApcState);
    Status = MmGetFileNameForAddress(BaseAddress, &ModuleName);
    KeUnstackDetachProcess(&ApcState);
    ObDereferenceObject(Process);

    if (!NT_SUCCESS(Status))
        return Status;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForWrite(MemoryInformation, MemoryInformationLength, sizeof(ULONG_PTR));
            if (ReturnLength != NULL)
                ProbeForWriteSize_t(ReturnLength);
        }

        if (MemoryInformationLength < sizeof(MEMORY_SECTION_NAME))
        {
            Status = STATUS_INFO_LENGTH_MISMATCH;
        }
        else if (MemoryInformationLength < sizeof(MEMORY_SECTION_NAME) + ModuleName.Length + sizeof(WCHAR))
        {
            Status = STATUS_BUFFER_OVERFLOW;
        }
        else
        {
            RtlZeroMemory(SectionName, sizeof(*SectionName));
            SectionName->SectionFileName.Buffer = (PWSTR)(SectionName + 1);
            SectionName->SectionFileName.Length = ModuleName.Length;
            SectionName->SectionFileName.MaximumLength = ModuleName.Length + sizeof(WCHAR);
            RtlCopyMemory(SectionName->SectionFileName.Buffer, ModuleName.Buffer, ModuleName.Length);
            SectionName->SectionFileName.Buffer[ModuleName.Length / sizeof(WCHAR)] = UNICODE_NULL;
        }

        if (ReturnLength != NULL)
            *ReturnLength = sizeof(MEMORY_SECTION_NAME) + ModuleName.Length + sizeof(WCHAR);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    ExFreePoolWithTag(ModuleName.Buffer, 'nFmM');
    return Status;
}

NTSTATUS
NTAPI
MmGetSectionImageInformation(
    _In_ PSECTION SectionObject,
    _Out_ PSECTION_IMAGE_INFORMATION ImageInformation)
{
    PMI_SECTION_OBJECT Section = (PMI_SECTION_OBJECT)SectionObject;

    if (!Section->Control->Image)
        return STATUS_SECTION_NOT_IMAGE;

    *ImageInformation = Section->Control->ImageInformation;
    return STATUS_SUCCESS;
}

VOID
NTAPI
MmGetImageInformation(
    _Out_ PSECTION_IMAGE_INFORMATION ImageInformation)
{
    PMI_SECTION_OBJECT Section = PsGetCurrentProcess()->SectionObject;

    ASSERT(Section != NULL && Section->Control->Image);
    *ImageInformation = Section->Control->ImageInformation;
}

static
BOOLEAN
MiCloseUnusedControlArea(
    _In_ PSECTION_OBJECT_POINTERS Pointers,
    _In_ BOOLEAN Image,
    _In_ BOOLEAN DelayClose)
{
    PMI_RWLOCK ControlLock = MiControlLockFor(Pointers);
    PMI_CONTROL_AREA Control;
    BOOLEAN Found;

    MI_RW_ACQUIRE_SHARED(ControlLock);
    Found = MiLookupControlArea(Pointers, Image, &Control);
    MI_RW_RELEASE_SHARED(ControlLock);

    if (!Found)
        return TRUE;

    if (Control == NULL)
        return TRUE;

    if (DelayClose)
        MiSegmentCloseWhenUnused(Control->Segment);

    return MiSegmentDereferenceAndClose(Control->Segment);
}

BOOLEAN
NTAPI
MmFlushImageSection(
    _In_ PSECTION_OBJECT_POINTERS SectionObjectPointer,
    _In_ MMFLUSH_TYPE FlushType)
{
    if (!MiCloseUnusedControlArea(SectionObjectPointer, TRUE, FALSE))
        return FALSE;

    if (FlushType == MmFlushForDelete)
        return MiCanFileBeDeleted(SectionObjectPointer);

    return TRUE;
}

BOOLEAN
NTAPI
MmForceSectionClosed(
    _In_ PSECTION_OBJECT_POINTERS SectionObjectPointer,
    _In_ BOOLEAN DelayClose)
{
    BOOLEAN ImageClosed;
    BOOLEAN DataClosed;

    ImageClosed = MiCloseUnusedControlArea(SectionObjectPointer, TRUE, DelayClose);
    DataClosed = MiCloseUnusedControlArea(SectionObjectPointer, FALSE, DelayClose);
    return (BOOLEAN)(ImageClosed && DataClosed);
}

BOOLEAN
NTAPI
MmForceSectionClosedEx(
    _In_ PSECTION_OBJECT_POINTERS SectionObjectPointer,
    _In_ ULONG ForceCloseFlags)
{
    BOOLEAN DelayClose = (ForceCloseFlags & MM_FORCE_CLOSED_LATER_OK) != 0;
    BOOLEAN Closed = TRUE;

    PAGED_CODE();

    if ((ForceCloseFlags & MM_FORCE_CLOSED_IMAGE) &&
        !MiCloseUnusedControlArea(SectionObjectPointer, TRUE, DelayClose))
    {
        Closed = FALSE;
    }
    if ((ForceCloseFlags & MM_FORCE_CLOSED_DATA) &&
        !MiCloseUnusedControlArea(SectionObjectPointer, FALSE, DelayClose))
    {
        Closed = FALSE;
    }
    return Closed;
}

BOOLEAN
NTAPI
MmDisableModifiedWriteOfSection(
    _In_ PSECTION_OBJECT_POINTERS SectionObjectPointer)
{
    UNREFERENCED_PARAMETER(SectionObjectPointer);
    return FALSE;
}

NTSTATUS
NTAPI
NtCreateSection(
    _Out_ PHANDLE SectionHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ PLARGE_INTEGER MaximumSize,
    _In_ ULONG SectionPageProtection,
    _In_ ULONG AllocationAttributes,
    _In_opt_ HANDLE FileHandle)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    LARGE_INTEGER SafeMaximumSize;
    PVOID SectionObject;
    NTSTATUS Status;
    HANDLE Handle;

    PAGED_CODE();

    SafeMaximumSize.QuadPart = 0;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForWriteHandle(SectionHandle);
            if (MaximumSize != NULL)
                ProbeForRead(MaximumSize, sizeof(LARGE_INTEGER), sizeof(ULONG));
        }

        if (MaximumSize != NULL)
            SafeMaximumSize = *MaximumSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (SafeMaximumSize.QuadPart < 0)
        return STATUS_SECTION_TOO_BIG;

    if (AllocationAttributes & SEC_FILE)
        return STATUS_INVALID_PARAMETER_6;

    if (PreviousMode != KernelMode && !(AllocationAttributes & SEC_IMAGE) &&
        (SectionPageProtection & PAGE_IS_EXECUTABLE) && MiDynamicCodeBlocked(PsGetCurrentProcess()))
    {
        return STATUS_DYNAMIC_CODE_BLOCKED;
    }

    Status = MiCreateSectionWithMode(&SectionObject, PreviousMode, FALSE, DesiredAccess, ObjectAttributes,
                                     &SafeMaximumSize, SectionPageProtection, AllocationAttributes, FileHandle,
                                     NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObInsertObject(SectionObject, NULL, DesiredAccess, 0, NULL, &Handle);
    if (!NT_SUCCESS(Status))
        return Status;

    _SEH2_TRY
    {
        *SectionHandle = Handle;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
NTAPI
NtCreateSectionEx(
    _Out_ PHANDLE SectionHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ PLARGE_INTEGER MaximumSize,
    _In_ ULONG SectionPageProtection,
    _In_ ULONG AllocationAttributes,
    _In_opt_ HANDLE FileHandle,
    _Inout_updates_opt_(ExtendedParameterCount) PMEM_EXTENDED_PARAMETER ExtendedParameters,
    _In_ ULONG ExtendedParameterCount)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    NTSTATUS Status = STATUS_SUCCESS;
    MEM_EXTENDED_PARAMETER Parameter;
    ULONG i;

    PAGED_CODE();

    if (ExtendedParameterCount != 0 && ExtendedParameters == NULL)
        return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode && ExtendedParameterCount != 0)
        {
            ProbeForRead(ExtendedParameters,
                         (SIZE_T)ExtendedParameterCount * sizeof(MEM_EXTENDED_PARAMETER),
                         sizeof(ULONG64));
        }

        for (i = 0; i < ExtendedParameterCount; i++)
        {
            Parameter = ExtendedParameters[i];

            switch (Parameter.Type)
            {
                case MemSectionExtendedParameterNumaNode:
                    /* The node is a preference; it only has to exist */
                    if (Parameter.ULong >= KeNumberNodes)
                        Status = STATUS_INVALID_PARAMETER;
                    break;

                case MemSectionExtendedParameterUserPhysicalFlags:
                case MemSectionExtendedParameterSigningLevel:
                    /* TODO: user physical flags and a signing level are not taken */
                    Status = STATUS_NOT_SUPPORTED;
                    break;

                default:
                    Status = STATUS_INVALID_PARAMETER;
                    break;
            }

            if (!NT_SUCCESS(Status))
                break;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
        return Status;

    return NtCreateSection(SectionHandle,
                           DesiredAccess,
                           ObjectAttributes,
                           MaximumSize,
                           SectionPageProtection,
                           AllocationAttributes,
                           FileHandle);
}

NTSTATUS
NTAPI
NtOpenSection(
    _Out_ PHANDLE SectionHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    NTSTATUS Status;
    HANDLE Handle;

    PAGED_CODE();

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForWriteHandle(SectionHandle);
            *SectionHandle = NULL;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    Status = ObOpenObjectByName(ObjectAttributes, MmSectionObjectType, PreviousMode, NULL, DesiredAccess, NULL,
                                &Handle);
    if (!NT_SUCCESS(Status))
        return Status;

    _SEH2_TRY
    {
        *SectionHandle = Handle;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

static
NTSTATUS
MiMapViewOfSectionNt(
    _In_ HANDLE SectionHandle,
    _In_ HANDLE ProcessHandle,
    _Inout_ PVOID *BaseAddress,
    _In_ ULONG_PTR ZeroBits,
    _In_ SIZE_T CommitSize,
    _Inout_opt_ PLARGE_INTEGER SectionOffset,
    _Inout_ PSIZE_T ViewSize,
    _In_ SECTION_INHERIT InheritDisposition,
    _In_ ULONG AllocationType,
    _In_ ULONG Protect,
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_ ULONG64 LowestAddress,
    _In_ ULONG64 HighestEndingAddress)
{
    PMI_SECTION_OBJECT Section;
    LARGE_INTEGER SafeOffset;
    ACCESS_MASK DesiredAccess;
    PVOID SafeBase;
    SIZE_T SafeSize;
    PEPROCESS Process;
    ULONG Protection;
    NTSTATUS Status;
    BOOLEAN RundownAcquired = FALSE;

    PAGED_CODE();

    if (AllocationType & ~(MEM_TOP_DOWN | MEM_LARGE_PAGES | MEM_DOS_LIM | SEC_NO_CHANGE | MEM_RESERVE |
                           MEM_REPLACE_PLACEHOLDER))
        return STATUS_INVALID_PARAMETER;

    if ((AllocationType & MEM_REPLACE_PLACEHOLDER) && (AllocationType & (MEM_LARGE_PAGES | MEM_DOS_LIM | MEM_RESERVE)))
        return STATUS_INVALID_PARAMETER;

    if ((AllocationType & MEM_DOS_LIM) && sizeof(ULONG_PTR) == sizeof(ULONG64))
        return STATUS_INVALID_PARAMETER_9;

    if (!MiAllocationProtectionFromWin32(Protect, &Protection))
        return STATUS_INVALID_PAGE_PROTECTION;

    if (InheritDisposition != ViewShare && InheritDisposition != ViewUnmap)
        return STATUS_INVALID_PARAMETER_8;

    SafeOffset.QuadPart = 0;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForWritePointer(BaseAddress);
            ProbeForWriteSize_t(ViewSize);
            if (SectionOffset != NULL)
                ProbeForWriteLargeInteger(SectionOffset);
        }

        SafeBase = *BaseAddress;
        SafeSize = *ViewSize;
        if (SectionOffset != NULL)
            SafeOffset = *SectionOffset;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if ((ULONG_PTR)SafeBase > (ULONG_PTR)MM_HIGHEST_VAD_ADDRESS)
        return STATUS_INVALID_PARAMETER_3;

    if ((ULONG_PTR)MM_HIGHEST_VAD_ADDRESS - (ULONG_PTR)SafeBase < SafeSize)
        return STATUS_INVALID_PARAMETER;

    if ((ZeroBits > 21 && ZeroBits < 32) || (ZeroBits >= 32 && sizeof(ZeroBits) < sizeof(ULONG64)))
        return STATUS_INVALID_PARAMETER_4;

    if (SafeBase != NULL && ZeroBits != 0 &&
        ((ZeroBits < 32) ? (((ULONG64)(ULONG_PTR)SafeBase >> (32 - ZeroBits)) != 0)
                         : (((ULONG_PTR)SafeBase & ~ZeroBits) != 0)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (ZeroBits >= 32 && (ULONG64)ZeroBits - (ULONG64)(ULONG_PTR)SafeBase < SafeSize)
        return STATUS_INVALID_PARAMETER;

    DesiredAccess = MiSectionAccessForProtection[Protection & MI_PROT_ACCESS_MASK];

    Status = ObReferenceObjectByHandle(ProcessHandle, PROCESS_VM_OPERATION, PsProcessType, PreviousMode,
                                       (PVOID *)&Process, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObReferenceObjectByHandle(SectionHandle, DesiredAccess, MmSectionObjectType, PreviousMode,
                                       (PVOID *)&Section, NULL);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Process);
        return Status;
    }

    if (PreviousMode != KernelMode && (Protect & PAGE_IS_EXECUTABLE) && !Section->Control->Image &&
        MiDynamicCodeBlocked(Process))
    {
        Status = STATUS_DYNAMIC_CODE_BLOCKED;
    }
    else if ((AllocationType & MEM_REPLACE_PLACEHOLDER) &&
             (SafeBase == NULL || Section->Control->Image || Section->Control->Physical))
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else if (!Section->Control->Physical && !(AllocationType & MEM_DOS_LIM) &&
             (((AllocationType & MEM_REPLACE_PLACEHOLDER) ?
               ((ULONG64)SafeOffset.QuadPart & (PAGE_SIZE - 1)) :
               (((ULONG_PTR)SafeBase | (ULONG64)SafeOffset.QuadPart) & (MiSpaceOfProcess(Process)->Granularity - 1)))))
    {
        Status = STATUS_MAPPED_ALIGNMENT;
    }
    else if ((AllocationType & MEM_RESERVE) && Section->Control->FileObject == NULL)
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else if ((AllocationType & MEM_RESERVE) && !MI_PROT_IS_WRITABLE(Section->Protection))
    {
        Status = STATUS_SECTION_PROTECTION;
    }
    else if ((AllocationType & (MEM_RESERVE | MEM_LARGE_PAGES)) == (MEM_RESERVE | MEM_LARGE_PAGES))
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else if (!Section->Control->Image && !(AllocationType & MEM_RESERVE) &&
             CommitSize > (SafeSize ? SafeSize :
                           (ULONG64)Section->SizeOfSection.QuadPart - (ULONG64)SafeOffset.QuadPart))
    {
        Status = STATUS_INVALID_PARAMETER_5;
    }
    else if (Process != PsGetCurrentProcess() &&
             !(RundownAcquired = ExAcquireRundownProtection(&Process->RundownProtect)))
    {
        Status = STATUS_PROCESS_IS_TERMINATING;
    }
    else
    {
        Status = MiMapViewOfSectionInProcess(Section, Process, &SafeBase, ZeroBits, CommitSize, &SafeOffset, &SafeSize,
                                             InheritDisposition, AllocationType, Protect, LowestAddress,
                                             HighestEndingAddress);
        if (RundownAcquired)
            ExReleaseRundownProtection(&Process->RundownProtect);
        if (NT_SUCCESS(Status) && Section->Control->Image &&
            Section->Control->ImageInformation.ImageContainsCode &&
            Section->Control->ImageInformation.Machine != PsGetProcessMachine(Process) &&
            Section->Control->ImageInformation.Machine != PsWow64GetProcessMachine(Process) &&
            Section->Control->ImageInformation.Machine != IMAGE_FILE_MACHINE_NATIVE &&
            !(Section->Control->ImageInformation.Machine == IMAGE_FILE_MACHINE_ARM64EC &&
              PsGetProcessMachine(Process) == IMAGE_FILE_MACHINE_ARM64))
        {
            Status = STATUS_IMAGE_MACHINE_TYPE_MISMATCH;
        }

        if (NT_SUCCESS(Status) && Section->Control->Image && (Process == PsGetCurrentProcess()))
        {
            DbgkMapViewOfSection(Section, SafeBase, SafeOffset.LowPart, SafeSize);
        }
    }

    ObDereferenceObject(Section);
    ObDereferenceObject(Process);

    if (!NT_SUCCESS(Status))
        return Status;

    _SEH2_TRY
    {
        *BaseAddress = SafeBase;
        *ViewSize = SafeSize;
        if (SectionOffset != NULL)
            *SectionOffset = SafeOffset;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
NTAPI
NtMapViewOfSection(
    _In_ HANDLE SectionHandle,
    _In_ HANDLE ProcessHandle,
    _Inout_ PVOID *BaseAddress,
    _In_ ULONG_PTR ZeroBits,
    _In_ SIZE_T CommitSize,
    _Inout_opt_ PLARGE_INTEGER SectionOffset,
    _Inout_ PSIZE_T ViewSize,
    _In_ SECTION_INHERIT InheritDisposition,
    _In_ ULONG AllocationType,
    _In_ ULONG Protect)
{
    return MiMapViewOfSectionNt(SectionHandle, ProcessHandle, BaseAddress, ZeroBits, CommitSize, SectionOffset,
                                ViewSize, InheritDisposition, AllocationType, Protect, ExGetPreviousMode(), 0, 0);
}

NTSTATUS
NTAPI
ZwMapViewOfSectionEx(
    _In_ HANDLE SectionHandle,
    _In_ HANDLE ProcessHandle,
    _Inout_ PVOID *BaseAddress,
    _Inout_opt_ PLARGE_INTEGER SectionOffset,
    _Inout_ PSIZE_T ViewSize,
    _In_ ULONG AllocationType,
    _In_ ULONG PageProtection,
    _Inout_updates_opt_(ExtendedParameterCount) PMEM_EXTENDED_PARAMETER ExtendedParameters,
    _In_ ULONG ExtendedParameterCount)
{
    PMI_SECTION_OBJECT Section;
    ULONG64 LowestAddress = 0;
    ULONG64 HighestEndingAddress = 0;
    USHORT Machine = 0;
    ULONG Present = 0;
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(SectionHandle, 0, MmSectionObjectType, KernelMode, (PVOID *)&Section, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    if ((ExtendedParameterCount == 0) != (ExtendedParameters == NULL))
        Status = STATUS_INVALID_PARAMETER;

    for (Index = 0; NT_SUCCESS(Status) && Index < ExtendedParameterCount; Index++)
    {
        PMEM_EXTENDED_PARAMETER Parameter = &ExtendedParameters[Index];
        PMEM_ADDRESS_REQUIREMENTS Requirements;

        if (Parameter->Reserved != 0 || Parameter->Type >= MemExtendedParameterMax ||
            (Present & (1u << Parameter->Type)) != 0)
        {
            Status = STATUS_INVALID_PARAMETER;
            break;
        }
        Present |= 1u << Parameter->Type;

        switch (Parameter->Type)
        {
            case MemExtendedParameterAddressRequirements:
                Requirements = Parameter->Pointer;
                if (Requirements == NULL || Requirements->Alignment != 0)
                {
                    Status = STATUS_INVALID_PARAMETER;
                    break;
                }
                LowestAddress = (ULONG64)(ULONG_PTR)Requirements->LowestStartingAddress;
                HighestEndingAddress = (ULONG64)(ULONG_PTR)Requirements->HighestEndingAddress;
                if ((LowestAddress & (MI_ALLOCATION_GRANULARITY - 1)) != 0 ||
                    (HighestEndingAddress != 0 &&
                     (((HighestEndingAddress + 1) & (PAGE_SIZE - 1)) != 0 ||
                      HighestEndingAddress > (ULONG64)(ULONG_PTR)MmHighestUserAddress ||
                      HighestEndingAddress < LowestAddress)))
                {
                    Status = STATUS_INVALID_PARAMETER;
                }
                break;

            case MemExtendedParameterNumaNode:
                if (Parameter->ULong64 >= KeNumberNodes)
                    Status = STATUS_INVALID_PARAMETER;
                break;

            case MemExtendedParameterAttributeFlags:
                if (Parameter->ULong64 != 0)
                    Status = STATUS_INVALID_PARAMETER;
                break;

            case MemExtendedParameterImageMachine:
                Machine = (USHORT)Parameter->ULong;
                break;

            default:
                Status = STATUS_INVALID_PARAMETER;
                break;
        }
    }

    if (NT_SUCCESS(Status) && Machine != 0)
    {
        if (!Section->Control->Image)
            Status = STATUS_INVALID_PARAMETER;
        else if (Machine != Section->Control->ImageInformation.Machine)
            Status = STATUS_NOT_SUPPORTED;
    }

    ObDereferenceObject(Section);

    if (!NT_SUCCESS(Status))
        return Status;

    if (*BaseAddress != NULL && (LowestAddress | HighestEndingAddress) != 0)
        return STATUS_INVALID_PARAMETER;

    return MiMapViewOfSectionNt(SectionHandle, ProcessHandle, BaseAddress, 0, 0, SectionOffset, ViewSize, ViewUnmap,
                                AllocationType, PageProtection, KernelMode, LowestAddress, HighestEndingAddress);
}

static
NTSTATUS
MiUnmapViewOfSectionNt(
    _In_ HANDLE ProcessHandle,
    _In_ PVOID BaseAddress,
    _In_ BOOLEAN PreservePlaceholder)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PEPROCESS Process;
    NTSTATUS Status;

    PAGED_CODE();

    if (PreviousMode != KernelMode && (ULONG_PTR)BaseAddress > (ULONG_PTR)MmHighestUserAddress)
        return STATUS_NOT_MAPPED_VIEW;

    Status = ObReferenceObjectByHandle(ProcessHandle, PROCESS_VM_OPERATION, PsProcessType, PreviousMode,
                                       (PVOID *)&Process, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    if (MiProcessHasSecureRanges(Process))
    {
        ULONG64 Start, End;

        MiVadRangeForAddress(MiSpaceOfProcess(Process), (ULONG64)(ULONG_PTR)BaseAddress, &Start, &End);
        if (MiSecureRangeConflict(Process, Start, End, TRUE, 0))
        {
            ObDereferenceObject(Process);
            return STATUS_UNABLE_TO_FREE_VM;
        }
    }

    if (Process == PsGetCurrentProcess() &&
        MiAddressIsImageView(MiSpaceOfProcess(Process), (ULONG64)(ULONG_PTR)BaseAddress))
    {
        DbgkUnMapViewOfSection(BaseAddress);
    }

    Status = MiUnmapProcessView(Process, BaseAddress, PreservePlaceholder);
    ObDereferenceObject(Process);
    return Status;
}

NTSTATUS
NTAPI
NtUnmapViewOfSection(
    _In_ HANDLE ProcessHandle,
    _In_ PVOID BaseAddress)
{
    return MiUnmapViewOfSectionNt(ProcessHandle, BaseAddress, FALSE);
}

NTSTATUS
NTAPI
NtUnmapViewOfSectionEx(
    _In_ HANDLE ProcessHandle,
    _In_opt_ PVOID BaseAddress,
    _In_ ULONG Flags)
{
    if (Flags & ~(MEM_UNMAP_WITH_TRANSIENT_BOOST | MEM_PRESERVE_PLACEHOLDER))
        return STATUS_INVALID_PARAMETER_3;

    return MiUnmapViewOfSectionNt(ProcessHandle, BaseAddress,
                                  (BOOLEAN)((Flags & MEM_PRESERVE_PLACEHOLDER) != 0));
}

NTSTATUS
NTAPI
NtExtendSection(
    _In_ HANDLE SectionHandle,
    _Inout_ PLARGE_INTEGER NewMaximumSize)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PMI_SECTION_OBJECT Section;
    LARGE_INTEGER SafeSize = {0};
    NTSTATUS Status;

    PAGED_CODE();

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
            ProbeForWriteLargeInteger(NewMaximumSize);

        SafeSize = *NewMaximumSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    Status = ObReferenceObjectByHandle(SectionHandle, SECTION_EXTEND_SIZE, MmSectionObjectType, PreviousMode,
                                       (PVOID *)&Section, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Section->Control->Image || Section->Control->FileObject == NULL)
    {
        Status = STATUS_SECTION_NOT_EXTENDED;
    }
    else if (SafeSize.QuadPart > Section->SizeOfSection.QuadPart)
    {
        LARGE_INTEGER FileSize;

        Status = FsRtlGetFileSize(Section->Control->FileObject, &FileSize);
        if (NT_SUCCESS(Status) && SafeSize.QuadPart > FileSize.QuadPart &&
            !MI_PROT_IS_WRITABLE(Section->Protection))
        {
            Status = STATUS_SECTION_NOT_EXTENDED;
        }
        else if (NT_SUCCESS(Status) && SafeSize.QuadPart > FileSize.QuadPart)
        {
            FILE_END_OF_FILE_INFORMATION EndOfFile;

            EndOfFile.EndOfFile = SafeSize;
            Status = IoSetInformation(Section->Control->FileObject, FileEndOfFileInformation, sizeof(EndOfFile),
                                      &EndOfFile);
        }

        if (NT_SUCCESS(Status))
            Status = MiSegmentExtend(Section->Control->Segment, (ULONG64)SafeSize.QuadPart);

        if (NT_SUCCESS(Status))
            Section->SizeOfSection = SafeSize;
    }

    SafeSize = Section->SizeOfSection;
    ObDereferenceObject(Section);

    _SEH2_TRY
    {
        *NewMaximumSize = SafeSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
NTAPI
NtQuerySection(
    _In_ HANDLE SectionHandle,
    _In_ SECTION_INFORMATION_CLASS SectionInformationClass,
    _Out_ PVOID SectionInformation,
    _In_ SIZE_T SectionInformationLength,
    _Out_opt_ PSIZE_T ResultLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PMI_SECTION_OBJECT Section;
    SIZE_T Needed;
    NTSTATUS Status;

    PAGED_CODE();

    if (SectionInformationClass == SectionBasicInformation)
        Needed = sizeof(SECTION_BASIC_INFORMATION);
    else if (SectionInformationClass == SectionImageInformation)
        Needed = sizeof(SECTION_IMAGE_INFORMATION);
    else
        return STATUS_INVALID_INFO_CLASS;

    if (SectionInformationLength < Needed)
        return STATUS_INFO_LENGTH_MISMATCH;

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            ProbeForWrite(SectionInformation, SectionInformationLength, sizeof(ULONG));
            if (ResultLength != NULL)
                ProbeForWriteSize_t(ResultLength);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    Status = ObReferenceObjectByHandle(SectionHandle, SECTION_QUERY, MmSectionObjectType, PreviousMode,
                                       (PVOID *)&Section, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    _SEH2_TRY
    {
        if (SectionInformationClass == SectionBasicInformation)
        {
            PSECTION_BASIC_INFORMATION Basic = SectionInformation;

            Basic->BaseAddress = Section->BasedAddress;
            Basic->Attributes = Section->AllocationAttributes;
            Basic->Size = Section->SizeOfSection;

            if (Section->Control->FileObject != NULL)
                Basic->Attributes = (Basic->Attributes & ~(SEC_COMMIT | SEC_RESERVE)) | SEC_FILE;
            if (Section->Control->Image)
                Basic->Attributes &= ~SEC_NOCACHE;
        }
        else if (!Section->Control->Image)
        {
            Status = STATUS_SECTION_NOT_IMAGE;
        }
        else
        {
            *(PSECTION_IMAGE_INFORMATION)SectionInformation = Section->Control->ImageInformation;
        }

        if (NT_SUCCESS(Status) && ResultLength != NULL)
            *ResultLength = Needed;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    ObDereferenceObject(Section);
    return Status;
}

NTSTATUS
NTAPI
NtAreMappedFilesTheSame(
    _In_ PVOID File1MappedAsAnImage,
    _In_ PVOID File2MappedAsFile)
{
    PMI_ADDRESS_SPACE Space = MiSpaceOfProcess(PsGetCurrentProcess());
    PMI_CONTROL_AREA First = MiReferenceControlForAddress(Space, File1MappedAsAnImage, NULL);
    PMI_CONTROL_AREA Second = MiReferenceControlForAddress(Space, File2MappedAsFile, NULL);
    NTSTATUS Status;

    if (First == NULL)
    {
        Status = STATUS_INVALID_ADDRESS;
    }
    else if (Second == NULL)
    {
        MI_MEMORY_INFORMATION Info;

        Status = MiQueryVirtualMemory(Space, (ULONG64)(ULONG_PTR)PAGE_ALIGN(File2MappedAsFile), &Info);
        Status = (NT_SUCCESS(Status) && Info.State != MI_MEM_FREE) ? STATUS_CONFLICTING_ADDRESSES
                                                                 : STATUS_INVALID_ADDRESS;
    }
    else if (!First->Image)
    {
        Status = STATUS_NOT_SAME_DEVICE;
    }
    else
    {
        Status = (First->FileObject->SectionObjectPointer == Second->FileObject->SectionObjectPointer)
                     ? STATUS_SUCCESS
                     : STATUS_NOT_SAME_DEVICE;
    }

    if (First != NULL)
        MiDereferenceControlArea(First);

    if (Second != NULL)
        MiDereferenceControlArea(Second);

    return Status;
}
