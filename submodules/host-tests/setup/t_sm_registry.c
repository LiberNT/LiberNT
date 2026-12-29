/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the paging file callback and system partition query during startup
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef int NTSTATUS;
typedef unsigned int ULONG;
typedef wchar_t WCHAR, *PWSTR;
typedef void *PVOID;

#define IN
#define NTAPI
#define TRUE 1
#define STATUS_SUCCESS 0
#define NT_SUCCESS(status) ((status) >= 0)
#define REG_SZ 1
#define REG_EXPAND_SZ 2
#define UNICODE_NULL 0

static unsigned Saved, Closed, Accepted;
static PWSTR LastName;
static char Message[160];

static NTSTATUS SmpSaveRegistryValue(PVOID list, PWSTR name, PWSTR value, int duplicate)
{
    assert(list == &Saved && !value && duplicate);
    ++Saved;
    LastName = name;
    return -1;
}

#include "sm_paging.h"

#define RtlInitUnicodeString(...) ((void)0)
#define NtQueryValueKey(...) Result
#define NtClose(handle) (++Closed)
#define DPRINT1(...) snprintf(Message, sizeof(Message), __VA_ARGS__)

static void QueryPartition(NTSTATUS Result, unsigned long Type)
{
    struct { unsigned long Type; } ValueBuffer = { Type }, *PartialInfo = &ValueBuffer;
    NTSTATUS Status;

    Message[0] = 0;
#include "sm_partition.h"
    ++Accepted;
}

static int CheckPaging(void)
{
    WCHAR File[] = L"?:\\pagefile.sys 16 32";
    WCHAR Empty[] = L"";
    NTSTATUS Status;

    Status = SmpConfigureMemoryMgmt(L"PagingFiles", REG_SZ, Empty, sizeof(Empty), NULL, &Saved);
    if (Status != STATUS_SUCCESS || Saved)
        return 1;
    Status = SmpConfigureMemoryMgmt(L"PagingFiles", REG_SZ, NULL, 0, NULL, &Saved);
    if (Status != STATUS_SUCCESS || Saved)
        return 1;
    Status = SmpConfigureMemoryMgmt(L"PagingFiles", REG_SZ, File, sizeof(File), NULL, &Saved);
    return Status != -1 || Saved != 1 || LastName != File;
}

static int CheckPartition(void)
{
    QueryPartition(-1, 12345);
    if (Closed != 1 || Accepted || !strstr(Message, "ffffffff") || strstr(Message, "12345"))
        return 1;
    QueryPartition(0, 12345);
    if (Closed != 2 || Accepted || !strstr(Message, "12345"))
        return 1;
    QueryPartition(0, REG_SZ);
    QueryPartition(0, REG_EXPAND_SZ);
    return Closed != 4 || Accepted != 2 || Message[0];
}

int main(void)
{
    int Paging = CheckPaging();
    int Partition = CheckPartition();
    if (Paging)
        fprintf(stderr, "Unexpected paging file saves: %u\n", Saved);
    if (Partition)
        fprintf(stderr, "Partition query closed %u, accepted %u: %s\n", Closed, Accepted, Message);
    return Paging || Partition;
}
