/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Fast resources: shared and exclusive holds, conversion, disowning and the state the resource shows
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

/* Sizes of FAST_ERESOURCE and FAST_OWNER_ENTRY in the Windows 11 public symbols */
typedef struct { ULONG64 Opaque[13]; } TEST_FAST_RESOURCE;
typedef struct { ULONG64 Opaque[9]; } TEST_FAST_OWNER;

typedef VOID (NTAPI *PINIT)(PVOID, ULONG);
typedef VOID (NTAPI *PINIT2)(PVOID, ULONG, ULONG);
typedef VOID (NTAPI *PINIT_ACQUIRED)(PVOID, ULONG, PVOID);
typedef VOID (NTAPI *PINIT_OWNER)(PVOID);
typedef BOOLEAN (NTAPI *PACQUIRE)(PVOID, PVOID, BOOLEAN);
typedef BOOLEAN (NTAPI *PACQUIRE_FLAGS)(PVOID, PVOID, ULONG);
typedef VOID (NTAPI *PRELEASE)(PVOID, PVOID);
typedef VOID (NTAPI *PRELEASE1)(PVOID);
typedef BOOLEAN (NTAPI *PCONVERT)(PVOID, PVOID);
typedef BOOLEAN (NTAPI *PQUERY)(PVOID);
typedef VOID (NTAPI *PMOVE)(PVOID, PVOID, PVOID, ULONG);

static PINIT pInit;
static PINIT2 pInit2;
static PINIT_ACQUIRED pInitAcquired;
static PINIT_OWNER pInitOwner;
static PACQUIRE pAcquireExclusive, pAcquireShared, pAcquireStarve;
static PACQUIRE_FLAGS pAcquireFlags;
static PRELEASE pRelease, pReleaseShared, pConvertToShared, pDisown, pReleaseDisowned, pReleaseDisownedShared;
static PRELEASE1 pReleaseExclusive, pReleaseDisownedExclusive, pReinitialize, pDelete;
static PCONVERT pTryConvert;
static PQUERY pIsHeld, pIsHeldExclusive, pIsContended;
static PMOVE pMove;

static TEST_FAST_RESOURCE Resource;
static KEVENT Holding, LetGo;
static BOOLEAN OtherGotIt;
static BOOLEAN OtherWantsExclusive;

static
PVOID
Routine(
    _In_ PCWSTR Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return MmGetSystemRoutineAddress(&String);
}

static
VOID
NTAPI
OtherThread(
    _In_ PVOID Context)
{
    TEST_FAST_OWNER Owner;

    UNREFERENCED_PARAMETER(Context);

    pInitOwner(&Owner);
    KeEnterCriticalRegion();

    if (OtherWantsExclusive)
        OtherGotIt = pAcquireExclusive(&Resource, NULL, FALSE);
    else
        OtherGotIt = pAcquireShared(&Resource, &Owner, FALSE);

    KeSetEvent(&Holding, IO_NO_INCREMENT, FALSE);
    KeWaitForSingleObject(&LetGo, Executive, KernelMode, FALSE, NULL);

    if (OtherGotIt)
        pRelease(&Resource, &Owner);

    KeLeaveCriticalRegion();
}

static
BOOLEAN
TryFromOtherThread(
    _In_ BOOLEAN Exclusive)
{
    PKTHREAD Thread;

    KeInitializeEvent(&Holding, NotificationEvent, FALSE);
    KeInitializeEvent(&LetGo, NotificationEvent, FALSE);
    OtherWantsExclusive = Exclusive;
    OtherGotIt = FALSE;

    Thread = KmtStartThread(OtherThread, NULL);
    KeWaitForSingleObject(&Holding, Executive, KernelMode, FALSE, NULL);
    KeSetEvent(&LetGo, IO_NO_INCREMENT, FALSE);
    KmtFinishThread(Thread, NULL);

    return OtherGotIt;
}

START_TEST(ExFastResource)
{
    TEST_FAST_OWNER Owner, Second;

    pInit = Routine(L"ExInitializeFastResource");
    pInit2 = Routine(L"ExInitializeFastResource2");
    pInitAcquired = Routine(L"ExInitializeFastResourceAcquired");
    pInitOwner = Routine(L"ExInitializeFastOwnerEntry");
    pAcquireExclusive = Routine(L"ExAcquireFastResourceExclusive");
    pAcquireShared = Routine(L"ExAcquireFastResourceShared");
    pAcquireStarve = Routine(L"ExAcquireFastResourceSharedStarveExclusive");
    pAcquireFlags = Routine(L"ExAcquireFastResourceWithFlags");
    pRelease = Routine(L"ExReleaseFastResource");
    pReleaseShared = Routine(L"ExReleaseFastResourceShared");
    pReleaseExclusive = Routine(L"ExReleaseFastResourceExclusive");
    pConvertToShared = Routine(L"ExConvertFastResourceExclusiveToShared");
    pTryConvert = Routine(L"ExTryToConvertFastResourceSharedToExclusive");
    pDisown = Routine(L"ExDisownFastResource");
    pReleaseDisowned = Routine(L"ExReleaseDisownedFastResource");
    pReleaseDisownedShared = Routine(L"ExReleaseDisownedFastResourceShared");
    pReleaseDisownedExclusive = Routine(L"ExReleaseDisownedFastResourceExclusive");
    pReinitialize = Routine(L"ExReinitializeFastResource");
    pDelete = Routine(L"ExDeleteFastResource");
    pIsHeld = Routine(L"ExIsFastResourceHeld");
    pIsHeldExclusive = Routine(L"ExIsFastResourceHeldExclusive");
    pIsContended = Routine(L"ExIsFastResourceContended");
    pMove = Routine(L"ExMoveFastResourceOwnershipWithFlags");

    if (!pInit || !pInit2 || !pInitAcquired || !pInitOwner || !pAcquireExclusive || !pAcquireShared ||
        !pAcquireStarve || !pAcquireFlags || !pRelease || !pReleaseShared || !pReleaseExclusive ||
        !pConvertToShared || !pTryConvert || !pDisown || !pReleaseDisowned || !pReleaseDisownedShared ||
        !pReleaseDisownedExclusive || !pReinitialize || !pDelete || !pIsHeld || !pIsHeldExclusive ||
        !pIsContended || !pMove)
    {
        skip(FALSE, "fast resource routines missing\n");
        return;
    }

    RtlFillMemory(&Resource, sizeof(Resource), 0xA5);
    pInit(&Resource, 0);
    ok_eq_hex64(Resource.Opaque[0], 0ULL);
    ok_eq_hex((ULONG)(Resource.Opaque[3] >> 16) & 0xFFFF, 1UL);
    ok_eq_hex((ULONG)(Resource.Opaque[3] >> 32), 0xFFFFFFFFUL);
    ok_eq_bool(pIsHeld(&Resource), FALSE);
    ok_eq_bool(pIsHeldExclusive(&Resource), FALSE);
    ok_eq_bool(pIsContended(&Resource), FALSE);

    RtlFillMemory(&Owner, sizeof(Owner), 0xA5);
    pInitOwner(&Owner);
    ok_eq_pointer((PVOID)(ULONG_PTR)Owner.Opaque[2], KeGetCurrentThread());
    ok_eq_hex64(Owner.Opaque[3], 0ULL);
    ok_eq_hex64(Owner.Opaque[4], 0ULL);
    ok_eq_hex64(Owner.Opaque[5], 0xA5A5A5A5A5A5A5A5ULL);
    pInitOwner(&Second);

    KeEnterCriticalRegion();

    ok_eq_bool(pAcquireExclusive(&Resource, NULL, TRUE), TRUE);
    ok_eq_hex64(Resource.Opaque[0], 1ULL);
    ok_eq_pointer((PVOID)(ULONG_PTR)Resource.Opaque[10], KeGetCurrentThread());
    ok_eq_bool(pIsHeld(&Resource), TRUE);
    ok_eq_bool(pIsHeldExclusive(&Resource), TRUE);
    ok_eq_bool(TryFromOtherThread(FALSE), FALSE);
    ok_eq_bool(TryFromOtherThread(TRUE), FALSE);
    ok_eq_bool(pIsContended(&Resource), FALSE);

    ok_eq_bool(pAcquireExclusive(&Resource, NULL, FALSE), TRUE);
    pReleaseExclusive(&Resource);
    ok_eq_bool(pIsHeldExclusive(&Resource), TRUE);

    pConvertToShared(&Resource, &Owner);
    ok_eq_hex64(Resource.Opaque[0], 4ULL);
    ok_eq_pointer((PVOID)(ULONG_PTR)Owner.Opaque[3], &Resource);
    ok_eq_bool(pIsHeld(&Resource), TRUE);
    ok_eq_bool(pIsHeldExclusive(&Resource), FALSE);
    ok_eq_bool(TryFromOtherThread(FALSE), TRUE);
    ok_eq_bool(TryFromOtherThread(TRUE), FALSE);

    ok_eq_bool(pAcquireShared(&Resource, &Second, FALSE), TRUE);
    ok_eq_hex64(Resource.Opaque[0], 8ULL);
    ok_eq_bool(pTryConvert(&Resource, &Owner), FALSE);
    pReleaseShared(&Resource, &Second);
    ok_eq_hex64(Resource.Opaque[0], 4ULL);

    ok_eq_bool(pTryConvert(&Resource, &Owner), TRUE);
    ok_eq_hex64(Resource.Opaque[0], 1ULL);
    ok_eq_bool(pIsHeldExclusive(&Resource), TRUE);
    pRelease(&Resource, &Owner);
    ok_eq_hex64(Resource.Opaque[0], 0ULL);
    ok_eq_bool(pIsHeld(&Resource), FALSE);

    ok_eq_bool(pAcquireStarve(&Resource, &Owner, TRUE), TRUE);
    ok_eq_hex64(Resource.Opaque[0], 4ULL);
    ok_eq_bool(pAcquireShared(&Resource, &Owner, TRUE), TRUE);
    ok_eq_hex64(Resource.Opaque[0], 4ULL);
    pRelease(&Resource, &Owner);
    ok_eq_bool(pIsHeld(&Resource), TRUE);
    pRelease(&Resource, &Owner);
    ok_eq_bool(pIsHeld(&Resource), FALSE);

    ok_eq_bool(pAcquireFlags(&Resource, &Owner, 2), TRUE);
    ok_eq_hex64(Resource.Opaque[0], 4ULL);
    pDisown(&Resource, &Owner);
    ok_eq_pointer((PVOID)(ULONG_PTR)Owner.Opaque[2], (PVOID)((ULONG_PTR)KeGetCurrentThread() | 1));
    ok_eq_bool(pIsHeld(&Resource), FALSE);
    ok_eq_hex64(Resource.Opaque[0], 4ULL);
    pReleaseDisownedShared(&Resource, &Owner);
    ok_eq_hex64(Resource.Opaque[0], 0ULL);

    pInitOwner(&Owner);
    ok_eq_bool(pAcquireFlags(&Resource, NULL, 1), TRUE);
    pDisown(&Resource, NULL);
    ok_eq_pointer((PVOID)(ULONG_PTR)Resource.Opaque[10], (PVOID)((ULONG_PTR)KeGetCurrentThread() | 1));
    ok_eq_bool(pIsHeldExclusive(&Resource), FALSE);
    ok_eq_hex64(Resource.Opaque[0], 1ULL);
    pReleaseDisowned(&Resource, NULL);
    ok_eq_hex64(Resource.Opaque[0], 0ULL);

    ok_eq_bool(pAcquireExclusive(&Resource, NULL, TRUE), TRUE);
    pMove(&Resource, NULL, NULL, 1);
    ok_eq_bool(pIsHeldExclusive(&Resource), FALSE);
    pReleaseDisownedExclusive(&Resource);
    ok_eq_hex64(Resource.Opaque[0], 0ULL);

    pReinitialize(&Resource);
    ok_eq_hex64(Resource.Opaque[0], 0ULL);
    pDelete(&Resource);
    ok_eq_hex((ULONG)(Resource.Opaque[3] >> 16) & 1, 0UL);

    pInit2(&Resource, 0, 8000);
    ok_eq_hex((ULONG)(Resource.Opaque[3] >> 32), 2UL);
    pDelete(&Resource);

    pInitOwner(&Owner);
    pInitAcquired(&Resource, 2, NULL);
    ok_eq_hex64(Resource.Opaque[0], 1ULL);
    ok_eq_bool(pIsHeldExclusive(&Resource), TRUE);
    pReleaseExclusive(&Resource);
    pDelete(&Resource);

    pInitAcquired(&Resource, 4, &Owner);
    ok_eq_hex64(Resource.Opaque[0], 4ULL);
    ok_eq_bool(pIsHeld(&Resource), TRUE);
    pReleaseShared(&Resource, &Owner);
    ok_eq_bool(pIsHeld(&Resource), FALSE);
    pDelete(&Resource);

    KeLeaveCriticalRegion();
}
