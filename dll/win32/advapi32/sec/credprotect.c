/*
 * PROJECT:     LiberNT Advanced API
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Credential protection, best-credential lookup and target information
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <advapi32.h>
#include <wincred.h>
#include <wincrypt.h>


#define PROTECTED_PREFIX L"@@D"
#define TRUSTED_PREFIX L"@@T"
#define PROTECTED_PREFIX_LENGTH 3

typedef BOOL (WINAPI *PFN_PROTECT)(DATA_BLOB *, LPCWSTR, DATA_BLOB *, PVOID, PVOID, DWORD, DATA_BLOB *);
typedef BOOL (WINAPI *PFN_UNPROTECT)(DATA_BLOB *, LPWSTR *, DATA_BLOB *, PVOID, PVOID, DWORD, DATA_BLOB *);

static const char Base64Alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static FARPROC
GetCryptFunction(const char *Name)
{
    HMODULE Crypt32 = LoadLibraryW(L"crypt32.dll");

    return Crypt32 ? GetProcAddress(Crypt32, Name) : NULL;
}

static DWORD
Base64Length(DWORD Bytes)
{
    return ((Bytes + 2) / 3) * 4;
}

static void
Base64Encode(const BYTE *Data, DWORD Length, LPWSTR Out)
{
    DWORD i, o = 0, Value;

    for (i = 0; i < Length; i += 3)
    {
        Value = (DWORD)Data[i] << 16;
        if (i + 1 < Length) Value |= (DWORD)Data[i + 1] << 8;
        if (i + 2 < Length) Value |= Data[i + 2];
        Out[o++] = Base64Alphabet[(Value >> 18) & 0x3f];
        Out[o++] = Base64Alphabet[(Value >> 12) & 0x3f];
        Out[o++] = (i + 1 < Length) ? Base64Alphabet[(Value >> 6) & 0x3f] : L'=';
        Out[o++] = (i + 2 < Length) ? Base64Alphabet[Value & 0x3f] : L'=';
    }
    Out[o] = 0;
}

static int
Base64Value(WCHAR c)
{
    if (c >= L'A' && c <= L'Z') return c - L'A';
    if (c >= L'a' && c <= L'z') return c - L'a' + 26;
    if (c >= L'0' && c <= L'9') return c - L'0' + 52;
    if (c == L'+') return 62;
    if (c == L'/') return 63;
    return -1;
}

static BYTE *
Base64Decode(LPCWSTR In, DWORD Chars, DWORD *Length)
{
    DWORD i, o = 0;
    BYTE *Data;
    int v[4], j;

    if (!Chars || (Chars % 4))
        return NULL;
    if (!(Data = HeapAlloc(GetProcessHeap(), 0, Chars / 4 * 3)))
        return NULL;

    for (i = 0; i < Chars; i += 4)
    {
        for (j = 0; j < 4; j++)
        {
            v[j] = (In[i + j] == L'=' && i + 4 == Chars && j >= 2) ? -2 : Base64Value(In[i + j]);
            if (v[j] == -1 || (v[j] == -2 && j == 2 && In[i + 3] != L'='))
            {
                HeapFree(GetProcessHeap(), 0, Data);
                return NULL;
            }
        }
        Data[o++] = (BYTE)((v[0] << 2) | (v[1] >> 4));
        if (v[2] != -2) Data[o++] = (BYTE)(((v[1] & 0xf) << 4) | (v[2] >> 2));
        if (v[3] != -2) Data[o++] = (BYTE)(((v[2] & 0x3) << 6) | v[3]);
    }
    *Length = o;
    return Data;
}

static DWORD
CountChars(LPCWSTR String, DWORD Chars)
{
    if (Chars == 0)
        return lstrlenW(String) + 1;
    return Chars;
}

static CRED_PROTECTION_TYPE
ProtectionOfString(LPCWSTR String, DWORD Chars)
{
    DWORD Length;

    Length = (Chars && String[Chars - 1] == 0) ? Chars - 1 : Chars;
    if (Length <= PROTECTED_PREFIX_LENGTH)
        return CredUnprotected;
    if (!memcmp(String, PROTECTED_PREFIX, PROTECTED_PREFIX_LENGTH * sizeof(WCHAR)))
        return CredUserProtection;
    if (!memcmp(String, TRUSTED_PREFIX, PROTECTED_PREFIX_LENGTH * sizeof(WCHAR)))
        return CredTrustedProtection;
    return CredUnprotected;
}

static BOOL
IsProtectedString(LPCWSTR String, DWORD Chars)
{
    return ProtectionOfString(String, Chars) != CredUnprotected;
}

static CRED_PROTECTION_TYPE
CallerProtectionType(void)
{
    BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    HANDLE Token;
    DWORD Size;
    BOOL System = FALSE;

    if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token) ||
        OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
    {
        if (GetTokenInformation(Token, TokenUser, Buffer, sizeof(Buffer), &Size))
            System = IsWellKnownSid(((PTOKEN_USER)Buffer)->User.Sid, WinLocalSystemSid);
        CloseHandle(Token);
    }
    return System ? CredTrustedProtection : CredUserProtection;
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
    PFN_PROTECT pProtect;
    DATA_BLOB In, Out;
    DWORD Chars, Required;
    CRED_PROTECTION_TYPE Type;

    UNREFERENCED_PARAMETER(fAsSelf);

    if (!pszCredentials || !pcchMaxChars)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Chars = CountChars(pszCredentials, cchCredentials);
    Type = CallerProtectionType();

    if (!(pProtect = (PFN_PROTECT)GetCryptFunction("CryptProtectData")))
    {
        SetLastError(ERROR_MOD_NOT_FOUND);
        return FALSE;
    }

    In.cbData = Chars * sizeof(WCHAR);
    In.pbData = (BYTE *)pszCredentials;
    if (!pProtect(&In, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &Out))
        return FALSE;

    Required = PROTECTED_PREFIX_LENGTH + Base64Length(Out.cbData) + 1;
    if (!pszProtectedCredentials || *pcchMaxChars < Required)
    {
        *pcchMaxChars = Required;
        LocalFree(Out.pbData);
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    memcpy(pszProtectedCredentials, Type == CredTrustedProtection ? TRUSTED_PREFIX : PROTECTED_PREFIX,
           PROTECTED_PREFIX_LENGTH * sizeof(WCHAR));
    Base64Encode(Out.pbData, Out.cbData, pszProtectedCredentials + PROTECTED_PREFIX_LENGTH);
    LocalFree(Out.pbData);
    *pcchMaxChars = Required;
    if (ProtectionType)
        *ProtectionType = Type;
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
    PFN_UNPROTECT pUnprotect;
    DATA_BLOB In, Out;
    DWORD Chars, Length, Required;
    BYTE *Data;

    UNREFERENCED_PARAMETER(fAsSelf);

    if (!pszProtectedCredentials || !pcchMaxChars)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Chars = CountChars(pszProtectedCredentials, cchProtectedCredentials);
    if (!IsProtectedString(pszProtectedCredentials, Chars))
    {
        if (!pszCredentials || *pcchMaxChars < Chars)
        {
            *pcchMaxChars = Chars;
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memcpy(pszCredentials, pszProtectedCredentials, Chars * sizeof(WCHAR));
        *pcchMaxChars = Chars;
        SetLastError(ERROR_INVALID_PARAMETER);
        return TRUE;
    }
    if (pszProtectedCredentials[Chars - 1] == 0)
        Chars--;

    Data = Base64Decode(pszProtectedCredentials + PROTECTED_PREFIX_LENGTH, Chars - PROTECTED_PREFIX_LENGTH, &Length);
    if (!Data)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!(pUnprotect = (PFN_UNPROTECT)GetCryptFunction("CryptUnprotectData")))
    {
        HeapFree(GetProcessHeap(), 0, Data);
        SetLastError(ERROR_MOD_NOT_FOUND);
        return FALSE;
    }

    In.cbData = Length;
    In.pbData = Data;
    if (!pUnprotect(&In, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &Out))
    {
        HeapFree(GetProcessHeap(), 0, Data);
        return FALSE;
    }
    HeapFree(GetProcessHeap(), 0, Data);

    Required = Out.cbData / sizeof(WCHAR);
    if (!pszCredentials || *pcchMaxChars < Required)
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
    if (!pszProtectedCredentials || !pProtectionType)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *pProtectionType = ProtectionOfString(pszProtectedCredentials, lstrlenW(pszProtectedCredentials));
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
    if (!pszProtectedCredentials || !pProtectionType)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (lstrlenA(pszProtectedCredentials) <= PROTECTED_PREFIX_LENGTH)
        *pProtectionType = CredUnprotected;
    else if (!memcmp(pszProtectedCredentials, "@@D", PROTECTED_PREFIX_LENGTH))
        *pProtectionType = CredUserProtection;
    else if (!memcmp(pszProtectedCredentials, "@@T", PROTECTED_PREFIX_LENGTH))
        *pProtectionType = CredTrustedProtection;
    else
        *pProtectionType = CredUnprotected;
    return TRUE;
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
