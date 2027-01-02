/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The block the kernel fills for ntdll, and the start of 32-bit code in a 64-bit process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <libernt/wow64shared.h>
#include <ldrname.h>
#include <ldrstart.h>

#define NDEBUG
#include <debug.h>

#ifdef _MSC_VER
#pragma section(".mrdata", read, write)
__declspec(allocate(".mrdata"))
#else
__attribute__((section(".mrdata")))
#endif
SYSTEM_DLL_INIT_BLOCK LdrSystemDllInitBlock = { sizeof(SYSTEM_DLL_INIT_BLOCK) };

NTSTATUS
LdrpProtectSystemDllInitBlock(VOID)
{
    PVOID Base = &LdrSystemDllInitBlock;
    SIZE_T Size = sizeof(LdrSystemDllInitBlock);
    ULONG Protection;

    return NtProtectVirtualMemory(NtCurrentProcess(), &Base, &Size, PAGE_READONLY, &Protection);
}

#ifdef _WIN64

/* The kernel copies the block up to and including this field to the 32-bit ntdll */
#define LDRP_SHARED_BLOCK_END RTL_SIZEOF_THROUGH_FIELD(SYSTEM_DLL_INIT_BLOCK, pRtlpFreezeTimeBias)

extern PVOID LdrpWow64PrepareForException;

static VOID (WINAPI *LdrpWow64LdrpInitialize)(PCONTEXT);

static
NTSTATUS
LdrpAppendSystemPath(
    _Inout_ PLDRP_NAME_BUFFER Path,
    _In_z_ PCWSTR Name)
{
    PCWSTR Root = SharedUserData->NtSystemRoot;
    NTSTATUS Status;

    Path->Name.Length = 0;
    Status = LdrpAppendName(Path, Root, wcslen(Root) * sizeof(WCHAR));
    return NT_SUCCESS(Status) ? LdrpAppendName(Path, Name, wcslen(Name) * sizeof(WCHAR)) : Status;
}

static
NTSTATUS
LdrpMapWow64NtdllFile(
    _Out_ PVOID *ViewBase)
{
    LDRP_NAME_BUFFER Path, NativeName;
    HANDLE Section = NULL;
    SIZE_T ViewSize = 0;
    NTSTATUS Status;

    *ViewBase = NULL;
    LdrpInitializeNameBuffer(&Path);
    LdrpInitializeNameBuffer(&NativeName);
    Status = LdrpAppendSystemPath(&Path, L"\\SysWOW64\\ntdll.dll");
    if (NT_SUCCESS(Status))
        Status = LdrpGetNativeName(&Path.Name, &NativeName);
    if (NT_SUCCESS(Status))
        Status = LdrpCreateDllSection(&NativeName.Name, NULL, NULL, &Section);
    if (NT_SUCCESS(Status))
    {
        Status = NtMapViewOfSection(Section, NtCurrentProcess(), ViewBase, MAXLONG, 0, NULL, &ViewSize, ViewShare, 0,
                                    PAGE_READWRITE);
        NtClose(Section);
    }
    LdrpFreeNameBuffer(&NativeName);
    LdrpFreeNameBuffer(&Path);
    return Status;
}

static
NTSTATUS
LdrpRelocateWow64Ntdll(
    _In_ PVOID ViewBase)
{
    PIMAGE_NT_HEADERS32 Headers = (PIMAGE_NT_HEADERS32)RtlImageNtHeader(ViewBase);
    NTSTATUS Status;

    if (Headers == NULL || Headers->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
        Headers->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        (ULONG64)(ULONG_PTR)ViewBase + Headers->OptionalHeader.SizeOfImage > 0x80000000ULL)
    {
        return STATUS_INVALID_IMAGE_FORMAT;
    }
    if ((ULONG_PTR)ViewBase == Headers->OptionalHeader.ImageBase)
        return STATUS_SUCCESS;

    Status = LdrpSetProtection(ViewBase, FALSE);
    if (NT_SUCCESS(Status))
    {
        Status = LdrRelocateImageWithBias(ViewBase, 0, NULL, STATUS_SUCCESS, STATUS_CONFLICTING_ADDRESSES,
                                          STATUS_INVALID_IMAGE_FORMAT);
    }
    return NT_SUCCESS(Status) ? LdrpSetProtection(ViewBase, TRUE) : Status;
}

static
NTSTATUS
LdrpFindWow64Routines(
    _In_ PVOID Module)
{
    const struct
    {
        PCSTR Name;
        PULONG64 Address;
        BOOLEAN Required;
    } Exports[] =
    {
        { "LdrInitializeThunk", &LdrSystemDllInitBlock.pLdrInitializeThunk, TRUE },
        { "KiUserExceptionDispatcher", &LdrSystemDllInitBlock.pKiUserExceptionDispatcher, TRUE },
        { "KiUserApcDispatcher", &LdrSystemDllInitBlock.pKiUserApcDispatcher, TRUE },
        { "KiUserCallbackDispatcher", &LdrSystemDllInitBlock.pKiUserCallbackDispatcher, TRUE },
        { "RtlUserThreadStart", &LdrSystemDllInitBlock.pRtlUserThreadStart, TRUE },
        { "RtlpQueryProcessDebugInformationRemote", &LdrSystemDllInitBlock.pRtlpQueryProcessDebugInformationRemote, FALSE },
        { "LdrSystemDllInitBlock", &LdrSystemDllInitBlock.pLdrSystemDllInitBlock, TRUE },
        { "RtlpFreezeTimeBias", &LdrSystemDllInitBlock.pRtlpFreezeTimeBias, FALSE },
    };
    PVOID Routine;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Exports); i++)
    {
        Routine = RtlFindExportedRoutineByName(Module, Exports[i].Name);
        if (Routine == NULL && Exports[i].Required)
            return STATUS_ENTRYPOINT_NOT_FOUND;
        if ((ULONG_PTR)Routine > MAXULONG)
            return STATUS_INVALID_ADDRESS;
        *Exports[i].Address = (ULONG_PTR)Routine;
    }
    return STATUS_SUCCESS;
}

/* The kernel maps the 32-bit ntdll before the process starts; without that it is mapped here */
static
NTSTATUS
LdrpPrepareWow64Ntdll(VOID)
{
    PVOID Module = (PVOID)(ULONG_PTR)LdrSystemDllInitBlock.ntdll_handle;
    PSYSTEM_DLL_INIT_BLOCK Block;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG ImageSize, Offset;

    if (Module == NULL)
        Status = LdrpMapWow64NtdllFile(&Module);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = LdrpRelocateWow64Ntdll(Module);
    if (!NT_SUCCESS(Status))
    {
        NtUnmapViewOfSection(NtCurrentProcess(), Module);
        return Status;
    }

    LdrSystemDllInitBlock.ntdll_handle = (ULONG_PTR)Module;
    Status = LdrpFindWow64Routines(Module);
    if (!NT_SUCCESS(Status))
        return Status;
    Block = (PSYSTEM_DLL_INIT_BLOCK)(ULONG_PTR)LdrSystemDllInitBlock.pLdrSystemDllInitBlock;
    Offset = (ULONG)((ULONG_PTR)Block - (ULONG_PTR)Module);
    ImageSize = RtlImageNtHeader(Module)->OptionalHeader.SizeOfImage;
    if (ImageSize < LDRP_SHARED_BLOCK_END || Offset > ImageSize - LDRP_SHARED_BLOCK_END || Block->Size < LDRP_SHARED_BLOCK_END)
        return STATUS_INVALID_IMAGE_FORMAT;
    RtlCopyMemory(Block->Wow64SharedInformation, LdrSystemDllInitBlock.Wow64SharedInformation,
                  LDRP_SHARED_BLOCK_END - FIELD_OFFSET(SYSTEM_DLL_INIT_BLOCK, Wow64SharedInformation));
    return LdrpProtectSystemDllInitBlock();
}

NTSTATUS
LdrpInitializeWow64(VOID)
{
    PVOID Module, Initialize, Prepare;
    LDRP_NAME_BUFFER Path;
    NTSTATUS Status;
#ifdef _M_ALPHA64
    PIMAGE_NT_HEADERS MainHeader = RtlImageNtHeader(NtCurrentPeb()->ImageBaseAddress);
    if (MainHeader && MainHeader->FileHeader.Machine == IMAGE_FILE_MACHINE_ALPHA)
    {
        LdrpInitializeNameBuffer(&Path);
        Status = LdrpAppendSystemPath(&Path, L"\\System32\\wow64axp32.dll");
        if (NT_SUCCESS(Status))
            Status = LdrLoadDll(NULL, NULL, &Path.Name, &Module);
        LdrpFreeNameBuffer(&Path);
        if (!NT_SUCCESS(Status))
            return Status;

        Initialize = RtlFindExportedRoutineByName(Module, "Wow64Axp32LdrpInitialize");
        if (Initialize == NULL)
            return STATUS_ENTRYPOINT_NOT_FOUND;
        LdrpWow64LdrpInitialize = Initialize;
        return STATUS_SUCCESS;
    }
#endif

    Status = LdrpPrepareWow64Ntdll();
    if (!NT_SUCCESS(Status))
        return Status;

    LdrpInitializeNameBuffer(&Path);
    Status = LdrpAppendSystemPath(&Path, L"\\System32\\wow64.dll");
    if (NT_SUCCESS(Status))
        Status = LdrLoadDll(NULL, NULL, &Path.Name, &Module);
    LdrpFreeNameBuffer(&Path);
    if (!NT_SUCCESS(Status))
        return Status;

    Initialize = RtlFindExportedRoutineByName(Module, "Wow64LdrpInitialize");
    Prepare = RtlFindExportedRoutineByName(Module, "Wow64PrepareForException");
    if (Initialize == NULL || Prepare == NULL)
        return STATUS_ENTRYPOINT_NOT_FOUND;
    LdrpWow64PrepareForException = Prepare;
    LdrpWow64LdrpInitialize = Initialize;
    return STATUS_SUCCESS;
}

/* Runs the 32-bit code of the thread and does not return then; in a native process it does nothing */
VOID
LdrpEnterWow64(
    _In_ PCONTEXT Context)
{
    if (LdrpWow64LdrpInitialize != NULL)
        LdrpWow64LdrpInitialize(Context);
}

#endif /* _WIN64 */
