/*
 * PROJECT:     LiberNT Credentials UI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Packing a name and a password into an authentication buffer, and unpacking it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <wincred.h>
#include <psdk/ntsecapi.h>
#include <objbase.h>
#include "logondlg.h"

#define LOGON_SIZE_32       36
#define LOGON_SIZE_64       64

/* what Windows 11 returns for CRED_PACK_GENERIC_CREDENTIALS */
typedef struct _GENERIC_LOGON
{
    ULONG Type;
    GUID Id;
    UNICODE_STRING User;
    UNICODE_STRING Password;
} GENERIC_LOGON, *PGENERIC_LOGON;

static const GUID GenericLogonId = { 0x2A818D91, 0x248E, 0x4AF7, { 0xB2, 0x0F, 0x09, 0xF6, 0xC1, 0xFD, 0x80, 0x76 } };

typedef struct _PART
{
    PCWSTR Text;
    DWORD Chars;
} PART, *PPART;

static BOOL Fail(DWORD Error)
{
    SetLastError(Error);
    return FALSE;
}

static PWSTR Protect(PWSTR Password)
{
    CRED_PROTECTION_TYPE Type;
    DWORD Chars = 0;
    PWSTR Protected;

    if (CredProtectW(FALSE, Password, lstrlenW(Password) + 1, NULL, &Chars, &Type) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER)
    {
        return NULL;
    }
    Protected = HeapAlloc(GetProcessHeap(), 0, Chars * sizeof(WCHAR));
    if (Protected == NULL)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    if (!CredProtectW(FALSE, Password, lstrlenW(Password) + 1, Protected, &Chars, &Type))
    {
        HeapFree(GetProcessHeap(), 0, Protected);
        return NULL;
    }
    return Protected;
}

static BOOL IsProtected(PWSTR Password)
{
    CRED_PROTECTION_TYPE Type = CredUnprotected;

    return CredIsProtectedW(Password, &Type) && Type != CredUnprotected;
}

static PWSTR Unprotect(PWSTR Password, DWORD Chars)
{
    DWORD Needed = 0;
    PWSTR Plain;

    if (CredUnprotectW(FALSE, Password, Chars + 1, NULL, &Needed) || GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return NULL;
    Plain = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (Needed + 1) * sizeof(WCHAR));
    if (Plain == NULL)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    if (!CredUnprotectW(FALSE, Password, Chars + 1, Plain, &Needed))
    {
        HeapFree(GetProcessHeap(), 0, Plain);
        return NULL;
    }
    return Plain;
}

static void FreeSecret(PWSTR Secret)
{
    if (Secret == NULL)
        return;
    SecureZeroMemory(Secret, lstrlenW(Secret) * sizeof(WCHAR));
    HeapFree(GetProcessHeap(), 0, Secret);
}

static BOOL PackGeneric(PCWSTR User, PCWSTR Password, PBYTE Buffer, DWORD *Size)
{
    DWORD UserSize = lstrlenW(User) * sizeof(WCHAR), PasswordSize = lstrlenW(Password) * sizeof(WCHAR);
    DWORD Needed = sizeof(GENERIC_LOGON) + UserSize + PasswordSize;
    GENERIC_LOGON Logon = { 0 };

    if (Buffer == NULL || *Size < Needed)
    {
        *Size = Needed;
        return Fail(ERROR_INSUFFICIENT_BUFFER);
    }
    Logon.Id = GenericLogonId;
    Logon.User.Length = Logon.User.MaximumLength = (USHORT)UserSize;
    Logon.User.Buffer = (PWSTR)(ULONG_PTR)sizeof(Logon);
    Logon.Password.Length = Logon.Password.MaximumLength = (USHORT)PasswordSize;
    Logon.Password.Buffer = (PWSTR)(ULONG_PTR)(sizeof(Logon) + UserSize);
    CopyMemory(Buffer, &Logon, sizeof(Logon));
    CopyMemory(Buffer + sizeof(Logon), User, UserSize);
    CopyMemory(Buffer + sizeof(Logon) + UserSize, Password, PasswordSize);
    return TRUE;
}

static BOOL PackInteractive(BOOL Wide, PCWSTR User, PCWSTR Password, PBYTE Buffer, DWORD *Size)
{
    PCWSTR Separator = wcschr(User, L'\\');
    DWORD Header = Wide ? LOGON_SIZE_64 : LOGON_SIZE_32, Step = Wide ? 16 : 8, At = Wide ? 8 : 4;
    DWORD Needed = Header, Offset = Header, i;
    PART Parts[3];

    Parts[0].Text = Separator != NULL ? User : NULL;
    Parts[0].Chars = Separator != NULL ? (DWORD)(Separator - User) : 0;
    Parts[1].Text = Separator != NULL ? Separator + 1 : User;
    Parts[1].Chars = lstrlenW(Parts[1].Text);
    Parts[2].Text = Password;
    Parts[2].Chars = lstrlenW(Password);
    for (i = 0; i < _countof(Parts); i++)
    {
        if (Parts[i].Text != NULL)
            Needed += (Parts[i].Chars + 1) * sizeof(WCHAR);
    }
    if (Buffer == NULL || *Size < Needed)
    {
        *Size = Needed;
        return Fail(ERROR_INSUFFICIENT_BUFFER);
    }
    ZeroMemory(Buffer, Needed);
    *(UNALIGNED ULONG *)Buffer = KerbInteractiveLogon;
    for (i = 0; i < _countof(Parts); i++, At += Step)
    {
        if (Parts[i].Text == NULL)
            continue;
        *(UNALIGNED USHORT *)(Buffer + At) = (USHORT)(Parts[i].Chars * sizeof(WCHAR));
        *(UNALIGNED USHORT *)(Buffer + At + 2) = (USHORT)((Parts[i].Chars + 1) * sizeof(WCHAR));
        *(UNALIGNED ULONG *)(Buffer + At + Step / 2) = Offset;
        CopyMemory(Buffer + Offset, Parts[i].Text, Parts[i].Chars * sizeof(WCHAR));
        Offset += (Parts[i].Chars + 1) * sizeof(WCHAR);
    }
    *Size = Needed;
    return TRUE;
}

BOOL WINAPI CredPackAuthenticationBufferW(DWORD Flags, PWSTR User, PWSTR Password, PBYTE Buffer, DWORD *Size)
{
    PWSTR Protected = NULL;
    BOOL Result;

    if (User == NULL || Password == NULL || Size == NULL || lstrlenW(User) > CREDUI_MAX_USERNAME_LENGTH ||
        lstrlenW(Password) > CREDUI_MAX_PASSWORD_LENGTH)
    {
        return Fail(ERROR_INVALID_PARAMETER);
    }
    if (Flags & CRED_PACK_GENERIC_CREDENTIALS)
        return PackGeneric(User, Password, Buffer, Size);
    /* TODO: CRED_PACK_ID_PROVIDER_CREDENTIALS, a SEC_WINNT_AUTH_IDENTITY_EX2; refused */
    if (Flags & CRED_PACK_ID_PROVIDER_CREDENTIALS)
        return Fail(ERROR_NOT_SUPPORTED);
    if (Flags & CRED_PACK_PROTECTED_CREDENTIALS)
    {
        Protected = Protect(Password);
        if (Protected == NULL)
            return FALSE;
    }
    Result = PackInteractive(sizeof(PVOID) == 8 && !(Flags & CRED_PACK_WOW_BUFFER), User,
                             Protected != NULL ? Protected : Password, Buffer, Size);
    if (Protected != NULL)
    {
        DWORD Error = GetLastError();

        FreeSecret(Protected);
        SetLastError(Error);
    }
    return Result;
}

static PWSTR CopyPart(const BYTE *Buffer, DWORD Size, ULONG_PTR Offset, USHORT Length)
{
    PWSTR Copy;

    if ((Length % sizeof(WCHAR)) != 0 || (Length != 0 && (Offset > Size || Length > Size - Offset)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    Copy = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Length + sizeof(WCHAR));
    if (Copy == NULL)
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    else if (Length != 0)
        CopyMemory(Copy, Buffer + Offset, Length);
    return Copy;
}

static PWSTR InteractivePart(const BYTE *Buffer, DWORD Size, BOOL Wide, DWORD Index)
{
    DWORD At = Wide ? 8 + Index * 16 : 4 + Index * 8;

    return CopyPart(Buffer, Size, *(const UNALIGNED ULONG *)(Buffer + At + (Wide ? 8 : 4)),
                    *(const UNALIGNED USHORT *)(Buffer + At));
}

static void SetEmpty(PWSTR Text, DWORD *Chars)
{
    if (Text != NULL && Chars != NULL && *Chars != 0)
        Text[0] = UNICODE_NULL;
}

BOOL WINAPI CredUnPackAuthenticationBufferW(DWORD Flags, PVOID Buffer, DWORD Size, PWSTR User, DWORD *UserChars,
                                            PWSTR Domain, DWORD *DomainChars, PWSTR Password, DWORD *PasswordChars)
{
    BOOL Wide = sizeof(PVOID) == 8 && !(Flags & CRED_PACK_WOW_BUFFER), Generic = FALSE, Result = FALSE;
    PWSTR DomainPart = NULL, UserPart = NULL, PasswordPart = NULL, Plain;
    DWORD UserNeeded, PasswordNeeded;

    if (Buffer == NULL || Size < sizeof(ULONG))
        return Fail(ERROR_INVALID_PARAMETER);
    if (*(const UNALIGNED ULONG *)Buffer == KerbInteractiveLogon)
    {
        if (Size < (DWORD)(Wide ? LOGON_SIZE_64 : LOGON_SIZE_32))
            return Fail(ERROR_INVALID_PARAMETER);
        DomainPart = InteractivePart(Buffer, Size, Wide, 0);
        UserPart = InteractivePart(Buffer, Size, Wide, 1);
        PasswordPart = InteractivePart(Buffer, Size, Wide, 2);
    }
    else
    {
        GENERIC_LOGON Logon;

        /* TODO: SEC_WINNT_AUTH_IDENTITY_EX2 buffers; refused */
        if (Size < sizeof(Logon))
            return Fail(ERROR_NOT_SUPPORTED);
        CopyMemory(&Logon, Buffer, sizeof(Logon));
        if (Logon.Type != 0 || !IsEqualGUID(&Logon.Id, &GenericLogonId))
            return Fail(ERROR_NOT_SUPPORTED);
        Generic = TRUE;
        DomainPart = CopyPart(Buffer, Size, 0, 0);
        UserPart = CopyPart(Buffer, Size, (ULONG_PTR)Logon.User.Buffer, Logon.User.Length);
        PasswordPart = CopyPart(Buffer, Size, (ULONG_PTR)Logon.Password.Buffer, Logon.Password.Length);
    }
    if (DomainPart == NULL || UserPart == NULL || PasswordPart == NULL)
        goto Done;
    if (!Generic && (Flags & CRED_PACK_PROTECTED_CREDENTIALS) && IsProtected(PasswordPart))
    {
        Plain = Unprotect(PasswordPart, lstrlenW(PasswordPart));
        if (Plain == NULL)
            goto Done;
        FreeSecret(PasswordPart);
        PasswordPart = Plain;
    }

    /* Windows 11 counts the separator of a name without a domain as well */
    UserNeeded = lstrlenW(UserPart) + 1 + (Generic ? 0 : lstrlenW(DomainPart) + 1);
    PasswordNeeded = lstrlenW(PasswordPart) + 1;
    if ((UserChars != NULL && (User == NULL || *UserChars < UserNeeded)) ||
        (PasswordChars != NULL && (Password == NULL || *PasswordChars < PasswordNeeded)))
    {
        SetEmpty(User, UserChars);
        SetEmpty(Domain, DomainChars);
        SetEmpty(Password, PasswordChars);
        if (DomainChars != NULL)
            *DomainChars = 0;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
    }
    else
    {
        if (User != NULL && UserChars != NULL)
        {
            User[0] = UNICODE_NULL;
            if (DomainPart[0] != UNICODE_NULL)
            {
                lstrcpyW(User, DomainPart);
                lstrcatW(User, L"\\");
            }
            lstrcatW(User, UserPart);
        }
        if (Password != NULL && PasswordChars != NULL)
            lstrcpyW(Password, PasswordPart);
        if (Generic)
        {
            SetEmpty(Domain, DomainChars);
            if (DomainChars != NULL)
                *DomainChars = 0;
        }
        Result = TRUE;
    }
    if (UserChars != NULL)
        *UserChars = UserNeeded;
    if (PasswordChars != NULL)
        *PasswordChars = PasswordNeeded;

Done:
    {
        DWORD Error = GetLastError();

        FreeSecret(PasswordPart);
        if (UserPart != NULL)
            HeapFree(GetProcessHeap(), 0, UserPart);
        if (DomainPart != NULL)
            HeapFree(GetProcessHeap(), 0, DomainPart);
        SetLastError(Error);
    }
    return Result;
}

/* what Windows 11 reports for a generic buffer, which belongs to no package */
#define NO_PACKAGE 255

DWORD WINAPI CredUIPromptForWindowsCredentialsW(PCREDUI_INFOW Info, DWORD Error, ULONG *Package, LPCVOID In, ULONG InSize,
                                                LPVOID *Out, ULONG *OutSize, BOOL *Save, DWORD Flags)
{
    DWORD PackFlags = Flags & CREDUIWIN_GENERIC ? CRED_PACK_GENERIC_CREDENTIALS : CRED_PACK_PROTECTED_CREDENTIALS;
    WCHAR Name[MAX_COMPUTERNAME_LENGTH + 1 + ARRAYSIZE(((PLOGON_PROMPT)0)->User)];
    DWORD Result, Size = 0, Chars;
    PLOGON_PROMPT Prompt;
    PVOID Buffer = NULL;

    if (Package == NULL || Out == NULL || OutSize == NULL)
        return ERROR_INVALID_PARAMETER;
    *Out = NULL;
    *OutSize = 0;
    if (Info != NULL && Info->cbSize != sizeof(*Info))
        return ERROR_GEN_FAILURE;
    if ((Flags & ~CREDUIWIN_VALID_FLAGS) || ((Flags & CREDUIWIN_GENERIC) && (Flags & CREDUIWIN_ENUMERATE_ADMINS)) ||
        ((Flags & CREDUIWIN_CHECKBOX) && Save == NULL) || (In == NULL && InSize != 0))
        return ERROR_INVALID_PARAMETER;

    Prompt = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Prompt));
    if (Prompt == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    if (Info != NULL)
    {
        Prompt->Owner = Info->hwndParent;
        Prompt->Heading = Info->pszCaptionText;
        Prompt->Message = Info->pszMessageText;
    }
    Prompt->Error = Error;
    Prompt->ShowSave = (Flags & CREDUIWIN_CHECKBOX) != 0;
    Prompt->Save = Prompt->ShowSave && *Save;
    if (In != NULL && InSize != 0)
    {
        DWORD UserChars = ARRAYSIZE(Prompt->User), PasswordChars = ARRAYSIZE(Prompt->Password);

        if (!CredUnPackAuthenticationBufferW(CRED_PACK_PROTECTED_CREDENTIALS, (PVOID)In, InSize, Prompt->User, &UserChars,
                                             NULL, NULL, Prompt->Password, &PasswordChars))
        {
            Result = GetLastError();
            goto Done;
        }
        Prompt->KeepUser = (Flags & CREDUIWIN_IN_CRED_ONLY) != 0;
    }
    /* TODO: the lists of accounts of CREDUIWIN_ENUMERATE_ADMINS and CREDUIWIN_ENUMERATE_CURRENT_USER; the user types the name */

    Result = ShowLogonPrompt(Prompt);
    if (Result != NO_ERROR)
        goto Done;

    Name[0] = 0;
    if (!(Flags & CREDUIWIN_GENERIC) && wcschr(Prompt->User, L'\\') == NULL && wcschr(Prompt->User, L'@') == NULL)
    {
        Chars = MAX_COMPUTERNAME_LENGTH + 1;
        if (!GetComputerNameW(Name, &Chars))
        {
            Result = GetLastError();
            goto Done;
        }
        wcscat(Name, L"\\");
    }
    wcscat(Name, Prompt->User);
    if (Flags & CREDUIWIN_PACK_32_WOW)
        PackFlags |= CRED_PACK_WOW_BUFFER;
    if (!CredPackAuthenticationBufferW(PackFlags, Name, Prompt->Password, NULL, &Size) &&
        GetLastError() != ERROR_INSUFFICIENT_BUFFER)
    {
        Result = GetLastError();
        goto Done;
    }
    Buffer = CoTaskMemAlloc(Size);
    if (Buffer == NULL)
    {
        Result = ERROR_NOT_ENOUGH_MEMORY;
        goto Done;
    }
    if (!CredPackAuthenticationBufferW(PackFlags, Name, Prompt->Password, Buffer, &Size))
    {
        Result = GetLastError();
        SecureZeroMemory(Buffer, Size);
        CoTaskMemFree(Buffer);
        goto Done;
    }
    *Out = Buffer;
    *OutSize = Size;
    if (Flags & CREDUIWIN_GENERIC)
        *Package = NO_PACKAGE;
    if (Prompt->ShowSave)
        *Save = Prompt->Save;

Done:
    SecureZeroMemory(Prompt, sizeof(*Prompt));
    HeapFree(GetProcessHeap(), 0, Prompt);
    return Result;
}
