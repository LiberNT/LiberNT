/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 errors of the filter manager status codes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <winerror.h>

#define PAIR(Name) { STATUS_FLT_##Name, ERROR_FLT_##Name, #Name }

static const struct
{
    NTSTATUS Status;
    HRESULT Error;
    PCSTR Name;
} Pairs[] =
{
    PAIR(NO_HANDLER_DEFINED),
    PAIR(CONTEXT_ALREADY_DEFINED),
    PAIR(INVALID_ASYNCHRONOUS_REQUEST),
    PAIR(DISALLOW_FAST_IO),
    PAIR(INVALID_NAME_REQUEST),
    PAIR(NOT_SAFE_TO_POST_OPERATION),
    PAIR(NOT_INITIALIZED),
    PAIR(FILTER_NOT_READY),
    PAIR(POST_OPERATION_CLEANUP),
    PAIR(INTERNAL_ERROR),
    PAIR(DELETING_OBJECT),
    PAIR(MUST_BE_NONPAGED_POOL),
    PAIR(DUPLICATE_ENTRY),
    PAIR(CBDQ_DISABLED),
    PAIR(DO_NOT_ATTACH),
    PAIR(DO_NOT_DETACH),
    PAIR(INSTANCE_ALTITUDE_COLLISION),
    PAIR(INSTANCE_NAME_COLLISION),
    PAIR(FILTER_NOT_FOUND),
    PAIR(VOLUME_NOT_FOUND),
    PAIR(INSTANCE_NOT_FOUND),
    PAIR(CONTEXT_ALLOCATION_NOT_FOUND),
    PAIR(INVALID_CONTEXT_REGISTRATION),
    PAIR(NAME_CACHE_MISS),
    PAIR(NO_DEVICE_OBJECT),
    PAIR(VOLUME_ALREADY_MOUNTED),
    PAIR(ALREADY_ENLISTED),
    PAIR(CONTEXT_ALREADY_LINKED),
    PAIR(NO_WAITER_FOR_REPLY),
    PAIR(REGISTRATION_BUSY),
    PAIR(WCOS_NOT_SUPPORTED),
};

START_TEST(FilterManagerErrors)
{
    ULONG Index, Error;

    for (Index = 0; Index < RTL_NUMBER_OF(Pairs); ++Index)
    {
        Error = RtlNtStatusToDosError(Pairs[Index].Status);
        ok(Error == (ULONG)Pairs[Index].Error, "%s: got 0x%08lx, expected 0x%08lx\n",
           Pairs[Index].Name, Error, (ULONG)Pairs[Index].Error);
    }
}
