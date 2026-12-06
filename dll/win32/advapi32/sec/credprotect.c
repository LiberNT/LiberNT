/*
 * PROJECT:     LiberNT Advanced API
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Credential protection, best-credential lookup and target information
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <advapi32.h>
#include <wincred.h>
#include <wincrypt.h>


typedef BOOL (WINAPI *PFN_PROTECT)(DATA_BLOB *, LPCWSTR, DATA_BLOB *, PVOID, PVOID, DWORD, DATA_BLOB *);
typedef BOOL (WINAPI *PFN_UNPROTECT)(DATA_BLOB *, LPWSTR *, DATA_BLOB *, PVOID, PVOID, DWORD, DATA_BLOB *);

static const LUID SystemLuid = SYSTEM_LUID;

static FARPROC
GetCryptFunction(const char *Name)
{
    HMODULE Crypt32 = LoadLibraryW(L"crypt32.dll");

    return Crypt32 ? GetProcAddress(Crypt32, Name) : NULL;
}

static DWORD
CountChars(LPCWSTR String, DWORD Chars)
{
    if (Chars == 0)
        return lstrlenW(String) + 1;
    return Chars;
}

static BOOL
CallerLogonId(LUID *LogonId)
{
    TOKEN_STATISTICS Statistics;
    HANDLE Token;
    DWORD Size;
    BOOL Ret;

    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token) &&
        !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    Ret = GetTokenInformation(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Size);
    CloseHandle(Token);
    if (Ret)
        *LogonId = Statistics.AuthenticationId;
    return Ret;
}

static PBINARY_BLOB_CREDENTIAL_INFO
UnmarshalProtected(LPCWSTR String)
{
    CRED_MARSHAL_TYPE Type;
    PVOID Info;
    DWORD Error = GetLastError();

    if (!CredUnmarshalCredentialW(String, &Type, &Info))
    {
        SetLastError(Error);
        return NULL;
    }
    if (Type != BinaryBlobCredential && Type != BinaryBlobForSystem)
    {
        CredFree(Info);
        return NULL;
    }
    return Info;
}

BOOL
WINAPI
CredProtectW(BOOL fAsSelf,
             LPWSTR pszCredentials,
             DWORD cchCredentials,
             LPWSTR pszProtectedCredentials,
             DWORD *pcchMaxChars,
             CRED_PROTECTION_TYPE *ProtectionType)
{
    BINARY_BLOB_CREDENTIAL_INFO Blob;
    PFN_PROTECT pProtect;
    DATA_BLOB In, Out;
    LPWSTR Marshaled;
    LUID LogonId;
    DWORD Chars, Required;
    BOOL Ret;

    UNREFERENCED_PARAMETER(fAsSelf);

    if (!pszCredentials || !pcchMaxChars || (*pcchMaxChars != 0 && !pszProtectedCredentials))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Chars = CountChars(pszCredentials, cchCredentials);
    if (!CallerLogonId(&LogonId))
        return FALSE;

    if (!(pProtect = (PFN_PROTECT)GetCryptFunction("CryptProtectData")))
    {
        SetLastError(ERROR_MOD_NOT_FOUND);
        return FALSE;
    }

    In.cbData = Chars * sizeof(WCHAR);
    In.pbData = (BYTE *)pszCredentials;
    if (!pProtect(&In, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &Out))
        return FALSE;

    Blob.cbBlob = sizeof(LogonId) + ((Out.cbData + 1) & ~1UL);
    Blob.pbBlob = LocalAlloc(LPTR, Blob.cbBlob);
    if (!Blob.pbBlob)
    {
        LocalFree(Out.pbData);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    memcpy(Blob.pbBlob, &LogonId, sizeof(LogonId));
    memcpy(Blob.pbBlob + sizeof(LogonId), Out.pbData, Out.cbData);
    LocalFree(Out.pbData);

    Ret = CredMarshalCredentialW(BinaryBlobCredential, &Blob, &Marshaled);
    LocalFree(Blob.pbBlob);
    if (!Ret)
        return FALSE;

    Required = lstrlenW(Marshaled) + 1;
    if (*pcchMaxChars < Required)
    {
        *pcchMaxChars = Required;
        CredFree(Marshaled);
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    memcpy(pszProtectedCredentials, Marshaled, Required * sizeof(WCHAR));
    CredFree(Marshaled);
    *pcchMaxChars = Required;
    if (ProtectionType)
        *ProtectionType = RtlEqualLuid(&LogonId, &SystemLuid) ? CredTrustedProtection : CredUserProtection;
    return TRUE;
}

BOOL
WINAPI
CredUnprotectW(BOOL fAsSelf,
               LPWSTR pszProtectedCredentials,
               DWORD cchProtectedCredentials,
               LPWSTR pszCredentials,
               DWORD *pcchMaxChars)
{
    PBINARY_BLOB_CREDENTIAL_INFO Blob;
    PFN_UNPROTECT pUnprotect;
    DATA_BLOB In, Out;
    DWORD Chars, Required;

    UNREFERENCED_PARAMETER(fAsSelf);

    if (!pszProtectedCredentials || !pcchMaxChars || (*pcchMaxChars != 0 && !pszCredentials))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Blob = UnmarshalProtected(pszProtectedCredentials);
    if (!Blob || Blob->cbBlob <= sizeof(LUID))
    {
        if (Blob)
            CredFree(Blob);
        Chars = CountChars(pszProtectedCredentials, cchProtectedCredentials);
        if (*pcchMaxChars < Chars)
        {
            *pcchMaxChars = Chars;
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memcpy(pszCredentials, pszProtectedCredentials, Chars * sizeof(WCHAR));
        *pcchMaxChars = Chars;
        return TRUE;
    }

    if (!(pUnprotect = (PFN_UNPROTECT)GetCryptFunction("CryptUnprotectData")))
    {
        CredFree(Blob);
        SetLastError(ERROR_MOD_NOT_FOUND);
        return FALSE;
    }

    In.cbData = Blob->cbBlob - sizeof(LUID);
    In.pbData = Blob->pbBlob + sizeof(LUID);
    if (!pUnprotect(&In, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &Out))
    {
        CredFree(Blob);
        return FALSE;
    }
    CredFree(Blob);

    Required = Out.cbData / sizeof(WCHAR);
    if (*pcchMaxChars < Required)
    {
        *pcchMaxChars = Required;
        SecureZeroMemory(Out.pbData, Out.cbData);
        LocalFree(Out.pbData);
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    memcpy(pszCredentials, Out.pbData, Required * sizeof(WCHAR));
    SecureZeroMemory(Out.pbData, Out.cbData);
    LocalFree(Out.pbData);
    *pcchMaxChars = Required;
    return TRUE;
}

BOOL
WINAPI
CredIsProtectedW(LPWSTR pszProtectedCredentials,
                 CRED_PROTECTION_TYPE *pProtectionType)
{
    PBINARY_BLOB_CREDENTIAL_INFO Blob;

    if (!pszProtectedCredentials || !pProtectionType)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Blob = UnmarshalProtected(pszProtectedCredentials);
    if (!Blob)
    {
        *pProtectionType = CredUnprotected;
        return TRUE;
    }
    if (Blob->cbBlob > sizeof(LUID))
        *pProtectionType = RtlEqualLuid((PLUID)Blob->pbBlob, &SystemLuid) ? CredTrustedProtection : CredUserProtection;
    CredFree(Blob);
    return TRUE;
}

static LPWSTR
AnsiToWide(LPCSTR String, DWORD Chars, DWORD *WideChars)
{
    int Length, InLength = Chars ? (int)Chars : -1;
    LPWSTR Wide;

    Length = MultiByteToWideChar(CP_ACP, 0, String, InLength, NULL, 0);
    if (!Length || !(Wide = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR))))
        return NULL;
    MultiByteToWideChar(CP_ACP, 0, String, InLength, Wide, Length);
    *WideChars = Length;
    return Wide;
}

static BOOL
WideResultToAnsi(LPCWSTR Wide, DWORD WideChars, LPSTR Out, DWORD *MaxChars)
{
    int Length = WideCharToMultiByte(CP_ACP, 0, Wide, WideChars, NULL, 0, NULL, NULL);

    if (!Out || *MaxChars < (DWORD)Length)
    {
        *MaxChars = Length;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    WideCharToMultiByte(CP_ACP, 0, Wide, WideChars, Out, Length, NULL, NULL);
    *MaxChars = Length;
    return TRUE;
}

BOOL
WINAPI
CredProtectA(BOOL fAsSelf,
             LPSTR pszCredentials,
             DWORD cchCredentials,
             LPSTR pszProtectedCredentials,
             DWORD *pcchMaxChars,
             CRED_PROTECTION_TYPE *ProtectionType)
{
    LPWSTR Wide, Protected;
    DWORD WideChars, ProtectedChars = 0;
    BOOL Ret = FALSE;

    if (!pszCredentials || !pcchMaxChars)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!(Wide = AnsiToWide(pszCredentials, cchCredentials, &WideChars)))
        return FALSE;

    CredProtectW(fAsSelf, Wide, WideChars, NULL, &ProtectedChars, NULL);
    if (ProtectedChars && (Protected = HeapAlloc(GetProcessHeap(), 0, ProtectedChars * sizeof(WCHAR))))
    {
        if (CredProtectW(fAsSelf, Wide, WideChars, Protected, &ProtectedChars, ProtectionType))
            Ret = WideResultToAnsi(Protected, ProtectedChars, pszProtectedCredentials, pcchMaxChars);
        HeapFree(GetProcessHeap(), 0, Protected);
    }
    SecureZeroMemory(Wide, WideChars * sizeof(WCHAR));
    HeapFree(GetProcessHeap(), 0, Wide);
    return Ret;
}

BOOL
WINAPI
CredUnprotectA(BOOL fAsSelf,
               LPSTR pszProtectedCredentials,
               DWORD cchProtectedCredentials,
               LPSTR pszCredentials,
               DWORD *pcchMaxChars)
{
    LPWSTR Wide, Plain;
    DWORD WideChars, PlainChars = 0;
    BOOL Ret = FALSE;

    if (!pszProtectedCredentials || !pcchMaxChars)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!(Wide = AnsiToWide(pszProtectedCredentials, cchProtectedCredentials, &WideChars)))
        return FALSE;

    CredUnprotectW(fAsSelf, Wide, WideChars, NULL, &PlainChars);
    if (PlainChars && (Plain = HeapAlloc(GetProcessHeap(), 0, PlainChars * sizeof(WCHAR))))
    {
        if (CredUnprotectW(fAsSelf, Wide, WideChars, Plain, &PlainChars))
            Ret = WideResultToAnsi(Plain, PlainChars, pszCredentials, pcchMaxChars);
        SecureZeroMemory(Plain, PlainChars * sizeof(WCHAR));
        HeapFree(GetProcessHeap(), 0, Plain);
    }
    HeapFree(GetProcessHeap(), 0, Wide);
    return Ret;
}

BOOL
WINAPI
CredIsProtectedA(LPSTR pszProtectedCredentials,
                 CRED_PROTECTION_TYPE *pProtectionType)
{
    LPWSTR Wide;
    DWORD WideChars;
    BOOL Ret;

    if (!pszProtectedCredentials || !pProtectionType)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!(Wide = AnsiToWide(pszProtectedCredentials, 0, &WideChars)))
        return FALSE;
    Ret = CredIsProtectedW(Wide, pProtectionType);
    HeapFree(GetProcessHeap(), 0, Wide);
    return Ret;
}

static BOOL
WildcardMatches(LPCWSTR Pattern, LPCWSTR Target)
{
    size_t PatternLength = lstrlenW(Pattern), TargetLength = lstrlenW(Target);

    if (PatternLength == 1 && Pattern[0] == L'*')
        return TRUE;
    if (PatternLength < 2 || Pattern[0] != L'*' || Pattern[1] != L'.')
        return FALSE;
    if (TargetLength < PatternLength - 1)
        return FALSE;
    return !lstrcmpiW(Target + TargetLength - (PatternLength - 1), Pattern + 1);
}

BOOL
WINAPI
CredFindBestCredentialW(LPCWSTR TargetName,
                        DWORD Type,
                        DWORD Flags,
                        PCREDENTIALW *Credential)
{
    PCREDENTIALW *List = NULL;
    LPCWSTR Best = NULL;
    DWORD Count = 0, i;
    BOOL Ret;

    if (!TargetName || !Credential || Flags)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    *Credential = NULL;

    if (CredReadW(TargetName, Type, 0, Credential))
        return TRUE;

    if (CredEnumerateW(NULL, 0, &Count, &List))
    {
        for (i = 0; i < Count; i++)
        {
            if (List[i]->Type != Type || !WildcardMatches(List[i]->TargetName, TargetName))
                continue;
            if (!Best || lstrlenW(List[i]->TargetName) > lstrlenW(Best))
                Best = List[i]->TargetName;
        }
    }

    Ret = Best && CredReadW(Best, Type, 0, Credential);
    if (List)
        CredFree(List);
    if (!Ret)
        SetLastError(ERROR_NOT_FOUND);
    return Ret;
}

BOOL
WINAPI
CredFindBestCredentialA(LPCSTR TargetName,
                        DWORD Type,
                        DWORD Flags,
                        PCREDENTIALA *Credential)
{
    PCREDENTIALW Wide = NULL;
    LPWSTR WideTarget;
    DWORD WideChars;
    BOOL Ret;

    if (!TargetName || !Credential || Flags)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    *Credential = NULL;
    if (!(WideTarget = AnsiToWide(TargetName, 0, &WideChars)))
        return FALSE;

    Ret = CredFindBestCredentialW(WideTarget, Type, Flags, &Wide);
    HeapFree(GetProcessHeap(), 0, WideTarget);
    if (!Ret)
        return FALSE;

    Ret = CredReadA(TargetName, Type, 0, Credential);
    if (!Ret)
    {
        CHAR Name[CRED_MAX_GENERIC_TARGET_NAME_LENGTH + 1];

        WideCharToMultiByte(CP_ACP, 0, Wide->TargetName, -1, Name, sizeof(Name), NULL, NULL);
        Ret = CredReadA(Name, Type, 0, Credential);
    }
    CredFree(Wide);
    return Ret;
}

BOOL
WINAPI
CredGetTargetInfoW(LPCWSTR TargetName,
                   DWORD Flags,
                   PCREDENTIAL_TARGET_INFORMATIONW *TargetInfo)
{
    if (!TargetName || !TargetInfo)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *TargetInfo = NULL;
    /* TODO: keep the target information authentication packages report */
    UNREFERENCED_PARAMETER(Flags);
    SetLastError(ERROR_NOT_FOUND);
    return FALSE;
}

BOOL
WINAPI
CredGetTargetInfoA(LPCSTR TargetName,
                   DWORD Flags,
                   PCREDENTIAL_TARGET_INFORMATIONA *TargetInfo)
{
    if (!TargetName || !TargetInfo)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *TargetInfo = NULL;
    UNREFERENCED_PARAMETER(Flags);
    SetLastError(ERROR_NOT_FOUND);
    return FALSE;
}

BOOL
WINAPI
CredRenameW(LPCWSTR OldTargetName,
            LPCWSTR NewTargetName,
            DWORD Type,
            DWORD Flags)
{
    UNREFERENCED_PARAMETER(OldTargetName);
    UNREFERENCED_PARAMETER(NewTargetName);
    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(Flags);
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
WINAPI
CredRenameA(LPCSTR OldTargetName,
            LPCSTR NewTargetName,
            DWORD Type,
            DWORD Flags)
{
    UNREFERENCED_PARAMETER(OldTargetName);
    UNREFERENCED_PARAMETER(NewTargetName);
    UNREFERENCED_PARAMETER(Type);
    UNREFERENCED_PARAMETER(Flags);
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

static BOOL
IsDomainCredentialType(DWORD Type)
{
    return Type == CRED_TYPE_DOMAIN_PASSWORD || Type == CRED_TYPE_DOMAIN_CERTIFICATE ||
           Type == CRED_TYPE_DOMAIN_VISIBLE_PASSWORD;
}

BOOL
WINAPI
CredWriteDomainCredentialsW(PCREDENTIAL_TARGET_INFORMATIONW TargetInfo,
                            PCREDENTIALW Credential,
                            DWORD Flags)
{
    if (!TargetInfo || !Credential || !Credential->TargetName || !IsDomainCredentialType(Credential->Type))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return CredWriteW(Credential, Flags);
}

BOOL
WINAPI
CredWriteDomainCredentialsA(PCREDENTIAL_TARGET_INFORMATIONA TargetInfo,
                            PCREDENTIALA Credential,
                            DWORD Flags)
{
    if (!TargetInfo || !Credential || !Credential->TargetName || !IsDomainCredentialType(Credential->Type))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return CredWriteA(Credential, Flags);
}
