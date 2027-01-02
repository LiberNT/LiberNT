/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Signature check of the images the kernel loads for itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/nt/mint.h>
#include <debug.h>

#define TAG_CODE_INTEGRITY 'gImM'

/* CI\DebugFlags: check drivers although a debugger is attached */
#define MI_CI_IGNORE_DEBUGGER 0x10

#define MI_BOOT_IMAGES_UNKNOWN 0
#define MI_BOOT_IMAGES_VERIFIED 1
#define MI_BOOT_IMAGES_UNVERIFIED 2

typedef struct _MI_BOOT_IMAGE_NAMES
{
    ULONG Count;
    UNICODE_STRING Names[ANYSIZE_ARRAY];
} MI_BOOT_IMAGE_NAMES, *PMI_BOOT_IMAGE_NAMES;

static BOOLEAN MiIntegrityChecksDisabled;
static LONG MiBootImageState = MI_BOOT_IMAGES_UNKNOWN;

CODE_SEG("INIT")
VOID
NTAPI
MmInitializeCodeIntegrity(
    _In_ BOOLEAN ChecksDisabled)
{
    /* TODO: TESTSIGNING, which accepts a signature of any certificate */
    MiIntegrityChecksDisabled = ChecksDisabled || sizeof(PVOID) < sizeof(ULONG64);
}

static
BOOLEAN
MiDebuggerAttached(VOID)
{
    return KdDebuggerEnabled && !KdDebuggerNotPresent;
}

static
BOOLEAN
MiDebuggerLiftsIntegrity(VOID)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\CI");
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"DebugFlags");
    UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION Value = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;
    HANDLE Key;
    ULONG Size;

    PAGED_CODE();

    if (!MiDebuggerAttached())
        return FALSE;

    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes)))
        return TRUE;

    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Buffer, sizeof(Buffer), &Size);
    ZwClose(Key);
    return !NT_SUCCESS(Status) || Value->Type != REG_DWORD || Value->DataLength != sizeof(ULONG) ||
           !(*(ULONG UNALIGNED *)Value->Data & MI_CI_IGNORE_DEBUGGER);
}

NTSTATUS
MiValidateDriverSigning(
    _In_ PSECTION Section,
    _In_ PCUNICODE_STRING FileName)
{
    PMI_CONTROL_AREA Control = ((PMI_SECTION_OBJECT)Section)->Control;
    NTSTATUS Status;
    MI_IMAGE_SIGNING_STATE State;

    PAGED_CODE();
    ASSERT(Control != NULL && Control->Image && Control->FileObject != NULL);

    if (MiIntegrityChecksDisabled || MiDebuggerLiftsIntegrity())
        return STATUS_SUCCESS;

    Status = MiQueryImageSigningState(Control->FileObject, &Control->SigningState, &State);
    if (!NT_SUCCESS(Status) || State == MiImageSigningBuildCatalog ||
        State == MiImageSigningEmbeddedMicrosoft)
        return Status;

    DPRINT1("%wZ has no valid signature and is not loaded\n", FileName);
    return STATUS_INVALID_IMAGE_HASH;
}

static
PMI_BOOT_IMAGE_NAMES
MiCollectBootImageNames(VOID)
{
    PMI_BOOT_IMAGE_NAMES List;
    PKLDR_DATA_TABLE_ENTRY Entry;
    SIZE_T Bytes = sizeof(*List);
    PLIST_ENTRY Link;
    PWCHAR Text;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquireResourceSharedLite(&PsLoadedModuleResource, TRUE);

    for (Link = PsLoadedModuleList.Flink; Link != &PsLoadedModuleList; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
        Bytes += sizeof(UNICODE_STRING) + Entry->FullDllName.Length;
    }

    List = ExAllocatePoolWithTag(PagedPool, Bytes, TAG_CODE_INTEGRITY);
    if (List != NULL)
    {
        List->Count = 0;
        Text = (PWCHAR)((PUCHAR)List + Bytes);
        for (Link = PsLoadedModuleList.Flink; Link != &PsLoadedModuleList; Link = Link->Flink)
        {
            Entry = CONTAINING_RECORD(Link, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
            /* TODO: the kernel cannot vouch for itself; the loader has to check it */
            if (Entry->SectionPointer != NULL || (ULONG_PTR)Entry->DllBase == PsNtosImageBase)
                continue;

            Text -= Entry->FullDllName.Length / sizeof(WCHAR);
            RtlCopyMemory(Text, Entry->FullDllName.Buffer, Entry->FullDllName.Length);
            List->Names[List->Count].Buffer = Text;
            List->Names[List->Count].Length = Entry->FullDllName.Length;
            List->Names[List->Count].MaximumLength = Entry->FullDllName.Length;
            List->Count++;
        }
        ASSERT((PUCHAR)Text >= (PUCHAR)&List->Names[List->Count]);
    }

    ExReleaseResourceLite(&PsLoadedModuleResource);
    KeLeaveCriticalRegion();
    return List;
}

static
NTSTATUS
MiVerifyBootImage(
    _In_ PUNICODE_STRING FileName,
    _Out_ PBOOLEAN Verified)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    PFILE_OBJECT FileObject;
    NTSTATUS Status;
    HANDLE File;

    PAGED_CODE();

    *Verified = FALSE;
    InitializeObjectAttributes(&Attributes, FileName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenFile(&File, FILE_READ_DATA | SYNCHRONIZE, &Attributes, &IoStatus, FILE_SHARE_READ | FILE_SHARE_DELETE,
                        FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObReferenceObjectByHandle(File, FILE_READ_DATA, IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
    if (NT_SUCCESS(Status))
    {
        MI_IMAGE_SIGNING_STATE State;

        Status = MiVerifyImageSigning(FileObject, TRUE, &State);
        if (NT_SUCCESS(Status))
            *Verified = (State == MiImageSigningBuildCatalog || State == MiImageSigningEmbeddedMicrosoft);
        ObDereferenceObject(FileObject);
    }

    ZwClose(File);
    return Status;
}

/* The loader brings the boot images in unchecked, so their files are checked before the kernel claims that only signed code runs */
static
LONG
MiQueryBootImageState(VOID)
{
    LONG State = ReadAcquire(&MiBootImageState);
    PMI_BOOT_IMAGE_NAMES List;
    BOOLEAN Verified;
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();

    if (State != MI_BOOT_IMAGES_UNKNOWN)
        return State;

    List = MiCollectBootImageNames();
    if (List == NULL)
        return MI_BOOT_IMAGES_UNKNOWN;

    State = MI_BOOT_IMAGES_VERIFIED;
    for (Index = 0; Index < List->Count; Index++)
    {
        Status = MiVerifyBootImage(&List->Names[Index], &Verified);
        if (NT_SUCCESS(Status) && Verified)
            continue;

        DPRINT1("The boot image %wZ has no valid signature (0x%lx)\n", &List->Names[Index], Status);
        State = MI_BOOT_IMAGES_UNVERIFIED;
    }

    ExFreePoolWithTag(List, TAG_CODE_INTEGRITY);
    InterlockedCompareExchange(&MiBootImageState, State, MI_BOOT_IMAGES_UNKNOWN);
    return State;
}

ULONG
NTAPI
MmQueryCodeIntegrityOptions(VOID)
{
    ULONG Options = 0;

    PAGED_CODE();

    if (!MiIntegrityChecksDisabled && MiQueryBootImageState() == MI_BOOT_IMAGES_VERIFIED)
        Options |= CODEINTEGRITY_OPTION_ENABLED;
    if (MiDebuggerAttached())
        Options |= CODEINTEGRITY_OPTION_DEBUGMODE_ENABLED;
    return Options;
}
