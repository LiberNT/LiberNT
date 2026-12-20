/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Adding a local account from Settings puts it in the Users group
 * COPYRIGHT:   Copyright 2026 larperdev <cracanak@gmail.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <lmcons.h>
#include <lmaccess.h>
#include <lmapibuf.h>
#include <lmerr.h>
#include <sddl.h>
#include <stdio.h>
#include <resource.h>

/* main.cpp of Settings numbers the buttons of the page path and the first control of the rows like this */
#define PATH_BUTTON 105
#define FIRST_ROW_CONTROL 1000

typedef struct _SEARCH
{
    DWORD ProcessId;
    HWND Window;
    HWND Button;
    HWND PathButton;
    HWND Dialog;
    WCHAR AddText[128];
    WCHAR ParentText[128];
    WCHAR DialogTitle[128];
} SEARCH;

static BOOL
LoadSettingsTexts(PCWSTR Path, SEARCH *Search)
{
    HMODULE Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE);
    BOOL Loaded;

    if (!Module)
        return FALSE;
    Loaded = LoadStringW(Module, IDS_ADD, Search->AddText, _countof(Search->AddText)) &&
             LoadStringW(Module, IDS_PAGE_ACCOUNTS, Search->ParentText, _countof(Search->ParentText)) &&
             LoadStringW(Module, IDS_ADD_ACCOUNT, Search->DialogTitle, _countof(Search->DialogTitle));
    FreeLibrary(Module);
    return Loaded;
}

static BOOL CALLBACK
FindButtons(HWND Window, LPARAM Param)
{
    SEARCH *Search = (SEARCH *)Param;
    WCHAR Class[64], Text[128];
    int Id = GetDlgCtrlID(Window);

    if (!IsWindowVisible(Window) || !IsWindowEnabled(Window) ||
        !GetClassNameW(Window, Class, _countof(Class)) || lstrcmpiW(Class, L"Button") ||
        !GetWindowTextW(Window, Text, _countof(Text)))
        return TRUE;
    if (Id == PATH_BUTTON && !lstrcmpW(Text, Search->ParentText))
        Search->PathButton = Window;
    else if (Id >= FIRST_ROW_CONTROL && !lstrcmpW(Text, Search->AddText))
        Search->Button = Window;
    return TRUE;
}

static BOOL CALLBACK
FindSettingsWindow(HWND Window, LPARAM Param)
{
    SEARCH *Search = (SEARCH *)Param;
    DWORD ProcessId = 0;
    WCHAR Class[64];

    GetWindowThreadProcessId(Window, &ProcessId);
    if (ProcessId != Search->ProcessId || !GetClassNameW(Window, Class, _countof(Class)) ||
        lstrcmpW(Class, L"LiberNTSettingsWindow"))
        return TRUE;
    Search->Window = Window;
    return FALSE;
}

static BOOL
IsSettingsDialog(HWND Window, const SEARCH *Search)
{
    DWORD ProcessId = 0;
    WCHAR Class[64];

    GetWindowThreadProcessId(Window, &ProcessId);
    return ProcessId == Search->ProcessId && IsWindowVisible(Window) &&
           GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpW(Class, L"#32770");
}

static BOOL CALLBACK
FindAddAccountDialog(HWND Window, LPARAM Param)
{
    SEARCH *Search = (SEARCH *)Param;
    WCHAR Text[128];

    if (!IsSettingsDialog(Window, Search) || GetWindow(Window, GW_OWNER) != Search->Window ||
        !GetWindowTextW(Window, Text, _countof(Text)) || lstrcmpW(Text, Search->DialogTitle))
        return TRUE;
    Search->Dialog = Window;
    return FALSE;
}

static BOOL CALLBACK
FindAnyDialog(HWND Window, LPARAM Param)
{
    SEARCH *Search = (SEARCH *)Param;

    if (!IsSettingsDialog(Window, Search))
        return TRUE;
    Search->Dialog = Window;
    return FALSE;
}

static HWND AddButton, ErrorDialog;
static BOOL PageRebuilt;

static void CALLBACK
SettingsEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[64];

    if (Object != OBJID_WINDOW || Child != CHILDID_SELF)
        return;
    if (Event == EVENT_OBJECT_DESTROY && Window == AddButton)
        PageRebuilt = TRUE;
    else if (Event == EVENT_OBJECT_SHOW && GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpW(Class, L"#32770"))
        ErrorDialog = Window;
}

static void
WaitForAddAccount(HANDLE Process)
{
    DWORD Start = GetTickCount(), Elapsed = 0;
    MSG Message;

    while (!PageRebuilt && !ErrorDialog && Elapsed < 60000)
    {
        if (MsgWaitForMultipleObjects(1, &Process, FALSE, 60000 - Elapsed, QS_ALLINPUT) != WAIT_OBJECT_0 + 1)
            break;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        Elapsed = GetTickCount() - Start;
    }
}

static void
TypeText(HWND Dialog, int Id, PCWSTR Text)
{
    HWND Edit = GetDlgItem(Dialog, Id);

    while (Edit && *Text)
        SendMessageW(Edit, WM_CHAR, *Text++, 1);
}

static BOOL
IsAdmin(VOID)
{
    SID_IDENTIFIER_AUTHORITY Authority = { SECURITY_NT_AUTHORITY };
    PSID Sid = NULL;
    BOOL Member = FALSE;

    if (AllocateAndInitializeSid(&Authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                 0, 0, 0, 0, 0, 0, &Sid))
    {
        CheckTokenMembership(NULL, Sid, &Member);
        FreeSid(Sid);
    }
    return Member;
}

static BOOL
InUsersGroup(PCWSTR UserName)
{
    LOCALGROUP_USERS_INFO_0 *Groups = NULL;
    DWORD Read = 0, Total = 0, i;
    NET_API_STATUS Status;
    PSID UsersSid = NULL;
    BOOL Found = FALSE;

    if (!ConvertStringSidToSidW(L"S-1-5-32-545", &UsersSid))
        return FALSE;
    Status = NetUserGetLocalGroups(NULL, UserName, 0, 0, (LPBYTE *)&Groups, MAX_PREFERRED_LENGTH, &Read, &Total);
    if (Status == NERR_Success && Groups)
    {
        for (i = 0; i < Read && !Found; i++)
        {
            BYTE Buffer[SECURITY_MAX_SID_SIZE];
            WCHAR Domain[DNLEN + 1];
            DWORD Size = sizeof(Buffer), DomainSize = _countof(Domain);
            SID_NAME_USE Use;
            PSID Sid = (PSID)Buffer;

            if (LookupAccountNameW(NULL, Groups[i].lgrui0_name, Sid, &Size, Domain, &DomainSize, &Use))
                Found = EqualSid(Sid, UsersSid);
        }
        NetApiBufferFree(Groups);
    }
    LocalFree(UsersSid);
    return Found;
}

static NET_API_STATUS
FindUser(PCWSTR UserName)
{
    USER_INFO_0 *User = NULL;
    NET_API_STATUS Status = NetUserGetInfo(NULL, UserName, 0, (LPBYTE *)&User);

    if (User)
        NetApiBufferFree(User);
    return Status;
}

/* No two runs get the same name, so an account that has it later belongs to this run */
static BOOL
ChooseUniqueName(WCHAR (*UserName)[UNLEN + 1])
{
    LUID Id;

    if (!AllocateLocallyUniqueId(&Id))
        return FALSE;
    wsprintfW(*UserName, L"Lnt%lx%08lx", Id.HighPart, Id.LowPart);
    return FindUser(*UserName) == NERR_UserNotFound;
}

static void
RunApiContract(void)
{
    WCHAR UserName[UNLEN + 1], Group[256], Domain[256];
    USER_INFO_1 Info = { 0 };
    LOCALGROUP_MEMBERS_INFO_3 Member;
    SID_NAME_USE Use;
    PSID Sid = NULL;
    DWORD NameSize = _countof(Group), DomainSize = _countof(Domain);
    NET_API_STATUS Status;

    if (!ChooseUniqueName(&UserName))
    {
        ok(FALSE, "no unused account name was found\n");
        return;
    }
    Info.usri1_name = UserName;
    Info.usri1_password = L"Test1234!";
    Info.usri1_priv = USER_PRIV_USER;
    Info.usri1_flags = UF_SCRIPT | UF_NORMAL_ACCOUNT | UF_DONT_EXPIRE_PASSWD;
    Status = NetUserAdd(NULL, 1, (LPBYTE)&Info, NULL);
    ok(Status == NERR_Success, "NetUserAdd failed: %lu\n", Status);
    if (Status != NERR_Success)
        return;

    if (ConvertStringSidToSidW(L"S-1-5-32-545", &Sid) &&
        LookupAccountSidW(NULL, Sid, Group, &NameSize, Domain, &DomainSize, &Use))
    {
        Member.lgrmi3_domainandname = UserName;
        Status = NetLocalGroupAddMembers(NULL, Group, 3, (LPBYTE)&Member, 1);
        ok(Status == NERR_Success || Status == ERROR_MEMBER_IN_ALIAS,
           "NetLocalGroupAddMembers failed: %lu\n", Status);
    }
    else
        ok(FALSE, "could not resolve the Users group\n");
    if (Sid)
        LocalFree(Sid);

    ok(InUsersGroup(UserName), "%ls is not a member of Users after the API sequence\n", UserName);
    ok(NetUserDel(NULL, UserName) == NERR_Success, "NetUserDel failed\n");
}

/* Uses nothing that the test learned about the account, so it also works when the completion event never came */
static void
EndSettings(HANDLE Process, PCWSTR SubmittedUser)
{
    BOOL Terminated = TerminateProcess(Process, 0);
    DWORD Error = Terminated ? ERROR_SUCCESS : GetLastError();
    DWORD Wait = WaitForSingleObject(Process, 30000);
    NET_API_STATUS Status;

    ok(Wait == WAIT_OBJECT_0, "Settings did not end, wait %lu, TerminateProcess error %lu\n", Wait, Error);
    if (!SubmittedUser)
        return;
    if (Wait != WAIT_OBJECT_0)
        trace("Settings can still add the account %ls\n", SubmittedUser);

    Status = FindUser(SubmittedUser);
    if (Status == NERR_Success)
    {
        Status = NetUserDel(NULL, SubmittedUser);
        ok(Status == NERR_Success, "NetUserDel failed: %lu\n", Status);
        Status = FindUser(SubmittedUser);
    }
    ok(Status == NERR_UserNotFound, "looking for %ls after the cleanup returned %lu\n", SubmittedUser, Status);
}

static void
RunSettings(BOOL LoseCompletion)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 64], UserName[UNLEN + 1], Text[256];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    SEARCH Search = { 0 };
    NET_API_STATUS Status;
    DWORD Length;
    int i;
    BOOL Submitted = FALSE;
    HWINEVENTHOOK Hook;

    AddButton = ErrorDialog = NULL;
    PageRebuilt = FALSE;
    Length = GetEnvironmentVariableW(L"LIBERNT_SETTINGS_PATH", Path, _countof(Path));
    if (!Length || Length >= _countof(Path))
    {
        GetWindowsDirectoryW(Path, _countof(Path));
        lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    }
    _snwprintf(Command, _countof(Command) - 1, L"\"%s\" ms-settings:otherusers", Path);
    Command[_countof(Command) - 1] = UNICODE_NULL;
    if (!LoadSettingsTexts(Path, &Search))
    {
        skip("the texts of systemsettings.exe are missing: %lu\n", GetLastError());
        return;
    }
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        return;
    }
    Search.ProcessId = Info.dwProcessId;

    for (i = 0; i < 100 && (!Search.Button || !Search.PathButton); i++)
    {
        if (!Search.Window)
            EnumWindows(FindSettingsWindow, (LPARAM)&Search);
        if (!Search.Window)
        {
            Sleep(200);
            continue;
        }
        Search.Button = Search.PathButton = NULL;
        EnumChildWindows(Search.Window, FindButtons, (LPARAM)&Search);
        if (!Search.Button || !Search.PathButton)
            Sleep(200);
    }
    if (!Search.Window)
    {
        skip("LiberNT Settings did not start\n");
        goto done;
    }
    ok(Search.Button != NULL, "the Add button on the Other users page was not found\n");
    ok(Search.PathButton != NULL, "the page path does not show %ls\n", Search.ParentText);
    if (!Search.Button)
        goto done;
    PostMessageW(Search.Button, BM_CLICK, 0, 0);

    for (i = 0; i < 100 && !Search.Dialog; i++)
    {
        EnumWindows(FindAddAccountDialog, (LPARAM)&Search);
        if (!Search.Dialog)
            Sleep(100);
    }
    ok(Search.Dialog != NULL, "Settings shows no dialog of its own with the title %ls\n", Search.DialogTitle);
    if (!Search.Dialog)
        goto done;
    ok(IsWindowVisible(Search.PathButton), "the page path is gone while the dialog is open\n");
    if (!ChooseUniqueName(&UserName))
    {
        ok(FALSE, "no unused account name was found\n");
        goto done;
    }
    TypeText(Search.Dialog, 200, UserName);
    TypeText(Search.Dialog, 201, L"Test1234!");
    TypeText(Search.Dialog, 202, L"Test1234!");
    TypeText(Search.Dialog, 203, L"hint");
    /* Settings replaces the page's buttons after it added the account and its group membership */
    AddButton = Search.Button;
    Hook = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_SHOW, NULL, SettingsEvent, Search.ProcessId, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed: %lu\n", GetLastError());
    if (!Hook)
        goto done;
    Submitted = PostMessageW(Search.Dialog, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED),
                             (LPARAM)GetDlgItem(Search.Dialog, IDOK));
    ok(Submitted, "the Add command was not posted: %lu\n", GetLastError());
    if (Submitted)
        WaitForAddAccount(Info.hProcess);
    UnhookWinEvent(Hook);
    if (!Submitted)
        goto done;
    ok(PageRebuilt, "Settings did not finish adding the account\n");
    /* The account exists now. Leave as if the event had been missed, so only the cleanup can find it */
    if (LoseCompletion)
        goto done;
    ok(!IsWindow(Search.Dialog), "the Add account dialog did not close\n");

    Search.Dialog = NULL;
    EnumWindows(FindAnyDialog, (LPARAM)&Search);
    if (Search.Dialog)
    {
        HWND Static = GetDlgItem(Search.Dialog, 0xFFFF);
        Text[0] = UNICODE_NULL;
        if (Static)
            GetWindowTextW(Static, Text, _countof(Text));
        ok(FALSE, "an error dialog appeared: %ls\n", Text);
    }

    Status = FindUser(UserName);
    ok(Status == NERR_Success, "NetUserGetInfo(%ls) failed: %lu\n", UserName, Status);
    if (Status == NERR_Success)
        ok(InUsersGroup(UserName), "%ls is not a member of the Users group\n", UserName);

done:
    EndSettings(Info.hProcess, Submitted ? UserName : NULL);
    CloseHandle(Info.hProcess);
    CloseHandle(Info.hThread);
}

START_TEST(AddAccountMembership)
{
    if (!IsAdmin())
    {
        skip("requires administrator rights\n");
        return;
    }

    RunApiContract();
    RunSettings(FALSE);
    RunSettings(TRUE);
}
