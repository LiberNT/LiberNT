/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for which privileges a token keeps, and in which order it lists them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <tlhelp32.h>

#define MAX_ENTRIES 66
#define ON  (SE_PRIVILEGE_ENABLED | SE_PRIVILEGE_ENABLED_BY_DEFAULT)
#define DEF SE_PRIVILEGE_ENABLED_BY_DEFAULT
#define EN  SE_PRIVILEGE_ENABLED

typedef struct _ENTRY
{
    ULONG Low;
    LONG High;
    ULONG Attributes;
} ENTRY;

typedef struct _LIST
{
    ULONG Count;
    LUID_AND_ATTRIBUTES Entry[MAX_ENTRIES + 1];
} LIST;

C_ASSERT(sizeof(ENTRY) == sizeof(LUID_AND_ATTRIBUTES));
C_ASSERT(FIELD_OFFSET(LIST, Entry) == FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges));

static LIST List;
static ULONG Level = SECURITY_MANDATORY_SYSTEM_RID;

#define NO_LABEL MAXULONG

#define ENTRIES(...) (const ENTRY[]){__VA_ARGS__}, sizeof((const ENTRY[]){__VA_ARGS__}) / sizeof(ENTRY)

static BOOLEAN
Hold(HANDLE Token, ULONG Privilege)
{
    TOKEN_PRIVILEGES New = {1, {{{Privilege, 0}, SE_PRIVILEGE_ENABLED}}};

    return NtAdjustPrivilegesToken(Token, FALSE, &New, 0, NULL, NULL) == STATUS_SUCCESS;
}

static BOOLEAN
BorrowCreateToken(VOID)
{
    PROCESSENTRY32W Entry = {sizeof(Entry)};
    HANDLE Snapshot, Process, Token, Copy;
    BOOLEAN Old, Found = FALSE;
    BOOL More;

    RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, TRUE, FALSE, &Old);
    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    for (More = Process32FirstW(Snapshot, &Entry); More && !Found; More = Process32NextW(Snapshot, &Entry))
    {
        Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Entry.th32ProcessID);
        if (!Process)
            continue;
        if (OpenProcessToken(Process, TOKEN_DUPLICATE, &Token))
        {
            if (DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenImpersonation, &Copy))
            {
                Found = Hold(Copy, SE_CREATE_TOKEN_PRIVILEGE) && SetThreadToken(NULL, Copy);
                CloseHandle(Copy);
            }
            CloseHandle(Token);
        }
        CloseHandle(Process);
    }
    CloseHandle(Snapshot);
    return Found;
}

static VOID
Fill(const ENTRY *Entries, ULONG Count)
{
    ASSERT(Count <= MAX_ENTRIES + 1);
    List.Count = Count;
    memcpy(List.Entry, Entries, Count * sizeof(*Entries));
}

static NTSTATUS
Create(PHANDLE Token)
{
    static UCHAR Group[SECURITY_MAX_SID_SIZE], Label[SECURITY_MAX_SID_SIZE];
    SID_IDENTIFIER_AUTHORITY LabelAuthority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
    SID_IDENTIFIER_AUTHORITY Authority = {SECURITY_NT_AUTHORITY};
    LUID Session = SYSTEM_LUID;
    LARGE_INTEGER Never = {{0xffffffff, 0x7fffffff}};
    OBJECT_ATTRIBUTES ObjectAttributes;
    SECURITY_QUALITY_OF_SERVICE Quality = {sizeof(Quality), SecurityImpersonation, SECURITY_STATIC_TRACKING, FALSE};
    TOKEN_SOURCE Source = {"apitest", {1, 0}};
    TOKEN_GROUPS Groups = {1, {{Label, SE_GROUP_INTEGRITY | SE_GROUP_INTEGRITY_ENABLED}}};
    TOKEN_USER User = {{Group, 0}};
    TOKEN_OWNER Owner = {Group};
    TOKEN_PRIMARY_GROUP Primary = {Group};
    TOKEN_DEFAULT_DACL Dacl = {NULL};

    RtlInitializeSid(Group, &Authority, 1);
    *RtlSubAuthoritySid(Group, 0) = SECURITY_LOCAL_SYSTEM_RID;
    RtlInitializeSid(Label, &LabelAuthority, 1);
    *RtlSubAuthoritySid(Label, 0) = Level;
    if (Level == NO_LABEL)
        Groups.GroupCount = 0;
    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    ObjectAttributes.SecurityQualityOfService = &Quality;
    *Token = NULL;
    return NtCreateToken(Token, TOKEN_ALL_ACCESS, &ObjectAttributes, TokenPrimary, &Session, &Never, &User, &Groups,
                         (PTOKEN_PRIVILEGES)&List, &Owner, &Primary, &Dacl, &Source);
}

static VOID
CheckEntries(ULONG Line, const char *What, const LUID_AND_ATTRIBUTES *Found, ULONG FoundCount, const ENTRY *Entries, ULONG Count)
{
    ULONG i;

    ok_(__FILE__, Line)(FoundCount == Count, "%s: %lu entries, expected %lu\n", What, FoundCount, Count);
    if (FoundCount != Count)
        return;
    for (i = 0; i < Count; i++)
    {
        ok_(__FILE__, Line)(Found[i].Luid.LowPart == Entries[i].Low && Found[i].Luid.HighPart == Entries[i].High,
                            "%s: [%lu] is %ld.%lu, expected %ld.%lu\n", What, i,
                            Found[i].Luid.HighPart, Found[i].Luid.LowPart, Entries[i].High, Entries[i].Low);
        ok_(__FILE__, Line)(Found[i].Attributes == Entries[i].Attributes, "%s: [%lu] has attributes 0x%lx, expected 0x%lx\n",
                            What, i, Found[i].Attributes, Entries[i].Attributes);
    }
}

static LUID
CheckToken(ULONG Line, HANDLE Token, const ENTRY *Entries, ULONG Count)
{
    static UCHAR Buffer[8192];
    PTOKEN_GROUPS_AND_PRIVILEGES Both = (PVOID)Buffer;
    PTOKEN_ACCESS_INFORMATION Access = (PVOID)Buffer;
    PTOKEN_PRIVILEGES Privileges = (PVOID)Buffer;
    TOKEN_STATISTICS Statistics = {{0}};
    NTSTATUS Status;
    ULONG Size = 0;

    Status = NtQueryInformationToken(Token, TokenPrivileges, Buffer, sizeof(Buffer), &Size);
    ok_(__FILE__, Line)(Status == STATUS_SUCCESS, "TokenPrivileges returned 0x%lx\n", Status);
    ok_(__FILE__, Line)(Size == FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges) + max(Count, 1) * sizeof(LUID_AND_ATTRIBUTES),
                        "TokenPrivileges needs %lu bytes\n", Size);
    CheckEntries(Line, "TokenPrivileges", Privileges->Privileges, Privileges->PrivilegeCount, Entries, Count);

    Status = NtQueryInformationToken(Token, TokenGroupsAndPrivileges, Buffer, sizeof(Buffer), &Size);
    ok_(__FILE__, Line)(Status == STATUS_SUCCESS, "TokenGroupsAndPrivileges returned 0x%lx\n", Status);
    ok_(__FILE__, Line)(Both->PrivilegeLength == Count * sizeof(LUID_AND_ATTRIBUTES), "PrivilegeLength is %lu\n", Both->PrivilegeLength);
    CheckEntries(Line, "TokenGroupsAndPrivileges", Both->Privileges, Both->PrivilegeCount, Entries, Count);

    Status = NtQueryInformationToken(Token, TokenAccessInformation, Buffer, sizeof(Buffer), &Size);
    ok_(__FILE__, Line)(Status == STATUS_SUCCESS, "TokenAccessInformation returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
        CheckEntries(Line, "TokenAccessInformation", Access->Privileges->Privileges, Access->Privileges->PrivilegeCount, Entries, Count);

    Status = NtQueryInformationToken(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Size);
    ok_(__FILE__, Line)(Status == STATUS_SUCCESS, "TokenStatistics returned 0x%lx\n", Status);
    ok_(__FILE__, Line)(Statistics.PrivilegeCount == Count, "PrivilegeCount is %lu, expected %lu\n", Statistics.PrivilegeCount, Count);
    return Statistics.ModifiedId;
}

#define HAS(Token, ...) CheckToken(__LINE__, Token, ENTRIES(__VA_ARGS__))
#define HAS_NONE(Token) CheckToken(__LINE__, Token, NULL, 0)

static NTSTATUS
CreateFrom(const ENTRY *Entries, ULONG Count, PHANDLE Token)
{
    Fill(Entries, Count);
    return Create(Token);
}

#define FAILS(Expected, ...) \
    do { \
        HANDLE Made_; \
        NTSTATUS Status_ = CreateFrom(ENTRIES(__VA_ARGS__), &Made_); \
        ok(Status_ == (Expected), "NtCreateToken returned 0x%lx, expected 0x%lx\n", Status_, (ULONG)(Expected)); \
        if (Made_) NtClose(Made_); \
    } while (0)

static VOID
TestCreate(VOID)
{
    static const ULONG Kept[][2] = {{0, 0}, {1, DEF}, {2, EN}, {3, ON}, {4, 0}, {5, DEF}, {6, EN}, {7, ON}, {0x80000000, 0}, {0x80000003, ON}};
    static const ULONG Refused[] = {8, 0x10, 0x40000000, 0x7ffffff8, 0xfffffffb, 0xffffffff};
    static const ULONG Unknown[] = {37, 38, 63, 64, 65, 87, 100, 0xffffffff};
    HANDLE Token;
    NTSTATUS Status;
    ENTRY All[MAX_ENTRIES + 1];
    ULONG i, Count;

    Status = CreateFrom(ENTRIES({35, 0, ON}, {2, 0, 0}, {20, 0, DEF}, {8, 0, EN}), &Token);
    ok_ntstatus(Status, STATUS_SUCCESS);
    HAS(Token, {2, 0, 0}, {8, 0, EN}, {20, 0, DEF}, {35, 0, ON});
    NtClose(Token);

    Status = CreateFrom(NULL, 0, &Token);
    ok_ntstatus(Status, STATUS_SUCCESS);
    HAS_NONE(Token);
    NtClose(Token);

    for (i = 0; i <= 36; i++)
    {
        All[i].Low = 36 - i;
        All[i].High = i & 1;
        All[i].Attributes = i % 4;
    }
    Status = CreateFrom(All, 37, &Token);
    ok_ntstatus(Status, STATUS_SUCCESS);
    for (i = 0; i <= 36; i++)
    {
        All[i].Low = i;
        All[i].High = 0;
        All[i].Attributes = (36 - i) % 4;
    }
    CheckToken(__LINE__, Token, All, 37);
    NtClose(Token);

    for (i = 0; i < RTL_NUMBER_OF(Kept); i++)
    {
        ENTRY One = {SE_CHANGE_NOTIFY_PRIVILEGE, 0, Kept[i][0]};

        Status = CreateFrom(&One, 1, &Token);
        ok(Status == STATUS_SUCCESS, "attributes 0x%lx: status 0x%lx\n", Kept[i][0], Status);
        if (!NT_SUCCESS(Status))
            continue;
        One.Attributes = Kept[i][1];
        CheckToken(__LINE__, Token, &One, 1);
        NtClose(Token);
    }

    for (i = 0; i < RTL_NUMBER_OF(Refused); i++)
        FAILS(STATUS_INVALID_PARAMETER, {20, 0, 0}, {23, 0, Refused[i]});
    for (i = 0; i < RTL_NUMBER_OF(Unknown); i++)
        FAILS(STATUS_NO_SUCH_PRIVILEGE, {23, 0, ON}, {Unknown[i], 0, ON});

    FAILS(STATUS_DUPLICATE_PRIVILEGES, {23, 0, ON}, {23, 0, ON});
    FAILS(STATUS_DUPLICATE_PRIVILEGES, {23, 0, ON}, {23, 1, 0});
    FAILS(STATUS_DUPLICATE_PRIVILEGES, {23, 0, 0}, {23, 0, 0}, {100, 0, 0});
    FAILS(STATUS_NO_SUCH_PRIVILEGE, {100, 0, 0}, {23, 0, 0}, {23, 0, 0});
    FAILS(STATUS_NO_SUCH_PRIVILEGE, {100, 0, 0}, {23, 0, 8});
    FAILS(STATUS_INVALID_PARAMETER, {23, 0, 8}, {100, 0, 0});
    FAILS(STATUS_INVALID_PARAMETER, {100, 0, 8});
    FAILS(STATUS_INVALID_PARAMETER, {23, 0, 0}, {23, 0, 8});

    for (Count = MAX_ENTRIES; Count <= MAX_ENTRIES + 1; Count++)
    {
        for (i = 0; i < Count; i++)
        {
            All[i].Low = SE_CHANGE_NOTIFY_PRIVILEGE;
            All[i].High = 0;
            All[i].Attributes = 0;
        }
        Status = CreateFrom(All, Count, &Token);
        ok(Status == (Count <= MAX_ENTRIES ? STATUS_DUPLICATE_PRIVILEGES : STATUS_INVALID_PARAMETER),
           "%lu entries: status 0x%lx\n", Count, Status);
        if (Token) NtClose(Token);
    }
}

typedef struct _BEFORE
{
    ULONG Count;
    LUID_AND_ATTRIBUTES Entry[MAX_ENTRIES];
} BEFORE;

static VOID
Adjust(ULONG Line, HANDLE Token, ULONG Room, NTSTATUS Expected, ULONG ExpectedSize, const ENTRY *Old, ULONG OldCount)
{
    BEFORE Before;
    ULONG Size = 0xdead;
    NTSTATUS Status;

    memset(&Before, 0xcc, sizeof(Before));
    Status = NtAdjustPrivilegesToken(Token, FALSE, (PTOKEN_PRIVILEGES)&List, Room, (PTOKEN_PRIVILEGES)&Before, &Size);
    ok_(__FILE__, Line)(Status == Expected, "NtAdjustPrivilegesToken returned 0x%lx, expected 0x%lx\n", Status, Expected);
    /* Windows 11 counts one change per privilege here and reports less than it writes when a privilege is named twice */
    if (ExpectedSize != 0)
        ok_(__FILE__, Line)(Size == ExpectedSize, "needs %lu bytes, expected %lu\n", Size, ExpectedSize);
    if (NT_ERROR(Status))
        ok_(__FILE__, Line)(Before.Count == 0xcccccccc, "the previous state was written\n");
    else
        CheckEntries(Line, "previous state", Before.Entry, Before.Count, Old, OldCount);
}

#define ASK(...) Fill(ENTRIES(__VA_ARGS__))
#define SIZE_OF(Count) (FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges) + (Count) * sizeof(LUID_AND_ATTRIBUTES))
#define CHANGES(Token, Expected, ...) Adjust(__LINE__, Token, sizeof(BEFORE), Expected, SIZE_OF(sizeof((const ENTRY[]){__VA_ARGS__}) / sizeof(ENTRY)), ENTRIES(__VA_ARGS__))
#define TWICE(Token, ...) Adjust(__LINE__, Token, sizeof(BEFORE), STATUS_SUCCESS, 0, ENTRIES(__VA_ARGS__))
#define NO_CHANGE(Token, Expected) Adjust(__LINE__, Token, sizeof(BEFORE), Expected, SIZE_OF(1), NULL, 0)
#define NO_ROOM(Token, Room, Needed) Adjust(__LINE__, Token, Room, STATUS_BUFFER_TOO_SMALL, Needed, NULL, 0)
#define SAME_ID(First, Second) RtlEqualLuid(&(First), &(Second))

static VOID
TestAdjust(VOID)
{
    BEFORE Before;
    HANDLE Token;
    LUID Id, Next;
    NTSTATUS Status;
    ULONG i, Size;

    Status = CreateFrom(ENTRIES({35, 0, 0}, {2, 0, 0}, {20, 0, ON}, {8, 0, DEF}), &Token);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Id = HAS(Token, {2, 0, 0}, {8, 0, DEF}, {20, 0, ON}, {35, 0, 0});

    ASK({20, 0, 0}, {35, 0, EN}, {2, 0, EN});
    CHANGES(Token, STATUS_SUCCESS, {20, 0, ON}, {35, 0, 0}, {2, 0, 0});
    Next = HAS(Token, {2, 0, EN}, {8, 0, DEF}, {20, 0, DEF}, {35, 0, EN});
    ok(!SAME_ID(Id, Next), "the modified ID did not change\n");
    NO_CHANGE(Token, STATUS_SUCCESS);
    Id = HAS(Token, {2, 0, EN}, {8, 0, DEF}, {20, 0, DEF}, {35, 0, EN});
    ok(SAME_ID(Id, Next), "the modified ID changed without a change\n");

    ASK({9, 0, EN}, {8, 0, EN});
    CHANGES(Token, STATUS_NOT_ALL_ASSIGNED, {8, 0, DEF});
    ASK({100, 0, EN}, {8, 0, 0});
    CHANGES(Token, STATUS_NOT_ALL_ASSIGNED, {8, 0, ON});
    ASK({8, 1, EN});
    CHANGES(Token, STATUS_SUCCESS, {8, 1, DEF});
    ASK({72, 5, 0});
    CHANGES(Token, STATUS_SUCCESS, {72, 5, ON});
    HAS(Token, {2, 0, EN}, {8, 0, DEF}, {20, 0, DEF}, {35, 0, EN});

    ASK({8, 0, EN}, {8, 0, 0});
    TWICE(Token, {8, 0, DEF}, {8, 0, ON});
    ASK({8, 0, EN}, {8, 0, 0}, {8, 0, EN});
    TWICE(Token, {8, 0, DEF}, {8, 0, ON}, {8, 0, DEF});
    HAS(Token, {2, 0, EN}, {8, 0, ON}, {20, 0, DEF}, {35, 0, EN});

    ASK({8, 0, 1});
    CHANGES(Token, STATUS_SUCCESS, {8, 0, ON});
    ASK({8, 0, 0xfffffff8});
    NO_CHANGE(Token, STATUS_SUCCESS);
    ASK({8, 0, 0x80000002});
    CHANGES(Token, STATUS_SUCCESS, {8, 0, DEF});
    Fill(NULL, 0);
    NO_CHANGE(Token, STATUS_SUCCESS);
    ASK({37, 0, SE_PRIVILEGE_REMOVED});
    NO_CHANGE(Token, STATUS_NOT_ALL_ASSIGNED);
    ASK({0xffffffff, 0, EN});
    NO_CHANGE(Token, STATUS_NOT_ALL_ASSIGNED);

    Id = HAS(Token, {2, 0, EN}, {8, 0, ON}, {20, 0, DEF}, {35, 0, EN});
    ASK({35, 0, 0}, {8, 0, 0});
    NO_ROOM(Token, SIZE_OF(1), SIZE_OF(2));
    ASK({2, 0, SE_PRIVILEGE_REMOVED}, {8, 0, 0});
    NO_ROOM(Token, SIZE_OF(1) - 1, SIZE_OF(1));
    ASK({2, 0, EN});
    NO_ROOM(Token, 0, SIZE_OF(1));
    Next = HAS(Token, {2, 0, EN}, {8, 0, ON}, {20, 0, DEF}, {35, 0, EN});
    ok(SAME_ID(Id, Next), "a refused change changed the modified ID\n");

    ASK({2, 0, SE_PRIVILEGE_REMOVED});
    NO_CHANGE(Token, STATUS_SUCCESS);
    Next = HAS(Token, {8, 0, ON}, {20, 0, DEF}, {35, 0, EN});
    ok(SAME_ID(Id, Next), "a removal changed the modified ID\n");
    NO_CHANGE(Token, STATUS_NOT_ALL_ASSIGNED);
    ASK({2, 0, EN});
    NO_CHANGE(Token, STATUS_NOT_ALL_ASSIGNED);
    ASK({8, 0, SE_PRIVILEGE_REMOVED | SE_PRIVILEGE_ENABLED});
    NO_CHANGE(Token, STATUS_SUCCESS);
    ASK({35, 0, SE_PRIVILEGE_REMOVED}, {35, 0, EN});
    NO_CHANGE(Token, STATUS_NOT_ALL_ASSIGNED);
    ASK({20, 0, EN}, {20, 0, SE_PRIVILEGE_REMOVED});
    CHANGES(Token, STATUS_SUCCESS, {20, 0, DEF});
    HAS_NONE(Token);
    NtClose(Token);

    Status = CreateFrom(ENTRIES({35, 0, EN}, {23, 0, ON}, {20, 0, DEF}, {8, 0, EN}), &Token);
    ok_ntstatus(Status, STATUS_SUCCESS);
    memset(&Before, 0xcc, sizeof(Before));
    Status = NtAdjustPrivilegesToken(Token, TRUE, NULL, SIZE_OF(3) - 1, (PTOKEN_PRIVILEGES)&Before, &Size);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);
    ok(Size == SIZE_OF(3), "needs %lu bytes\n", Size);
    ok(Before.Count == 0xcccccccc, "the previous state was written\n");
    Status = NtAdjustPrivilegesToken(Token, TRUE, NULL, SIZE_OF(3), (PTOKEN_PRIVILEGES)&Before, &Size);
    ok_ntstatus(Status, STATUS_SUCCESS);
    CheckEntries(__LINE__, "previous state", Before.Entry, Before.Count, ENTRIES({8, 0, EN}, {23, 0, ON}, {35, 0, EN}));
    HAS(Token, {8, 0, 0}, {20, 0, DEF}, {23, 0, DEF}, {35, 0, 0});
    Status = NtAdjustPrivilegesToken(Token, TRUE, NULL, sizeof(Before), (PTOKEN_PRIVILEGES)&Before, &Size);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Before.Count == 0 && Size == SIZE_OF(1), "%lu entries, %lu bytes\n", Before.Count, Size);

    List.Count = MAX_ENTRIES + 1;
    for (i = 0; i < List.Count; i++)
    {
        List.Entry[i].Luid.LowPart = 23;
        List.Entry[i].Luid.HighPart = 0;
        List.Entry[i].Attributes = EN;
    }
    Status = NtAdjustPrivilegesToken(Token, FALSE, (PTOKEN_PRIVILEGES)&List, 0, NULL, NULL);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
    List.Count = MAX_ENTRIES;
    Status = NtAdjustPrivilegesToken(Token, FALSE, (PTOKEN_PRIVILEGES)&List, 0, NULL, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    HAS(Token, {8, 0, 0}, {20, 0, DEF}, {23, 0, ON}, {35, 0, 0});
    NtClose(Token);
}

static VOID
TestCopies(VOID)
{
    static const ULONG Asked[][3] = {{23, 0, 1}, {23, 1, 1}, {87, 0, 1}, {151, 0, 1}, {35, 0, 1}, {99, 0, 1},
                                     {8, 0, 0}, {72, 0, 0}, {20, 0, 0}, {0, 0, 0}, {100, 0, 0}, {99999, 0, 0}};
    struct
    {
        ULONG Count;
        ULONG Control;
        LUID_AND_ATTRIBUTES Entry[MAX_ENTRIES + 1];
    } Set;
    SECURITY_QUALITY_OF_SERVICE Quality = {sizeof(Quality), SecurityImpersonation, SECURITY_STATIC_TRACKING, TRUE};
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Token, Copy;
    NTSTATUS Status;
    BOOLEAN Result;
    ULONG i;

    Status = CreateFrom(ENTRIES({35, 0, EN}, {23, 0, ON}, {20, 0, DEF}, {8, 0, 0}, {2, 0, EN}), &Token);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    ObjectAttributes.SecurityQualityOfService = &Quality;
    Status = NtDuplicateToken(Token, TOKEN_ALL_ACCESS, &ObjectAttributes, TRUE, TokenImpersonation, &Copy);
    ok_ntstatus(Status, STATUS_SUCCESS);
    HAS(Copy, {2, 0, EN}, {23, 0, ON}, {35, 0, EN});
    NtClose(Copy);

    ASK({8, 0, 0}, {100, 0, 0}, {35, 1, 0}, {66, 0, 4});
    Status = NtFilterToken(Token, 0, NULL, (PTOKEN_PRIVILEGES)&List, NULL, &Copy);
    ok_ntstatus(Status, STATUS_SUCCESS);
    HAS(Copy, {2, 0, EN}, {20, 0, DEF}, {23, 0, ON});
    NtClose(Copy);

    Status = NtFilterToken(Token, DISABLE_MAX_PRIVILEGE, NULL, NULL, NULL, &Copy);
    ok_ntstatus(Status, STATUS_SUCCESS);
    HAS(Copy, {23, 0, ON});
    NtClose(Copy);

    List.Count = MAX_ENTRIES + 1;
    memset(List.Entry, 0, sizeof(List.Entry));
    Status = NtFilterToken(Token, 0, NULL, (PTOKEN_PRIVILEGES)&List, NULL, &Copy);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
    if (NT_SUCCESS(Status)) NtClose(Copy);
    List.Count = MAX_ENTRIES;
    Status = NtFilterToken(Token, 0, NULL, (PTOKEN_PRIVILEGES)&List, NULL, &Copy);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status)) NtClose(Copy);

    Quality.EffectiveOnly = FALSE;
    Status = NtDuplicateToken(Token, TOKEN_ALL_ACCESS, &ObjectAttributes, FALSE, TokenImpersonation, &Copy);
    ok_ntstatus(Status, STATUS_SUCCESS);
    HAS(Copy, {2, 0, EN}, {8, 0, 0}, {20, 0, DEF}, {23, 0, ON}, {35, 0, EN});
    for (i = 0; i < RTL_NUMBER_OF(Asked); i++)
    {
        Set.Count = 1;
        Set.Control = PRIVILEGE_SET_ALL_NECESSARY;
        Set.Entry[0].Luid.LowPart = Asked[i][0];
        Set.Entry[0].Luid.HighPart = Asked[i][1];
        Set.Entry[0].Attributes = 0;
        Result = 2;
        Status = NtPrivilegeCheck(Copy, (PPRIVILEGE_SET)&Set, &Result);
        ok_ntstatus(Status, STATUS_SUCCESS);
        ok(Result == Asked[i][2], "%lu.%lu: %u\n", Asked[i][1], Asked[i][0], Result);
        ok(Set.Entry[0].Attributes == (Asked[i][2] ? SE_PRIVILEGE_USED_FOR_ACCESS : 0), "%lu.%lu: attributes 0x%lx\n",
           Asked[i][1], Asked[i][0], Set.Entry[0].Attributes);
    }
    for (Set.Count = 0; Set.Count <= MAX_ENTRIES; Set.Count++)
    {
        Set.Entry[Set.Count].Luid.LowPart = 23;
        Set.Entry[Set.Count].Luid.HighPart = 0;
        Set.Entry[Set.Count].Attributes = 0;
    }
    Status = NtPrivilegeCheck(Copy, (PPRIVILEGE_SET)&Set, &Result);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
    Set.Count = MAX_ENTRIES;
    Status = NtPrivilegeCheck(Copy, (PPRIVILEGE_SET)&Set, &Result);
    ok_ntstatus(Status, STATUS_SUCCESS);
    NtClose(Copy);
    NtClose(Token);
}

static ULONG
FillAll(ENTRY *All, ULONG64 Enabled)
{
    ULONG i;

    for (i = 0; i <= 36; i++)
    {
        All[i].Low = i;
        All[i].High = 0;
        All[i].Attributes = (Enabled >> i & 1) ? ON : 0;
    }
    return 37;
}

static VOID
TestIntegrity(VOID)
{
#define BIT(n) (1ULL << (n))
    static const ULONG64 High = BIT(2) | BIT(7) | BIT(9) | BIT(10) | BIT(17) | BIT(18) | BIT(20) | BIT(29) | BIT(32) | BIT(36);
    static const ULONG64 Low = BIT(23) | BIT(25) | BIT(33);
    const struct { ULONG Level; ULONG64 Enabled; } Levels[] =
    {
        {SECURITY_MANDATORY_UNTRUSTED_RID, Low}, {SECURITY_MANDATORY_LOW_RID, Low}, {SECURITY_MANDATORY_MEDIUM_RID - 1, Low},
        {SECURITY_MANDATORY_MEDIUM_RID, ~High}, {SECURITY_MANDATORY_MEDIUM_RID + 0x100, ~High}, {SECURITY_MANDATORY_HIGH_RID - 1, ~High},
        {NO_LABEL, ~High}, {SECURITY_MANDATORY_HIGH_RID, ~0ULL}, {SECURITY_MANDATORY_SYSTEM_RID, ~0ULL},
    };
    SID_IDENTIFIER_AUTHORITY Authority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
    SID_IDENTIFIER_AUTHORITY PackageAuthority = {SECURITY_APP_PACKAGE_AUTHORITY};
    UCHAR Package[SECURITY_MAX_SID_SIZE];
    HANDLE LowBox;
    UCHAR Sid[SECURITY_MAX_SID_SIZE];
    TOKEN_MANDATORY_LABEL Label = {{Sid, SE_GROUP_INTEGRITY}};
    ENTRY Kept[] = {{23, 0, ON}, {33, 0, ON}};
    ENTRY All[37];
    HANDLE Token;
    LUID Id, Next;
    NTSTATUS Status;
    ULONG i, j;

    RtlInitializeSid(Sid, &Authority, 1);

    for (i = 0; i < RTL_NUMBER_OF(Levels); i++)
    {
        trace("level 0x%lx\n", Levels[i].Level);
        Level = Levels[i].Level;
        Status = CreateFrom(All, FillAll(All, ~0ULL), &Token);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            continue;
        Id = CheckToken(__LINE__, Token, All, FillAll(All, Levels[i].Enabled));

        ASK({20, 0, EN}, {23, 0, EN}, {17, 0, EN});
        if (Levels[i].Enabled & BIT(20))
            NO_CHANGE(Token, STATUS_SUCCESS);
        else
            CHANGES(Token, STATUS_NOT_ALL_ASSIGNED, {20, 0, 0}, {17, 0, 0});
        Next = CheckToken(__LINE__, Token, All, FillAll(All, Levels[i].Enabled));
        ok(SAME_ID(Id, Next) == !!(Levels[i].Enabled & BIT(20)), "modified ID\n");
        NtClose(Token);
    }

    Level = SECURITY_MANDATORY_SYSTEM_RID;
    Status = CreateFrom(All, FillAll(All, ~0ULL), &Token);
    ok_ntstatus(Status, STATUS_SUCCESS);
    for (j = RTL_NUMBER_OF(Levels); j-- > 0;)
    {
        if (Levels[j].Level == NO_LABEL)
            continue;
        *RtlSubAuthoritySid(Sid, 0) = Levels[j].Level;
        Status = NtSetInformationToken(Token, TokenIntegrityLevel, &Label, sizeof(Label));
        ok(Status == STATUS_SUCCESS, "level 0x%lx returned 0x%lx\n", Levels[j].Level, Status);
        CheckToken(__LINE__, Token, All, FillAll(All, Levels[j].Enabled));
    }
    NtClose(Token);

    Status = CreateFrom(All, FillAll(All, ~0ULL), &Token);
    ok_ntstatus(Status, STATUS_SUCCESS);
    RtlInitializeSid(Package, &PackageAuthority, SECURITY_APP_PACKAGE_RID_COUNT);
    for (i = 0; i < SECURITY_APP_PACKAGE_RID_COUNT; i++)
        *RtlSubAuthoritySid(Package, i) = i == 0 ? SECURITY_APP_PACKAGE_BASE_RID : i;
    Status = NtCreateLowBoxToken(&LowBox, Token, TOKEN_ALL_ACCESS, NULL, Package, 0, NULL, 0, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        CheckToken(__LINE__, LowBox, Kept, RTL_NUMBER_OF(Kept));
        NtClose(LowBox);
    }
    NtClose(Token);
}

START_TEST(TokenPrivileges)
{
    if (!BorrowCreateToken())
    {
        skip("No token with SeCreateTokenPrivilege\n");
        return;
    }

    TestCreate();
    TestAdjust();
    TestCopies();
    TestIntegrity();
    SetThreadToken(NULL, NULL);
}
