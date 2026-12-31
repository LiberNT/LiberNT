/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GDI handle table: a reused entry belongs to its new object, and handles stay private to their process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/gdihandle.c"
#include <hostrt.h>
#include "session.h"

static const PCW32K_SESSION_PART HostBaseParts[] = { &W32kGdiHandleSessionPart };

static HANDLE CurrentProcess = (HANDLE)(ULONG_PTR)4;
static W32K_GDI_SHARED_MEMORY *SharedView;
static ULONG Cleanups;
static BOOLEAN CreateInCleanup;
static PW32K_GDI_OBJECT Successor;
static HANDLE SuccessorHandle;

#define OWNER_PROCESS ((HANDLE)(ULONG_PTR)4)
#define OTHER_PROCESS ((HANDLE)(ULONG_PTR)8)

HANDLE NTAPI PsGetCurrentProcessId(VOID) { return CurrentProcess; }

NTSTATUS NTAPI MmCreateSection(PVOID *Section, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes,
                               PLARGE_INTEGER Size, ULONG Protection, ULONG Allocation, HANDLE File, PFILE_OBJECT FileObject)
{
    (VOID)Access;
    (VOID)Attributes;
    (VOID)Protection;
    (VOID)Allocation;
    (VOID)File;
    (VOID)FileObject;
    HOST_CHECK(Size->QuadPart == sizeof(W32K_GDI_SHARED_MEMORY));
    *Section = &SharedView;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI MmMapViewInSessionSpace(PVOID Section, PVOID *Base, PSIZE_T ViewSize)
{
    HOST_CHECK(Section == &SharedView);
    SharedView = calloc(1, sizeof(*SharedView));
    HOST_CHECK(SharedView != NULL);
    *Base = SharedView;
    *ViewSize = sizeof(*SharedView);
    return STATUS_SUCCESS;
}

static VOID NTAPI CleanupObject(PW32K_GDI_OBJECT Object)
{
    (VOID)Object;
    Cleanups++;
    if (CreateInCleanup)
    {
        CreateInCleanup = FALSE;
        Successor = W32kCreateGdiObject(W32kGdiTypeDc, sizeof(W32K_GDI_OBJECT), 0, &SuccessorHandle);
    }
}

static PW32K_GDI_HANDLE_ENTRY SharedEntry(HANDLE Handle)
{
    return &SharedView->Handles[W32K_GDI_HANDLE_INDEX(Handle)];
}

static VOID TestReusedEntry(VOID)
{
    static UCHAR FirstAttr, SecondAttr;
    PW32K_GDI_OBJECT First;
    HANDLE FirstHandle;
    ULONG Index;

    First = W32kCreateGdiObject(W32kGdiTypeDc, sizeof(W32K_GDI_OBJECT), 0, &FirstHandle);
    HOST_CHECK(First != NULL);
    W32kDereferenceGdiObject(First);
    Index = W32K_GDI_HANDLE_INDEX(FirstHandle);
    W32kSetGdiUserPointer(First, &FirstAttr);
    HOST_CHECK_MSG(SharedEntry(FirstHandle)->UserPointer == (ULONG64)(ULONG_PTR)&FirstAttr,
                   "the DC attributes are not published with the handle");
    HOST_CHECK(W32kReferenceGdiHandle(FirstHandle, W32kGdiTypeDc) == First);

    HOST_CHECK(W32kDeleteGdiHandle(FirstHandle, W32kGdiTypeDc));
    HOST_CHECK_MSG(SharedEntry(FirstHandle)->Type == 0 && SharedEntry(FirstHandle)->Owner == 0,
                   "a deleted handle still reads as live in user mode");
    HOST_CHECK_MSG(W32kReferenceGdiHandle(FirstHandle, W32kGdiTypeDc) == NULL, "a deleted handle still resolves");
    HOST_CHECK_MSG(Cleanups == 0, "the object went while a reference was held");

    CreateInCleanup = TRUE;
    W32kDereferenceGdiObject(First);
    HOST_CHECK(Cleanups == 1);
    HOST_CHECK(Successor != NULL);
    W32kDereferenceGdiObject(Successor);
    HOST_CHECK_MSG(W32K_GDI_HANDLE_INDEX(SuccessorHandle) == Index, "the freed entry was not reused");
    HOST_CHECK_MSG(SuccessorHandle != FirstHandle, "the reused entry gave the old handle again");
    HOST_CHECK_MSG(SharedEntry(SuccessorHandle)->Type == W32kGdiTypeDc &&
                   SharedEntry(SuccessorHandle)->Owner == (ULONG)(ULONG_PTR)OWNER_PROCESS &&
                   SharedEntry(SuccessorHandle)->Unique == HIWORD((ULONG_PTR)SuccessorHandle),
                   "the new object of the entry is not published");
    HOST_CHECK_MSG(SharedEntry(SuccessorHandle)->UserPointer == 0,
                   "the new object of the entry shows the old object's attributes");
    HOST_CHECK_MSG(W32kReferenceGdiHandle(FirstHandle, W32kGdiTypeDc) == NULL,
                   "the old handle reaches the object that reused its entry");

    W32kSetGdiUserPointer(Successor, &SecondAttr);
    HOST_CHECK(SharedEntry(SuccessorHandle)->UserPointer == (ULONG64)(ULONG_PTR)&SecondAttr);
    HOST_CHECK_MSG(!W32kDeleteGdiHandle(FirstHandle, W32kGdiTypeDc), "the old handle deleted the new object");
    HOST_CHECK(SharedEntry(SuccessorHandle)->UserPointer == (ULONG64)(ULONG_PTR)&SecondAttr);

    HOST_CHECK(W32kDeleteGdiHandle(SuccessorHandle, W32kGdiTypeDc));
    HOST_CHECK(Cleanups == 2);
    HOST_CHECK(SharedEntry(SuccessorHandle)->Type == 0);
    HOST_CHECK(W32kGdiLive == 0);
}

static VOID TestProcessHandles(VOID)
{
    PW32K_GDI_OBJECT Object, Other, Public;
    HANDLE Handle, OtherHandle, PublicHandle;

    Cleanups = 0;
    Object = W32kCreateGdiObject(W32kGdiTypeSurface, sizeof(W32K_GDI_OBJECT), 0, &Handle);
    HOST_CHECK(Object != NULL);
    W32kDereferenceGdiObject(Object);
    HOST_CHECK(W32kCountGdiObjects(OWNER_PROCESS) == 1);
    HOST_CHECK(W32kReferenceGdiHandle(Handle, W32kGdiTypeSurface) == Object);

    CurrentProcess = OTHER_PROCESS;
    HOST_CHECK_MSG(W32kReferenceGdiHandle(Handle, W32kGdiTypeSurface) == NULL,
                   "another process resolves a private handle");
    HOST_CHECK_MSG(!W32kDeleteGdiHandle(Handle, W32kGdiTypeSurface), "another process deleted a private handle");
    HOST_CHECK(W32kCountGdiObjects(OWNER_PROCESS) == 1);
    HOST_CHECK(W32kCountGdiObjects(OTHER_PROCESS) == 0);
    Other = W32kCreateGdiObject(W32kGdiTypeSurface, sizeof(W32K_GDI_OBJECT), 0, &OtherHandle);
    HOST_CHECK(Other != NULL);
    W32kDereferenceGdiObject(Other);
    Public = W32kCreateGdiObject(W32kGdiTypeSurface, sizeof(W32K_GDI_OBJECT), W32K_GDI_CREATE_PUBLIC, &PublicHandle);
    HOST_CHECK(Public != NULL);
    W32kDereferenceGdiObject(Public);
    HOST_CHECK(W32kCountGdiObjects(OTHER_PROCESS) == 1);

    CurrentProcess = OWNER_PROCESS;
    HOST_CHECK_MSG(W32kReferenceGdiHandle(PublicHandle, W32kGdiTypeSurface) == Public,
                   "a public object is not reachable from every process");
    W32kDereferenceGdiObject(Public);
    HOST_CHECK(W32kDeleteGdiHandle(Handle, W32kGdiTypeSurface));
    HOST_CHECK_MSG(W32kCountGdiObjects(OWNER_PROCESS) == 0, "a deleted object still counts for its owner");
    HOST_CHECK_MSG(Cleanups == 0, "the object went while a reference was held");

    CurrentProcess = OTHER_PROCESS;
    W32kDereferenceGdiObject(Object);
    HOST_CHECK(Cleanups == 1);
    HOST_CHECK(W32kCountGdiObjects(OWNER_PROCESS) == 0);
    HOST_CHECK_MSG(W32kCountGdiObjects(OTHER_PROCESS) == 1, "the last reference counted the object to its releaser");

    CurrentProcess = OWNER_PROCESS;
    W32kDestroyProcessGdiObjects(OTHER_PROCESS);
    HOST_CHECK(Cleanups == 2);
    HOST_CHECK(W32kCountGdiObjects(OTHER_PROCESS) == 0);
    HOST_CHECK_MSG(W32kReferenceGdiHandle(PublicHandle, W32kGdiTypeSurface) == Public,
                   "the exit of a process deleted a public object");
    W32kDereferenceGdiObject(Public);
    HOST_CHECK(W32kGdiLive == 1);
    HOST_CHECK(W32kDeleteGdiHandle(PublicHandle, W32kGdiTypeSurface));
    HOST_CHECK(Cleanups == 3);
    HOST_CHECK(W32kGdiLive == 0);
}

/* A program that deletes the handle of a surface the engine made is told it worked, and the surface stays */
static VOID TestEngineObject(VOID)
{
    PW32K_GDI_OBJECT Object;
    HANDLE Handle;

    Cleanups = 0;
    Object = W32kCreateGdiObject(W32kGdiTypeSurface, sizeof(W32K_GDI_OBJECT), W32K_GDI_CREATE_PUBLIC | W32K_GDI_CREATE_ENGINE,
                                 &Handle);
    HOST_CHECK(Object != NULL);
    W32kDereferenceGdiObject(Object);
    HOST_CHECK(W32kDeleteGdiHandle(Handle, W32kGdiTypeSurface));
    HOST_CHECK(W32kMarkGdiUndeletable(Handle, W32kGdiTypeSurface, FALSE) == FALSE);
    HOST_CHECK(W32kDeleteGdiHandle(Handle, W32kGdiTypeSurface));
    HOST_CHECK(!NtGdiMakeObjectUnXferable(Handle));
    HOST_CHECK(NtGdiSetBitmapAttributes((HBITMAP)Handle, W32K_GDI_ATTRIBUTE_STOCK) == NULL);
    HOST_CHECK_MSG(Cleanups == 0, "a program deleted a surface of the engine");
    HOST_CHECK(W32kReferenceGdiHandle(Handle, W32kGdiTypeSurface) == Object);
    W32kDereferenceGdiObject(Object);
    HOST_CHECK(SharedEntry(Handle)->Owner == 0);

    HOST_CHECK(W32kDeleteEngineObject(Handle, W32kGdiTypeSurface));
    HOST_CHECK(Cleanups == 1);
    HOST_CHECK(W32kReferenceGdiHandle(Handle, W32kGdiTypeSurface) == NULL);
    HOST_CHECK(!W32kDeleteEngineObject(Handle, W32kGdiTypeSurface));

    /* A palette made for a program is the program's to delete, and goes with it */
    Object = W32kCreateGdiObject(W32kGdiTypePalette, sizeof(W32K_GDI_OBJECT), W32K_GDI_CREATE_PUBLIC | W32K_GDI_CREATE_ENGINE,
                                 &Handle);
    HOST_CHECK(Object != NULL);
    W32kSetGdiOwner(Object, OWNER_PROCESS);
    W32kDereferenceGdiObject(Object);
    HOST_CHECK(SharedEntry(Handle)->Owner == (ULONG)(ULONG_PTR)OWNER_PROCESS);
    HOST_CHECK(W32kCountGdiObjects(OWNER_PROCESS) == 1);
    HOST_CHECK(W32kDeleteGdiHandle(Handle, W32kGdiTypePalette));
    HOST_CHECK_MSG(W32kReferenceGdiHandle(Handle, W32kGdiTypePalette) == NULL, "a program cannot delete its palette");
    HOST_CHECK(W32kCountGdiObjects(OWNER_PROCESS) == 0);
    HOST_CHECK(W32kGdiLive == 0);
}

int main(void)
{
    HostSessionState.UserState = HOST_SESSION_AREA(HostBaseParts);
    HOST_CHECK(NT_SUCCESS(W32kInitializeGdiHandles()));
    W32kRegisterGdiCleanup(W32kGdiTypeDc, CleanupObject);
    W32kRegisterGdiCleanup(W32kGdiTypeSurface, CleanupObject);

    TestReusedEntry();
    TestProcessHandles();
    TestEngineObject();
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == 1, "only the table itself is left in pool");
    return HOST_CHECK_DONE();
}
