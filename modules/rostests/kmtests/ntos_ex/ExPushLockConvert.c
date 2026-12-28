/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Push lock ownership conversions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef BOOLEAN (FASTCALL *PTRY_CONVERT)(PEX_PUSH_LOCK, ULONG);
typedef VOID (FASTCALL *PCONVERT)(PEX_PUSH_LOCK);

START_TEST(ExPushLockConvert)
{
    UNICODE_STRING Name;
    PTRY_CONVERT pTryConvert;
    PCONVERT pConvert;
    EX_PUSH_LOCK Lock;

    RtlInitUnicodeString(&Name, L"ExTryConvertPushLockSharedToExclusiveEx");
    pTryConvert = MmGetSystemRoutineAddress(&Name);
    RtlInitUnicodeString(&Name, L"ExConvertPushLockExclusiveToShared");
    pConvert = MmGetSystemRoutineAddress(&Name);
    if (!pTryConvert || !pConvert)
    {
        skip(FALSE, "push lock conversions missing\n");
        return;
    }

    KeEnterCriticalRegion();

    Lock.Value = 0x11;
    ok_eq_uint(pTryConvert(&Lock, 0), TRUE);
    ok_eq_ulongptr(Lock.Value, 1);
    pConvert(&Lock);
    ok_eq_ulongptr(Lock.Value, 0x11);

    Lock.Value = 0x21;
    ok_eq_uint(pTryConvert(&Lock, 7), FALSE);
    ok_eq_ulongptr(Lock.Value, 0x21);

    Lock.Value = 0x1;
    ok_eq_uint(pTryConvert(&Lock, 0), FALSE);
    ok_eq_ulongptr(Lock.Value, 1);

    Lock.Value = 0;
    ok_eq_uint(pTryConvert(&Lock, 0), FALSE);
    ok_eq_ulongptr(Lock.Value, 0);

    Lock.Value = 0x11;
    pConvert(&Lock);
    ok_eq_ulongptr(Lock.Value, 0x11);

    KeLeaveCriticalRegion();
}
