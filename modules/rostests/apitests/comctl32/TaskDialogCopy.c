/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test copying a task dialog with Ctrl+C
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>

typedef HRESULT (WINAPI *FN_TaskDialogIndirect)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);

typedef struct COPY_STATE
{
    BOOL ToDialog;
    TASKDIALOGCONFIG *Next;
    BOOL Copied;
} COPY_STATE;

static void SetControl(BOOL Down)
{
    BYTE Keys[256];

    GetKeyboardState(Keys);
    Keys[VK_CONTROL] = Down ? 0x80 : 0;
    Keys[VK_LCONTROL] = Down ? 0x80 : 0;
    SetKeyboardState(Keys);
}

static void PostCopy(HWND hwnd, COPY_STATE *State)
{
    HWND Target = State->ToDialog ? hwnd : GetFocus();

    ok(Target != NULL, "no focus\n");
    SetControl(TRUE);
    PostMessageW(Target, WM_KEYDOWN, 'C', 0x002e0001);
    PostMessageW(hwnd, TDM_CLICK_BUTTON, IDOK, 0);
    State->Next = NULL;
    State->Copied = TRUE;
}

static HRESULT CALLBACK
CopyCallback(HWND hwnd, UINT uNotification, WPARAM wParam, LPARAM lParam, LONG_PTR lpRefData)
{
    COPY_STATE *State = (COPY_STATE *)lpRefData;

    if (uNotification == TDN_CREATED)
    {
        if (State->Next)
            SendMessageW(hwnd, TDM_NAVIGATE_PAGE, 0, (LPARAM)State->Next);
        else
            PostCopy(hwnd, State);
    }
    else if (uNotification == TDN_NAVIGATED)
    {
        PostCopy(hwnd, State);
    }
    return S_OK;
}

static void EmptyClip(void)
{
    if (OpenClipboard(NULL))
    {
        EmptyClipboard();
        CloseClipboard();
    }
}

static void CheckClip(const WCHAR *Expected, const char *Name)
{
    HANDLE Data;
    const WCHAR *Text;

    ok(OpenClipboard(NULL), "%s: OpenClipboard failed\n", Name);
    Data = GetClipboardData(CF_UNICODETEXT);
    Text = Data ? GlobalLock(Data) : NULL;
    if (!Expected)
    {
        ok(Text == NULL, "%s: the clipboard has %s\n", Name, wine_dbgstr_w(Text));
    }
    else
    {
        ok(Text != NULL, "%s: the clipboard is empty\n", Name);
        if (Text)
        {
            size_t i;

            for (i = 0; Text[i] && Text[i] == Expected[i]; i++);
            ok(Text[i] == Expected[i], "%s: at %Iu got %s, expected %s\n", Name, i, wine_dbgstr_wn(Text + i, 40),
               wine_dbgstr_wn(Expected + i, 40));
        }
    }
    if (Text)
        GlobalUnlock(Data);
    CloseClipboard();
}

static void TestCopy(FN_TaskDialogIndirect pTaskDialogIndirect, TASKDIALOGCONFIG *Config,
                     TASKDIALOGCONFIG *Next, BOOL ToDialog, const WCHAR *Expected, const char *Name)
{
    COPY_STATE State = { ToDialog, Next, FALSE };
    int Button = 0;
    HRESULT hr;

    EmptyClip();
    Config->cbSize = sizeof(*Config);
    Config->pfCallback = CopyCallback;
    Config->lpCallbackData = (LONG_PTR)&State;
    if (Next)
        Next->lpCallbackData = (LONG_PTR)&State;
    hr = pTaskDialogIndirect(Config, &Button, NULL, NULL);
    SetControl(FALSE);
    Config->lpCallbackData = 0;
    if (Next)
        Next->lpCallbackData = 0;
    ok(hr == S_OK, "%s: TaskDialogIndirect returned 0x%08lx\n", Name, hr);
    ok(State.Copied, "%s: the dialog was not created\n", Name);
    ok(Button == IDOK, "%s: Button = %d\n", Name, Button);
    CheckClip(Expected, Name);
}

START_TEST(TaskDialogCopy)
{
    static const TASKDIALOG_BUTTON Custom[] = { { 101, L"&First" }, { 102, L"Second\nNote line" } };
    static const TASKDIALOG_BUTTON Radios[] = { { 201, L"Radio &one" }, { 202, L"Radio two" } };
    FN_TaskDialogIndirect pTaskDialogIndirect;
    HMODULE hComctl32 = LoadLibraryW(L"comctl32.dll");
    TASKDIALOGCONFIG Config, Next;

    pTaskDialogIndirect = (FN_TaskDialogIndirect)GetProcAddress(hComctl32, "TaskDialogIndirect");
    if (!pTaskDialogIndirect)
    {
        skip("TaskDialogIndirect is not available\n");
        return;
    }

    ZeroMemory(&Config, sizeof(Config));
    Config.pszWindowTitle = L"Title";
    Config.pszMainInstruction = L"Main instruction";
    Config.pszContent = L"Content line 1\nContent line 2";
    Config.pszExpandedInformation = L"Expanded line 1\nExpanded line 2";
    Config.pszCollapsedControlText = L"&More";
    Config.pszExpandedControlText = L"&Less";
    Config.pszVerificationText = L"&Verify me";
    Config.pszFooter = L"Footer text";
    Config.pButtons = Custom;
    Config.cButtons = ARRAYSIZE(Custom);
    Config.pRadioButtons = Radios;
    Config.cRadioButtons = ARRAYSIZE(Radios);
    Config.dwCommonButtons = TDCBF_OK_BUTTON;
    TestCopy(pTaskDialogIndirect, &Config, NULL, FALSE,
             L"[Window Title]\r\nTitle\r\n\r\n[Main Instruction]\r\nMain instruction\r\n\r\n"
             L"[Content]\r\nContent line 1\r\nContent line 2\r\n\r\n"
             L"[Expanded Information]\r\nExpanded line 1\r\nExpanded line 2\r\n\r\n"
             L"[V] More  [ ] Verify me  [First] [Second\r\nNote line] [OK]\r\n\r\n[Footer]\r\nFooter text",
             "content area");

    Config.dwFlags = TDF_EXPAND_FOOTER_AREA | TDF_EXPANDED_BY_DEFAULT | TDF_VERIFICATION_FLAG_CHECKED |
                     TDF_USE_COMMAND_LINKS | TDF_ENABLE_HYPERLINKS;
    Config.pszMainInstruction = NULL;
    Config.pszContent = L"Go to <a href=\"x\">the link</a> now";
    TestCopy(pTaskDialogIndirect, &Config, NULL, FALSE,
             L"[Window Title]\r\nTitle\r\n\r\n[Content]\r\nGo to the link now\r\n\r\n"
             L"[^] Less  [ ] Verify me  [First] [Second] [OK]\r\n\r\n[Footer]\r\nFooter text\r\n\r\n"
             L"[Expanded Information]\r\nExpanded line 1\r\nExpanded line 2",
             "footer area");

    ZeroMemory(&Config, sizeof(Config));
    Config.pszWindowTitle = L"Title";
    Config.pszContent = L"Content";
    TestCopy(pTaskDialogIndirect, &Config, NULL, TRUE, NULL, "key to the dialog");
    TestCopy(pTaskDialogIndirect, &Config, NULL, FALSE,
             L"[Window Title]\r\nTitle\r\n\r\n[Content]\r\nContent\r\n\r\n[OK]", "no buttons given");

    ZeroMemory(&Next, sizeof(Next));
    Next.cbSize = sizeof(Next);
    Next.pszWindowTitle = L"Second";
    Next.pszMainInstruction = L"Next page";
    Next.dwCommonButtons = TDCBF_OK_BUTTON;
    Next.pfCallback = CopyCallback;
    TestCopy(pTaskDialogIndirect, &Config, &Next, FALSE,
             L"[Window Title]\r\nSecond\r\n\r\n[Main Instruction]\r\nNext page\r\n\r\n[OK]", "navigated");
}
