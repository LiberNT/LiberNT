/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify that account-name lookup closes its registry handles
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/samsrv/domain.c"
#include <hostwine.h>
#include <string.h>

typedef struct { BOOL Open; } TEST_KEY;

static const WCHAR *const Containers[] = {L"Aliases", L"Groups", L"Users"};
static TEST_KEY Keys[6], Domain;
static NTSTATUS QueryStatus[3];
static unsigned Queries;

static BOOL Same(LPCWSTR First, LPCWSTR Second)
{
    while (*First && *First == *Second)
        First++, Second++;
    return *First == *Second;
}

NTSTATUS SampRegOpenKey(HANDLE ParentKey, LPCWSTR KeyName, ACCESS_MASK DesiredAccess, PHANDLE KeyHandle)
{
    TEST_KEY *Parent = ParentKey;
    unsigned Index;

    HOST_CHECK(DesiredAccess == KEY_READ);
    if (Parent == &Domain)
    {
        for (Index = 0; Index < 2 && !Same(KeyName, Containers[Index]); Index++)
            ;
        HOST_CHECK(Same(KeyName, Containers[Index]));
    }
    else
    {
        HOST_CHECK(Parent >= &Keys[0] && Parent < &Keys[3] && Parent->Open && Same(KeyName, L"Names"));
        Index = (unsigned)(Parent - &Keys[0]) + 3;
    }

    HOST_CHECK(!Keys[Index].Open);
    Keys[Index].Open = TRUE;
    *KeyHandle = &Keys[Index];
    return STATUS_SUCCESS;
}

NTSTATUS SampRegQueryValue(HANDLE KeyHandle, LPCWSTR ValueName, PULONG Type, LPVOID Data, PULONG DataLength)
{
    TEST_KEY *Key = KeyHandle;

    HOST_CHECK(Key >= &Keys[3] && Key < &Keys[6] && Key->Open && Same(ValueName, L"account"));
    HOST_CHECK(!Type && !Data && !DataLength);
    Queries++;
    return QueryStatus[Key - &Keys[3]];
}

NTSTATUS SampRegCloseKey(PHANDLE KeyHandle)
{
    TEST_KEY *Key = *KeyHandle;

    HOST_CHECK(Key && Key->Open);
    Key->Open = FALSE;
    *KeyHandle = NULL;
    return STATUS_SUCCESS;
}

static void CheckCase(const char *Description, unsigned Stop, NTSTATUS Query, NTSTATUS Expected)
{
    SAM_DB_OBJECT Object = {.KeyHandle = &Domain};
    unsigned Index, Open = 0;
    NTSTATUS Status;

    memset(Keys, 0, sizeof(Keys));
    Queries = 0;
    for (Index = 0; Index < 3; Index++)
        QueryStatus[Index] = Index == Stop ? Query : STATUS_OBJECT_NAME_NOT_FOUND;

    Status = SampCheckAccountNameInDomain(&Object, L"account");
    for (Index = 0; Index < 6; Index++)
        Open += Keys[Index].Open;

    HOST_CHECK_MSG(Status == Expected, "%s: status %#x", Description, (unsigned)Status);
    HOST_CHECK_MSG(Queries == (Stop < 3 ? Stop + 1 : 3), "%s: %u queries", Description, Queries);
    HOST_CHECK_MSG(!Open, "%s: %u keys still open", Description, Open);
}

int main(void)
{
    CheckCase("absent from all containers", 3, STATUS_SUCCESS, STATUS_SUCCESS);
    CheckCase("alias exists", 0, STATUS_SUCCESS, STATUS_ALIAS_EXISTS);
    CheckCase("group exists", 1, STATUS_SUCCESS, STATUS_GROUP_EXISTS);
    CheckCase("user exists", 2, STATUS_SUCCESS, STATUS_USER_EXISTS);
    CheckCase("alias query failed", 0, STATUS_ACCESS_DENIED, STATUS_ACCESS_DENIED);
    CheckCase("group query failed", 1, STATUS_ACCESS_DENIED, STATUS_ACCESS_DENIED);
    CheckCase("user query failed", 2, STATUS_ACCESS_DENIED, STATUS_ACCESS_DENIED);
    return HOST_CHECK_DONE();
}
