/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only the session bit of the load flags places a system image in session space
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntimgload.c"
#include <hostrt.h>

#define TEST_GLOBAL_FLAG 0x80000000UL

BOOLEAN KdDebuggerEnabled;

static EPROCESS Process;
static ETHREAD Thread;
static KLDR_DATA_TABLE_ENTRY Loaded;
static UCHAR LoadedImage[16];
static BOOLEAN IsLoaded;
static LONG Locks;
static ULONG Sections;
static ACCESS_MASK SectionAccess;
static ULONG Closes;

BOOLEAN NTAPI MmIsSessionAddress(PVOID Address)
{
    HOST_CHECK(Address == LoadedImage);
    return FALSE;
}

VOID MiLockSystemImages(VOID)
{
    HOST_CHECK(Locks == 0);
    Locks++;
}

VOID MiUnlockSystemImages(VOID)
{
    HOST_CHECK(Locks == 1);
    Locks--;
}

PKLDR_DATA_TABLE_ENTRY MiFindSystemImage(PCUNICODE_STRING Name, BOOLEAN MatchFullName)
{
    static const UNICODE_STRING Expected = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\win32kbase.sys");

    HOST_CHECK(Locks == 1);
    HOST_CHECK(MatchFullName);
    HOST_CHECK(RtlEqualUnicodeString(Name, &Expected, TRUE));
    return IsLoaded ? &Loaded : NULL;
}

NTSTATUS NTAPI ZwOpenFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                          PIO_STATUS_BLOCK IoStatusBlock, ULONG ShareAccess, ULONG OpenOptions)
{
    (void)ObjectAttributes;
    (void)IoStatusBlock;
    (void)ShareAccess;
    (void)OpenOptions;
    HOST_CHECK(DesiredAccess == FILE_EXECUTE);
    *FileHandle = (HANDLE)(ULONG_PTR)0x40;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwCreateSection(PHANDLE SectionHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                               PLARGE_INTEGER MaximumSize, ULONG SectionPageProtection, ULONG AllocationAttributes,
                               HANDLE FileHandle)
{
    (void)SectionHandle;
    (void)ObjectAttributes;
    (void)MaximumSize;
    HOST_CHECK(SectionPageProtection == PAGE_EXECUTE && AllocationAttributes == SEC_IMAGE);
    HOST_CHECK(FileHandle == (HANDLE)(ULONG_PTR)0x40);
    Sections++;
    if (Sections == 1)
        return STATUS_UNSUCCESSFUL;
    SectionAccess = DesiredAccess;
    return STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    HOST_CHECK(Handle == (HANDLE)(ULONG_PTR)0x40);
    Closes++;
    return STATUS_SUCCESS;
}

static NTSTATUS Load(ULONG Flags, BOOLEAN AlreadyLoaded, BOOLEAN InSession, PVOID *Module, PVOID *Base)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\win32kbase.sys");

    RtlZeroMemory(&Loaded, sizeof(Loaded));
    RtlInitUnicodeString(&Loaded.FullDllName, L"\\SystemRoot\\System32\\win32kbase.sys");
    RtlInitUnicodeString(&Loaded.BaseDllName, L"win32kbase.sys");
    Loaded.DllBase = LoadedImage;
    Loaded.LoadCount = 1;
    IsLoaded = AlreadyLoaded;
    Process.ProcessInSession = InSession;
    Thread.Tcb.ApcState.Process = &Process.Pcb;
    __writegsqword(0x188, (ULONG64)(ULONG_PTR)&Thread.Tcb);
    Locks = 0;
    Sections = Closes = 0;
    SectionAccess = 0;
    *Module = NULL;
    *Base = NULL;
    return MmLoadSystemImage(&Name, NULL, NULL, Flags, Module, Base);
}

static VOID GlobalFlagFindsTheLoadedImage(VOID)
{
    PVOID Module, Base;
    NTSTATUS Status;

    Status = Load(TEST_GLOBAL_FLAG, TRUE, TRUE, &Module, &Base);
    HOST_CHECK_MSG(Status == STATUS_IMAGE_ALREADY_LOADED, "a second load with flag 0x80000000 gives %#lx", (unsigned long)Status);
    HOST_CHECK_MSG(Module == &Loaded, "a second load does not give the loaded module");
    HOST_CHECK_MSG(Base == LoadedImage, "a second load does not give the base of the loaded image");
    HOST_CHECK(Loaded.LoadCount == 1);
    HOST_CHECK(Locks == 0);

    Status = Load(TEST_GLOBAL_FLAG, TRUE, FALSE, &Module, &Base);
    HOST_CHECK_MSG(Status == STATUS_IMAGE_ALREADY_LOADED, "flag 0x80000000 outside a session gives %#lx", (unsigned long)Status);
    HOST_CHECK(Module == &Loaded && Base == LoadedImage);
}

static VOID GlobalFlagMapsASystemImage(VOID)
{
    PVOID Module, Base;
    NTSTATUS Status;

    Status = Load(TEST_GLOBAL_FLAG, FALSE, TRUE, &Module, &Base);
    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "a first load with flag 0x80000000 gives %#lx", (unsigned long)Status);
    HOST_CHECK_MSG(Sections == 2, "%lu sections were created", (unsigned long)Sections);
    HOST_CHECK_MSG(SectionAccess == SECTION_ALL_ACCESS, "the image section is opened with %#lx, not as a system image",
                   (unsigned long)SectionAccess);
    HOST_CHECK(Closes == 1);
    HOST_CHECK(Module == NULL && Base == NULL);
    HOST_CHECK(Locks == 0);
}

static VOID SessionBitStillPlacesInSession(VOID)
{
    PVOID Module, Base;
    NTSTATUS Status;

    Status = Load(TEST_GLOBAL_FLAG | 1, TRUE, FALSE, &Module, &Base);
    HOST_CHECK_MSG(Status == STATUS_NO_MEMORY, "a session load outside a session gives %#lx", (unsigned long)Status);
    HOST_CHECK(Module == NULL && Base == NULL);
    HOST_CHECK(Sections == 0);
}

static VOID NoFlagFindsTheLoadedImage(VOID)
{
    PVOID Module, Base;
    NTSTATUS Status;

    Status = Load(0, TRUE, TRUE, &Module, &Base);
    HOST_CHECK(Status == STATUS_IMAGE_ALREADY_LOADED);
    HOST_CHECK(Module == &Loaded && Base == LoadedImage);
}

int main(void)
{
    GlobalFlagFindsTheLoadedImage();
    GlobalFlagMapsASystemImage();
    SessionBitStillPlacesInSession();
    NoFlagFindsTheLoadedImage();
    return HOST_CHECK_DONE();
}
