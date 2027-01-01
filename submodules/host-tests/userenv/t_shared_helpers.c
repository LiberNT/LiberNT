/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A path gets one trailing backslash and the shared objects get their three access rights
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_LEAN_AND_MEAN
#include "dll/win32/userenv/misc.c"
#include <sddl.h>
#include <hostcheck.h>

int fork(void);
int waitpid(int, int *, int);
void _exit(int);

typedef struct _GRANT
{
    char Name[3];
    ACCESS_MASK Mask;
    BYTE Authority;
    DWORD Count, First, Second;
} GRANT;

HINSTANCE hInstance;

static const GRANT Grants[] =
{
    { "SY", GENERIC_ALL, 5, 1, SECURITY_LOCAL_SYSTEM_RID, 0 },
    { "BA", GENERIC_ALL, 5, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS },
    { "WD", GENERIC_EXECUTE, 1, 1, SECURITY_WORLD_RID, 0 },
};

static UINT Calls, FailedCall;
static INT Blocks;

ULONG __cdecl DbgPrint(PCSTR Format, ...)
{
    (void)Format;
    return 0;
}

VOID WINAPI SetLastError(DWORD Error)
{
    (void)Error;
}

INT WINAPI lstrlenW(LPCWSTR Text)
{
    INT Length = 0;

    while (Text[Length] != 0)
        Length++;
    return Length;
}

static PVOID Allocate(SIZE_T Size)
{
    PVOID Block;

    if (++Calls == FailedCall)
        return NULL;
    Block = malloc(Size);
    memset(Block, 0xCC, Size);
    Blocks++;
    return Block;
}

HLOCAL WINAPI LocalAlloc(UINT Flags, SIZE_T Size)
{
    (void)Flags;
    return Allocate(Size);
}

HLOCAL WINAPI LocalFree(HLOCAL Block)
{
    if (Block != NULL)
        Blocks--;
    free(Block);
    return NULL;
}

PVOID WINAPI FreeSid(PSID Sid)
{
    LocalFree(Sid);
    return NULL;
}

DWORD WINAPI GetLengthSid(PSID Sid)
{
    return FIELD_OFFSET(SID, SubAuthority) + ((SID *)Sid)->SubAuthorityCount * sizeof(DWORD);
}

BOOL WINAPI AllocateAndInitializeSid(PSID_IDENTIFIER_AUTHORITY Authority, BYTE Count, DWORD First, DWORD Second,
                                     DWORD Third, DWORD Fourth, DWORD Fifth, DWORD Sixth, DWORD Seventh, DWORD Eighth,
                                     PSID *Result)
{
    SID *Sid = Allocate(FIELD_OFFSET(SID, SubAuthority) + 8 * sizeof(DWORD));

    (void)Third, (void)Fourth, (void)Fifth, (void)Sixth, (void)Seventh, (void)Eighth;
    if (Sid == NULL)
        return FALSE;
    Sid->Revision = SID_REVISION;
    Sid->SubAuthorityCount = Count;
    Sid->IdentifierAuthority = *Authority;
    Sid->SubAuthority[0] = First;
    Sid->SubAuthority[1] = Second;
    *Result = Sid;
    return TRUE;
}

BOOL WINAPI InitializeSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor, DWORD Revision)
{
    memset(Descriptor, 0, sizeof(SECURITY_DESCRIPTOR));
    ((SECURITY_DESCRIPTOR *)Descriptor)->Revision = (BYTE)Revision;
    return TRUE;
}

BOOL WINAPI InitializeAcl(PACL Acl, DWORD Size, DWORD Revision)
{
    memset(Acl, 0, sizeof(*Acl));
    Acl->AclRevision = (BYTE)Revision;
    Acl->AclSize = (WORD)Size;
    return TRUE;
}

static ACCESS_ALLOWED_ACE *GetAllowedAce(PACL Acl, UINT Index)
{
    BYTE *Place = (BYTE *)(Acl + 1);

    while (Index-- != 0)
        Place += ((ACE_HEADER *)Place)->AceSize;
    return (ACCESS_ALLOWED_ACE *)Place;
}

BOOL WINAPI AddAccessAllowedAce(PACL Acl, DWORD Revision, DWORD Mask, PSID Sid)
{
    ACCESS_ALLOWED_ACE *Ace = GetAllowedAce(Acl, Acl->AceCount);
    DWORD Size = FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + GetLengthSid(Sid);

    (void)Revision;
    if ((BYTE *)Ace + Size > (BYTE *)Acl + Acl->AclSize)
        return FALSE;
    Ace->Header.AceType = ACCESS_ALLOWED_ACE_TYPE;
    Ace->Header.AceFlags = 0;
    Ace->Header.AceSize = (WORD)Size;
    Ace->Mask = Mask;
    memcpy(&Ace->SidStart, Sid, GetLengthSid(Sid));
    Acl->AceCount++;
    return TRUE;
}

BOOL WINAPI SetSecurityDescriptorDacl(PSECURITY_DESCRIPTOR Descriptor, BOOL Present, PACL Dacl, BOOL Defaulted)
{
    SECURITY_DESCRIPTOR *Absolute = Descriptor;

    Absolute->Control = (Present ? SE_DACL_PRESENT : 0) | (Defaulted ? SE_DACL_DEFAULTED : 0);
    Absolute->Dacl = Dacl;
    return TRUE;
}

/* Reads "D:" and then "(A;;<right>;;;<account>)" entries, with the names that the grants above use */
BOOL WINAPI ConvertStringSecurityDescriptorToSecurityDescriptorW(LPCWSTR Text, DWORD Revision,
                                                                 PSECURITY_DESCRIPTOR *Result, PULONG Size)
{
    SECURITY_DESCRIPTOR_RELATIVE *Descriptor;
    BYTE SidSpace[FIELD_OFFSET(SID, SubAuthority) + 2 * sizeof(DWORD)];
    SID *Sid = (SID *)SidSpace;
    char Entry[12];
    UINT Index, Grant;
    PACL Acl;

    HOST_CHECK(Revision == SDDL_REVISION_1 && Size == NULL && Text[0] == 'D' && Text[1] == ':');
    Descriptor = Allocate(256);
    if (Descriptor == NULL)
        return FALSE;
    memset(Descriptor, 0, sizeof(*Descriptor));
    Descriptor->Revision = SECURITY_DESCRIPTOR_REVISION;
    Descriptor->Control = SE_DACL_PRESENT | SE_SELF_RELATIVE;
    Descriptor->Dacl = sizeof(*Descriptor);
    Acl = (PACL)(Descriptor + 1);
    InitializeAcl(Acl, 256 - sizeof(*Descriptor), ACL_REVISION);

    for (Text += 2; *Text != 0; Text += 12)
    {
        for (Index = 0; Index < 12 && Text[Index] != 0; Index++)
            Entry[Index] = (char)Text[Index];
        HOST_CHECK(Index == 12 && !memcmp(Entry, "(A;;G", 5) && !memcmp(Entry + 6, ";;;", 3) && Entry[11] == ')');
        if (Index != 12)
            break;
        for (Grant = 0; Grant < _countof(Grants) - 1 && memcmp(Entry + 9, Grants[Grant].Name, 2); Grant++)
            ;
        memset(SidSpace, 0, sizeof(SidSpace));
        Sid->Revision = SID_REVISION;
        Sid->SubAuthorityCount = (BYTE)Grants[Grant].Count;
        Sid->IdentifierAuthority.Value[5] = Grants[Grant].Authority;
        Sid->SubAuthority[0] = Grants[Grant].First;
        if (Grants[Grant].Count > 1)
            Sid->SubAuthority[1] = Grants[Grant].Second;
        AddAccessAllowedAce(Acl, ACL_REVISION, Entry[5] == 'A' ? GENERIC_ALL : GENERIC_EXECUTE, Sid);
    }
    *Result = Descriptor;
    return TRUE;
}

static PACL GetDacl(PSECURITY_DESCRIPTOR Descriptor)
{
    SECURITY_DESCRIPTOR_RELATIVE *Relative = Descriptor;

    if (!(Relative->Control & SE_DACL_PRESENT) || (Relative->Control & SE_DACL_DEFAULTED))
        return NULL;
    return Relative->Control & SE_SELF_RELATIVE ? (PACL)((BYTE *)Descriptor + Relative->Dacl)
                                                : ((SECURITY_DESCRIPTOR *)Descriptor)->Dacl;
}

static void CheckDescriptor(void)
{
    PSECURITY_DESCRIPTOR Descriptor = CreateDefaultSecurityDescriptor();
    UINT Index, Needed;
    PACL Dacl;

    HOST_CHECK(Descriptor != NULL);
    if (Descriptor == NULL)
        return;
    Needed = Calls;
    Dacl = GetDacl(Descriptor);
    HOST_CHECK(Dacl != NULL && Dacl->AceCount == _countof(Grants));
    for (Index = 0; Dacl != NULL && Index < _countof(Grants) && Index < Dacl->AceCount; Index++)
    {
        ACCESS_ALLOWED_ACE *Ace = GetAllowedAce(Dacl, Index);
        SID *Sid = (SID *)&Ace->SidStart;
        const GRANT *Grant = &Grants[Index];

        HOST_CHECK_MSG(Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && Ace->Header.AceFlags == 0 &&
                       Ace->Mask == Grant->Mask, "%s: mask %#x", Grant->Name, (UINT)Ace->Mask);
        HOST_CHECK_MSG(Sid->SubAuthorityCount == Grant->Count &&
                       Sid->IdentifierAuthority.Value[5] == Grant->Authority && Sid->SubAuthority[0] == Grant->First &&
                       (Grant->Count == 1 || Sid->SubAuthority[1] == Grant->Second), "%s: account", Grant->Name);
    }
    LocalFree(Descriptor);
    HOST_CHECK_MSG(Blocks == 0, "%d blocks left", Blocks);

    for (FailedCall = 1; FailedCall <= Needed; FailedCall++)
    {
        Calls = 0;
        Descriptor = CreateDefaultSecurityDescriptor();
        HOST_CHECK_MSG(Descriptor == NULL && Blocks == 0, "allocation %u fails: %d blocks left", FailedCall, Blocks);
    }
}

static void CheckBackslash(const char *Path, const char *Wanted)
{
    WCHAR Space[32];
    PWSTR End;
    UINT Index;

    for (Index = 0; Path[Index] != 0; Index++)
        Space[Index] = (WCHAR)Path[Index];
    Space[Index] = 0;
    End = AppendBackslash(Space);
    for (Index = 0; Wanted[Index] != 0 && Space[Index] == (WCHAR)Wanted[Index]; Index++)
        ;
    HOST_CHECK_MSG(Wanted[Index] == 0 && Space[Index] == 0, "\"%s\": differs at %u", Path, Index);
    HOST_CHECK_MSG(End == Space + strlen(Wanted), "\"%s\": end at %d", Path, (int)(End - Space));
}

int main(void)
{
    static const SID_IDENTIFIER_AUTHORITY NtAuthority = { SECURITY_NT_AUTHORITY };
    int Status = 0, Child;

    fflush(NULL);
    Child = fork();
    if (Child == 0)
    {
        CheckBackslash("", "");
        fflush(NULL);
        _exit(HostCheckFailures != 0);
    }
    waitpid(Child, &Status, 0);
    HOST_CHECK_MSG(Status == 0, "empty path: status %#x", Status);
    CheckBackslash("C:\\Users", "C:\\Users\\");
    CheckBackslash("C:\\Users\\", "C:\\Users\\");
    CheckBackslash("C:", "C:\\");
    CheckBackslash("\\", "\\");
    CheckDescriptor();
    HOST_CHECK(!memcmp(&LocalSystemAuthority, &NtAuthority, sizeof(NtAuthority)));
    return HOST_CHECK_DONE();
}
