/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Local group lists too long for their size are refused before a buffer is allocated
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdlib.h>
#include <string.h>
#include "dll/win32/netapi32/local_group.c"
#include <hostcheck.h>

#define NO_SIZE ((SIZE_T)0x123456789ULL)

static HANDLE Domain = &Domain;
static SIZE_T Asked;
static ULONG Requests, Returned, Freed, SidLengths[2];

NET_API_STATUS WINAPI NetApiBufferAllocate(DWORD Size, LPVOID *Buffer)
{
    Requests++;
    Asked = Size;
    return ERROR_NOT_ENOUGH_MEMORY;
}

NET_API_STATUS WINAPI NetApiBufferFree(LPVOID Buffer) { free(Buffer); return NERR_Success; }
NET_API_STATUS WINAPI NetpNtStatusToApiStatus(NTSTATUS Status) { return RtlNtStatusToDosError(Status); }
int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
const char *wine_dbgstr_wn(const WCHAR *Text, int Length) { return ""; }
HANDLE WINAPI GetProcessHeap(VOID) { return Domain; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { Requests++; Asked = Size; return NULL; }
LPVOID WINAPI HeapReAlloc(HANDLE Heap, DWORD Flags, LPVOID Memory, SIZE_T Size) { Requests++; Asked = Size; return NULL; }
VOID NTAPI RtlInitUnicodeString(PUNICODE_STRING String, PCWSTR Source) { memset(String, 0, sizeof(*String)); }
ULONG NTAPI RtlLengthSid(PSID Sid) { return SidLengths[(ULONG_PTR)Sid]; }

NTSTATUS NTAPI SamEnumerateAliasesInDomain(SAM_HANDLE Handle, PSAM_ENUMERATE_HANDLE Context, PVOID *Buffer, ULONG Length, PULONG Count)
{
    ULONG i;
    PSAM_RID_ENUMERATION Found = calloc(Returned, sizeof(*Found));

    for (i = 0; i < Returned; i++)
        Found[i].Name.Buffer = malloc(sizeof(WCHAR));
    *Buffer = Found;
    *Count = Returned;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI SamFreeMemory(PVOID Buffer) { Freed++; free(Buffer); return STATUS_SUCCESS; }

static void TestGroups(void)
{
    static const struct { ULONG Count, Returned; SIZE_T Size; } Cases[] =
    {
        { 0, 3, 3 * sizeof(ENUM_ALIAS) },
        { 5, 3, 8 * sizeof(ENUM_ALIAS) },
        { MAXDWORD - 3, 3, (SIZE_T)MAXDWORD * sizeof(ENUM_ALIAS) },
        { MAXDWORD - 2, 3, NO_SIZE },
        { MAXDWORD, 1, NO_SIZE },
    };
    ULONG Case;

    for (Case = 0; Case < ARRAYSIZE(Cases); Case++)
    {
        ENUM_CONTEXT Context = { 0 };
        ENUM_ALIAS Alias;
        NET_API_STATUS Status;

        Context.Count = Cases[Case].Count;
        Context.Aliases = Cases[Case].Count ? &Alias : NULL;
        Returned = Cases[Case].Returned;
        Asked = NO_SIZE;
        Requests = Freed = 0;
        Status = CollectAliases(&Context, Domain);
        HOST_CHECK_MSG(Status == ERROR_NOT_ENOUGH_MEMORY, "groups %u: status %u", Case, Status);
        HOST_CHECK_MSG(Asked == Cases[Case].Size, "groups %u: asked for 0x%llx bytes", Case, (unsigned long long)Asked);
        HOST_CHECK_MSG(Requests == (Cases[Case].Size != NO_SIZE), "groups %u: %u requests", Case, Requests);
        HOST_CHECK_MSG(Context.Count == Cases[Case].Count, "groups %u: the count is now %u", Case, Context.Count);
        HOST_CHECK_MSG(Freed == Returned + 1, "groups %u: %u of %u buffers freed", Case, Freed, Returned + 1);
    }
}

static void TestNames(void)
{
    static const struct { ULONG Count; SIZE_T Size; } Cases[] =
    {
        { 1, sizeof(UNICODE_STRING) },
        { MAXDWORD / sizeof(UNICODE_STRING), MAXDWORD / sizeof(UNICODE_STRING) * sizeof(UNICODE_STRING) },
        { MAXDWORD / sizeof(UNICODE_STRING) + 1, NO_SIZE },
        { MAXDWORD / sizeof(UNICODE_STRING) + 2, NO_SIZE },
        { MAXDWORD, NO_SIZE },
    };
    ULONG Case;

    for (Case = 0; Case < ARRAYSIZE(Cases); Case++)
    {
        LOCALGROUP_MEMBERS_INFO_3 Name = { 0 };
        PLOCALGROUP_MEMBERS_INFO_0 Members = (PVOID)1;
        NET_API_STATUS Status;

        Asked = NO_SIZE;
        Requests = 0;
        Status = BuildSidListFromDomainAndName(NULL, &Name, Cases[Case].Count, &Members);
        HOST_CHECK_MSG(Status == ERROR_NOT_ENOUGH_MEMORY && Members == NULL, "names %u: status %u", Case, Status);
        HOST_CHECK_MSG(Asked == Cases[Case].Size, "names %u: asked for 0x%llx bytes", Case, (unsigned long long)Asked);
        HOST_CHECK_MSG(Requests == (Cases[Case].Size != NO_SIZE), "names %u: %u requests", Case, Requests);
    }
}

static void TestMembers(void)
{
    static const struct { ULONG Level, Lengths[2]; SIZE_T Size; } Cases[] =
    {
        { 0, { 0x10, 0x20 }, 0x30 + 2 * sizeof(LOCALGROUP_MEMBERS_INFO_0) },
        { 0, { 0x80000000, 0x7FFFFFFF - 2 * sizeof(LOCALGROUP_MEMBERS_INFO_0) }, MAXDWORD },
        { 0, { 0x80000000, 0x80000000 - 2 * sizeof(LOCALGROUP_MEMBERS_INFO_0) }, NO_SIZE },
        { 0, { 0xFFFFFFFF, 0xFFFFFFFF }, NO_SIZE },
        { 1, { 0x80000000, 0x80000000 }, NO_SIZE },
        { 2, { 0x80000000, 0x80000000 }, NO_SIZE },
    };
    ULONG Case;

    for (Case = 0; Case < ARRAYSIZE(Cases); Case++)
    {
        PMEMBER_ENUM_CONTEXT Context = calloc(1, sizeof(*Context));
        LSA_TRANSLATED_NAME Names[2] = { { 0 } };
        DWORD Read = 1, Total = 0;
        LPBYTE Buffer = (LPBYTE)1;
        DWORD_PTR Resume = (DWORD_PTR)Context;
        NET_API_STATUS Status;

        Names[0].DomainIndex = Names[1].DomainIndex = -1;
        Context->Count = 2;
        Context->Sids = calloc(2, sizeof(PSID));
        Context->Sids[1] = (PSID)(ULONG_PTR)1;
        Context->Names = malloc(sizeof(Names));
        memcpy(Context->Names, Names, sizeof(Names));
        memcpy(SidLengths, Cases[Case].Lengths, sizeof(SidLengths));
        Asked = NO_SIZE;
        Requests = 0;
        Status = NetLocalGroupGetMembers(NULL, NULL, Cases[Case].Level, &Buffer, MAX_PREFERRED_LENGTH, &Read, &Total, &Resume);
        HOST_CHECK_MSG(Status == ERROR_NOT_ENOUGH_MEMORY, "members %u: status %u", Case, Status);
        HOST_CHECK_MSG(Asked == Cases[Case].Size, "members %u: asked for 0x%llx bytes", Case, (unsigned long long)Asked);
        HOST_CHECK_MSG(Requests == (Cases[Case].Size != NO_SIZE), "members %u: %u requests", Case, Requests);
        HOST_CHECK_MSG(Read == 0 && Buffer == NULL && Total == 2, "members %u: %u read, %u in all", Case, Read, Total);
    }
}

NTSTATUS NTAPI LsaFreeMemory(PVOID Buffer) { free(Buffer); return STATUS_SUCCESS; }

static void TestArraySize(void)
{
    static const struct { ULONG Count, More; SIZE_T Element, Limit, Size; } Cases[] =
    {
        { 0, 0, 8, MAXDWORD, 0 },
        { 0, 1, 8, MAXDWORD, 8 },
        /* a 32-bit SIZE_T with the 8 bytes that an entry takes there */
        { 0x1FFFFFFE, 1, 8, MAXDWORD, 0xFFFFFFF8 },
        { 0x1FFFFFFF, 1, 8, MAXDWORD, NO_SIZE },
        { 0, 0x20000000, 8, MAXDWORD, NO_SIZE },
        { 0x10000000, 0x10000000, 8, MAXDWORD, NO_SIZE },
        { MAXDWORD, 1, 8, MAXDWORD, NO_SIZE },
        { 1, MAXDWORD, 8, MAXDWORD, NO_SIZE },
        { 0, MAXDWORD, 1, MAXDWORD, MAXDWORD },
        /* a 64-bit one */
        { MAXDWORD - 1, 1, 16, MAXULONGLONG, 0xFFFFFFFF0ULL },
        { MAXDWORD, 1, 16, MAXULONGLONG, NO_SIZE },
    };
    ULONG Case;

    for (Case = 0; Case < ARRAYSIZE(Cases); Case++)
    {
        SIZE_T Size = NO_SIZE;
        BOOL Fits = GetArraySize(Cases[Case].Count, Cases[Case].More, Cases[Case].Element, Cases[Case].Limit, &Size);

        HOST_CHECK_MSG(Fits == (Cases[Case].Size != NO_SIZE), "array %u: fits %d", Case, Fits);
        HOST_CHECK_MSG(!Fits || Size == Cases[Case].Size, "array %u: 0x%llx bytes", Case, (unsigned long long)Size);
    }
}

int main(void)
{
    TestGroups();
    TestNames();
    TestMembers();
    TestArraySize();
    return HOST_CHECK_DONE();
}
