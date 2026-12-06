/*
 * PROJECT:     LiberNT Credentials UI
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Credential prompt on the console
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>
#include <stdlib.h>

#include "windef.h"
#include "winbase.h"
#include "wincon.h"
#include "winnls.h"
#include "winuser.h"
#include "wincred.h"
#include "sspi.h"

#include "wine/debug.h"

#include "credui_resources.h"

WINE_DEFAULT_DEBUG_CHANNEL(credui);

BOOL credui_find_existing_credential(const WCHAR *target, WCHAR *username, ULONG len_username,
                                     WCHAR *password, ULONG len_password);
DWORD credui_keep_credentials(const WCHAR *target, const WCHAR *username, const WCHAR *password, DWORD flags);
HINSTANCE credui_instance(void);

#define LINE_CHARS (CREDUI_MAX_USERNAME_LENGTH + 2)

#define CMDLINE_FLAGS (CREDUI_FLAGS_INCORRECT_PASSWORD | CREDUI_FLAGS_DO_NOT_PERSIST | \
                       CREDUI_FLAGS_REQUEST_ADMINISTRATOR | CREDUI_FLAGS_EXCLUDE_CERTIFICATES | \
                       CREDUI_FLAGS_SHOW_SAVE_CHECK_BOX | CREDUI_FLAGS_REQUIRE_SMARTCARD | \
                       CREDUI_FLAGS_PASSWORD_ONLY_OK | CREDUI_FLAGS_VALIDATE_USERNAME | \
                       CREDUI_FLAGS_COMPLETE_USERNAME | CREDUI_FLAGS_PERSIST | CREDUI_FLAGS_SERVER_CREDENTIAL | \
                       CREDUI_FLAGS_EXPECT_CONFIRMATION | CREDUI_FLAGS_GENERIC_CREDENTIALS | \
                       CREDUI_FLAGS_USERNAME_TARGET_CREDENTIALS | CREDUI_FLAGS_KEEP_USERNAME)

static
VOID
Print(
    _In_ HANDLE Output,
    _In_ UINT Id,
    _In_opt_ const WCHAR *First,
    _In_opt_ const WCHAR *Second)
{
    WCHAR Format[256], Text[2 * LINE_CHARS + 256];
    DWORD Written;
    int Length;

    if (!LoadStringW(credui_instance(), Id, Format, ARRAYSIZE(Format)))
        return;
    Length = _snwprintf(Text, ARRAYSIZE(Text) - 1, Format, First, Second);
    if (Length < 0)
        Length = ARRAYSIZE(Text) - 1;
    Text[Length] = 0;
    WriteConsoleW(Output, Text, Length, &Written, NULL);
}

static
BOOL
ReadLine(
    _In_ HANDLE Input,
    _In_ HANDLE Output,
    _In_ BOOL Echo,
    _Out_writes_(LINE_CHARS) WCHAR *Line)
{
    DWORD Mode, Read = 0, Written;
    BOOL Ok;

    if (!GetConsoleMode(Input, &Mode))
        return FALSE;
    SetConsoleMode(Input, ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT | (Echo ? ENABLE_ECHO_INPUT : 0));
    Ok = ReadConsoleW(Input, Line, LINE_CHARS - 1, &Read, NULL);
    SetConsoleMode(Input, Mode);
    if (!Echo)
        WriteConsoleW(Output, L"\r\n", 2, &Written, NULL);
    if (!Ok)
        return FALSE;
    Line[Read] = 0;
    while (Read && (Line[Read - 1] == L'\r' || Line[Read - 1] == L'\n'))
        Line[--Read] = 0;
    return TRUE;
}

static
BOOL
ValidUserName(
    _In_ const WCHAR *Name)
{
    WCHAR User[LINE_CHARS], Domain[LINE_CHARS];

    return !wcspbrk(Name, L"\\@") || !CredUIParseUserNameW(Name, User, ARRAYSIZE(User), Domain, ARRAYSIZE(Domain));
}

static
DWORD
ComposeUserName(
    _In_ const WCHAR *Target,
    _In_ const WCHAR *Name,
    _In_ DWORD Flags,
    _Out_writes_(Size) WCHAR *Full,
    _In_ SIZE_T Size)
{
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD ComputerLength = ARRAYSIZE(Computer);
    const WCHAR *Domain = Target;

    if ((Flags & CREDUI_FLAGS_GENERIC_CREDENTIALS) || wcschr(Name, L'\\') || wcschr(Name, L'@'))
    {
        lstrcpynW(Full, Name, (int)Size);
        return ERROR_SUCCESS;
    }
    if (wcschr(Target, L'*') && GetComputerNameW(Computer, &ComputerLength))
        Domain = Computer;
    _snwprintf(Full, Size - 1, L"%s\\%s", Domain, Name);
    Full[Size - 1] = 0;
    return *Domain ? ERROR_SUCCESS : ERROR_BAD_USERNAME;
}

DWORD WINAPI CredUICmdLinePromptForCredentialsW(PCWSTR TargetName, PCtxtHandle Reserved, DWORD AuthError,
                                                PWSTR UserName, ULONG UserNameMaxChars, PWSTR Password,
                                                ULONG PasswordMaxChars, PBOOL Save, DWORD Flags)
{
    WCHAR Name[LINE_CHARS], Secret[LINE_CHARS], Line[LINE_CHARS], Full[2 * LINE_CHARS];
    WCHAR Existing[LINE_CHARS], ExistingSecret[LINE_CHARS];
    HANDLE Input = GetStdHandle(STD_INPUT_HANDLE), Output = GetStdHandle(STD_OUTPUT_HANDLE);
    BOOL Prefilled, Offered = FALSE, Keep = FALSE;
    DWORD Result;

    TRACE("%s, %p, %lu, %p, %lu, %p, %lu, %p, %#lx\n", debugstr_w(TargetName), Reserved, AuthError, UserName,
          UserNameMaxChars, Password, PasswordMaxChars, Save, Flags);

    if (!TargetName || !UserName || !Password)
        return ERROR_INVALID_PARAMETER;
    if ((Flags & ~CMDLINE_FLAGS) ||
        !(Flags & CREDUI_FLAGS_EXCLUDE_CERTIFICATES) == !(Flags & CREDUI_FLAGS_REQUIRE_SMARTCARD) ||
        ((Flags & CREDUI_FLAGS_DO_NOT_PERSIST) && (Flags & CREDUI_FLAGS_PERSIST)))
    {
        return ERROR_INVALID_FLAGS;
    }
    if (Flags & CREDUI_FLAGS_REQUIRE_SMARTCARD)
    {
        FIXME("smart card credentials are not prompted for\n");
        if (UserNameMaxChars)
            UserName[0] = 0;
        if (PasswordMaxChars)
            Password[0] = 0;
        return ERROR_CANCELLED;
    }

    Prefilled = UserNameMaxChars && *UserName;
    if (Prefilled)
    {
        lstrcpynW(Name, UserName, ARRAYSIZE(Name));
    }
    else
    {
        Existing[0] = 0;
        if ((Flags & CREDUI_FLAGS_DO_NOT_PERSIST) ||
            !credui_find_existing_credential(TargetName, Existing, ARRAYSIZE(Existing), ExistingSecret,
                                             ARRAYSIZE(ExistingSecret)))
        {
            Existing[0] = 0;
        }
        SecureZeroMemory(ExistingSecret, sizeof(ExistingSecret));
        for (;;)
        {
            if (*Existing)
                Print(Output, IDS_CMDLINE_EXISTING, Existing, TargetName);
            else
                Print(Output, IDS_CMDLINE_USERNAME, TargetName, NULL);
            if (!ReadLine(Input, Output, TRUE, Line))
                return ERROR_CANCELLED;
            if (!*Line)
            {
                if (!*Existing)
                    return ERROR_CANCELLED;
                wcscpy(Line, Existing);
                Offered = TRUE;
            }
            if ((Flags & CREDUI_FLAGS_GENERIC_CREDENTIALS) || ValidUserName(Line))
                break;
            Print(Output, IDS_CMDLINE_INVALID_USER, NULL, NULL);
        }
        wcscpy(Name, Line);
    }

    if (Prefilled || Offered)
        Print(Output, IDS_CMDLINE_USER_PASSWORD, Name, TargetName);
    else
        Print(Output, IDS_CMDLINE_PASSWORD, TargetName, NULL);
    if (!ReadLine(Input, Output, FALSE, Secret))
        return ERROR_CANCELLED;

    Result = ComposeUserName(TargetName, Name, Flags, Full, ARRAYSIZE(Full));
    if (wcslen(Full) >= UserNameMaxChars)
    {
        if (UserNameMaxChars)
            UserName[0] = 0;
        SecureZeroMemory(Secret, sizeof(Secret));
        return ERROR_INVALID_PARAMETER;
    }
    wcscpy(UserName, Full);
    if (wcslen(Secret) >= PasswordMaxChars)
    {
        if (PasswordMaxChars)
            Password[0] = 0;
        SecureZeroMemory(Secret, sizeof(Secret));
        return ERROR_INVALID_PARAMETER;
    }
    wcscpy(Password, Secret);
    SecureZeroMemory(Secret, sizeof(Secret));
    if (Result)
        return Result;

    if (Flags & CREDUI_FLAGS_PERSIST)
    {
        Keep = TRUE;
    }
    else if (!(Flags & CREDUI_FLAGS_DO_NOT_PERSIST))
    {
        for (;;)
        {
            Print(Output, IDS_CMDLINE_SAVE, NULL, NULL);
            if (!ReadLine(Input, Output, TRUE, Line))
                break;
            if (Line[0] == L'y' || Line[0] == L'Y' || Line[0] == L'n' || Line[0] == L'N')
            {
                Keep = Line[0] == L'y' || Line[0] == L'Y';
                break;
            }
        }
    }
    if (Save)
        *Save = Keep;
    if (!Keep)
        return ERROR_SUCCESS;
    return credui_keep_credentials(TargetName, UserName, Password, Flags);
}

static
WCHAR *
ToWide(
    _In_opt_ const char *Ansi)
{
    WCHAR *Wide;
    int Length;

    if (!Ansi)
        return NULL;
    Length = MultiByteToWideChar(CP_ACP, 0, Ansi, -1, NULL, 0);
    if ((Wide = malloc(Length * sizeof(WCHAR))))
        MultiByteToWideChar(CP_ACP, 0, Ansi, -1, Wide, Length);
    return Wide;
}

static
DWORD
ToAnsi(
    _In_ const WCHAR *Wide,
    _Out_writes_(Size) char *Ansi,
    _In_ ULONG Size)
{
    int Length = WideCharToMultiByte(CP_ACP, 0, Wide, -1, NULL, 0, NULL, NULL);

    if (!Size || Length > (int)Size)
    {
        if (Size)
            Ansi[0] = 0;
        return ERROR_INSUFFICIENT_BUFFER;
    }
    WideCharToMultiByte(CP_ACP, 0, Wide, -1, Ansi, Size, NULL, NULL);
    return ERROR_SUCCESS;
}

DWORD WINAPI CredUICmdLinePromptForCredentialsA(PCSTR TargetName, PCtxtHandle Reserved, DWORD AuthError,
                                                PSTR UserName, ULONG UserNameMaxChars, PSTR Password,
                                                ULONG PasswordMaxChars, PBOOL Save, DWORD Flags)
{
    WCHAR *Target = NULL, *User = NULL, *Secret = NULL;
    DWORD Result = ERROR_OUTOFMEMORY;

    if (!TargetName || !UserName || !Password)
        return ERROR_INVALID_PARAMETER;
    if (!(Target = ToWide(TargetName)) || !(User = calloc(max(UserNameMaxChars, 1), sizeof(WCHAR))) ||
        !(Secret = calloc(max(PasswordMaxChars, 1), sizeof(WCHAR))))
    {
        goto done;
    }
    if (UserNameMaxChars && *UserName)
        MultiByteToWideChar(CP_ACP, 0, UserName, -1, User, UserNameMaxChars);
    Result = CredUICmdLinePromptForCredentialsW(Target, Reserved, AuthError, User, UserNameMaxChars, Secret,
                                                PasswordMaxChars, Save, Flags);
    if (UserNameMaxChars && ToAnsi(User, UserName, UserNameMaxChars) && !Result)
        Result = ERROR_INVALID_PARAMETER;
    if (PasswordMaxChars && ToAnsi(Secret, Password, PasswordMaxChars) && !Result)
        Result = ERROR_INVALID_PARAMETER;
    SecureZeroMemory(Secret, max(PasswordMaxChars, 1) * sizeof(WCHAR));
done:
    free(Target);
    free(User);
    free(Secret);
    return Result;
}

DWORD WINAPI CredUIConfirmCredentialsA(PCSTR TargetName, BOOL Confirm)
{
    WCHAR *Target;
    DWORD Result;

    if (!TargetName)
        return ERROR_NOT_FOUND;
    if (!(Target = ToWide(TargetName)))
        return ERROR_OUTOFMEMORY;
    Result = CredUIConfirmCredentialsW(Target, Confirm);
    free(Target);
    return Result;
}

DWORD WINAPI CredUIParseUserNameA(PCSTR UserName, PSTR User, ULONG UserMaxChars, PSTR Domain, ULONG DomainMaxChars)
{
    WCHAR *Name, *WideUser = NULL, *WideDomain = NULL;
    DWORD Result = ERROR_OUTOFMEMORY;

    if (!UserName || !User || !UserMaxChars || !Domain || !DomainMaxChars)
        return ERROR_INVALID_PARAMETER;
    if (!(Name = ToWide(UserName)) || !(WideUser = calloc(UserMaxChars, sizeof(WCHAR))) ||
        !(WideDomain = calloc(DomainMaxChars, sizeof(WCHAR))))
    {
        goto done;
    }
    Result = CredUIParseUserNameW(Name, WideUser, UserMaxChars, WideDomain, DomainMaxChars);
    if (!Result)
        Result = ToAnsi(WideUser, User, UserMaxChars);
    if (!Result)
        Result = ToAnsi(WideDomain, Domain, DomainMaxChars);
done:
    free(Name);
    free(WideUser);
    free(WideDomain);
    return Result;
}
