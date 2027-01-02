/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Key enumeration refuses a missing state or name pointer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <signal.h>

unsigned int towlower(unsigned int Character);

#include "dll/win32/ncrypt/keystore.c"
#include <hostcheck.h>

#define READ_THROUGH_NULL ((SECURITY_STATUS)STATUS_ACCESS_VIOLATION)

static sigjmp_buf AccessError;

static void OnAccessError(int Signal)
{
    siglongjmp(AccessError, Signal);
}

DWORD WINAPI GetEnvironmentVariableW(LPCWSTR Name, LPWSTR Value, DWORD Count)
{
    (void)Name; (void)Value; (void)Count;
    return 0;
}

static SECURITY_STATUS Enumerate(void **State, NCryptKeyName **Name)
{
    if (sigsetjmp(AccessError, 1))
        return READ_THROUGH_NULL;
    return keystore_enum(TRUE, State, Name);
}

int main(void)
{
    struct keystore_enum_state Foreign = { ~KEYSTORE_MAGIC, 0 };
    NCryptKeyName *Name;
    void *State;
    SECURITY_STATUS Status;

    signal(SIGSEGV, OnAccessError);

    Status = Enumerate(NULL, &Name);
    HOST_CHECK_MSG(Status == NTE_INVALID_PARAMETER, "no state pointer: %#x", (unsigned)Status);
    Status = Enumerate(NULL, NULL);
    HOST_CHECK_MSG(Status == NTE_INVALID_PARAMETER, "no pointer at all: %#x", (unsigned)Status);
    State = NULL;
    Status = Enumerate(&State, NULL);
    HOST_CHECK_MSG(Status == NTE_INVALID_PARAMETER, "no name pointer: %#x", (unsigned)Status);
    HOST_CHECK(State == NULL);
    State = &Foreign;
    Status = Enumerate(&State, &Name);
    HOST_CHECK_MSG(Status == NTE_INVALID_PARAMETER, "foreign state: %#x", (unsigned)Status);
    HOST_CHECK(State == &Foreign);

    State = NULL;
    Name = (NCryptKeyName *)&Foreign;
    Status = Enumerate(&State, &Name);
    HOST_CHECK_MSG(Status == NTE_NO_MORE_ITEMS, "no key folder: %#x", (unsigned)Status);
    HOST_CHECK(State != NULL);
    HOST_CHECK(Name == NULL);
    free(State);
    return HOST_CHECK_DONE();
}
