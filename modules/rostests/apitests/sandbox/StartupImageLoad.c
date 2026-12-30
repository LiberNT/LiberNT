/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A browser-style target started with its lockdown and initial tokens loads the DLLs of its own directory
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ndk/iofuncs.h>

#define SBX_IMAGE_CHILD L"sandbox_imagechild.exe"
#define SBX_IMAGE_DLL   L"sandbox_imagedll.dll"
#define SBX_IMAGE_EXPLICIT_DLL L"sandbox_imagedll_explicit.dll"
#define SBX_IMAGE_WAIT_MS 10000
#define SBX_IMAGE_PACKAGE L"sbx_image_lpac"
#define SBX_IMAGE_CAPABILITY L"sbxImageInstallFiles"

typedef BOOL (WINAPI *PFN_DeriveCapabilitySidsFromName)(LPCWSTR, PSID **, DWORD *, PSID **, DWORD *);

typedef enum _SBX_TOKEN_LEVEL
{
    SbxRestrictedSameAccess,
    SbxRestrictedNonAdmin,
    SbxLimited,
    SbxRestricted,
    SbxLockdown
} SBX_TOKEN_LEVEL;

typedef struct _SBX_IMAGE_SHAPE
{
    PCSTR Name;
    SBX_TOKEN_LEVEL Lockdown;
    BOOL AlternateDesktop;
    BOOL FontDisable;
} SBX_IMAGE_SHAPE;

static const SBX_IMAGE_SHAPE Shapes[] =
{
    { "content", SbxRestricted, TRUE, FALSE },
    { "gpu", SbxRestrictedNonAdmin, FALSE, FALSE },
    { "gpu2", SbxLimited, FALSE, FALSE },
    { "rdd", SbxLimited, TRUE, TRUE },
    { "utility", SbxLockdown, TRUE, TRUE },
};

typedef struct _SBX_SID_LIST
{
    SID_AND_ATTRIBUTES Entries[64];
    DWORD Count;
} SBX_SID_LIST;

static VOID
SidListAdd(SBX_SID_LIST *List, PSID Sid)
{
    if (!Sid || List->Count >= ARRAYSIZE(List->Entries)) return;
    List->Entries[List->Count].Sid = Sid;
    List->Entries[List->Count].Attributes = 0;
    List->Count++;
}

static PVOID
QueryToken(HANDLE Token, TOKEN_INFORMATION_CLASS Class)
{
    DWORD Length = 0;
    PVOID Buffer;

    GetTokenInformation(Token, Class, NULL, 0, &Length);
    if (!Length) return NULL;
    Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Length);
    if (Buffer && !GetTokenInformation(Token, Class, Buffer, Length, &Length))
    {
        HeapFree(GetProcessHeap(), 0, Buffer);
        Buffer = NULL;
    }
    return Buffer;
}

static BOOL
IsDenyException(PSID Sid, SBX_TOKEN_LEVEL Level)
{
    if (Level == SbxLimited)
        return IsWellKnownSid(Sid, WinBuiltinUsersSid) || IsWellKnownSid(Sid, WinWorldSid) ||
               IsWellKnownSid(Sid, WinInteractiveSid);
    if (Level == SbxRestrictedNonAdmin)
        return IsWellKnownSid(Sid, WinBuiltinUsersSid) || IsWellKnownSid(Sid, WinWorldSid) ||
               IsWellKnownSid(Sid, WinInteractiveSid) || IsWellKnownSid(Sid, WinAuthenticatedUserSid);
    return FALSE;
}

static PSID
LogonSidOf(PTOKEN_GROUPS Groups)
{
    DWORD Index;

    for (Index = 0; Index < Groups->GroupCount; Index++)
    {
        if ((Groups->Groups[Index].Attributes & SE_GROUP_LOGON_ID) == SE_GROUP_LOGON_ID)
            return Groups->Groups[Index].Sid;
    }
    return NULL;
}

static BOOL
SetSandboxDefaultDacl(HANDLE Token, PSID UniqueSid, PSID LogonSid, PSID UserSid)
{
    static SID OwnerRightsSid = {SID_REVISION, 1, {SECURITY_CREATOR_SID_AUTHORITY}, {SECURITY_CREATOR_OWNER_RIGHTS_RID}};
    PTOKEN_DEFAULT_DACL Old;
    TOKEN_DEFAULT_DACL New;
    EXPLICIT_ACCESSW Entries[4];
    DWORD Count = 0;
    PACL Acl = NULL;
    BOOL Success = FALSE;

    Old = QueryToken(Token, TokenDefaultDacl);
    ZeroMemory(Entries, sizeof(Entries));
    if (LogonSid)
    {
        Entries[Count].grfAccessMode = REVOKE_ACCESS;
        Entries[Count].Trustee.TrusteeForm = TRUSTEE_IS_SID;
        Entries[Count].Trustee.ptstrName = (LPWSTR)LogonSid;
        Count++;
    }
    Entries[Count].grfAccessPermissions = GENERIC_ALL;
    Entries[Count].grfAccessMode = GRANT_ACCESS;
    Entries[Count].Trustee.TrusteeForm = TRUSTEE_IS_SID;
    Entries[Count].Trustee.ptstrName = (LPWSTR)UniqueSid;
    Count++;
    Entries[Count].grfAccessPermissions = READ_CONTROL;
    Entries[Count].grfAccessMode = GRANT_ACCESS;
    Entries[Count].Trustee.TrusteeForm = TRUSTEE_IS_SID;
    Entries[Count].Trustee.ptstrName = (LPWSTR)&OwnerRightsSid;
    Count++;
    Entries[Count].grfAccessPermissions = GENERIC_ALL;
    Entries[Count].grfAccessMode = GRANT_ACCESS;
    Entries[Count].Trustee.TrusteeForm = TRUSTEE_IS_SID;
    Entries[Count].Trustee.ptstrName = (LPWSTR)UserSid;
    Count++;

    if (SetEntriesInAclW(Count, Entries, Old ? Old->DefaultDacl : NULL, &Acl) == ERROR_SUCCESS)
    {
        New.DefaultDacl = Acl;
        Success = SetTokenInformation(Token, TokenDefaultDacl, &New, sizeof(New));
        LocalFree(Acl);
    }
    if (Old) HeapFree(GetProcessHeap(), 0, Old);
    return Success;
}

static BOOL
RemoveAllPrivileges(HANDLE Token)
{
    PTOKEN_PRIVILEGES Privileges = QueryToken(Token, TokenPrivileges);
    DWORD Index;
    BOOL Success;

    if (!Privileges) return FALSE;
    for (Index = 0; Index < Privileges->PrivilegeCount; Index++)
        Privileges->Privileges[Index].Attributes = SE_PRIVILEGE_REMOVED;
    Success = AdjustTokenPrivileges(Token, FALSE, Privileges, 0, NULL, NULL) &&
              GetLastError() == ERROR_SUCCESS;
    HeapFree(GetProcessHeap(), 0, Privileges);
    return Success;
}

static HANDLE
CreateSandboxToken(HANDLE Base, SBX_TOKEN_LEVEL Level, PSID UniqueSid, TOKEN_TYPE Type)
{
    SID_IDENTIFIER_AUTHORITY NullAuthority = {SECURITY_NULL_SID_AUTHORITY};
    SID_IDENTIFIER_AUTHORITY NtAuthority = {SECURITY_NT_AUTHORITY};
    PSID NullSid = NULL, UsersSid = NULL, WorldSid = NULL, InteractiveSid = NULL, AuthenticatedSid = NULL, RestrictedSid = NULL;
    SID_IDENTIFIER_AUTHORITY WorldAuthority = {SECURITY_WORLD_SID_AUTHORITY};
    PTOKEN_GROUPS Groups;
    PTOKEN_USER User;
    SBX_SID_LIST Deny, Restrict;
    HANDLE Restricted = NULL, Token = NULL;
    DWORD Index, Flags = 0;
    BOOL Ok = TRUE;

    Groups = QueryToken(Base, TokenGroups);
    User = QueryToken(Base, TokenUser);
    if (!Groups || !User)
    {
        if (Groups) HeapFree(GetProcessHeap(), 0, Groups);
        if (User) HeapFree(GetProcessHeap(), 0, User);
        return NULL;
    }

    AllocateAndInitializeSid(&NullAuthority, 1, SECURITY_NULL_RID, 0, 0, 0, 0, 0, 0, 0, &NullSid);
    AllocateAndInitializeSid(&NtAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_USERS, 0, 0, 0, 0, 0, 0, &UsersSid);
    AllocateAndInitializeSid(&WorldAuthority, 1, SECURITY_WORLD_RID, 0, 0, 0, 0, 0, 0, 0, &WorldSid);
    AllocateAndInitializeSid(&NtAuthority, 1, SECURITY_INTERACTIVE_RID, 0, 0, 0, 0, 0, 0, 0, &InteractiveSid);
    AllocateAndInitializeSid(&NtAuthority, 1, SECURITY_AUTHENTICATED_USER_RID, 0, 0, 0, 0, 0, 0, 0, &AuthenticatedSid);
    AllocateAndInitializeSid(&NtAuthority, 1, SECURITY_RESTRICTED_CODE_RID, 0, 0, 0, 0, 0, 0, 0, &RestrictedSid);

    ZeroMemory(&Deny, sizeof(Deny));
    ZeroMemory(&Restrict, sizeof(Restrict));

    if (Level != SbxRestrictedSameAccess)
    {
        Flags = DISABLE_MAX_PRIVILEGE;
        for (Index = 0; Index < Groups->GroupCount; Index++)
        {
            DWORD Attributes = Groups->Groups[Index].Attributes;
            if (Attributes & SE_GROUP_INTEGRITY) continue;
            if ((Attributes & SE_GROUP_LOGON_ID) == SE_GROUP_LOGON_ID) continue;
            if (IsDenyException(Groups->Groups[Index].Sid, Level)) continue;
            SidListAdd(&Deny, Groups->Groups[Index].Sid);
        }
    }

    switch (Level)
    {
        case SbxRestrictedSameAccess:
            SidListAdd(&Restrict, User->User.Sid);
            for (Index = 0; Index < Groups->GroupCount; Index++)
            {
                if (Groups->Groups[Index].Attributes & SE_GROUP_INTEGRITY) continue;
                SidListAdd(&Restrict, Groups->Groups[Index].Sid);
            }
            break;
        case SbxRestrictedNonAdmin:
            SidListAdd(&Restrict, UsersSid);
            SidListAdd(&Restrict, WorldSid);
            SidListAdd(&Restrict, InteractiveSid);
            SidListAdd(&Restrict, AuthenticatedSid);
            SidListAdd(&Restrict, RestrictedSid);
            SidListAdd(&Restrict, User->User.Sid);
            SidListAdd(&Restrict, LogonSidOf(Groups));
            SidListAdd(&Restrict, UniqueSid);
            break;
        case SbxLimited:
            SidListAdd(&Restrict, UsersSid);
            SidListAdd(&Restrict, WorldSid);
            SidListAdd(&Restrict, RestrictedSid);
            SidListAdd(&Restrict, UniqueSid);
            SidListAdd(&Restrict, LogonSidOf(Groups));
            break;
        case SbxRestricted:
            SidListAdd(&Restrict, RestrictedSid);
            SidListAdd(&Restrict, UniqueSid);
            break;
        case SbxLockdown:
            SidListAdd(&Restrict, NullSid);
            SidListAdd(&Restrict, UniqueSid);
            break;
    }

    if (!CreateRestrictedToken(Base, Flags, Deny.Count, Deny.Count ? Deny.Entries : NULL, 0, NULL,
                               Restrict.Count, Restrict.Count ? Restrict.Entries : NULL, &Restricted))
    {
        Ok = FALSE;
    }
    if (Ok && Level == SbxLockdown) Ok = RemoveAllPrivileges(Restricted);
    if (Ok) Ok = SetSandboxDefaultDacl(Restricted, UniqueSid, LogonSidOf(Groups), User->User.Sid);
    if (Ok) Ok = SbxSetTokenIntegrity(Restricted, SECURITY_MANDATORY_LOW_RID);
    if (Ok && Type == TokenPrimary)
    {
        Token = Restricted;
        Restricted = NULL;
    }
    else if (Ok)
    {
        if (!DuplicateTokenEx(Restricted, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenImpersonation, &Token))
            Token = NULL;
    }

    if (Restricted) CloseHandle(Restricted);
    FreeSid(NullSid);
    FreeSid(UsersSid);
    FreeSid(WorldSid);
    FreeSid(InteractiveSid);
    FreeSid(AuthenticatedSid);
    FreeSid(RestrictedSid);
    HeapFree(GetProcessHeap(), 0, Groups);
    HeapFree(GetProcessHeap(), 0, User);
    return Token;
}

static HANDLE
CreateLockdownJob(VOID)
{
    HANDLE Job = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits;
    JOBOBJECT_BASIC_UI_RESTRICTIONS Ui;

    if (!Job) return NULL;
    ZeroMemory(&Limits, sizeof(Limits));
    Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS |
                                              JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
    Limits.BasicLimitInformation.ActiveProcessLimit = 1;
    ok(SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)),
       "job limits failed %lu\n", GetLastError());
    Ui.UIRestrictionsClass = JOB_OBJECT_UILIMIT_WRITECLIPBOARD | JOB_OBJECT_UILIMIT_READCLIPBOARD |
                             JOB_OBJECT_UILIMIT_HANDLES | JOB_OBJECT_UILIMIT_GLOBALATOMS |
                             JOB_OBJECT_UILIMIT_DISPLAYSETTINGS | JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS |
                             JOB_OBJECT_UILIMIT_DESKTOP | JOB_OBJECT_UILIMIT_EXITWINDOWS;
    ok(SetInformationJobObject(Job, JobObjectBasicUIRestrictions, &Ui, sizeof(Ui)),
       "job UI limits failed %lu\n", GetLastError());
    return Job;
}

static PACL
CopyObjectDacl(HANDLE Object, BOOL DenyRestricted)
{
    PSECURITY_DESCRIPTOR Sd = NULL;
    EXPLICIT_ACCESSW Entries[3];
    PSID RestrictedSid = NULL, WorldSid = NULL, PackagesSid = NULL;
    PACL Dacl = NULL, Result = NULL;
    DWORD Count = 0;

    if (GetSecurityInfo(Object, SE_WINDOW_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &Dacl, NULL, &Sd) !=
        ERROR_SUCCESS)
    {
        return NULL;
    }
    ConvertStringSidToSidW(L"S-1-5-12", &RestrictedSid);
    ConvertStringSidToSidW(L"S-1-1-0", &WorldSid);
    ConvertStringSidToSidW(L"S-1-15-2-1", &PackagesSid);
    ZeroMemory(Entries, sizeof(Entries));
    if (DenyRestricted && !Dacl)
    {
        Entries[Count].grfAccessPermissions = GENERIC_ALL;
        Entries[Count].grfAccessMode = GRANT_ACCESS;
        Entries[Count].Trustee.TrusteeForm = TRUSTEE_IS_SID;
        Entries[Count].Trustee.ptstrName = (LPWSTR)PackagesSid;
        Count++;
        Entries[Count].grfAccessPermissions = GENERIC_ALL;
        Entries[Count].grfAccessMode = GRANT_ACCESS;
        Entries[Count].Trustee.TrusteeForm = TRUSTEE_IS_SID;
        Entries[Count].Trustee.ptstrName = (LPWSTR)WorldSid;
        Count++;
    }
    if (DenyRestricted)
    {
        Entries[Count].grfAccessPermissions = WRITE_DAC | WRITE_OWNER | DELETE | DESKTOP_CREATEMENU |
                                              DESKTOP_CREATEWINDOW | DESKTOP_HOOKCONTROL | DESKTOP_JOURNALPLAYBACK |
                                              DESKTOP_JOURNALRECORD | DESKTOP_SWITCHDESKTOP;
        Entries[Count].grfAccessMode = DENY_ACCESS;
        Entries[Count].Trustee.TrusteeForm = TRUSTEE_IS_SID;
        Entries[Count].Trustee.ptstrName = (LPWSTR)RestrictedSid;
        Count++;
    }
    if (!RestrictedSid || !WorldSid || !PackagesSid ||
        SetEntriesInAclW(Count, Count ? Entries : NULL, Dacl, &Result) != ERROR_SUCCESS)
    {
        Result = NULL;
    }
    LocalFree(RestrictedSid);
    LocalFree(WorldSid);
    LocalFree(PackagesSid);
    LocalFree(Sd);
    return Result;
}

static BOOL
CreateAlternateDesktop(HWINSTA *Station, HDESK *Desktop, PWSTR FullName, SIZE_T FullNameCount)
{
    HWINSTA Original = GetProcessWindowStation();
    WCHAR StationName[MAX_PATH], DesktopName[64];
    SECURITY_DESCRIPTOR Sd;
    SECURITY_ATTRIBUTES Sa = { sizeof(Sa), &Sd, FALSE };
    PACL Dacl;

    Dacl = CopyObjectDacl(Original, FALSE);
    if (!Dacl || !InitializeSecurityDescriptor(&Sd, SECURITY_DESCRIPTOR_REVISION) ||
        !SetSecurityDescriptorDacl(&Sd, TRUE, Dacl, FALSE))
    {
        LocalFree(Dacl);
        return FALSE;
    }
    *Station = CreateWindowStationW(NULL, 0, GENERIC_READ | WINSTA_CREATEDESKTOP, &Sa);
    LocalFree(Dacl);
    if (!*Station) return FALSE;

    Dacl = CopyObjectDacl(GetThreadDesktop(GetCurrentThreadId()), TRUE);
    if (!Dacl || !SetSecurityDescriptorDacl(&Sd, TRUE, Dacl, FALSE))
    {
        LocalFree(Dacl);
        return FALSE;
    }
    if (!SetProcessWindowStation(*Station))
    {
        LocalFree(Dacl);
        return FALSE;
    }
    StringCchPrintfW(DesktopName, ARRAYSIZE(DesktopName), L"sbox_alternate_desktop_0x%lX", GetCurrentProcessId());
    *Desktop = CreateDesktopW(DesktopName, NULL, NULL, 0,
                              DESKTOP_CREATEWINDOW | DESKTOP_READOBJECTS | READ_CONTROL | WRITE_DAC | WRITE_OWNER,
                              &Sa);
    SetProcessWindowStation(Original);
    LocalFree(Dacl);
    if (!*Desktop) return FALSE;
    SbxSetLabel(*Desktop, SE_WINDOW_OBJECT, SECURITY_MANDATORY_LOW_RID, SYSTEM_MANDATORY_LABEL_NO_WRITE_UP);
    if (!GetUserObjectInformationW(*Station, UOI_NAME, StationName, sizeof(StationName), NULL))
        return FALSE;
    return SUCCEEDED(StringCchPrintfW(FullName, FullNameCount, L"%s\\%s", StationName, DesktopName));
}

static PSID
DeriveNamedCapability(PCWSTR Name)
{
    PFN_DeriveCapabilitySidsFromName pDerive;
    PSID *Groups = NULL, *Capabilities = NULL, Result = NULL;
    DWORD GroupCount = 0, CapabilityCount = 0, Index, Length;

    pDerive = (PFN_DeriveCapabilitySidsFromName)GetProcAddress(GetModuleHandleW(L"kernelbase.dll"),
                                                              "DeriveCapabilitySidsFromName");
    if (!pDerive || !pDerive(Name, &Groups, &GroupCount, &Capabilities, &CapabilityCount))
        return NULL;
    if (CapabilityCount)
    {
        Length = GetLengthSid(Capabilities[0]);
        Result = LocalAlloc(LMEM_FIXED, Length);
        if (Result && !CopySid(Length, Result, Capabilities[0]))
        {
            LocalFree(Result);
            Result = NULL;
        }
    }
    for (Index = 0; Index < GroupCount; Index++) LocalFree(Groups[Index]);
    for (Index = 0; Index < CapabilityCount; Index++) LocalFree(Capabilities[Index]);
    LocalFree(Groups);
    LocalFree(Capabilities);
    return Result;
}

static BOOL
GrantCapabilityOnDirectory(PCWSTR Directory, PSID Capability)
{
    PSECURITY_DESCRIPTOR Sd = NULL;
    EXPLICIT_ACCESSW Access;
    PACL Dacl = NULL, NewDacl = NULL;
    HANDLE Handle;
    BOOL Success = FALSE;

    Handle = CreateFileW(Directory, WRITE_DAC | READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (Handle == INVALID_HANDLE_VALUE) return FALSE;
    ZeroMemory(&Access, sizeof(Access));
    Access.grfAccessMode = GRANT_ACCESS;
    Access.grfAccessPermissions = GENERIC_READ | GENERIC_EXECUTE;
    Access.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
    BuildTrusteeWithSidW(&Access.Trustee, Capability);
    if (GetSecurityInfo(Handle, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &Dacl, NULL, &Sd) ==
            ERROR_SUCCESS &&
        Dacl && SetEntriesInAclW(1, &Access, Dacl, &NewDacl) == ERROR_SUCCESS)
    {
        Success = SetSecurityInfo(Handle, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, NewDacl, NULL) ==
                  ERROR_SUCCESS;
    }
    LocalFree(NewDacl);
    LocalFree(Sd);
    CloseHandle(Handle);
    return Success;
}

static HANDLE
CreateLowBoxImpersonationToken(HANDLE Base, PSID Package, PSID_AND_ATTRIBUTES Capabilities, DWORD CapabilityCount)
{
    PFN_NtCreateLowBoxToken pCreate;
    HANDLE LowBox = NULL, Token = NULL;

    pCreate = (PFN_NtCreateLowBoxToken)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtCreateLowBoxToken");
    if (!pCreate ||
        !NT_SUCCESS(pCreate(&LowBox, Base, TOKEN_ALL_ACCESS, NULL, Package, CapabilityCount, Capabilities, 0, NULL)))
    {
        return NULL;
    }
    if (!DuplicateTokenEx(LowBox, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenImpersonation, &Token))
        Token = NULL;
    CloseHandle(LowBox);
    return Token;
}

static BOOL
StageImageDirectory(PWSTR Directory, SIZE_T DirectoryCount)
{
    static const PCWSTR Files[] = { SBX_IMAGE_CHILD, SBX_IMAGE_DLL };
    WCHAR Source[MAX_PATH], Target[MAX_PATH], Windows[MAX_PATH], *FileName;
    SECURITY_ATTRIBUTES Sa = { sizeof(Sa), NULL, FALSE };
    DWORD Index;
    BOOL Success;

    if (!GetModuleFileNameW(NULL, Source, ARRAYSIZE(Source)) || !(FileName = wcsrchr(Source, L'\\')) ||
        !GetWindowsDirectoryW(Windows, ARRAYSIZE(Windows)))
    {
        return FALSE;
    }
    Windows[3] = UNICODE_NULL;
    if (FAILED(StringCchPrintfW(Directory, DirectoryCount, L"%ssbx-image-%lu", Windows, GetCurrentProcessId())))
        return FALSE;

    Sa.lpSecurityDescriptor = SbxSdFromSddl(L"O:BAD:P(A;OICI;FA;;;WD)(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)");
    if (!Sa.lpSecurityDescriptor) return FALSE;
    Success = CreateDirectoryW(Directory, &Sa);
    LocalFree(Sa.lpSecurityDescriptor);
    if (!Success) return FALSE;

    for (Index = 0; Index < ARRAYSIZE(Files); Index++)
    {
        if (FAILED(StringCchCopyW(FileName + 1, ARRAYSIZE(Source) - (FileName + 1 - Source), Files[Index])) ||
            FAILED(StringCchPrintfW(Target, ARRAYSIZE(Target), L"%s\\%s", Directory, Files[Index])) ||
            !CopyFileW(Source, Target, FALSE))
        {
            return FALSE;
        }
    }
    return TRUE;
}

static VOID
RemoveImageDirectory(PCWSTR Directory)
{
    WCHAR Path[MAX_PATH];

    if (!Directory[0]) return;
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Directory, SBX_IMAGE_CHILD);
    DeleteFileW(Path);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Directory, SBX_IMAGE_DLL);
    DeleteFileW(Path);
    RemoveDirectoryW(Directory);
}

static VOID
RunShape(HANDLE Base, PCWSTR Directory, const SBX_IMAGE_SHAPE *Shape)
{
    ULONGLONG Mitigations[2] = {0, 0};
    COMPONENT_FILTER Filter = {COMPONENT_KTM};
    LPPROC_THREAD_ATTRIBUTE_LIST Attributes = NULL;
    SIZE_T Size = 0;
    STARTUPINFOEXW Startup;
    PROCESS_INFORMATION Info;
    WCHAR Application[MAX_PATH], CommandLine[MAX_PATH + 8], DesktopPath[MAX_PATH + 64];
    HWINSTA Station = NULL;
    HDESK Desktop = NULL;
    HANDLE Job, Lockdown, Initial, Worn = NULL;
    PSID UniqueSid;
    SECURITY_IMPERSONATION_LEVEL Level = SecurityAnonymous;
    DWORD Length, ExitCode = 0xFFFFFFFF;
    BOOL Success;

    UniqueSid = SbxCreateUniqueSid();
    ok(UniqueSid != NULL, "%s: unique SID failed %lu\n", Shape->Name, GetLastError());
    if (!UniqueSid) return;
    Lockdown = CreateSandboxToken(Base, Shape->Lockdown, UniqueSid, TokenPrimary);
    Initial = CreateSandboxToken(Base, SbxRestrictedSameAccess, UniqueSid, TokenImpersonation);
    ok(Lockdown != NULL, "%s: lockdown token failed %lu\n", Shape->Name, GetLastError());
    ok(Initial != NULL, "%s: initial token failed %lu\n", Shape->Name, GetLastError());
    Job = CreateLockdownJob();
    ok(Job != NULL, "%s: job failed %lu\n", Shape->Name, GetLastError());
    if (Shape->AlternateDesktop)
        ok(CreateAlternateDesktop(&Station, &Desktop, DesktopPath, ARRAYSIZE(DesktopPath)),
           "%s: alternate desktop failed %lu\n", Shape->Name, GetLastError());

    Mitigations[0] = PROCESS_CREATION_MITIGATION_POLICY_HEAP_TERMINATE_ALWAYS_ON |
                     PROCESS_CREATION_MITIGATION_POLICY_BOTTOM_UP_ASLR_ALWAYS_ON |
                     PROCESS_CREATION_MITIGATION_POLICY_EXTENSION_POINT_DISABLE_ALWAYS_ON |
                     PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_REMOTE_ALWAYS_ON |
                     PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_LOW_LABEL_ALWAYS_ON;
    if (Shape->FontDisable)
        Mitigations[0] |= PROCESS_CREATION_MITIGATION_POLICY_FONT_DISABLE_ALWAYS_ON;
    Mitigations[1] = PROCESS_CREATION_MITIGATION_POLICY2_FSCTL_SYSTEM_CALL_DISABLE_ALWAYS_ON;

    InitializeProcThreadAttributeList(NULL, 3, 0, &Size);
    Attributes = HeapAlloc(GetProcessHeap(), 0, Size);
    Success = Attributes && InitializeProcThreadAttributeList(Attributes, 3, 0, &Size) &&
              UpdateProcThreadAttribute(Attributes, 0, PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY,
                                        Mitigations, sizeof(Mitigations), NULL, NULL) &&
              UpdateProcThreadAttribute(Attributes, 0, PROC_THREAD_ATTRIBUTE_COMPONENT_FILTER,
                                        &Filter, sizeof(Filter), NULL, NULL) &&
              UpdateProcThreadAttribute(Attributes, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                        &Job, sizeof(Job), NULL, NULL);
    ok(Success, "%s: attribute setup failed %lu\n", Shape->Name, GetLastError());

    StringCchPrintfW(Application, ARRAYSIZE(Application), L"%s\\%s", Directory, SBX_IMAGE_CHILD);
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\"", Application);
    ZeroMemory(&Startup, sizeof(Startup));
    Startup.StartupInfo.cb = sizeof(Startup);
    Startup.StartupInfo.lpDesktop = Desktop ? DesktopPath : NULL;
    Startup.lpAttributeList = Attributes;
    ZeroMemory(&Info, sizeof(Info));
    if (Success && Lockdown && Initial && Job)
    {
        Success = CreateProcessAsUserW(Lockdown, Application, CommandLine, NULL, NULL, FALSE,
                                       CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT |
                                       DETACHED_PROCESS,
                                       NULL, Directory, &Startup.StartupInfo, &Info);
        ok(Success, "%s: CreateProcessAsUser failed %lu\n", Shape->Name, GetLastError());
    }
    else
    {
        Success = FALSE;
    }

    if (Success)
    {
        ok(SetThreadToken(&Info.hThread, Initial), "%s: SetThreadToken failed %lu\n", Shape->Name, GetLastError());
        ok(OpenThreadToken(Info.hThread, TOKEN_QUERY, FALSE, &Worn), "%s: OpenThreadToken failed %lu\n",
           Shape->Name, GetLastError());
        if (Worn)
        {
            ok(GetTokenInformation(Worn, TokenImpersonationLevel, &Level, sizeof(Level), &Length),
               "%s: impersonation level query failed %lu\n", Shape->Name, GetLastError());
            ok(Level == SecurityImpersonation, "%s: target wears its initial token at level %u\n",
               Shape->Name, Level);
            CloseHandle(Worn);
        }
        ok(ResumeThread(Info.hThread) == 1, "%s: ResumeThread failed %lu\n", Shape->Name, GetLastError());
        ok(WaitForSingleObject(Info.hProcess, SBX_IMAGE_WAIT_MS) == WAIT_OBJECT_0,
           "%s: target did not finish\n", Shape->Name);
        GetExitCodeProcess(Info.hProcess, &ExitCode);
        ok(ExitCode == 0, "%s: target exit code 0x%08lx\n", Shape->Name, ExitCode);
        TerminateProcess(Info.hProcess, 0xDEAD);
        WaitForSingleObject(Info.hProcess, 1000);
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }

    if (Attributes)
    {
        DeleteProcThreadAttributeList(Attributes);
        HeapFree(GetProcessHeap(), 0, Attributes);
    }
    if (Desktop) CloseDesktop(Desktop);
    if (Station) CloseWindowStation(Station);
    if (Job) CloseHandle(Job);
    if (Initial) CloseHandle(Initial);
    if (Lockdown) CloseHandle(Lockdown);
    FreeSid(UniqueSid);
}

static NTSTATUS
OpenImageSection(PCWSTR Path, PHANDLE Section)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    HANDLE File;
    NTSTATUS Status;

    *Section = NULL;
    if (!RtlDosPathNameToNtPathName_U(Path, &Name, NULL, NULL)) return STATUS_OBJECT_PATH_NOT_FOUND;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&File, SYNCHRONIZE | FILE_EXECUTE | FILE_READ_DATA, &Attributes, &Io,
                        FILE_SHARE_READ | FILE_SHARE_DELETE, FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    RtlFreeUnicodeString(&Name);
    if (!NT_SUCCESS(Status)) return Status;
    Status = NtCreateSection(Section, SECTION_MAP_READ | SECTION_MAP_EXECUTE | SECTION_QUERY, NULL, NULL,
                             PAGE_EXECUTE, SEC_IMAGE, File);
    NtClose(File);
    return Status;
}

static NTSTATUS
OpenImageSectionAs(HANDLE Token, PCWSTR Path)
{
    HANDLE Section = NULL;
    NTSTATUS Status;

    if (!SetThreadToken(NULL, Token)) return STATUS_BAD_IMPERSONATION_LEVEL;
    Status = OpenImageSection(Path, &Section);
    RevertToSelf();
    if (Section) NtClose(Section);
    return Status;
}

static BOOL
FileHasInheritedCapabilityAce(PCWSTR Path, PSID Capability)
{
    static GENERIC_MAPPING FileMapping = {FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
    PSECURITY_DESCRIPTOR Sd = NULL;
    PACL Dacl = NULL;
    ACCESS_ALLOWED_ACE *Ace;
    ACCESS_MASK Mask;
    DWORD Index;
    BOOL Found = FALSE;

    if (GetNamedSecurityInfoW((LPWSTR)Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &Dacl, NULL, &Sd) !=
            ERROR_SUCCESS ||
        !Dacl)
    {
        LocalFree(Sd);
        return FALSE;
    }
    for (Index = 0; Index < Dacl->AceCount && !Found; Index++)
    {
        if (!GetAce(Dacl, Index, (PVOID *)&Ace) || Ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE) continue;
        if (!(Ace->Header.AceFlags & INHERITED_ACE) || !EqualSid((PSID)&Ace->SidStart, Capability)) continue;
        Mask = Ace->Mask;
        MapGenericMask(&Mask, &FileMapping);
        Found = (Mask & (FILE_READ_DATA | FILE_EXECUTE)) == (FILE_READ_DATA | FILE_EXECUTE);
    }
    LocalFree(Sd);
    return Found;
}

static VOID
TestInstallDirectoryCapability(HANDLE Base, PCWSTR Directory)
{
    PSECURITY_DESCRIPTOR Everyone;
    WCHAR Dll[MAX_PATH], Explicit[MAX_PATH];
    PSID Package = NULL, Capability;
    SID_AND_ATTRIBUTES CapabilityAttribute;
    HANDLE LowBox = NULL;
    NTSTATUS Status;

    StringCchPrintfW(Dll, ARRAYSIZE(Dll), L"%s\\%s", Directory, SBX_IMAGE_DLL);
    StringCchPrintfW(Explicit, ARRAYSIZE(Explicit), L"%s\\%s", Directory, SBX_IMAGE_EXPLICIT_DLL);
    ok(CopyFileW(Dll, Explicit, FALSE), "copying the explicit DLL failed %lu\n", GetLastError());
    Everyone = SbxSdFromSddl(L"O:BAD:(A;OICI;FA;;;WD)");
    ok(Everyone != NULL, "explicit SD failed %lu\n", GetLastError());
    if (!Everyone) return;
    ok(SetFileSecurityW(Explicit, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, Everyone),
       "explicit DLL SD failed %lu\n", GetLastError());
    LocalFree(Everyone);

    ok(DeriveAppContainerSidFromAppContainerName(SBX_IMAGE_PACKAGE, &Package) == S_OK, "package SID failed\n");
    Capability = DeriveNamedCapability(SBX_IMAGE_CAPABILITY);
    ok(Capability != NULL, "capability derivation failed %lu\n", GetLastError());
    if (Package && Capability)
    {
        CapabilityAttribute.Sid = Capability;
        CapabilityAttribute.Attributes = SE_GROUP_ENABLED;
        LowBox = CreateLowBoxImpersonationToken(Base, Package, &CapabilityAttribute, 1);
    }
    ok(LowBox != NULL, "lowbox token failed %lu\n", GetLastError());
    if (LowBox)
    {
        ok(!FileHasInheritedCapabilityAce(Dll, Capability), "DLL carries the capability before the grant\n");
        Status = OpenImageSectionAs(LowBox, Dll);
        ok(Status == STATUS_ACCESS_DENIED, "lowbox image open before the grant: 0x%08lx\n", Status);
        Status = OpenImageSectionAs(LowBox, Explicit);
        ok(Status == STATUS_ACCESS_DENIED, "lowbox explicit image open before the grant: 0x%08lx\n", Status);

        ok(GrantCapabilityOnDirectory(Directory, Capability), "directory grant failed %lu\n", GetLastError());
        ok(FileHasInheritedCapabilityAce(Dll, Capability),
           "the directory grant did not reach the DLL already in it\n");
        Status = OpenImageSectionAs(LowBox, Dll);
        ok(Status == STATUS_SUCCESS, "lowbox image open after the grant: 0x%08lx\n", Status);
        ok(!FileHasInheritedCapabilityAce(Explicit, Capability),
           "the directory grant reached a DLL with its own explicit list\n");
        Status = OpenImageSectionAs(LowBox, Explicit);
        ok(Status == STATUS_ACCESS_DENIED, "lowbox explicit image open after the grant: 0x%08lx\n", Status);
        CloseHandle(LowBox);
    }
    DeleteFileW(Explicit);
    if (Capability) LocalFree(Capability);
    if (Package) FreeSid(Package);
}

START_TEST(StartupImageLoad)
{
    WCHAR Directory[MAX_PATH];
    HANDLE Base;
    DWORD Index;

    Base = SbxOpenToken(TOKEN_ALL_ACCESS);
    ok(Base != NULL, "OpenProcessToken failed %lu\n", GetLastError());
    if (!Base) return;

    Directory[0] = UNICODE_NULL;
    if (!StageImageDirectory(Directory, ARRAYSIZE(Directory)))
    {
        ok(0, "staging the target directory failed %lu\n", GetLastError());
        RemoveImageDirectory(Directory);
        CloseHandle(Base);
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(Shapes); Index++)
        RunShape(Base, Directory, &Shapes[Index]);
    TestInstallDirectoryCapability(Base, Directory);

    RemoveImageDirectory(Directory);
    CloseHandle(Base);
}
