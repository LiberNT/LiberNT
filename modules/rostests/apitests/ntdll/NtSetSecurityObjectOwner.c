/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The owners a caller without privileges may give an object it creates or changes
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

static UCHAR SystemSid[12] = { 1, 1, 0, 0, 0, 0, 0, 5, 18, 0, 0, 0 };
static UCHAR WorldSid[12] = { 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0 };

static
NTSTATUS
CreateEventOwnedBy(
    _In_ PSID Owner,
    _Out_ PHANDLE Event)
{
    SECURITY_DESCRIPTOR Descriptor;
    OBJECT_ATTRIBUTES Attributes;

    InitializeSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    SetSecurityDescriptorOwner(&Descriptor, Owner, FALSE);
    SetSecurityDescriptorDacl(&Descriptor, TRUE, NULL, FALSE);
    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, &Descriptor);
    *Event = NULL;
    return NtCreateEvent(Event, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
}

static
NTSTATUS
SetOwner(
    _In_ HANDLE Handle,
    _In_ PSID Owner)
{
    SECURITY_DESCRIPTOR Descriptor;

    InitializeSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    SetSecurityDescriptorOwner(&Descriptor, Owner, FALSE);
    return NtSetSecurityObject(Handle, OWNER_SECURITY_INFORMATION, &Descriptor);
}

static
BOOL
CopyOwner(
    _In_ HANDLE Handle,
    _Out_writes_bytes_(Size) PSID Copy,
    _In_ ULONG Size)
{
    UCHAR Buffer[512];
    PSECURITY_DESCRIPTOR Descriptor = (PSECURITY_DESCRIPTOR)Buffer;
    ULONG Length;
    PSID Owner;
    BOOL Defaulted;

    if (!NT_SUCCESS(NtQuerySecurityObject(Handle, OWNER_SECURITY_INFORMATION, Descriptor, sizeof(Buffer), &Length)) ||
        !GetSecurityDescriptorOwner(Descriptor, &Owner, &Defaulted) || !Owner)
    {
        return FALSE;
    }
    return CopySid(Size, Copy, Owner);
}

static
BOOL
OwnerIs(
    _In_ HANDLE Handle,
    _In_ PSID Expected)
{
    UCHAR Buffer[512];
    PSECURITY_DESCRIPTOR Descriptor = (PSECURITY_DESCRIPTOR)Buffer;
    ULONG Length;
    PSID Owner;
    BOOL Defaulted;
    NTSTATUS Status;

    Status = NtQuerySecurityObject(Handle, OWNER_SECURITY_INFORMATION, Descriptor, sizeof(Buffer), &Length);
    if (!NT_SUCCESS(Status) || !GetSecurityDescriptorOwner(Descriptor, &Owner, &Defaulted) || !Owner)
        return FALSE;
    return EqualSid(Owner, Expected);
}

static
VOID
TestOwners(
    _In_ PSID User)
{
    WCHAR Path[MAX_PATH];
    UCHAR Original[SECURITY_MAX_SID_SIZE];
    HANDLE Event, File;
    NTSTATUS Status;

    Status = CreateEventOwnedBy(User, &Event);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok(OwnerIs(Event, User), "the event is not owned by the caller\n");
        CloseHandle(Event);
    }

    Status = CreateEventOwnedBy((PSID)SystemSid, &Event);
    ok_hex(Status, STATUS_INVALID_OWNER);
    if (NT_SUCCESS(Status))
        CloseHandle(Event);

    Status = CreateEventOwnedBy((PSID)WorldSid, &Event);
    ok_hex(Status, STATUS_INVALID_OWNER);
    if (NT_SUCCESS(Status))
        CloseHandle(Event);

    Status = CreateEventOwnedBy(User, &Event);
    if (!NT_SUCCESS(Status))
    {
        skip("No event of the caller\n");
        return;
    }
    ok_hex(SetOwner(Event, (PSID)SystemSid), STATUS_INVALID_OWNER);
    ok(OwnerIs(Event, User), "the event changed owner to SYSTEM\n");
    ok_hex(SetOwner(Event, (PSID)WorldSid), STATUS_INVALID_OWNER);
    ok(OwnerIs(Event, User), "the event changed owner to Everyone\n");
    ok_hex(SetOwner(Event, User), STATUS_SUCCESS);
    CloseHandle(Event);

    GetTempPathW(ARRAYSIZE(Path), Path);
    wcscat(Path, L"NtSetSecurityObjectOwner.tmp");
    File = CreateFileW(Path, READ_CONTROL | WRITE_OWNER | DELETE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(CopyOwner(File, (PSID)Original, sizeof(Original)), "no owner of the file\n");
    ok_hex(SetOwner(File, (PSID)SystemSid), STATUS_INVALID_OWNER);
    ok(OwnerIs(File, (PSID)Original), "the file changed owner to SYSTEM\n");
    ok_hex(SetOwner(File, (PSID)WorldSid), STATUS_INVALID_OWNER);
    ok(OwnerIs(File, (PSID)Original), "the file changed owner to Everyone\n");
    ok_hex(SetOwner(File, User), STATUS_SUCCESS);
    CloseHandle(File);
}

START_TEST(NtSetSecurityObjectOwner)
{
    UCHAR Buffer[256];
    PTOKEN_USER Caller = (PTOKEN_USER)Buffer;
    HANDLE Process, Token;
    ULONG Length;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &Process))
    {
        skip("OpenProcessToken failed with %lu\n", GetLastError());
        return;
    }
    if (!GetTokenInformation(Process, TokenUser, Caller, sizeof(Buffer), &Length) ||
        !DuplicateTokenEx(Process, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenImpersonation, &Token))
    {
        skip("No impersonation token (error %lu)\n", GetLastError());
        CloseHandle(Process);
        return;
    }

    ok(AdjustTokenPrivileges(Token, TRUE, NULL, 0, NULL, NULL), "AdjustTokenPrivileges failed with %lu\n", GetLastError());
    ok(SetThreadToken(NULL, Token), "SetThreadToken failed with %lu\n", GetLastError());
    TestOwners(Caller->User.Sid);
    RevertToSelf();

    CloseHandle(Token);
    CloseHandle(Process);
}
