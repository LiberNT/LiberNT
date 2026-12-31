/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The logon window stays open until the logon succeeded, the user gave up or another account cannot help
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <windows.h>
#include <apitest.h>
#include <wincred.h>
#include <credui_resources.h>
#include <libernt/logonprompt.h>
#include "../include/waitlimit.h"

typedef VOID (*IDLE)(HWND Dialog);

static IDLE OnIdle;
static ULONG Step, Attempts;
static DWORD Results[4];
static BOOL Retries[4], Saves[4];
static WCHAR Users[4][64], Passwords[4][64];
static HANDLE Release;
static HWND Owner;

/* the dialog reports to its owner each time it has nothing left to do */
static LRESULT CALLBACK OwnerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ENTERIDLE && wParam == MSGF_DIALOGBOX && OnIdle != NULL)
        OnIdle((HWND)lParam);
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD CALLBACK Attempt(PVOID Context, PCWSTR User, PCWSTR Password, BOOL Save, BOOL *Retry)
{
    ULONG Index = Attempts++;

    ok(Context == &Attempts, "The context is %p\n", Context);
    if (Index >= ARRAYSIZE(Results))
        return ERROR_CANCELLED;
    lstrcpynW(Users[Index], User, ARRAYSIZE(Users[0]));
    lstrcpynW(Passwords[Index], Password, ARRAYSIZE(Passwords[0]));
    Saves[Index] = Save;
    if (Release != NULL)
        WaitForSingleObject(Release, WAIT_LIMIT);
    *Retry = Retries[Index];
    return Results[Index];
}

static BOOL Busy(HWND Dialog)
{
    return !IsWindowEnabled(GetDlgItem(Dialog, IDOK));
}

static VOID Click(HWND Dialog, int Id)
{
    SendDlgItemMessageW(Dialog, Id, BM_CLICK, 0, 0);
}

static VOID CheckText(HWND Dialog, int Id, PCWSTR Expected)
{
    WCHAR Text[512] = L"";

    GetDlgItemTextW(Dialog, Id, Text, ARRAYSIZE(Text));
    ok(!wcscmp(Text, Expected), "Control %d reads \"%ls\", expected \"%ls\"\n", Id, Text, Expected);
}

static VOID CheckError(HWND Dialog, UINT Id)
{
    WCHAR Text[512] = L"";

    ok(LoadStringW(GetModuleHandleW(L"credui.dll"), Id, Text, ARRAYSIZE(Text)) != 0, "Text %u is missing\n", Id);
    CheckText(Dialog, IDC_STATUS, Text);
}

/* each error that a server or the way to it can have is explained; every other one has the text of the system */
static VOID CheckReasons(VOID)
{
    static const struct { DWORD Error; UINT Id; } Reasons[] =
    {
        { ERROR_INVALID_PASSWORD, IDS_WHY_PASSWORD }, { ERROR_LOGON_FAILURE, IDS_WHY_PASSWORD },
        { ERROR_ACCESS_DENIED, IDS_WHY_DENIED }, { ERROR_SMB_GUEST_LOGON_BLOCKED, IDS_WHY_GUEST },
        { ERROR_INVALID_LOGON_HOURS, IDS_WHY_RESTRICTED }, { ERROR_INVALID_WORKSTATION, IDS_WHY_RESTRICTED },
        { ERROR_LOGON_TYPE_NOT_GRANTED, IDS_WHY_RESTRICTED }, { ERROR_ACCOUNT_RESTRICTION, IDS_WHY_BLANK },
        { ERROR_PASSWORD_EXPIRED, IDS_WHY_EXPIRED }, { ERROR_PASSWORD_MUST_CHANGE, IDS_WHY_EXPIRED },
        { ERROR_ACCOUNT_DISABLED, IDS_WHY_DISABLED }, { ERROR_ACCOUNT_EXPIRED, IDS_WHY_DISABLED },
        { ERROR_ACCOUNT_LOCKED_OUT, IDS_WHY_LOCKED }, { ERROR_BAD_USERNAME, IDS_WHY_NAME },
        { ERROR_BAD_NETPATH, IDS_WHY_NO_ANSWER }, { ERROR_SEM_TIMEOUT, IDS_WHY_NO_ANSWER },
        { ERROR_NETWORK_UNREACHABLE, IDS_WHY_NO_ANSWER }, { ERROR_NETNAME_DELETED, IDS_WHY_LOST },
        { ERROR_SESSION_CREDENTIAL_CONFLICT, IDS_WHY_CONFLICT }, { ERROR_BAD_NET_NAME, IDS_WHY_NO_SHARE },
        { ERROR_FILE_NOT_FOUND, 0 }, { ERROR_DISK_FULL, 0 },
    };
    HMODULE CredUi = GetModuleHandleW(L"credui.dll");
    PLNT_NETWORK_ERROR Explain = (PLNT_NETWORK_ERROR)GetProcAddress(CredUi, LNT_NETWORK_ERROR_ENTRY);
    WCHAR Expected[512], Text[512];
    DWORD Length;
    ULONG i;

    ok(Explain != NULL, "The explanations are missing\n");
    if (Explain == NULL)
        return;
    for (i = 0; i < ARRAYSIZE(Reasons); i++)
    {
        Length = Reasons[i].Id ? LoadStringW(CredUi, Reasons[i].Id, Expected, ARRAYSIZE(Expected)) :
            FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Reasons[i].Error, 0,
                           Expected, ARRAYSIZE(Expected), NULL);
        while (Length > 0 && (Expected[Length - 1] == L'\n' || Expected[Length - 1] == L'\r'))
            Expected[--Length] = 0;
        ok(Length != 0, "Error %lu has no text\n", Reasons[i].Error);
        Text[0] = 0;
        ok(Explain(Reasons[i].Error, Text, ARRAYSIZE(Text)) == Length, "Error %lu: another length\n", Reasons[i].Error);
        ok(!wcscmp(Text, Expected), "Error %lu reads \"%ls\", expected \"%ls\"\n", Reasons[i].Error, Text, Expected);
    }
    ok(Explain(0x2FFFFFFF, Text, ARRAYSIZE(Text)) == 0, "An unknown error reads \"%ls\"\n", Text);
}

static DWORD Ask(PCWSTR User, DWORD Error, BOOL Save, IDLE Idle)
{
    PLNT_LOGON_PROMPT Prompt = (PLNT_LOGON_PROMPT)GetProcAddress(GetModuleHandleW(L"credui.dll"), LNT_LOGON_PROMPT_ENTRY);
    DWORD Result;

    if (Prompt == NULL)
        return ERROR_PROC_NOT_FOUND;
    Step = Attempts = 0;
    OnIdle = Idle;
    Result = Prompt(Owner, L"nas", User, Error, Save, Attempt, &Attempts);
    OnIdle = NULL;
    ok(IsWindowEnabled(Owner), "The owner stays disabled\n");
    return Result;
}

static VOID CheckHidden(HWND Password)
{
    WCHAR Hidden = (WCHAR)SendMessageW(Password, EM_GETPASSWORDCHAR, 0, 0);
    WORD Glyph = 0xFFFF;
    HGDIOBJ Old;
    HDC Dc = GetDC(Password);

    ok(Hidden != 0, "The password is readable\n");
    Old = SelectObject(Dc, (HFONT)SendMessageW(Password, WM_GETFONT, 0, 0));
    ok(GetGlyphIndicesW(Dc, &Hidden, 1, &Glyph, GGI_MARK_NONEXISTING_GLYPHS) == 1, "GetGlyphIndicesW failed\n");
    ok(Glyph != 0xFFFF, "The font has no glyph for %04X, which hides the password\n", Hidden);
    SelectObject(Dc, Old);
    ReleaseDC(Password, Dc);
}

/* the compositor gives a shadow and an outline only to windows that have an edge */
static VOID CheckFrame(HWND Dialog)
{
    RECT Client, Window;

    GetClientRect(Dialog, &Client);
    GetWindowRect(Dialog, &Window);
    ok(GetWindowLongW(Dialog, GWL_STYLE) & WS_DLGFRAME, "The window has no edge\n");
    if (IsWindowVisible(GetDlgItem(Dialog, IDCLOSE)))
        ok(Client.right == Window.right - Window.left && Client.bottom == Window.bottom - Window.top,
           "The frame takes room: %ldx%ld in %ldx%ld\n", Client.right, Client.bottom, Window.right - Window.left,
           Window.bottom - Window.top);
}

static VOID WrongThenRight(HWND Dialog)
{
    HWND User = GetDlgItem(Dialog, IDC_USERNAME), Password = GetDlgItem(Dialog, IDC_PASSWORD);
    HWND Reveal = GetDlgItem(Dialog, IDC_SHOW);
    WCHAR Text[512];
    DWORD Start = 0, End = 0;

    if (Busy(Dialog))
        return;
    switch (Step++)
    {
        case 0:
            CheckFrame(Dialog);
            CheckText(Dialog, IDC_USERNAME, L"nasuser");
            CheckText(Dialog, IDC_PASSWORD, L"");
            CheckText(Dialog, IDC_STATUS, L"");
            GetDlgItemTextW(Dialog, IDC_MESSAGE, Text, ARRAYSIZE(Text));
            ok(wcsstr(Text, L"nas") != NULL, "The message does not name the server: \"%ls\"\n", Text);
            ok(GetFocus() == Password, "The focus is not on the password\n");
            ok(!IsWindowEnabled(Owner), "The owner is enabled\n");
            ok(!IsWindowVisible(Reveal), "Nothing is typed yet the eye shows\n");
            SetWindowTextW(Password, L"wrong");
            ok(IsWindowVisible(Reveal), "The eye does not show\n");
            CheckHidden(Password);
            Click(Dialog, IDC_SHOW);
            ok(SendMessageW(Password, EM_GETPASSWORDCHAR, 0, 0) == 0, "The password is hidden\n");
            CheckText(Dialog, IDC_PASSWORD, L"wrong");
            ok(GetFocus() == Password, "The eye took the focus\n");
            Click(Dialog, IDC_SHOW);
            CheckHidden(Password);
            ok(IsDlgButtonChecked(Dialog, IDC_SAVE) == BST_UNCHECKED, "The box is checked\n");
            Click(Dialog, IDOK);
            break;

        case 1:
            ok_long(Attempts, 1);
            ok(IsWindowVisible(Dialog), "The window is gone\n");
            CheckError(Dialog, IDS_WHY_PASSWORD);
            CheckText(Dialog, IDC_USERNAME, L"nasuser");
            ok(IsWindowEnabled(User) && IsWindowEnabled(Password), "The fields are disabled\n");
            ok(GetFocus() == Password, "The focus is not on the password\n");
            SendMessageW(Password, EM_GETSEL, (WPARAM)&Start, (LPARAM)&End);
            ok(Start == 0 && End == 5, "The selection is %lu to %lu\n", Start, End);
            SetWindowTextW(User, L"NAS\\other");
            SendMessageW(Password, EM_REPLACESEL, FALSE, (LPARAM)L"right");
            Click(Dialog, IDC_SAVE);
            ok(IsDlgButtonChecked(Dialog, IDC_SAVE) == BST_CHECKED, "The box is not checked\n");
            Click(Dialog, IDOK);
            break;

        default:
            ok(FALSE, "The window is still open after the logon succeeded\n");
            Click(Dialog, IDCANCEL);
            break;
    }
}

static VOID NeedsUser(HWND Dialog)
{
    if (Busy(Dialog))
        return;
    switch (Step++)
    {
        case 0:
            CheckError(Dialog, IDS_WHY_DISABLED);
            ok(GetFocus() == GetDlgItem(Dialog, IDC_USERNAME), "The focus is not on the user name\n");
            ok(IsDlgButtonChecked(Dialog, IDC_SAVE) == BST_CHECKED, "The box is not checked\n");
            SetDlgItemTextW(Dialog, IDC_PASSWORD, L"x");
            SetFocus(GetDlgItem(Dialog, IDC_PASSWORD));
            Click(Dialog, IDOK);
            ok(!Busy(Dialog) && Attempts == 0, "A logon without a user name\n");
            ok(GetFocus() == GetDlgItem(Dialog, IDC_USERNAME), "The focus is not on the user name\n");
            SetDlgItemTextW(Dialog, IDC_USERNAME, L"someone");
            Click(Dialog, IDOK);
            break;

        default:
            ok(FALSE, "The window is still open though no account can help\n");
            Click(Dialog, IDCANCEL);
            break;
    }
}

static VOID CancelWhileBusy(HWND Dialog)
{
    if (!Busy(Dialog))
    {
        ok(Step == 0, "Back at the fields after Cancel\n");
        Step = 1;
        SetDlgItemTextW(Dialog, IDC_PASSWORD, L"right");
        Click(Dialog, IDOK);
        return;
    }
    if (Step != 1)
        return;
    Step = 2;
    ok(IsWindowEnabled(GetDlgItem(Dialog, IDCANCEL)), "Cancel is disabled\n");
    ok(!IsWindowEnabled(GetDlgItem(Dialog, IDC_USERNAME)) && !IsWindowEnabled(GetDlgItem(Dialog, IDC_PASSWORD)),
       "The fields can be changed\n");
    Click(Dialog, IDCANCEL);
    ok(!IsWindowVisible(Dialog), "The window waits for the server after Cancel\n");
    ok(IsWindowEnabled(Owner), "The owner waits for the server after Cancel\n");
    SetEvent(Release);
}

static VOID CancelAtOnce(HWND Dialog)
{
    SetDlgItemTextW(Dialog, IDC_PASSWORD, L"secret");
    SendMessageW(Dialog, WM_COMMAND, IDCANCEL, 0);
}

static VOID DrawLabel(HWND Dialog, HWND Label, HDC Dc, PCWSTR Text, UINT Format)
{
    HBRUSH Brush = (HBRUSH)SendMessageW(Dialog, WM_CTLCOLORSTATIC, (WPARAM)Dc, (LPARAM)Label);
    RECT Rect;

    GetClientRect(Label, &Rect);
    FillRect(Dc, &Rect, Brush);
    if (Text != NULL)
        DrawTextW(Dc, Text, -1, &Rect, Format);
    else
        SendMessageW(Label, WM_PRINTCLIENT, (WPARAM)Dc, PRF_CLIENT);
    GdiFlush();
}

/* the name of the server stands at the end of the sentence, which is on the left in Hebrew */
static VOID ReadFromTheRight(HWND Dialog)
{
    const UINT Format = DT_WORDBREAK | DT_EXPANDTABS | DT_EDITCONTROL | DT_NOPREFIX | DT_RIGHT;
    HWND Label = GetDlgItem(Dialog, IDC_MESSAGE);
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), 0, 0, 1, 32, BI_RGB } };
    WCHAR Text[512] = L"";
    PDWORD Bits, Right, Left;
    HGDIOBJ OldBitmap, OldFont;
    HBITMAP Bitmap;
    SIZE_T Size;
    RECT Rect;
    HDC Dc;

    GetWindowTextW(Label, Text, ARRAYSIZE(Text));
    ok(Text[0] >= 0x5D0 && Text[0] <= 0x5EA && wcsstr(Text, L"nas") != NULL, "The message reads \"%ls\"\n", Text);
    GetClientRect(Label, &Rect);
    ok(Rect.right > 0 && Rect.bottom > 0, "The message has no room\n");
    Info.bmiHeader.biWidth = Rect.right;
    Info.bmiHeader.biHeight = -Rect.bottom;
    Size = Rect.right * Rect.bottom * sizeof(DWORD);
    Right = HeapAlloc(GetProcessHeap(), 0, Size);
    Left = HeapAlloc(GetProcessHeap(), 0, Size);
    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(Right && Left && Dc && Bitmap, "Nothing to draw on: %lu\n", GetLastError());
    if (Right && Left && Dc && Bitmap)
    {
        OldBitmap = SelectObject(Dc, Bitmap);
        OldFont = SelectObject(Dc, (HFONT)SendMessageW(Label, WM_GETFONT, 0, 0));
        DrawLabel(Dialog, Label, Dc, Text, Format | DT_RTLREADING);
        memcpy(Right, Bits, Size);
        DrawLabel(Dialog, Label, Dc, Text, Format);
        memcpy(Left, Bits, Size);
        ok(memcmp(Right, Left, Size), "Nothing can be told from the picture\n");
        DrawLabel(Dialog, Label, Dc, NULL, 0);
        ok(!memcmp(Bits, Right, Size), "The message is read from the %s\n",
           memcmp(Bits, Left, Size) ? "wrong place" : "left");
        SelectObject(Dc, OldFont);
        SelectObject(Dc, OldBitmap);
    }
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    HeapFree(GetProcessHeap(), 0, Right);
    HeapFree(GetProcessHeap(), 0, Left);
    CancelAtOnce(Dialog);
}

static VOID OldPrompt(HWND Dialog)
{
    if (Step++ != 0)
    {
        ok(FALSE, "The window is still open\n");
        SendMessageW(Dialog, WM_COMMAND, IDCANCEL, 0);
        return;
    }
    CheckError(Dialog, IDS_WHY_PASSWORD);
    CheckText(Dialog, IDC_MESSAGE, L"The message");
    SetDlgItemTextW(Dialog, IDC_USERNAME, L"someone");
    SetDlgItemTextW(Dialog, IDC_PASSWORD, L"secret");
    Click(Dialog, IDC_SAVE);
    Click(Dialog, IDOK);
}

static VOID TestOldPrompt(VOID)
{
    WCHAR User[CREDUI_MAX_USERNAME_LENGTH + 1] = L"", Password[CREDUI_MAX_PASSWORD_LENGTH + 1] = L"";
    CREDUI_INFOW Info = { sizeof(Info), Owner, L"The message", L"The caption", NULL };
    BOOL Save = FALSE;
    DWORD Error;

    Step = 0;
    OnIdle = OldPrompt;
    Error = CredUIPromptForCredentialsW(&Info, L"lnt-test", NULL, 0, User, ARRAYSIZE(User), Password, ARRAYSIZE(Password),
                                        &Save, CREDUI_FLAGS_DO_NOT_PERSIST | CREDUI_FLAGS_SHOW_SAVE_CHECK_BOX |
                                        CREDUI_FLAGS_INCORRECT_PASSWORD);
    ok_long(Error, NO_ERROR);
    ok_wstr(User, L"lnt-test\\someone");
    ok_wstr(Password, L"secret");
    ok_int(Save, TRUE);

    Step = 0;
    User[0] = Password[0] = 0;
    Error = CredUIPromptForCredentialsW(&Info, L"lnt-test", NULL, 0, User, ARRAYSIZE(User), Password, ARRAYSIZE(Password),
                                        &Save, CREDUI_FLAGS_DO_NOT_PERSIST | CREDUI_FLAGS_SHOW_SAVE_CHECK_BOX |
                                        CREDUI_FLAGS_INCORRECT_PASSWORD | CREDUI_FLAGS_GENERIC_CREDENTIALS);
    ok_long(Error, NO_ERROR);
    ok_wstr(User, L"someone");
    ok_int(Save, FALSE);
    OnIdle = NULL;
}

START_TEST(LogonWindow)
{
    WNDCLASSW Class = { 0 };
    LANGID Language;
    DWORD Error;

    if (!is_reactos())
    {
        skip("The dialog of Windows runs in another process\n");
        return;
    }
    Class.lpfnWndProc = OwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LogonWindowOwner";
    RegisterClassW(&Class);
    Owner = CreateWindowW(L"LogonWindowOwner", L"owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 500, 400, NULL, NULL,
                          Class.hInstance, NULL);
    ok(Owner != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    if (Owner == NULL)
        return;

    CheckReasons();
    Results[0] = ERROR_LOGON_FAILURE;
    Retries[0] = TRUE;
    Results[1] = NO_ERROR;
    Error = Ask(L"nasuser", NO_ERROR, FALSE, WrongThenRight);
    ok_long(Error, NO_ERROR);
    ok_long(Attempts, 2);
    ok_wstr(Users[0], L"nasuser");
    ok_wstr(Passwords[0], L"wrong");
    ok_int(Saves[0], FALSE);
    ok_wstr(Users[1], L"NAS\\other");
    ok_wstr(Passwords[1], L"right");
    ok_int(Saves[1], TRUE);

    Results[0] = ERROR_BAD_NETPATH;
    Retries[0] = FALSE;
    Error = Ask(NULL, ERROR_ACCOUNT_DISABLED, TRUE, NeedsUser);
    ok_long(Error, ERROR_BAD_NETPATH);
    ok_long(Attempts, 1);
    ok_wstr(Users[0], L"someone");
    ok_int(Saves[0], TRUE);

    Results[0] = NO_ERROR;
    Release = CreateEventW(NULL, TRUE, FALSE, NULL);
    Error = Ask(L"nasuser", NO_ERROR, FALSE, CancelWhileBusy);
    ok_long(Error, ERROR_CANCELLED);
    ok_long(Attempts, 1);
    CloseHandle(Release);
    Release = NULL;

    Error = Ask(L"nasuser", NO_ERROR, FALSE, CancelAtOnce);
    ok_long(Error, ERROR_CANCELLED);
    ok_long(Attempts, 0);

    Language = GetThreadUILanguage();
    SetThreadUILanguage(MAKELANGID(LANG_HEBREW, SUBLANG_DEFAULT));
    Error = Ask(L"nasuser", NO_ERROR, FALSE, ReadFromTheRight);
    ok_long(Error, ERROR_CANCELLED);
    SetThreadUILanguage(Language);

    TestOldPrompt();
    DestroyWindow(Owner);
}
