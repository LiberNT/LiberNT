/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that CcWaitForCurrentLazyWriterActivity covers pending lazy closes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193.001@gmail.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

typedef struct _TEST_FCB
{
    FSRTL_ADVANCED_FCB_HEADER Header;
    SECTION_OBJECT_POINTERS SectionObjectPointers;
    FAST_MUTEX HeaderMutex;
} TEST_FCB, *PTEST_FCB;

/* The stream has no lock of its own, so the cache manager may always go ahead */
static BOOLEAN NTAPI
GoAhead(_In_ PVOID Context, _In_ BOOLEAN Wait)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Wait);
    return TRUE;
}

static VOID NTAPI
Finished(_In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
}

static CACHE_MANAGER_CALLBACKS Callbacks =
{
    .AcquireForReadAhead = GoAhead,
    .ReleaseFromReadAhead = Finished,
    .AcquireForLazyWrite = GoAhead,
    .ReleaseFromLazyWrite = Finished,
};

#define STREAM_BYTES { .QuadPart = 16 * PAGE_SIZE }

static CC_FILE_SIZES FileSizes =
{
    .ValidDataLength = STREAM_BYTES,
    .FileSize = STREAM_BYTES,
    .AllocationSize = STREAM_BYTES,
};

static
VOID
TestLazyClose(VOID)
{
    PFILE_OBJECT FileObject;
    PTEST_FCB Fcb;
    NTSTATUS Status;

    FileObject = IoCreateStreamFileObject(NULL, KmtDriverObject->DeviceObject);
    if (skip(FileObject != NULL, "IoCreateStreamFileObject failed\n"))
        return;

    Fcb = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Fcb), 'zLmK');
    if (skip(Fcb != NULL, "Out of memory\n"))
    {
        ObDereferenceObject(FileObject);
        return;
    }

    RtlZeroMemory(Fcb, sizeof(*Fcb));
    ExInitializeFastMutex(&Fcb->HeaderMutex);
    FsRtlSetupAdvancedHeader(&Fcb->Header, &Fcb->HeaderMutex);
    Fcb->Header.AllocationSize = FileSizes.AllocationSize;
    Fcb->Header.FileSize = FileSizes.FileSize;
    Fcb->Header.ValidDataLength = FileSizes.ValidDataLength;
    FileObject->FsContext = Fcb;
    FileObject->SectionObjectPointer = &Fcb->SectionObjectPointers;

    KmtStartSeh();
    CcInitializeCacheMap(FileObject, &FileSizes, FALSE, &Callbacks, NULL);
    KmtEndSeh(STATUS_SUCCESS);

    if (!skip(CcIsFileCached(FileObject), "CcInitializeCacheMap failed\n"))
    {
        ok(Fcb->SectionObjectPointers.SharedCacheMap != NULL, "No shared cache map after CcInitializeCacheMap\n");
        CcUninitializeCacheMap(FileObject, NULL, NULL);

        Status = CcWaitForCurrentLazyWriterActivity();
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok(Fcb->SectionObjectPointers.SharedCacheMap == NULL,
           "The lazy close of the last cached open was still pending after the lazy writer wait\n");
        if (Fcb->SectionObjectPointers.SharedCacheMap != NULL)
            return;
    }

    FileObject->SectionObjectPointer = NULL;
    FileObject->FsContext = NULL;
    ExFreePoolWithTag(Fcb, 'zLmK');
    ObDereferenceObject(FileObject);
}

START_TEST(CcLazyWriter)
{
    NTSTATUS Status;

    Status = CcWaitForCurrentLazyWriterActivity();
    ok_eq_hex(Status, STATUS_SUCCESS);

    TestLazyClose();
}
