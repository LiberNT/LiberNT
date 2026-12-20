/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the command line credential prompt
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <apitest.h>
#include <wincred.h>

#define EXCLUDE CREDUI_FLAGS_EXCLUDE_CERTIFICATES
#define NO_SAVE (CREDUI_FLAGS_EXCLUDE_CERTIFICATES | CREDUI_FLAGS_DO_NOT_PERSIST)

static HANDLE Input, Screen;
static WCHAR Lines[16][256];
static ULONG LineCount;
static SHORT ScreenWidth;

static VOID Type(PCWSTR Text)
{
    INPUT_RECORD Records[512];
    DWORD Count = 0, Written;
    WCHAR Char;

    FlushConsoleInputBuffer(Input);
    for (; *Text && Count + 2 <= ARRAYSIZE(Records); Text++)
    {
        Char = *Text == L'\n' ? L'\r' : *Text;
        ZeroMemory(&Records[Count], sizeof(Records[Count]));
        Records[Count].EventType = KEY_EVENT;
        Records[Count].Event.KeyEvent.bKeyDown = TRUE;
        Records[Count].Event.KeyEvent.wRepeatCount = 1;
        Records[Count].Event.KeyEvent.uChar.UnicodeChar = Char;
        Records[Count].Event.KeyEvent.wVirtualKeyCode = Char == L'\r' ? VK_RETURN : LOBYTE(VkKeyScanW(Char));
        Records[Count + 1] = Records[Count];
        Records[Count + 1].Event.KeyEvent.bKeyDown = FALSE;
        Count += 2;
    }
    WriteConsoleInputW(Input, Records, Count, &Written);
}

static VOID ClearScreen(VOID)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    COORD Origin = { 0, 0 };
    DWORD Written;

    GetConsoleScreenBufferInfo(Screen, &Info);
    FillConsoleOutputCharacterW(Screen, L' ', Info.dwSize.X * Info.dwSize.Y, Origin, &Written);
    SetConsoleCursorPosition(Screen, Origin);
}

static VOID ReadScreen(VOID)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    WCHAR Line[512];
    DWORD Read;
    COORD Where;
    SHORT Row;

    LineCount = 0;
    GetConsoleScreenBufferInfo(Screen, &Info);
    ScreenWidth = Info.dwSize.X;
    for (Row = 0; Row <= Info.dwCursorPosition.Y && LineCount < ARRAYSIZE(Lines); Row++)
    {
        Where.X = 0;
        Where.Y = Row;
        ReadConsoleOutputCharacterW(Screen, Line, min(Info.dwSize.X, (SHORT)ARRAYSIZE(Line) - 1), Where, &Read);
        while (Read && Line[Read - 1] == L' ')
            Read--;
        Line[Read] = 0;
        if (Read)
            lstrcpynW(Lines[LineCount++], Line, ARRAYSIZE(Lines[0]));
    }
}

static DWORD Prompt(PCWSTR Target, DWORD AuthError, PCWSTR Typed, PWSTR User, ULONG UserChars, PWSTR Password,
                    ULONG PasswordChars, PBOOL Save, DWORD Flags)
{
    HANDLE Output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD Result;

    Type(Typed);
    ClearScreen();
    SetStdHandle(STD_OUTPUT_HANDLE, Screen);
    Result = CredUICmdLinePromptForCredentialsW(Target, NULL, AuthError, User, UserChars, Password, PasswordChars, Save,
                                                Flags);
    SetStdHandle(STD_OUTPUT_HANDLE, Output);
    ReadScreen();
    return Result;
}

static VOID CheckScreen(PCSTR What, PCWSTR Expected)
{
    WCHAR Text[1024] = L"";
    ULONG i;

    for (i = 0; i < LineCount; i++)
    {
        if (i && wcslen(Lines[i - 1]) < (SIZE_T)ScreenWidth)
            wcscat(Text, L" ");
        wcscat(Text, Lines[i]);
    }
    ok(!wcscmp(Text, Expected), "%s: screen [%ls]\n", What, Text);
}

static VOID CheckResult(PCSTR What, PCWSTR Target, DWORD AuthError, PCWSTR Prefilled, PCWSTR Typed, DWORD Flags,
                        DWORD ExpectedResult, PCWSTR ExpectedUser, PCWSTR ExpectedPassword, BOOL ExpectedSave)
{
    WCHAR User[128], Password[64];
    BOOL Save = 7;
    DWORD Result;

    wcscpy(User, Prefilled);
    wcscpy(Password, L"zz");
    Result = Prompt(Target, AuthError, Typed, User, ARRAYSIZE(User), Password, ARRAYSIZE(Password), &Save, Flags);
    ok(Result == ExpectedResult, "%s: %lu\n", What, Result);
    ok(!wcscmp(User, ExpectedUser), "%s: user [%ls]\n", What, User);
    ok(!wcscmp(Password, ExpectedPassword), "%s: password [%ls]\n", What, Password);
    ok(Save == ExpectedSave, "%s: save %d\n", What, Save);
}

static VOID TestPrompts(VOID)
{
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1], Expected[64];
    DWORD Length = ARRAYSIZE(Computer);

    CheckResult("basic", L"srv", 0, L"", L"alice\nsecret\n", NO_SAVE, ERROR_SUCCESS, L"srv\\alice", L"secret", FALSE);
    CheckScreen("basic", L"Enter the user name for 'srv': alice Enter the password for srv:");
    CheckResult("invalid name", L"srv", 0, L"", L"\\carl\ncarl\ncpass\n", NO_SAVE, ERROR_SUCCESS, L"srv\\carl", L"cpass",
                FALSE);
    CheckScreen("invalid name", L"Enter the user name for 'srv': \\carl Invalid user name. Examples of valid user names are "
                L"\"username@domain\" and \"domain\\username\". Enter the user name for 'srv': carl Enter the password for srv:");
    CheckResult("dot name", L"srv", 0, L"", L".\\alice\nann\napass\n", NO_SAVE, ERROR_SUCCESS, L"srv\\ann", L"apass",
                FALSE);
    CheckResult("domain only", L"srv", 0, L"", L"dom\\\nbea\nbpass\n", NO_SAVE, ERROR_SUCCESS, L"srv\\bea", L"bpass",
                FALSE);
    CheckResult("trailing at", L"srv", 0, L"", L"alice@\ncat\ncpass\n", NO_SAVE, ERROR_SUCCESS, L"srv\\cat", L"cpass",
                FALSE);
    CheckResult("prefilled", L"srv", 0, L"fay", L"fpass\n", NO_SAVE, ERROR_SUCCESS, L"srv\\fay", L"fpass", FALSE);
    CheckScreen("prefilled", L"Enter the password for 'fay' to connect to 'srv':");
    CheckResult("prefilled domain", L"srv", 0, L"dom\\bob", L"bpass\n", NO_SAVE, ERROR_SUCCESS, L"dom\\bob", L"bpass",
                FALSE);
    CheckResult("logon failure", L"srv", ERROR_LOGON_FAILURE, L"dan", L"dpass\n", NO_SAVE, ERROR_SUCCESS, L"srv\\dan",
                L"dpass", FALSE);
    CheckResult("upn", L"srv", 0, L"", L"alice@corp.example\napass\n", NO_SAVE, ERROR_SUCCESS, L"alice@corp.example",
                L"apass", FALSE);
    CheckResult("dotted target", L"srv.example.com", 0, L"", L"alice\napass\n", NO_SAVE, ERROR_SUCCESS,
                L"srv.example.com\\alice", L"apass", FALSE);
    CheckResult("spaces", L"srv", 0, L"", L"  ollie  \nopass\n", NO_SAVE, ERROR_SUCCESS, L"srv\\  ollie  ", L"opass",
                FALSE);
    CheckResult("empty password", L"srv", 0, L"", L"ned\n\n", NO_SAVE, ERROR_SUCCESS, L"srv\\ned", L"", FALSE);
    CheckResult("generic", L"gen", 0, L"", L"gus\ngpass\n", NO_SAVE | CREDUI_FLAGS_GENERIC_CREDENTIALS, ERROR_SUCCESS,
                L"gus", L"gpass", FALSE);
    CheckResult("generic dot name", L"gen", 0, L"", L".\\alice\napass\n", NO_SAVE | CREDUI_FLAGS_GENERIC_CREDENTIALS,
                ERROR_SUCCESS, L".\\alice", L"apass", FALSE);
    CheckResult("empty name", L"srv", 0, L"", L"\n", NO_SAVE, ERROR_CANCELLED, L"", L"zz", 7);
    CheckScreen("empty name", L"Enter the user name for 'srv':");
    CheckResult("empty target", L"", 0, L"", L"mo\nmpass\n", NO_SAVE, ERROR_BAD_USERNAME, L"\\mo", L"mpass", 7);
    CheckResult("smart card", L"srv", 0, L"", L"lou\nlpass\n", CREDUI_FLAGS_REQUIRE_SMARTCARD | CREDUI_FLAGS_DO_NOT_PERSIST,
                ERROR_CANCELLED, L"", L"", 7);
    GetComputerNameW(Computer, &Length);
    wcscpy(Expected, Computer);
    wcscat(Expected, L"\\alice");
    CheckResult("wildcard target", L"*.example.com", 0, L"", L"alice\napass\n", NO_SAVE, ERROR_SUCCESS, Expected,
                L"apass", FALSE);
}

static VOID TestArguments(VOID)
{
    static const DWORD BadFlags[] =
    {
        0, CREDUI_FLAGS_DO_NOT_PERSIST, CREDUI_FLAGS_GENERIC_CREDENTIALS | CREDUI_FLAGS_DO_NOT_PERSIST,
        EXCLUDE | CREDUI_FLAGS_REQUIRE_CERTIFICATE, EXCLUDE | 0x20, EXCLUDE | CREDUI_FLAGS_ALWAYS_SHOW_UI,
        EXCLUDE | CREDUI_FLAGS_REQUIRE_SMARTCARD, EXCLUDE | 0x2000, EXCLUDE | 0x8000, EXCLUDE | 0x10000,
        EXCLUDE | 0x200000, EXCLUDE | 0x40000000, NO_SAVE | CREDUI_FLAGS_PERSIST,
    };
    WCHAR User[8], Password[8];
    BOOL Save;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(BadFlags); i++)
    {
        User[0] = 0;
        ok(Prompt(L"srv", 0, L"u\np\n", User, ARRAYSIZE(User), Password, ARRAYSIZE(Password), &Save, BadFlags[i]) ==
           ERROR_INVALID_FLAGS, "flags %#lx\n", BadFlags[i]);
    }
    ok(Prompt(NULL, 0, L"u\np\n", User, ARRAYSIZE(User), Password, ARRAYSIZE(Password), &Save, NO_SAVE) ==
       ERROR_INVALID_PARAMETER, "no target\n");
    ok(Prompt(L"srv", 0, L"u\np\n", NULL, ARRAYSIZE(User), Password, ARRAYSIZE(Password), &Save, NO_SAVE) ==
       ERROR_INVALID_PARAMETER, "no user buffer\n");
    ok(Prompt(L"srv", 0, L"u\np\n", User, ARRAYSIZE(User), NULL, ARRAYSIZE(Password), &Save, NO_SAVE) ==
       ERROR_INVALID_PARAMETER, "no password buffer\n");

    User[0] = 0;
    ok(Prompt(L"srv", 0, L"abc\npw\n", User, 8, Password, 8, &Save, NO_SAVE) == ERROR_SUCCESS &&
       !wcscmp(User, L"srv\\abc"), "name that fits: %ls\n", User);
    User[0] = 0;
    ok(Prompt(L"srv", 0, L"abcd\npw\n", User, 8, Password, 8, &Save, NO_SAVE) == ERROR_INVALID_PARAMETER && !User[0],
       "name too long: %ls\n", User);
    User[0] = 0;
    ok(Prompt(L"srv", 0, L"u\n1234567\n", User, 8, Password, 8, &Save, NO_SAVE) == ERROR_SUCCESS &&
       !wcscmp(Password, L"1234567"), "password that fits\n");
    User[0] = 0;
    ok(Prompt(L"srv", 0, L"u\n12345678\n", User, 8, Password, 8, &Save, NO_SAVE) == ERROR_INVALID_PARAMETER &&
       !wcscmp(User, L"srv\\u"), "password too long: %ls\n", User);
    User[0] = 0;
    ok(Prompt(L"srv", 0, L"u\npw\n", User, 0, Password, 8, &Save, NO_SAVE) == ERROR_INVALID_PARAMETER, "no user room\n");
    User[0] = 0;
    ok(Prompt(L"srv", 0, L"u\npw\n", User, 8, Password, 0, &Save, NO_SAVE) == ERROR_INVALID_PARAMETER,
       "no password room\n");
}

static VOID CheckCredential(PCSTR What, PCWSTR Target, DWORD Type, PCWSTR UserName, PCWSTR Blob)
{
    PCREDENTIALW Credential;

    if (!UserName)
    {
        ok(!CredReadW(Target, Type, 0, &Credential) && GetLastError() == ERROR_NOT_FOUND, "%s: saved\n", What);
        return;
    }
    ok(CredReadW(Target, Type, 0, &Credential), "%s: not saved, %lu\n", What, GetLastError());
    if (!Credential)
        return;
    ok(Credential->Type == Type && Credential->Persist == CRED_PERSIST_ENTERPRISE && !Credential->Flags &&
       !wcscmp(Credential->UserName, UserName) && !wcscmp(Credential->TargetName, Target),
       "%s: type %lu persist %lu flags %#lx user %ls\n", What, Credential->Type, Credential->Persist,
       Credential->Flags, Credential->UserName);
    if (Blob)
        ok(Credential->CredentialBlobSize == wcslen(Blob) * sizeof(WCHAR) &&
           !memcmp(Credential->CredentialBlob, Blob, Credential->CredentialBlobSize), "%s: blob\n", What);
    CredFree(Credential);
    CredDeleteW(Target, Type, 0);
}

static VOID TestSave(VOID)
{
    WCHAR User[64], Password[64];
    CREDENTIALW Credential;
    DWORD Result;

    CheckResult("save", L"LiberNTSave", 0, L"", L"bob\nbpass\nx\ny\n", EXCLUDE, ERROR_SUCCESS, L"LiberNTSave\\bob",
                L"bpass", TRUE);
    CheckScreen("save", L"Enter the user name for 'LiberNTSave': bob Enter the password for LiberNTSave: Remember this password? (Y/N)x Remember this password? (Y/N)y");
    CheckCredential("save", L"LiberNTSave", CRED_TYPE_DOMAIN_PASSWORD, L"LiberNTSave\\bob", NULL);
    CheckResult("save upper", L"LiberNTSave", 0, L"", L"ida\nipass\nYES\n", EXCLUDE, ERROR_SUCCESS, L"LiberNTSave\\ida",
                L"ipass", TRUE);
    CheckCredential("save upper", L"LiberNTSave", CRED_TYPE_DOMAIN_PASSWORD, L"LiberNTSave\\ida", NULL);
    CheckResult("do not save", L"LiberNTSave", 0, L"", L"joe\njpass\nn\n", EXCLUDE, ERROR_SUCCESS, L"LiberNTSave\\joe",
                L"jpass", FALSE);
    CheckCredential("do not save", L"LiberNTSave", CRED_TYPE_DOMAIN_PASSWORD, NULL, NULL);
    CheckResult("persist", L"LiberNTSave", 0, L"", L"kim\nkpass\n", EXCLUDE | CREDUI_FLAGS_PERSIST, ERROR_SUCCESS,
                L"LiberNTSave\\kim", L"kpass", TRUE);
    CheckScreen("persist", L"Enter the user name for 'LiberNTSave': kim Enter the password for LiberNTSave:");
    CheckCredential("persist", L"LiberNTSave", CRED_TYPE_DOMAIN_PASSWORD, L"LiberNTSave\\kim", NULL);
    CheckResult("generic save", L"LiberNTGeneric", 0, L"", L"rob\nrpass\ny\n", EXCLUDE | CREDUI_FLAGS_GENERIC_CREDENTIALS,
                ERROR_SUCCESS, L"rob", L"rpass", TRUE);
    CheckCredential("generic save", L"LiberNTGeneric", CRED_TYPE_GENERIC, L"rob", L"rpass");

    User[0] = 0;
    Result = Prompt(L"LiberNTSave", 0, L"eve\nepass\ny\n", User, ARRAYSIZE(User), Password, ARRAYSIZE(Password), NULL,
                    EXCLUDE);
    ok(Result == ERROR_SUCCESS && !wcscmp(User, L"LiberNTSave\\eve"), "no save pointer: %lu\n", Result);
    CheckScreen("no save pointer", L"Enter the user name for 'LiberNTSave': eve Enter the password for LiberNTSave: Remember this password? (Y/N)y");
    CheckCredential("no save pointer", L"LiberNTSave", CRED_TYPE_DOMAIN_PASSWORD, L"LiberNTSave\\eve", NULL);

    CheckResult("confirmation", L"LiberNTConfirm", 0, L"", L"gus\ngpass\ny\n", EXCLUDE | CREDUI_FLAGS_EXPECT_CONFIRMATION,
                ERROR_SUCCESS, L"LiberNTConfirm\\gus", L"gpass", TRUE);
    CheckCredential("before confirmation", L"LiberNTConfirm", CRED_TYPE_DOMAIN_PASSWORD, NULL, NULL);
    ok(CredUIConfirmCredentialsA("LiberNTConfirm", TRUE) == ERROR_SUCCESS, "confirm\n");
    CheckCredential("confirmed", L"LiberNTConfirm", CRED_TYPE_DOMAIN_PASSWORD, L"LiberNTConfirm\\gus", NULL);
    ok(CredUIConfirmCredentialsA("LiberNTConfirm", TRUE) == ERROR_NOT_FOUND, "confirm twice\n");

    ZeroMemory(&Credential, sizeof(Credential));
    Credential.Type = CRED_TYPE_DOMAIN_PASSWORD;
    Credential.TargetName = (PWSTR)L"LiberNTExisting";
    Credential.UserName = (PWSTR)L"dom\\saved";
    Credential.CredentialBlob = (BYTE *)L"old";
    Credential.CredentialBlobSize = 6;
    Credential.Persist = CRED_PERSIST_ENTERPRISE;
    ok(CredWriteW(&Credential, 0), "CredWrite: %lu\n", GetLastError());
    CheckResult("not offered without saving", L"LiberNTExisting", 0, L"", L"\n", NO_SAVE, ERROR_CANCELLED, L"", L"zz", 7);
    CheckScreen("not offered without saving", L"Enter the user name for 'LiberNTExisting':");
    CheckResult("offered", L"LiberNTExisting", 0, L"", L"\nopass\nn\n", EXCLUDE, ERROR_SUCCESS, L"dom\\saved",
                L"opass", FALSE);
    CheckScreen("offered", L"To connect dom\\saved to LiberNTExisting, press ENTER, or type a new user name: "
                L"Enter the password for 'dom\\saved' to connect to 'LiberNTExisting': Remember this password? (Y/N)n");
    CheckCredential("kept after no", L"LiberNTExisting", CRED_TYPE_DOMAIN_PASSWORD, L"dom\\saved", NULL);
    ok(CredWriteW(&Credential, 0), "CredWrite: %lu\n", GetLastError());
    CheckResult("offer declined", L"LiberNTExisting", 0, L"", L"hal\nhpass\nn\n", EXCLUDE, ERROR_SUCCESS,
                L"LiberNTExisting\\hal", L"hpass", FALSE);
    CheckScreen("offer declined", L"To connect dom\\saved to LiberNTExisting, press ENTER, or type a new user name: hal "
                L"Enter the password for LiberNTExisting: Remember this password? (Y/N)n");
    CredDeleteW(L"LiberNTExisting", CRED_TYPE_DOMAIN_PASSWORD, 0);
    CheckResult("deleted", L"LiberNTExisting", 0, L"", L"\n", EXCLUDE, ERROR_CANCELLED, L"", L"zz", 7);
    CheckScreen("deleted", L"Enter the user name for 'LiberNTExisting':");
}

static VOID TestAnsi(VOID)
{
    char User[64] = "", Password[64], Name[16], Domain[16];
    BOOL Save = 7;
    DWORD Result;

    Type(L"alice\nsecret\n");
    Result = CredUICmdLinePromptForCredentialsA("srv", NULL, 0, User, sizeof(User), Password, sizeof(Password), &Save,
                                                NO_SAVE);
    ok(Result == ERROR_SUCCESS && !strcmp(User, "srv\\alice") && !strcmp(Password, "secret") && !Save,
       "ANSI prompt: %lu %s\n", Result, User);
    ok(CredUIParseUserNameA("dom\\user", Name, sizeof(Name), Domain, sizeof(Domain)) == ERROR_SUCCESS &&
       !strcmp(Name, "user") && !strcmp(Domain, "dom"), "parse domain\\user\n");
    {
        static const struct
        {
            PCWSTR Name;
            ULONG UserChars, DomainChars;
            DWORD Result;
            PCWSTR User, Domain;
        } Parses[] =
        {
            { L"user@dom.example", 64, 64, ERROR_SUCCESS, L"user@dom.example", L"" },
            { L"a@b@c", 64, 64, ERROR_SUCCESS, L"a@b@c", L"" },
            { L"dom\\a@b", 64, 64, ERROR_SUCCESS, L"a@b", L"dom" },
            { L"plain", 64, 64, ERROR_INVALID_ACCOUNT_NAME, L"", L"" },
            { L"\\x", 64, 64, ERROR_INVALID_ACCOUNT_NAME, L"", L"" },
            { L"alice@", 64, 64, ERROR_INVALID_ACCOUNT_NAME, L"", L"" },
            { L"@dom", 64, 64, ERROR_INVALID_ACCOUNT_NAME, L"", L"" },
            { L"dom\\", 64, 64, ERROR_INVALID_ACCOUNT_NAME, L"", L"" },
            { L".\\x", 64, 64, ERROR_INVALID_ACCOUNT_NAME, L"", L"" },
            { L"a\\b\\c", 64, 64, ERROR_INVALID_ACCOUNT_NAME, L"", L"" },
            { L"u@d", 4, 1, ERROR_SUCCESS, L"u@d", L"" },
            { L"u@d", 3, 1, ERROR_INSUFFICIENT_BUFFER, L"", L"" },
            { L"dom\\u", 2, 4, ERROR_SUCCESS, L"u", L"dom" },
            { L"dom\\u", 2, 3, ERROR_INSUFFICIENT_BUFFER, L"u", L"" },
        };
        WCHAR WideName[64], WideDomain[64];
        char BigName[64], BigDomain[64];
        ULONG i;

        for (i = 0; i < ARRAYSIZE(Parses); i++)
        {
            WideName[0] = WideDomain[0] = L'#';
            Result = CredUIParseUserNameW(Parses[i].Name, WideName, Parses[i].UserChars, WideDomain,
                                          Parses[i].DomainChars);
            ok(Result == Parses[i].Result && !wcscmp(WideName, Parses[i].User) && !wcscmp(WideDomain, Parses[i].Domain),
               "parse %ls: %lu [%ls] [%ls]\n", Parses[i].Name, Result, WideName, WideDomain);
        }
        ok(CredUIParseUserNameA("user@dom.example", BigName, sizeof(BigName), BigDomain, sizeof(BigDomain)) ==
           ERROR_SUCCESS && !strcmp(BigName, "user@dom.example") && !BigDomain[0], "ANSI UPN\n");
    }
    ok(CredUIConfirmCredentialsA(NULL, TRUE) == ERROR_NOT_FOUND, "confirm no target\n");
}

START_TEST(CmdLinePrompt)
{
    Input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                        OPEN_EXISTING, 0, NULL);
    Screen = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         OPEN_EXISTING, 0, NULL);
    if (Input == INVALID_HANDLE_VALUE || Screen == INVALID_HANDLE_VALUE ||
        GetFileType(GetStdHandle(STD_INPUT_HANDLE)) != FILE_TYPE_CHAR)
    {
        skip("the test needs a console for its input\n");
        return;
    }
    CredDeleteW(L"LiberNTSave", CRED_TYPE_DOMAIN_PASSWORD, 0);
    CredDeleteW(L"LiberNTGeneric", CRED_TYPE_GENERIC, 0);
    CredDeleteW(L"LiberNTConfirm", CRED_TYPE_DOMAIN_PASSWORD, 0);
    CredDeleteW(L"LiberNTExisting", CRED_TYPE_DOMAIN_PASSWORD, 0);
    TestPrompts();
    TestArguments();
    TestSave();
    TestAnsi();
    CloseHandle(Input);
    CloseHandle(Screen);
}
