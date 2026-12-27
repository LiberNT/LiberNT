/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify that account-name lookup closes its registry handles
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef const wchar_t *LPCWSTR;
typedef struct TestKey { unsigned Open; } *HANDLE;
typedef struct { HANDLE KeyHandle; } SAM_DB_OBJECT, *PSAM_DB_OBJECT;

#define IN
#define TRACE(...) ((void)0)
#define KEY_READ 0x20019
#define NT_SUCCESS(status) ((status) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define STATUS_USER_EXISTS ((NTSTATUS)0xC0000063)
#define STATUS_GROUP_EXISTS ((NTSTATUS)0xC0000065)
#define STATUS_ALIAS_EXISTS ((NTSTATUS)0xC0000154)

static const wchar_t *const Containers[] = {L"Aliases", L"Groups", L"Users"};
static struct TestKey Keys[6], Domain;
static NTSTATUS QueryStatus[3];
static unsigned Queries;

static NTSTATUS SampRegOpenKey(HANDLE parent, LPCWSTR name, ULONG access, HANDLE *result)
{
    unsigned index;

    assert(access == KEY_READ);
    if (parent == &Domain)
    {
        for (index = 0; index < 3; index++)
            if (!wcscmp(name, Containers[index]))
                break;
        assert(index < 3);
    }
    else
    {
        assert(parent >= &Keys[0] && parent < &Keys[3] && parent->Open);
        assert(!wcscmp(name, L"Names"));
        index = (unsigned)(parent - &Keys[0]) + 3;
    }

    assert(!Keys[index].Open);
    Keys[index].Open = 1;
    *result = &Keys[index];
    return STATUS_SUCCESS;
}

static NTSTATUS SampRegQueryValue(HANDLE key, LPCWSTR name, void *type, void *data, void *length)
{
    assert(key >= &Keys[3] && key < &Keys[6]);
    assert(key->Open && !wcscmp(name, L"account"));
    assert(!type && !data && !length);
    Queries++;
    return QueryStatus[key - &Keys[3]];
}

static void SampRegCloseKey(HANDLE *key)
{
    assert(*key && (*key)->Open);
    (*key)->Open = 0;
    *key = NULL;
}

#include "account-name-implementation.h"

static int CheckCase(const char *description, unsigned stop, NTSTATUS query, NTSTATUS expected)
{
    SAM_DB_OBJECT domain = {&Domain};
    unsigned index, open = 0;
    NTSTATUS status;

    memset(Keys, 0, sizeof(Keys));
    Queries = 0;
    for (index = 0; index < 3; index++)
        QueryStatus[index] = index == stop ? query : STATUS_OBJECT_NAME_NOT_FOUND;

    status = SampCheckAccountNameInDomain(&domain, L"account");
    for (index = 0; index < 6; index++)
        open += Keys[index].Open;

    if (status == expected && Queries == (stop < 3 ? stop + 1 : 3) && !open)
        return 0;

    fprintf(stderr, "%s: status %#x, expected %#x, queries %u, keys still open %u\n",
            description, (unsigned)status, (unsigned)expected, Queries, open);
    return 1;
}

int main(void)
{
    int failed = CheckCase("absent from all containers", 3, STATUS_SUCCESS, STATUS_SUCCESS);

    failed |= CheckCase("alias exists", 0, STATUS_SUCCESS, STATUS_ALIAS_EXISTS);
    failed |= CheckCase("group exists", 1, STATUS_SUCCESS, STATUS_GROUP_EXISTS);
    failed |= CheckCase("user exists", 2, STATUS_SUCCESS, STATUS_USER_EXISTS);
    failed |= CheckCase("alias query failed", 0, STATUS_ACCESS_DENIED, STATUS_ACCESS_DENIED);
    failed |= CheckCase("group query failed", 1, STATUS_ACCESS_DENIED, STATUS_ACCESS_DENIED);
    failed |= CheckCase("user query failed", 2, STATUS_ACCESS_DENIED, STATUS_ACCESS_DENIED);
    return failed;
}
