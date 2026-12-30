/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that deleting a DC leaves the next owner of its handle entry alone
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <win32k.h>
#include <kmt_test.h>

PROCESSINFO TestProcessInfo;
THREADINFO TestThreadInfo;

#define OTHER_PROCESS_ID UlongToHandle(0x7ffffffc)

static PROCESSINFO OtherProcessInfo;
static BOOLEAN InOtherProcess;
LONG ProcessReferences;

HANDLE CurrentProcessId(VOID)
{
    return InOtherProcess ? OTHER_PROCESS_ID : PsGetCurrentProcessId();
}

PVOID CurrentProcessInfo(VOID)
{
    return InOtherProcess ? &OtherProcessInfo : &TestProcessInfo;
}

NTSTATUS LookupProcess(HANDLE ProcessId, PEPROCESS *Process)
{
    *Process = (PEPROCESS)(ProcessId == OTHER_PROCESS_ID ? &OtherProcessInfo : &TestProcessInfo);
    ProcessReferences++;
    return STATUS_SUCCESS;
}

#undef PsGetCurrentProcessWin32Process
#undef PsGetCurrentThreadWin32Thread
#undef PsGetProcessWin32Process
#undef ObDereferenceObject
#define PsGetCurrentProcessWin32Process() CurrentProcessInfo()
#define PsGetCurrentThreadWin32Thread() ((PVOID)&TestThreadInfo)
#define PsGetProcessWin32Process(Process) ((PVOID)(Process))
#define PsGetCurrentProcessId CurrentProcessId
#define PsLookupProcessByProcessId LookupProcess
#define ObDereferenceObject(Object) ((void)(Object), ProcessReferences--)

#include "gdi/ntgdi/gdiobj.c"
#include "gdi/ntgdi/dcattr.c"

#define TEST_TAG 'aDtK'

static DC_ATTR TestAttributes[4];
static ULONG TestAttributesUsed;
static PVOID TestLastFreed;
static ULONG TestFreeCount;
static BOOLEAN TestReuseEntry;
static PDC TestSuccessor;

PVOID NTAPI GdiPoolAllocate(PGDI_POOL pPool)
{
    return &TestAttributes[TestAttributesUsed++];
}

VOID NTAPI GdiPoolFree(PGDI_POOL pPool, PVOID pvAlloc)
{
    TestLastFreed = pvAlloc;
    TestFreeCount++;
}

static PDC CreateTestDc(VOID)
{
    PDC Dc = (PDC)GDIOBJ_AllocateObject(GDIObjType_DC_TYPE, sizeof(DC), 0);

    if (Dc == NULL)
        return NULL;

    Dc->pdcattr = &Dc->dcattr;
    GDIOBJ_hInsertObject(&Dc->BaseObject, GDI_OBJ_HMGR_POWNED);
    DC_bAllocDcAttr(Dc);
    GDIOBJ_vUnlockObject(&Dc->BaseObject);
    return Dc;
}

VOID NTAPI DC_vCleanup(PVOID ObjectBody)
{
    if (TestReuseEntry)
    {
        TestReuseEntry = FALSE;
        TestSuccessor = CreateTestDc();
    }

    DC_vFreeDcAttr((PDC)ObjectBody);
}

VOID NTAPI REGION_vCleanup(PVOID ObjectBody) { }
VOID NTAPI SURFACE_vCleanup(PVOID ObjectBody) { }
VOID NTAPI PALETTE_vCleanup(PVOID ObjectBody) { }
VOID NTAPI LFONT_vCleanup(PVOID ObjectBody) { }
VOID NTAPI DRIVEROBJ_vCleanup(PVOID ObjectBody) { }
VOID NTAPI BRUSH_vDeleteObject(PVOID ObjectBody) { }

INT FASTCALL PALETTE_GetObject(PPALETTE pGdiObject, INT cbCount, LPLOGBRUSH lpBuffer) { return 0; }
ULONG FASTCALL FontGetObject(PTEXTOBJ TextObj, ULONG Count, PVOID Buffer) { return 0; }
INT APIENTRY BITMAP_GetObject(SURFACE *bmp, INT count, LPVOID buffer) { return 0; }
INT FASTCALL BRUSH_GetObject(PBRUSH GdiObject, INT Count, LPLOGBRUSH Buffer) { return 0; }
INT NTAPI PEN_GetObject(PPEN pPen, INT Count, PLOGPEN Buffer) { return 0; }
PVOID APIENTRY EngAllocSectionMem(PVOID *ppvSection, ULONG fl, SIZE_T cjSize, ULONG ulTag) { return NULL; }
BOOL APIENTRY EngFreeSectionMem(PVOID pvSection, PVOID pvMappedBase) { return FALSE; }

START_TEST(GdiDcAttrEntry)
{
    PDC Dc;
    ULONG Index;
    PVOID Attribute;

    gpentHmgr = ExAllocatePoolZero(PagedPool, sizeof(GDI_HANDLE_TABLE), TEST_TAG);
    gpaulRefCount = ExAllocatePoolZero(PagedPool, GDI_HANDLE_COUNT * sizeof(ULONG), TEST_TAG);
    if (skip(gpentHmgr != NULL && gpaulRefCount != NULL, "No memory for a handle table\n"))
        goto Cleanup;

    gulFirstFree = 0;
    gulFirstUnused = RESERVE_ENTRIES_COUNT;
    TestAttributesUsed = 0;
    TestFreeCount = 0;
    TestLastFreed = NULL;
    TestSuccessor = NULL;

    Dc = CreateTestDc();
    if (skip(Dc != NULL, "No memory for a DC\n"))
        goto Cleanup;

    Index = GDI_HANDLE_GET_INDEX(Dc->BaseObject.hHmgr);
    ok_eq_pointer(gpentHmgr[Index].pUser, (PVOID)&TestAttributes[0]);

    DC_vFreeDcAttr(Dc);
    ok_eq_pointer(gpentHmgr[Index].pUser, NULL);
    ok_eq_pointer(Dc->pdcattr, &Dc->dcattr);
    ok_eq_pointer(TestLastFreed, (PVOID)&TestAttributes[0]);
    ok_eq_ulong(TestFreeCount, 1UL);

    DC_bAllocDcAttr(Dc);
    Attribute = Dc->pdcattr;
    ok_eq_pointer(gpentHmgr[Index].pUser, Attribute);

    TestReuseEntry = TRUE;
    ok_bool_true(GreDeleteObject(Dc->BaseObject.hHmgr), "GreDeleteObject returned");
    ok_eq_pointer(TestLastFreed, Attribute);
    ok_eq_ulong(TestFreeCount, 2UL);

    if (!skip(TestSuccessor != NULL, "No memory for the second DC\n"))
    {
        ok_eq_ulong((ULONG)GDI_HANDLE_GET_INDEX(TestSuccessor->BaseObject.hHmgr), Index);
        ok_eq_pointer(gpentHmgr[Index].einfo.pobj, (PVOID)TestSuccessor);
        ok_eq_pointer(gpentHmgr[Index].pUser, (PVOID)TestSuccessor->pdcattr);

        ok_bool_true(GreDeleteObject(TestSuccessor->BaseObject.hHmgr), "GreDeleteObject returned");
        ok_eq_pointer(gpentHmgr[Index].pUser, NULL);
        ok_eq_ulong(TestFreeCount, 3UL);
    }

Cleanup:
    if (gpaulRefCount != NULL)
        ExFreePoolWithTag(gpaulRefCount, TEST_TAG);
    if (gpentHmgr != NULL)
        ExFreePoolWithTag(gpentHmgr, TEST_TAG);
    gpaulRefCount = NULL;
    gpentHmgr = NULL;
}

START_TEST(GdiHandleCount)
{
    POBJ Object;
    ULONG Index;

    gpentHmgr = ExAllocatePoolZero(PagedPool, sizeof(GDI_HANDLE_TABLE), TEST_TAG);
    gpaulRefCount = ExAllocatePoolZero(PagedPool, GDI_HANDLE_COUNT * sizeof(ULONG), TEST_TAG);
    if (skip(gpentHmgr != NULL && gpaulRefCount != NULL, "No memory for a handle table\n"))
        goto Cleanup;

    gulFirstFree = 0;
    gulFirstUnused = RESERVE_ENTRIES_COUNT;
    TestProcessInfo.GDIHandleCount = 0;
    OtherProcessInfo.GDIHandleCount = 0;
    ProcessReferences = 0;

    Object = GDIOBJ_AllocateObject(GDIObjType_SURF_TYPE, sizeof(SURFACE), 0);
    if (skip(Object != NULL, "No memory for an object\n"))
        goto Cleanup;

    GDIOBJ_hInsertObject(Object, GDI_OBJ_HMGR_POWNED);
    GDIOBJ_vUnlockObject(Object);
    Index = GDI_HANDLE_GET_INDEX(Object->hHmgr);
    ok_eq_ulong((ULONG)TestProcessInfo.GDIHandleCount, 1UL);

    ok_eq_pointer(GDIOBJ_ReferenceObjectByHandle(Object->hHmgr, GDIObjType_SURF_TYPE), Object);
    ok_bool_true(GreDeleteObject(Object->hHmgr), "GreDeleteObject returned");
    ok_eq_ulong((ULONG)TestProcessInfo.GDIHandleCount, 0UL);
    ok_eq_pointer(gpentHmgr[Index].einfo.pobj, Object);

    InOtherProcess = TRUE;
    GDIOBJ_vDereferenceObject(Object);
    InOtherProcess = FALSE;
    ok_eq_ulong((ULONG)TestProcessInfo.GDIHandleCount, 0UL);
    ok_eq_ulong((ULONG)OtherProcessInfo.GDIHandleCount, 0UL);
    ok_eq_ulong(gpaulRefCount[Index] & REF_MASK_INUSE, 0UL);

    Object = GDIOBJ_AllocateObject(GDIObjType_SURF_TYPE, sizeof(SURFACE), 0);
    if (skip(Object != NULL, "No memory for an object\n"))
        goto Cleanup;

    GDIOBJ_hInsertObject(Object, GDI_OBJ_HMGR_POWNED);
    GDIOBJ_vUnlockObject(Object);
    ok_eq_ulong((ULONG)TestProcessInfo.GDIHandleCount, 1UL);
    ok_eq_pointer(GDIOBJ_ReferenceObjectByHandle(Object->hHmgr, GDIObjType_SURF_TYPE), Object);

    InOtherProcess = TRUE;
    GDIOBJ_vDeleteObject(Object);
    InOtherProcess = FALSE;
    ok_eq_ulong((ULONG)TestProcessInfo.GDIHandleCount, 0UL);
    ok_eq_ulong((ULONG)OtherProcessInfo.GDIHandleCount, 0UL);
    ok_eq_long(ProcessReferences, 0L);

Cleanup:
    if (gpaulRefCount != NULL)
        ExFreePoolWithTag(gpaulRefCount, TEST_TAG);
    if (gpentHmgr != NULL)
        ExFreePoolWithTag(gpentHmgr, TEST_TAG);
    gpaulRefCount = NULL;
    gpentHmgr = NULL;
}
