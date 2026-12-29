/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the token queries that return one SID with SIDs of every length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <ndk/sefuncs.h>

typedef union _TEST_SID
{
    SID Sid;
    UCHAR Room[SECURITY_MAX_SID_SIZE];
} TEST_SID;

static TEST_SID User, Group;

static VOID
MakeSid(TEST_SID *Sid, UCHAR Count, ULONG Last)
{
    SID_IDENTIFIER_AUTHORITY Authority = {SECURITY_NT_AUTHORITY};
    UCHAR i;

    RtlInitializeSid(&Sid->Sid, &Authority, Count);
    for (i = 0; i < Count; i++)
        *RtlSubAuthoritySid(&Sid->Sid, i) = i == Count - 1 ? Last : 7200 + i;
}

static VOID
CheckAnswer(HANDLE Token, TOKEN_INFORMATION_CLASS Class, ULONG Header, PSID Expected)
{
    ULONG64 Buffer[32];
    ULONG Size = 0, Needed = Header + RtlLengthSid(Expected);
    PSID Sid;
    NTSTATUS Status;

    Status = NtQueryInformationToken(Token, Class, NULL, 0, &Size);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "class %d without a buffer returned 0x%lx\n", Class, Status);
    ok(Size == Needed, "class %d needs %lu, expected %lu\n", Class, Size, Needed);
    RtlFillMemory(Buffer, sizeof(Buffer), 0xcc);
    Status = NtQueryInformationToken(Token, Class, Buffer, Needed, &Size);
    ok(Status == STATUS_SUCCESS, "class %d returned 0x%lx\n", Class, Status);
    ok(Size == Needed, "class %d returned %lu bytes, expected %lu\n", Class, Size, Needed);
    if (!NT_SUCCESS(Status))
        return;
    Sid = *(PSID *)Buffer;
    ok(Sid == (PUCHAR)Buffer + Header, "class %d: the SID is at %p\n", Class, Sid);
    if (Sid == (PUCHAR)Buffer + Header)
        ok(RtlEqualSid(Sid, Expected), "class %d: wrong SID\n", Class);
}

START_TEST(TokenLongSids)
{
    LUID Session = SYSTEM_LUID;
    LARGE_INTEGER Never = {{0xffffffff, 0x7fffffff}};
    OBJECT_ATTRIBUTES ObjectAttributes;
    TOKEN_SOURCE Source = {"apitest", {1, 0}};
    TOKEN_USER Holding = {{&User, 0}};
    TOKEN_GROUPS Groups = {1, {{&Group, SE_GROUP_ENABLED}}};
    TOKEN_OWNER Owner = {&User};
    TOKEN_PRIMARY_GROUP Primary = {&Group};
    TOKEN_DEFAULT_DACL Dacl = {NULL};
    TOKEN_PRIVILEGES None = {0};
    HANDLE Token;
    NTSTATUS Status;
    UCHAR Count;

    if (!BorrowCreateToken())
    {
        skip("No token with SeCreateTokenPrivilege\n");
        return;
    }

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    for (Count = 1; Count <= SID_MAX_SUB_AUTHORITIES; Count++)
    {
        winetest_push_context("%u subauthorities", Count);
        MakeSid(&User, Count, 7301);
        MakeSid(&Group, Count, 7302);
        Status = NtCreateToken(&Token, TOKEN_ALL_ACCESS, &ObjectAttributes, TokenPrimary, &Session, &Never, &Holding,
                               &Groups, &None, &Owner, &Primary, &Dacl, &Source);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            CheckAnswer(Token, TokenUser, sizeof(TOKEN_USER), &User);
            CheckAnswer(Token, TokenOwner, sizeof(TOKEN_OWNER), &User);
            CheckAnswer(Token, TokenPrimaryGroup, sizeof(TOKEN_PRIMARY_GROUP), &Group);
            NtClose(Token);
        }
        winetest_pop_context();
    }
    SetThreadToken(NULL, NULL);
}
