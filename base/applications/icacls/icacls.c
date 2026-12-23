/*
 * PROJECT:     LiberNT applications
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Displays or modifies discretionary access control lists (icacls)
 * COPYRIGHT:   Copyright 2026 LiberNT Project
 */

#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <winnt.h>
#include <accctrl.h>
#include <aclapi.h>
#include <sddl.h>
#include <stdio.h>
#include <tchar.h>

/* Specific-rights letters as documented for icacls permission strings */
typedef struct _RIGHT_LETTER
{
    const TCHAR *Name;
    ACCESS_MASK Mask;
} RIGHT_LETTER;

static const RIGHT_LETTER SpecificRights[] =
{
    { _T("DE"),   DELETE },
    { _T("RC"),   READ_CONTROL },
    { _T("WDAC"), WRITE_DAC },
    { _T("WO"),   WRITE_OWNER },
    { _T("S"),    SYNCHRONIZE },
    { _T("AS"),   ACCESS_SYSTEM_SECURITY },
    { _T("MA"),   MAXIMUM_ALLOWED },
    { _T("GR"),   GENERIC_READ },
    { _T("GW"),   GENERIC_WRITE },
    { _T("GE"),   GENERIC_EXECUTE },
    { _T("GA"),   GENERIC_ALL },
    { _T("RD"),   FILE_READ_DATA },
    { _T("WD"),   FILE_WRITE_DATA },
    { _T("AD"),   FILE_APPEND_DATA },
    { _T("REA"),  FILE_READ_EA },
    { _T("WEA"),  FILE_WRITE_EA },
    { _T("X"),    FILE_EXECUTE },
    { _T("DC"),   FILE_DELETE_CHILD },
    { _T("RA"),   FILE_READ_ATTRIBUTES },
    { _T("WA"),   FILE_WRITE_ATTRIBUTES },
};

/* Simple rights: single-letter shorthands expanding to documented combinations */
static const RIGHT_LETTER SimpleRights[] =
{
    { _T("N"),  0 },
    { _T("F"),  FILE_ALL_ACCESS },
    { _T("M"),  FILE_GENERIC_READ | FILE_GENERIC_WRITE | FILE_GENERIC_EXECUTE | DELETE },
    { _T("RX"), FILE_GENERIC_READ | FILE_GENERIC_EXECUTE },
    { _T("R"),  FILE_GENERIC_READ },
    { _T("W"),  FILE_GENERIC_WRITE },
    { _T("D"),  DELETE },
};

static VOID
PrintUsage(VOID)
{
    _tprintf(_T("ICACLS name [/grant[:r] User:(perm)] [/deny User:(perm)]\n")
             _T("           [/inheritance:e|d|r]\n")
             _T("\n")
             _T("    perm is a sequence of letters: simple rights N F M RX R W D\n")
             _T("    or specific rights DE RC WDAC WO S AS MA GR GW GE GA RD WD AD\n")
             _T("    REA WEA X DC RA WA. User may be a name or *SID.\n"));
}

/* Parse a parenthesized permission sequence such as (S) or (R,W) into an access mask */
static BOOL
ParsePermissions(
    IN const TCHAR *String,
    OUT ACCESS_MASK *Mask)
{
    TCHAR Buf[128];
    TCHAR *Token, *Ctx;
    SIZE_T Len;

    *Mask = 0;
    Len = _tcslen(String);
    if (Len == 0 || Len >= ARRAYSIZE(Buf))
        return FALSE;

    _tcscpy(Buf, String);
    for (Token = _tcstok_s(Buf, _T(","), &Ctx);
         Token != NULL;
         Token = _tcstok_s(NULL, _T(","), &Ctx))
    {
        BOOL Found = FALSE;
        size_t i;

        for (i = 0; i < ARRAYSIZE(SpecificRights); i++)
        {
            if (_tcsicmp(Token, SpecificRights[i].Name) == 0)
            {
                *Mask |= SpecificRights[i].Mask;
                Found = TRUE;
                break;
            }
        }
        if (!Found)
        {
            for (i = 0; i < ARRAYSIZE(SimpleRights); i++)
            {
                if (_tcsicmp(Token, SimpleRights[i].Name) == 0)
                {
                    *Mask |= SimpleRights[i].Mask;
                    Found = TRUE;
                    break;
                }
            }
        }
        if (!Found)
            return FALSE;
    }
    return TRUE;
}

/* Resolve "*S-1-5-..." or an account name into a SID; caller frees with FreeSid */
static BOOL
ResolveUser(
    IN const TCHAR *Name,
    OUT PSID *Sid)
{
    TCHAR DomainName[256];
    DWORD DomainSize;
    SID_NAME_USE Use;
    DWORD SidSize;
    PSID pSid;

    if (Name[0] == _T('*'))
    {
        if (!ConvertStringSidToSid(Name + 1, &pSid))
            return FALSE;
        *Sid = pSid;
        return TRUE;
    }

    /* first probe the sizes */
    DomainSize = 0;
    SidSize = 0;
    LookupAccountName(NULL, Name, NULL, &SidSize, NULL, &DomainSize, &Use);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return FALSE;

    pSid = HeapAlloc(GetProcessHeap(), 0, SidSize);
    if (pSid == NULL)
        return FALSE;

    if (!LookupAccountName(NULL, Name, pSid, &SidSize, DomainName, &DomainSize, &Use))
    {
        HeapFree(GetProcessHeap(), 0, pSid);
        return FALSE;
    }

    *Sid = pSid;
    return TRUE;
}


/* Print the permission letters for a mask, icacls style: simple letter when the
   mask matches a documented simple-rights combination, otherwise the specific
   letters. */
static VOID
PrintMaskLetters(
    IN ACCESS_MASK Mask)
{
    size_t i;

    if (Mask == FILE_ALL_ACCESS)
    {
        _tprintf(_T("F"));
        return;
    }

    for (i = 0; i < ARRAYSIZE(SimpleRights); i++)
    {
        if (i == 0)
            continue; /* N never printed for nonzero masks */
        if (Mask == SimpleRights[i].Mask)
        {
            _tprintf(_T("%s"), SimpleRights[i].Name);
            return;
        }
    }

    /* specific letters, in icacls documentation order: generic first is not
       what Windows prints for file ACEs; it prints the object letters then
       the standard rights. Keep the table order but skip generic bits when a
       simple composite almost matched. */
    {
        BOOL First = TRUE;
        ACCESS_MASK Left = Mask;

        for (i = 0; i < ARRAYSIZE(SpecificRights); i++)
        {
            if ((Left & SpecificRights[i].Mask) == SpecificRights[i].Mask &&
                SpecificRights[i].Mask != 0)
            {
                if (!First)
                    _tprintf(_T(","));
                _tprintf(_T("%s"), SpecificRights[i].Name);
                Left &= ~SpecificRights[i].Mask;
                First = FALSE;
            }
        }
        if (Left != 0)
        {
            if (!First)
                _tprintf(_T(","));
            _tprintf(_T("0x%lx"), Left);
        }
    }
}

static DWORD
DisplayAcl(
    IN const TCHAR *FileName)
{
    PSECURITY_DESCRIPTOR SecurityDescriptor = NULL;
    PACL Dacl = NULL;
    BOOL Present, Defaulted;
    DWORD Error;
    INT AceIndex;
    UINT ColumnWidth;

    Error = GetNamedSecurityInfo((PTSTR)FileName,
                                 SE_FILE_OBJECT,
                                 DACL_SECURITY_INFORMATION,
                                 NULL, NULL, &Dacl, NULL,
                                 &SecurityDescriptor);
    if (Error != ERROR_SUCCESS)
    {
        _tprintf(_T("%s: %s\n"), FileName, _T("error reading security"));
        return 1;
    }

    _tprintf(_T("%s "), FileName);
    ColumnWidth = _tcslen(FileName) + 1;

    if (Dacl == NULL)
    {
        _tprintf(_T("\nNo permissions are set. All users have full control.\n"));
        LocalFree(SecurityDescriptor);
        return 0;
    }

    for (AceIndex = 0; AceIndex < Dacl->AceCount; AceIndex++)
    {
        PACE_HEADER Header;
        PACCESS_ALLOWED_ACE Ace;
        TCHAR Account[256], Domain[256];
        DWORD AccountSize, DomainSize;
        SID_NAME_USE Use;

        if (!GetAce(Dacl, AceIndex, (PVOID *)&Header))
            continue;
        if (Header->AceType != ACCESS_ALLOWED_ACE_TYPE &&
            Header->AceType != ACCESS_DENIED_ACE_TYPE)
            continue;

        Ace = (PACCESS_ALLOWED_ACE)Header;
        AccountSize = ARRAYSIZE(Account);
        DomainSize = ARRAYSIZE(Domain);
        if (!LookupAccountSid(NULL, &Ace->SidStart, Account, &AccountSize,
                              Domain, &DomainSize, &Use))
        {
            LPWSTR SidString = NULL;
            if (ConvertSidToStringSid(&Ace->SidStart, &SidString))
            {
                _tcscpy(Account, _T("*"));
                _tcscat(Account, SidString);
                LocalFree(SidString);
                Domain[0] = 0;
            }
            else
            {
                continue;
            }
        }

        if (AceIndex != 0)
        {
            UINT Pad;
            for (Pad = 0; Pad < ColumnWidth; Pad++)
                _tprintf(_T(" "));
        }

        if (Domain[0])
            _tprintf(_T("%s\\%s"), Domain, Account);
        else
            _tprintf(_T("%s"), Account);
        _tprintf(_T(":"));

        if (Header->AceType == ACCESS_DENIED_ACE_TYPE)
            _tprintf(_T("(DENY)"));

        if (Header->AceFlags & INHERITED_ACE)
            _tprintf(_T("(I)"));
        else
        {
            if (Header->AceFlags & OBJECT_INHERIT_ACE)
                _tprintf(_T("(OI)"));
            if (Header->AceFlags & CONTAINER_INHERIT_ACE)
                _tprintf(_T("(CI)"));
            if (Header->AceFlags & INHERIT_ONLY_ACE)
                _tprintf(_T("(IO)"));
        }

        _tprintf(_T("("));
        PrintMaskLetters(Ace->Mask);
        _tprintf(_T(")\n"));
    }

    _tprintf(_T("\n"));
    LocalFree(SecurityDescriptor);

    (void)Present;
    (void)Defaulted;
    return 0;
}

/* Apply /grant or /deny for one user:perm pair on one file */
static DWORD
ChangeAcl(
    IN const TCHAR *FileName,
    IN const TCHAR *User,
    IN const TCHAR *Perms,
    IN BOOL Deny)
{
    EXPLICIT_ACCESS ExplicitAccess;
    PACL NewDacl = NULL, OldDacl = NULL;
    PSECURITY_DESCRIPTOR SecurityDescriptor = NULL;
    ACCESS_MASK Mask;
    DWORD Error;
    PSID Sid = NULL;

    if (!ParsePermissions(Perms, &Mask))
    {
        _tprintf(_T("Invalid parameter format: %s\n"), Perms);
        return 1;
    }

    if (!ResolveUser(User, &Sid))
    {
        _tprintf(_T("Invalid account name or SID: %s\n"), User);
        return 1;
    }

    Error = GetNamedSecurityInfo((PTSTR)FileName,
                                 SE_FILE_OBJECT,
                                 DACL_SECURITY_INFORMATION,
                                 NULL, NULL, &OldDacl, NULL,
                                 &SecurityDescriptor);
    if (Error != ERROR_SUCCESS)
    {
        _tprintf(_T("%s: error %lu reading security\n"), FileName, Error);
        return 1;
    }

    ZeroMemory(&ExplicitAccess, sizeof(ExplicitAccess));
    ExplicitAccess.grfAccessPermissions = Mask;
    ExplicitAccess.grfAccessMode = Deny ? DENY_ACCESS : GRANT_ACCESS;
    ExplicitAccess.grfInheritance = NO_INHERITANCE;
    ExplicitAccess.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    ExplicitAccess.Trustee.TrusteeType = TRUSTEE_IS_UNKNOWN;
    ExplicitAccess.Trustee.ptstrName = (PTSTR)Sid;

    Error = SetEntriesInAcl(1, &ExplicitAccess, OldDacl, &NewDacl);
    if (Error != ERROR_SUCCESS)
    {
        _tprintf(_T("error %lu building new ACL\n"), Error);
        LocalFree(SecurityDescriptor);
        return 1;
    }

    Error = SetNamedSecurityInfo((PTSTR)FileName,
                                 SE_FILE_OBJECT,
                                 DACL_SECURITY_INFORMATION,
                                 NULL, NULL, NewDacl, NULL);
    if (Error != ERROR_SUCCESS)
    {
        _tprintf(_T("%s: error %lu writing security\n"), FileName, Error);
        LocalFree(NewDacl);
        LocalFree(SecurityDescriptor);
        return 1;
    }

    _tprintf(_T("processed file: %s\n"), FileName);

    LocalFree(NewDacl);
    LocalFree(SecurityDescriptor);
    return 0;
}

/* /inheritance:e|d|r — enable, disable-copy, disable-remove inherited ACEs */
static DWORD
ChangeInheritance(
    IN const TCHAR *FileName,
    IN TCHAR Mode)
{
    PSECURITY_DESCRIPTOR SecurityDescriptor = NULL;
    SECURITY_INFORMATION Info = DACL_SECURITY_INFORMATION;
    PACL OldDacl = NULL, NewDacl = NULL;
    DWORD Error;

    Error = GetNamedSecurityInfo((PTSTR)FileName,
                                 SE_FILE_OBJECT,
                                 DACL_SECURITY_INFORMATION,
                                 NULL, NULL, &OldDacl, NULL,
                                 &SecurityDescriptor);
    if (Error != ERROR_SUCCESS)
    {
        _tprintf(_T("%s: error %lu reading security\n"), FileName, Error);
        return 1;
    }

    NewDacl = OldDacl;

    if (Mode == _T('e'))
    {
        /* enable inheritance: clear the protected flag */
        Info |= UNPROTECTED_DACL_SECURITY_INFORMATION;
    }
    else
    {
        Info |= PROTECTED_DACL_SECURITY_INFORMATION;

        if (Mode == _T('r') && OldDacl != NULL)
        {
            /* remove inherited ACEs: rebuild the DACL with only explicit entries */
            INT AceIndex;
            DWORD NewSize = sizeof(ACL);

            for (AceIndex = 0; AceIndex < OldDacl->AceCount; AceIndex++)
            {
                PACE_HEADER Header;
                if (!GetAce(OldDacl, AceIndex, (PVOID *)&Header))
                    continue;
                if (!(Header->AceFlags & INHERITED_ACE))
                {
                    NewSize += Header->AceSize;
                }
            }

            NewDacl = LocalAlloc(LPTR, NewSize);
            if (NewDacl == NULL)
            {
                LocalFree(SecurityDescriptor);
                return 1;
            }
            NewDacl->AclRevision = ACL_REVISION;
            NewDacl->Sbz1 = 0;
            NewDacl->AclSize = (USHORT)NewSize;
            NewDacl->AceCount = 0;
            NewDacl->Sbz2 = 0;

            {
                PBYTE Out = (PBYTE)NewDacl + sizeof(ACL);
                for (AceIndex = 0; AceIndex < OldDacl->AceCount; AceIndex++)
                {
                    PACE_HEADER Header;
                    if (!GetAce(OldDacl, AceIndex, (PVOID *)&Header))
                        continue;
                    if (Header->AceFlags & INHERITED_ACE)
                        continue;
                    CopyMemory(Out, Header, Header->AceSize);
                    Out += Header->AceSize;
                    NewDacl->AceCount++;
                }
            }
        }
        /* Mode == 'd': keep the ACL as-is but protect it, which copies
           inherited ACEs into explicit ones on the next write per Windows
           semantics; SetNamedSecurityInfo performs the copy when DACL is
           supplied together with the protected flag. */
    }

    Error = SetNamedSecurityInfo((PTSTR)FileName,
                                 SE_FILE_OBJECT,
                                 Info,
                                 NULL, NULL, NewDacl, NULL);

    if (Mode == _T('r') && NewDacl != OldDacl)
        LocalFree(NewDacl);

    if (Error != ERROR_SUCCESS)
    {
        _tprintf(_T("%s: error %lu writing security\n"), FileName, Error);
        LocalFree(SecurityDescriptor);
        return 1;
    }

    _tprintf(_T("processed file: %s\n"), FileName);
    LocalFree(SecurityDescriptor);
    return 0;
}

int
_tmain(int argc, const TCHAR *argv[])
{
    INT i;
    UINT Processed = 0, Failed = 0;

    if (argc < 2)
    {
        PrintUsage();
        return 1;
    }

    /* display mode: just a file name */
    if (argc == 2)
    {
        if (DisplayAcl(argv[1]) == 0)
            Processed = 1;
        else
            Failed = 1;
        _tprintf(_T("Successfully processed %u files; Failed processing %u files\n"),
                 Processed, Failed);
        return Failed ? 1 : 0;
    }

    /* edit mode */
    for (i = 2; i < argc; i++)
    {
        if (_tcsnicmp(argv[i], _T("/grant"), 6) == 0)
        {
            const TCHAR *Spec = argv[++i];
            const TCHAR *Colon;
            TCHAR User[256];

            if (Spec == NULL || (Colon = _tcsrchr(Spec, _T(':'))) == NULL ||
                Colon[1] != _T('(') || Spec[_tcslen(Spec) - 1] != _T(')'))
            {
                _tprintf(_T("Invalid /grant specification: %s\n"), Spec ? Spec : _T(""));
                return 1;
            }
            {
                SIZE_T UserLen = Colon - Spec;
                TCHAR PermBuf[64];
                if (UserLen >= ARRAYSIZE(User))
                    return 1;
                _tcsncpy(User, Spec, UserLen);
                User[UserLen] = 0;
                _tcscpy(PermBuf, Colon + 2);
                PermBuf[_tcslen(PermBuf) - 1] = 0; /* strip trailing ) */
                if (ChangeAcl(argv[1], User, PermBuf, FALSE) == 0)
                    Processed++;
                else
                    Failed++;
            }
        }
        else if (_tcsicmp(argv[i], _T("/deny")) == 0)
        {
            const TCHAR *Spec = argv[++i];
            const TCHAR *Colon;
            TCHAR User[256];

            if (Spec == NULL || (Colon = _tcsrchr(Spec, _T(':'))) == NULL ||
                Colon[1] != _T('(') || Spec[_tcslen(Spec) - 1] != _T(')'))
            {
                _tprintf(_T("Invalid /deny specification: %s\n"), Spec ? Spec : _T(""));
                return 1;
            }
            {
                SIZE_T UserLen = Colon - Spec;
                TCHAR PermBuf[64];
                if (UserLen >= ARRAYSIZE(User))
                    return 1;
                _tcsncpy(User, Spec, UserLen);
                User[UserLen] = 0;
                _tcscpy(PermBuf, Colon + 2);
                PermBuf[_tcslen(PermBuf) - 1] = 0;
                if (ChangeAcl(argv[1], User, PermBuf, TRUE) == 0)
                    Processed++;
                else
                    Failed++;
            }
        }
        else if (_tcsnicmp(argv[i], _T("/inheritance:"), 13) == 0)
        {
            TCHAR Mode = argv[i][13];
            if (Mode != _T('e') && Mode != _T('d') && Mode != _T('r'))
            {
                _tprintf(_T("Invalid /inheritance mode\n"));
                return 1;
            }
            if (ChangeInheritance(argv[1], Mode) == 0)
                Processed++;
            else
                Failed++;
        }
        else
        {
            _tprintf(_T("Invalid parameter: %s\n"), argv[i]);
            return 1;
        }
    }

    _tprintf(_T("Successfully processed %u files; Failed processing %u files\n"),
             Processed, Failed);
    return Failed ? 1 : 0;
}
