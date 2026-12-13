/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for NetScheduleJobEnum
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <lm.h>

static
VOID
Enumerate(
    _In_opt_ PDWORD ResumeHandle)
{
    PAT_ENUM Buffer = (PAT_ENUM)(ULONG_PTR)0x5555;
    DWORD Read = 0x5555, Total = 0x5555;
    DWORD Error;

    Error = NetScheduleJobEnum(NULL, (LPBYTE *)&Buffer, MAX_PREFERRED_LENGTH, &Read, &Total, ResumeHandle);
    ok(Error == NERR_Success || Error == NERR_ServiceNotInstalled, "resume %p: %lu\n", ResumeHandle, Error);
    if (Error != NERR_Success)
        return;
    ok(Read <= Total, "resume %p: read %lu of %lu\n", ResumeHandle, Read, Total);
    ok(Read == 0 || Buffer != NULL, "resume %p: read %lu into %p\n", ResumeHandle, Read, Buffer);
    if (ResumeHandle)
        ok(*ResumeHandle == 0, "resume handle %lu\n", *ResumeHandle);
    if (Buffer != (PAT_ENUM)(ULONG_PTR)0x5555)
        NetApiBufferFree(Buffer);
}

START_TEST(NetScheduleJobEnum)
{
    DWORD Resume = 0;

    Enumerate(NULL);
    Enumerate(&Resume);
}
