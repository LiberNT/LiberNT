/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A drive letter of the SMB engine is a DOS device of one logon session
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "base/services/smbc/letters.c"
#include <hostcheck.h>

#define TARGET L"\\Device\\LanmanRedirector\;Z:000000020001abcd\\nas\\data"

static const LUID Alice = { 0x1abcd, 2 }, Local = SYSTEM_LUID;
static struct { WCHAR Path[80], Target[200]; } Links[8];
static ULONG Handles, FoundCount;
static BOOL LongLink;
static WCHAR FoundText[4][256], SecurityText[256];
static SECURITY_LOGON_SESSION_DATA Session;
static ULONG SessionReads;

VOID NTAPI RtlInitUnicodeString(PUNICODE_STRING Out, PCWSTR Text)
{
    Out->Buffer = (PWSTR)Text;
    Out->Length = (USHORT)(wcslen(Text) * sizeof(WCHAR));
    Out->MaximumLength = Out->Length + sizeof(WCHAR);
}

static int Find(PCWSTR Path)
{
    int i;

    for (i = 0; i < ARRAYSIZE(Links); i++)
        if (_wcsicmp(Links[i].Path, Path) == 0)
            return i;
    return -1;
}

NTSTATUS NTAPI NtOpenSymbolicLinkObject(PHANDLE Link, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    int Index = Find(Attributes->ObjectName->Buffer);

    HOST_CHECK(Access & SYMBOLIC_LINK_QUERY);
    if (Index < 0)
        return wcsstr(Attributes->ObjectName->Buffer, L"77777777") ? STATUS_OBJECT_PATH_NOT_FOUND : STATUS_OBJECT_NAME_NOT_FOUND;
    if (wcscmp(Links[Index].Target, L"locked") == 0)
        return STATUS_ACCESS_DENIED;
    *Link = (HANDLE)(ULONG_PTR)(Index + 1);
    Handles++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtCreateSymbolicLinkObject(PHANDLE Link, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PUNICODE_STRING Target)
{
    int Index = Find(L"");

    HOST_CHECK((Attributes->Attributes & OBJ_PERMANENT) && !(Attributes->Attributes & OBJ_OPENIF));
    HOST_CHECK(Attributes->SecurityDescriptor == (PVOID)&Handles);
    if (Find(Attributes->ObjectName->Buffer) >= 0)
        return STATUS_OBJECT_NAME_COLLISION;
    if (wcsstr(Attributes->ObjectName->Buffer, L"77777777"))
        return STATUS_OBJECT_PATH_NOT_FOUND;
    wcscpy(Links[Index].Path, Attributes->ObjectName->Buffer);
    wcscpy(Links[Index].Target, Target->Buffer);
    *Link = (HANDLE)(ULONG_PTR)(Index + 1);
    Handles++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQuerySymbolicLinkObject(HANDLE Link, PUNICODE_STRING Target, PULONG Length)
{
    PCWSTR Text = Links[(ULONG_PTR)Link - 1].Target;

    if (LongLink)
        return STATUS_BUFFER_TOO_SMALL;
    HOST_CHECK(Target->MaximumLength > wcslen(Text) * sizeof(WCHAR));
    memset(Target->Buffer, 0xCC, Target->MaximumLength);
    Target->Length = (USHORT)(wcslen(Text) * sizeof(WCHAR));
    memcpy(Target->Buffer, Text, Target->Length);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtMakeTemporaryObject(HANDLE Link) { Links[(ULONG_PTR)Link - 1].Path[0] = 0; return STATUS_SUCCESS; }
NTSTATUS NTAPI NtClose(HANDLE Handle) { Handles--; return STATUS_SUCCESS; }

NTSTATUS NTAPI NtOpenDirectoryObject(PHANDLE Directory, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    HOST_CHECK(wcscmp(Attributes->ObjectName->Buffer, L"\\Sessions\\0\\DosDevices") == 0);
    *Directory = (HANDLE)100;
    Handles++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQueryDirectoryObject(HANDLE Directory, PVOID Buffer, ULONG Size, BOOLEAN Single, BOOLEAN Restart,
                                      PULONG Context, PULONG Length)
{
    static const PCWSTR Names[] = { L"00000002-0001abcd", L"0000000z-0001abcd", L"short", L"00000000-fffffff0" };
    POBJECT_DIRECTORY_INFORMATION Entry = Buffer;

    HOST_CHECK(Single && Restart == (*Context == 0));
    if (*Context == ARRAYSIZE(Names))
        return STATUS_NO_MORE_ENTRIES;
    RtlInitUnicodeString(&Entry->Name, Names[(*Context)++]);
    return STATUS_SUCCESS;
}

BOOL WINAPI ConvertStringSecurityDescriptorToSecurityDescriptorW(LPCWSTR Text, DWORD Revision, PSECURITY_DESCRIPTOR *Security,
                                                                 PULONG Size)
{
    HOST_CHECK(wcslen(Text) < ARRAYSIZE(SecurityText));
    wcscpy(SecurityText, Text);
    *Security = (PSECURITY_DESCRIPTOR)&Handles;
    return TRUE;
}

NTSTATUS NTAPI LsaGetLogonSessionData(PLUID LogonId, PSECURITY_LOGON_SESSION_DATA *Data)
{
    if (LogonId->HighPart == 5)
        return STATUS_NO_SUCH_LOGON_SESSION;
    Session.Sid = LogonId->HighPart == 6 ? NULL : (PSID)&Session;
    *Data = &Session;
    SessionReads++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI LsaFreeReturnBuffer(PVOID Buffer) { HOST_CHECK(Buffer == &Session); SessionReads--; return STATUS_SUCCESS; }

BOOL WINAPI ConvertSidToStringSidW(PSID Sid, LPWSTR *Text)
{
    static WCHAR User[] = L"S-1-5-21-1-2-3-1000";

    HOST_CHECK(Sid == (PSID)&Session);
    *Text = User;
    return TRUE;
}

HLOCAL WINAPI LocalFree(HLOCAL Memory) { HOST_CHECK(Memory != NULL); return NULL; }
DWORD WINAPI GetLastError(VOID) { return ERROR_NOT_ENOUGH_MEMORY; }
ULONG NTAPI RtlNtStatusToDosError(NTSTATUS Status)
{
    return Status == STATUS_OBJECT_NAME_NOT_FOUND ? ERROR_FILE_NOT_FOUND : ERROR_PATH_NOT_FOUND;
}

static VOID Put(int Index, PCWSTR Path, PCWSTR Target)
{
    wcscpy(Links[Index].Path, Path);
    wcscpy(Links[Index].Target, Target);
}

static VOID Remember(const LUID *LogonId, PCWSTR Letter, PCWSTR Target)
{
    HOST_CHECK(FoundCount < ARRAYSIZE(FoundText));
    _snwprintf(FoundText[FoundCount++], 256, L"%x.%x %s %s", LogonId->HighPart, LogonId->LowPart, Letter, Target);
}

int main(void)
{
    static const LUID Gone = { 0x77777777, 0 }, Other = { 0xfffffff0, 0 }, Ended = { 1, 5 }, Nobody = { 1, 6 };

    /* the letter goes to the logon it is for, and to nobody else */
    HOST_CHECK(SmbcLetterDefine(&Alice, L"Z:", TARGET) == NO_ERROR);
    HOST_CHECK(Find(L"\\Sessions\\0\\DosDevices\\00000002-0001abcd\\Z:") == 0 && wcscmp(Links[0].Target, TARGET) == 0);
    HOST_CHECK(SmbcLetterIsUsed(&Alice, L"Z:") && !SmbcLetterIsUsed(&Other, L"Z:") && !SmbcLetterIsUsed(&Local, L"Z:"));
    /* measured on Windows 11: the system, the administrators and the user of the logon may do everything with it */
    HOST_CHECK(wcscmp(SecurityText, L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;S-1-5-21-1-2-3-1000)") == 0);
    HOST_CHECK(SmbcLetterDefine(&Alice, L"Z:", TARGET) == ERROR_ALREADY_ASSIGNED);
    HOST_CHECK(SmbcLetterDefine(&Ended, L"Z:", TARGET) == ERROR_NO_SUCH_LOGON_SESSION);
    HOST_CHECK(SmbcLetterDefine(&Nobody, L"Z:", TARGET) == ERROR_NO_SUCH_LOGON_SESSION);
    HOST_CHECK(SmbcLetterDefine(&Other, L"Z:", TARGET) == NO_ERROR);
    HOST_CHECK(SmbcLetterDefine(&Gone, L"Z:", TARGET) == ERROR_PATH_NOT_FOUND);

    /* a service has the letters of the machine, which are taken for everybody */
    HOST_CHECK(SmbcLetterDefine(&Local, L"Y:", TARGET) == NO_ERROR && Find(L"\\GLOBAL??\\Y:") >= 0);
    HOST_CHECK(wcscmp(SecurityText, L"D:(A;;GA;;;SY)(A;;0x20001;;;WD)") == 0);
    HOST_CHECK(SmbcLetterIsUsed(&Alice, L"Y:") && SmbcLetterIsUsed(&Local, L"Y:"));

    /* a letter that leads elsewhere by now is not the engine's to remove */
    HOST_CHECK(SmbcLetterRemove(&Alice, L"Z:", L"\\??\\C:\\folder") == ERROR_FILE_NOT_FOUND);
    HOST_CHECK(SmbcLetterRemove(&Alice, L"X:", TARGET) == ERROR_FILE_NOT_FOUND);
    HOST_CHECK(SmbcLetterIsUsed(&Alice, L"Z:"));

    /* all of them, each with its logon; names that are no logon are passed over */
    Put(5, L"\\Sessions\\0\\DosDevices\\00000002-0001abcd\\S:", L"locked");
    SmbcLettersEnumerate(Remember);
    HOST_CHECK(FoundCount == 3);
    HOST_CHECK(wcscmp(FoundText[0], L"0.3e7 Y: " TARGET) == 0);
    HOST_CHECK(wcscmp(FoundText[1], L"2.1abcd Z: " TARGET) == 0);
    HOST_CHECK(wcscmp(FoundText[2], L"0.fffffff0 Z: " TARGET) == 0);
    /* one that cannot be opened is taken all the same */
    HOST_CHECK(SmbcLetterIsUsed(&Alice, L"S:"));
    LongLink = TRUE;
    FoundCount = 0;
    SmbcLettersEnumerate(Remember);
    HOST_CHECK(FoundCount == 0);
    LongLink = FALSE;

    HOST_CHECK(SmbcLetterRemove(&Alice, L"Z:", TARGET) == NO_ERROR && !SmbcLetterIsUsed(&Alice, L"Z:"));
    HOST_CHECK(SmbcLetterIsUsed(&Other, L"Z:"));
    HOST_CHECK(Handles == 0 && SessionReads == 0);
    return HOST_CHECK_DONE();
}
