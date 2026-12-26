/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The accounts that come back for the names typed into the "Select Users or Groups" window
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#define COBJMACROS
#include <winuser.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <richedit.h>
#include <richole.h>
#include <objbase.h>
#include <lm.h>
#include <strsafe.h>
#include <initguid.h>
#include <objsel.h>

#define DOWN_ACCOUNTS (DSOP_DOWNLEVEL_FILTER_USERS | DSOP_DOWNLEVEL_FILTER_LOCAL_GROUPS | \
                       DSOP_DOWNLEVEL_FILTER_GLOBAL_GROUPS | DSOP_DOWNLEVEL_FILTER_ALL_WELLKNOWN_SIDS)
#define SCOPE_ALL (DSOP_SCOPE_FLAG_STARTING_SCOPE | DSOP_SCOPE_FLAG_DEFAULT_FILTER_USERS | DSOP_SCOPE_FLAG_DEFAULT_FILTER_GROUPS)

#define ID_NAMES 214
#define ID_CHECK_NAMES 235
#define ID_NOT_FOUND_TEXT 197
#define ID_REMOVE 200
#define ID_CORRECTED 199
#define ID_MATCHES 154
#define ID_ADVANCED 236
#define ID_FIND_NOW 259
#define ID_STOP 260
#define ID_RESULTS 282
#define ID_MESSAGE_TEXT 183

#define WM_OPENED (WM_APP + 1)
#define WM_CLOSED (WM_APP + 2)
#define WM_IDLE (WM_APP + 3)

typedef enum _KIND { None, Main, NotFound, Multiple, Message, Other } KIND;

typedef struct _CASE
{
    PCWSTR Names;
    ULONG Options;
    ULONG Filter;
    ULONG Scope;
    PCWSTR Answer;       /* R: remove and press OK again, C: correct to Everyone, X: cancel, 1: the first match, A: all matches, M: close the message, T: type over the checked name */
    PCWSTR Windows;      /* N: name not found, S: several names, M: message */
    HRESULT Result;
    PCWSTR Selected;
} CASE;

static const CASE Cases[] =
{
    { L"Everyone", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK, L"Everyone" },
    { L"eVERYONE", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK, L"Everyone" },
    { L"Everyone; Administrators; Guest; SYSTEM; Users", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK,
      L"Everyone;Administrators;Guest;SYSTEM;Users" },
    { L"Everyone;Guest;", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK, L"Everyone;Guest" },
    { L";Everyone", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK, L"Everyone" },
    { L"Everyone;;Guest", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK, L"Everyone;Guest" },
    { L"  Everyone", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK, L"Everyone" },
    { L"Everyone;  Guest", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK, L"Everyone;Guest" },
    { L"Guest;guest;Guest", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK, L"Guest" },
    { L"%COMPUTER%\\Guest", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK, L"Guest" },
    { L"nosuchuser", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"X", L"N", S_FALSE, L"" },
    { L"Gues", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"X", L"N", S_FALSE, L"" },
    { L"nosuchuser", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"C", L"N", S_OK, L"Everyone" },
    { L"Everyone; nosuchuser; Users", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"R", L"N", S_OK, L"Everyone;Users" },
    { L"nosuch1; Guest; nosuch2", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"RC", L"NN", S_OK, L"Guest;Everyone" },
    { L"NT AUTHORITY\\SYSTEM", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"X", L"N", S_FALSE, L"" },
    { L"S-1-5-32-544", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"X", L"N", S_FALSE, L"" },
    { L"\"Everyone\"", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"X", L"N", S_FALSE, L"" },
    { L"net", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"X", L"S", S_FALSE, L"" },
    { L"net", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"1", L"S", S_OK, L"NETWORK" },
    { L"net; Guest", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"A", L"S", S_OK, L"NETWORK;NETWORK SERVICE;Guest" },
    { L"NETWORK", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"X", L"S", S_FALSE, L"" },
    { L"NETWORK", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"O", L"S", S_OK, L"NETWORK" },
    { L"NETWORK SERVICE", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK, L"NETWORK SERVICE" },
    { L"Administrator", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK, L"Administrator" },
    { L"BUILTIN\\Users", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"X", L"N", S_FALSE, L"" },
    { L"nosuchplace\\Guest", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"X", L"N", S_FALSE, L"" },
    { L"None", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK, L"None" },
    { L"Administrator; Administrators", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK, L"Administrator;Administrators" },
    { L"Everyo", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"", L"", S_OK, L"Everyone" },
    { L"Guest", 0, DSOP_DOWNLEVEL_FILTER_USERS, DSOP_SCOPE_FLAG_STARTING_SCOPE, L"", L"", S_OK, L"Guest" },
    { L"Everyone; Guest", 0, DOWN_ACCOUNTS, SCOPE_ALL, L"M", L"M", S_FALSE, L"" },
    { L"Users", DSOP_FLAG_MULTISELECT, DSOP_DOWNLEVEL_FILTER_USERS, DSOP_SCOPE_FLAG_STARTING_SCOPE, L"X", L"N", S_FALSE, L"" },
    { L"Guest", DSOP_FLAG_MULTISELECT, DSOP_DOWNLEVEL_FILTER_LOCAL_GROUPS, DSOP_SCOPE_FLAG_STARTING_SCOPE, L"X", L"N", S_FALSE, L"" },
    { L"Everyone", DSOP_FLAG_MULTISELECT, DSOP_DOWNLEVEL_FILTER_USERS, DSOP_SCOPE_FLAG_STARTING_SCOPE, L"X", L"N", S_FALSE, L"" },
    { L"Everyone", DSOP_FLAG_MULTISELECT, DSOP_DOWNLEVEL_FILTER_WORLD, DSOP_SCOPE_FLAG_STARTING_SCOPE, L"", L"", S_OK, L"Everyone" },
    { L"Everyone", DSOP_FLAG_MULTISELECT, DOWN_ACCOUNTS, SCOPE_ALL, L"T", L"", S_FALSE, L"" },
};

static const CASE *Now;
static HWND Driver, MainWindow, Owner;
static WCHAR Seen[16], Text[1024], Computer[MAX_COMPUTERNAME_LENGTH + 1];
static UINT SeenCount, AnswerCount;
static BOOL GiveUp, PressAgain, Stopping;

static KIND KindOf(HWND Window)
{
    if (GetDlgItem(Window, ID_NAMES) && GetDlgItem(Window, ID_CHECK_NAMES))
        return Main;
    if (GetDlgItem(Window, ID_REMOVE))
        return NotFound;
    if (GetDlgItem(Window, ID_MATCHES))
        return Multiple;
    if (GetDlgItem(Window, ID_MESSAGE_TEXT))
        return Message;
    return Other;
}

/* Windows 11 puts a checked name into the box as an object, LiberNT underlines the text */
static BOOL IsNameChecked(HWND Names)
{
    CHARFORMAT2W Format = { sizeof(Format) };
    IRichEditOle *Ole = NULL;
    LONG Objects = 0;
    DWORD Start, End;

    if (SendMessageW(Names, EM_GETOLEINTERFACE, 0, (LPARAM)&Ole) && Ole != NULL)
    {
        Objects = IRichEditOle_GetObjectCount(Ole);
        IRichEditOle_Release(Ole);
    }
    SendMessageW(Names, EM_GETSEL, (WPARAM)&Start, (LPARAM)&End);
    SendMessageW(Names, EM_SETSEL, 0, 1);
    SendMessageW(Names, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&Format);
    SendMessageW(Names, EM_SETSEL, Start, End);
    return Objects > 0 || (Format.dwEffects & CFE_UNDERLINE) != 0;
}

static LRESULT CALLBACK WatchDialogs(int Code, WPARAM wParam, LPARAM lParam)
{
    const CWPRETSTRUCT *Call = (const CWPRETSTRUCT *)lParam;

    if (Code == HC_ACTION && Call->message == WM_INITDIALOG && !(GetWindowLongW(Call->hwnd, GWL_STYLE) & WS_CHILD))
        PostMessageW(Driver, WM_OPENED, (WPARAM)Call->hwnd, 0);
    if (Code == HC_ACTION && Call->message == WM_DESTROY && Call->hwnd != MainWindow && KindOf(Call->hwnd) != None && KindOf(Call->hwnd) != Other)
        PostMessageW(Driver, WM_CLOSED, 0, 0);
    if (Code == HC_ACTION && Call->message == WM_ENTERIDLE && (HWND)Call->lParam == MainWindow && Now->Answer[0] == 'T' &&
        AnswerCount == 0 && IsWindowEnabled(GetDlgItem(MainWindow, ID_CHECK_NAMES)))
        PostMessageW(Driver, WM_IDLE, 0, 0);
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static VOID Press(HWND Window, int Id)
{
    ok(IsWindowEnabled(GetDlgItem(Window, Id)), "'%S': button %d is off\n", Now->Names, Id);
    PostMessageW(Window, WM_COMMAND, MAKEWPARAM(Id, BN_CLICKED), (LPARAM)GetDlgItem(Window, Id));
}

static BOOL CALLBACK CheckButton(HWND Control, LPARAM lParam)
{
    WCHAR Class[16] = L"";
    DLLGETVERSIONPROC GetVersion;
    DLLVERSIONINFO Version = { sizeof(Version) };

    GetClassNameW(Control, Class, _countof(Class));
    if (wcscmp(Class, L"Button"))
        return TRUE;
    GetVersion = (DLLGETVERSIONPROC)GetProcAddress((HMODULE)GetClassLongPtrW(Control, GCLP_HMODULE), "DllGetVersion");
    if (GetVersion != NULL)
        GetVersion(&Version);
    ok(Version.dwMajorVersion == 6, "'%S': button %d has version %lu\n", Now->Names, GetDlgCtrlID(Control), Version.dwMajorVersion);
    return TRUE;
}

static VOID AnswerMain(HWND Window)
{
    WCHAR Names[512];

    MainWindow = Window;
    EnumChildWindows(Window, CheckButton, 0);
    if (!wcsncmp(Now->Names, L"%COMPUTER%", 10))
        StringCchPrintfW(Names, _countof(Names), L"%s%s", Computer, Now->Names + 10);
    else
        StringCchCopyW(Names, _countof(Names), Now->Names);
    ok(!IsWindowEnabled(GetDlgItem(Window, IDOK)), "'%S': OK is on without a name\n", Now->Names);
    ok(!IsWindowEnabled(GetDlgItem(Window, ID_CHECK_NAMES)), "'%S': Check Names is on without a name\n", Now->Names);
    SetDlgItemTextW(Window, ID_NAMES, Names);
    ok(IsWindowEnabled(GetDlgItem(Window, ID_CHECK_NAMES)), "'%S': Check Names is off\n", Now->Names);
    Press(Window, Now->Answer[0] == 'T' ? ID_CHECK_NAMES : IDOK);
}

static VOID TypeOver(VOID)
{
    HWND Names = GetDlgItem(MainWindow, ID_NAMES);
    WCHAR Typed[16] = L"";

    AnswerCount++;
    ok(IsNameChecked(Names), "'%S': the name does not look like a checked one\n", Now->Names);
    SendMessageW(Names, EM_SETSEL, 0, -1);
    SendMessageW(Names, WM_CHAR, 'a', 0);
    SendMessageW(Names, WM_CHAR, 'b', 0);
    GetWindowTextW(Names, Typed, _countof(Typed));
    ok(!wcscmp(Typed, L"ab"), "'%S': the text is '%S'\n", Now->Names, Typed);
    ok(!IsNameChecked(Names), "'%S': the new text looks like a checked name\n", Now->Names);
    PostMessageW(MainWindow, WM_COMMAND, IDCANCEL, 0);
}

static VOID AnswerOther(HWND Window, KIND Kind)
{
    WCHAR Answer = Now->Answer[AnswerCount];

    if (Answer != UNICODE_NULL)
        AnswerCount++;
    if (Kind == NotFound || Kind == Multiple)
        EnumChildWindows(Window, CheckButton, 0);
    Seen[SeenCount++] = L"?.NSM?"[Kind];
    GiveUp = SeenCount == _countof(Seen) - 1;
    if (Kind == NotFound)
        GetDlgItemTextW(Window, ID_NOT_FOUND_TEXT, Text, _countof(Text));
    if (Kind == NotFound && Answer == 'R')
    {
        SendDlgItemMessageW(Window, ID_REMOVE, BM_CLICK, 0, 0);
        PressAgain = TRUE;
        Press(Window, IDOK);
    }
    else if (Kind == NotFound && Answer == 'C')
    {
        SetDlgItemTextW(Window, ID_CORRECTED, L"Everyone");
        Press(Window, IDOK);
    }
    else if (Kind == Multiple && Answer == 'O')
    {
        ok(IsWindowEnabled(GetDlgItem(Window, IDOK)), "'%S': OK is off\n", Now->Names);
        Press(Window, IDOK);
    }
    else if (Kind == Multiple && (Answer == '1' || Answer == 'A'))
    {
        ok(!IsWindowEnabled(GetDlgItem(Window, IDOK)), "'%S': OK is on without a choice\n", Now->Names);
        ListView_SetItemState(GetDlgItem(Window, ID_MATCHES), Answer == 'A' ? -1 : 0, LVIS_SELECTED, LVIS_SELECTED);
        Press(Window, IDOK);
    }
    else
    {
        GiveUp = TRUE;
        PostMessageW(Window, WM_COMMAND, Kind == Message ? IDOK : IDCANCEL, 0);
    }
}

#define LIMIT 300000  /* only a test that fails waits this long */

/* stops a search whose answer is already in the message queue */
static VOID StopSearch(HWND Advanced)
{
    ULONGLONG End = GetTickCount64() + LIMIT, Now;
    MSG Waiting;
    BOOL Runs;

    if (!GetDlgItem(Advanced, ID_FIND_NOW) || !GetDlgItem(Advanced, ID_STOP))
    {
        ok(FALSE, "another window came up\n");
        PostMessageW(Advanced, WM_COMMAND, IDCANCEL, 0);
        PostMessageW(MainWindow, WM_COMMAND, IDCANCEL, 0);
        return;
    }
    SendMessageW(Advanced, WM_COMMAND, MAKEWPARAM(ID_FIND_NOW, BN_CLICKED), (LPARAM)GetDlgItem(Advanced, ID_FIND_NOW));
    Runs = IsWindowEnabled(GetDlgItem(Advanced, ID_STOP));
    ok(Runs, "nothing to stop\n");
    while (Runs && !PeekMessageW(&Waiting, Advanced, WM_APP, 0xBFFF, PM_NOREMOVE))
    {
        Now = GetTickCount64();
        Runs = Now < End && MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)(End - Now), QS_POSTMESSAGE) == WAIT_OBJECT_0;
        ok(Runs, "the search does not answer\n");
    }
    SendMessageW(Advanced, WM_COMMAND, MAKEWPARAM(ID_STOP, BN_CLICKED), (LPARAM)GetDlgItem(Advanced, ID_STOP));
    ok(!PeekMessageW(&Waiting, Advanced, WM_APP, 0xBFFF, PM_NOREMOVE), "the answer of the stopped search still comes, message %#x\n", Waiting.message);
    ok(ListView_GetItemCount(GetDlgItem(Advanced, ID_RESULTS)) == 0, "%d results\n", ListView_GetItemCount(GetDlgItem(Advanced, ID_RESULTS)));
    ok(!IsWindowEnabled(GetDlgItem(Advanced, ID_STOP)), "Stop is still on\n");
    ok(IsWindowEnabled(GetDlgItem(Advanced, ID_FIND_NOW)), "Find Now is off\n");
    PostMessageW(Advanced, WM_COMMAND, IDCANCEL, 0);
    PostMessageW(MainWindow, WM_COMMAND, IDCANCEL, 0);
}

static LRESULT CALLBACK DriverProc(HWND Window, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    KIND Kind;

    if (Msg == WM_OPENED && Stopping)
    {
        if (KindOf((HWND)wParam) == Main)
        {
            MainWindow = (HWND)wParam;
            PostMessageW(MainWindow, WM_COMMAND, MAKEWPARAM(ID_ADVANCED, BN_CLICKED), (LPARAM)GetDlgItem(MainWindow, ID_ADVANCED));
        }
        else
        {
            StopSearch((HWND)wParam);
        }
        return 0;
    }
    if (Msg == WM_OPENED)
    {
        Kind = KindOf((HWND)wParam);
        if (Kind == Main)
            AnswerMain((HWND)wParam);
        else if (Kind != Other)
            AnswerOther((HWND)wParam, Kind);
        else if (GetDlgItem((HWND)wParam, IDOK) || GetDlgItem((HWND)wParam, IDCANCEL))
        {
            ok(FALSE, "'%S': another window came up\n", Now->Names);
            PostMessageW((HWND)wParam, WM_COMMAND, IDCANCEL, 0);
            PostMessageW(MainWindow, WM_COMMAND, IDCANCEL, 0);
        }
        return 0;
    }
    if (Msg == WM_CLOSED)
    {
        if (GiveUp)
            PostMessageW(MainWindow, WM_COMMAND, IDCANCEL, 0);
        else if (PressAgain)
            Press(MainWindow, IDOK);
        PressAgain = FALSE;
        return 0;
    }
    if (Msg == WM_IDLE)
    {
        if (AnswerCount == 0)
            TypeOver();
        return 0;
    }
    return DefWindowProcW(Window, Msg, wParam, lParam);
}

static VOID CheckSelection(const DS_SELECTION *Selection)
{
    WCHAR Path[512], Domain[256];
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    DWORD SidSize = sizeof(Sid), DomainLength = _countof(Domain);
    SID_NAME_USE Use = SidTypeUnknown;
    const VARIANT *Value = Selection->pvarFetchedAttributes;
    NETSETUP_JOIN_STATUS Join;
    PWSTR Group = NULL;
    BOOL Local;

    ok(LookupAccountNameW(NULL, Selection->pwzName, Sid, &SidSize, Domain, &DomainLength, &Use), "%S: no such account\n",
       Selection->pwzName);
    ok(Value != NULL && V_VT(Value) == (VT_ARRAY | VT_UI1), "%S: the SID has type %x\n", Selection->pwzName, Value ? V_VT(Value) : 0);
    if (Value != NULL && V_VT(Value) == (VT_ARRAY | VT_UI1))
        ok(EqualSid(V_ARRAY(Value)->pvData, Sid), "%S: wrong SID\n", Selection->pwzName);
    ok(!wcscmp(Selection->pwzClass, Use == SidTypeUser ? L"User" : L"Group"), "%S: class '%S'\n", Selection->pwzName, Selection->pwzClass);
    ok(Selection->pwzUPN != NULL && !*Selection->pwzUPN, "%S: UPN '%S'\n", Selection->pwzName, Selection->pwzUPN);
    ok(Selection->flScopeType == DSOP_SCOPE_TYPE_TARGET_COMPUTER, "%S: scope %lx\n", Selection->pwzName, Selection->flScopeType);

    Local = Use == SidTypeUser || Use == SidTypeAlias || Use == SidTypeGroup;
    Path[0] = UNICODE_NULL;
    if (Local && NetGetJoinInformation(NULL, &Group, &Join) == NERR_Success)
        StringCchPrintfW(Path, _countof(Path), L"WinNT://%s/%s/%s", Group, Computer, Selection->pwzName);
    NetApiBufferFree(Group);
    ok(!wcscmp(Selection->pwzADsPath, Path), "%S: path '%S', expected '%S'\n", Selection->pwzName, Selection->pwzADsPath, Path);
    if (Value == NULL)
        return;
    ok(V_VT(&Value[1]) == (Local ? VT_BSTR : VT_EMPTY), "%S: the description has type %x\n", Selection->pwzName, V_VT(&Value[1]));
    ok(V_VT(&Value[2]) == VT_EMPTY, "%S: an attribute that does not exist has type %x\n", Selection->pwzName, V_VT(&Value[2]));
}

static VOID CheckData(IDataObject *Data)
{
    FORMATETC Format = { (CLIPFORMAT)RegisterClipboardFormat(CFSTR_DSOP_DS_SELECTION_LIST), NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM Medium;
    DS_SELECTION_LIST *List;
    WCHAR Names[512] = L"";
    HRESULT hr;
    ULONG Index;

    ZeroMemory(&Medium, sizeof(Medium));
    hr = IDataObject_GetData(Data, &Format, &Medium);
    ok(hr == S_OK, "'%S': GetData gives 0x%08lx\n", Now->Names, hr);
    if (hr != S_OK)
        return;
    List = GlobalLock(Medium.hGlobal);
    ok(List->cFetchedAttributes == 3, "'%S': %lu attributes\n", Now->Names, List->cFetchedAttributes);
    for (Index = 0; Index < List->cItems; Index++)
    {
        if (Index)
            StringCchCatW(Names, _countof(Names), L";");
        StringCchCatW(Names, _countof(Names), List->aDsSelection[Index].pwzName);
        CheckSelection(&List->aDsSelection[Index]);
    }
    ok(!wcscmp(Names, Now->Selected), "'%S': got '%S' and not '%S'\n", Now->Names, Names, Now->Selected);
    GlobalUnlock(Medium.hGlobal);
    ReleaseStgMedium(&Medium);
}

static VOID TestNames(const CASE *Case)
{
    static PCWSTR Attributes[] = { L"ObjectSid", L"Description", L"lntNoSuchAttribute" };
    DSOP_SCOPE_INIT_INFO Scope = { sizeof(Scope) };
    DSOP_INIT_INFO Init = { sizeof(Init) };
    IDsObjectPicker *Picker;
    IDataObject *Data = NULL;
    HRESULT hr;

    Now = Case;
    trace("'%S' %S\n", Case->Names, Case->Answer);
    MainWindow = NULL;
    GiveUp = PressAgain = FALSE;
    AnswerCount = SeenCount = 0;
    ZeroMemory(Seen, sizeof(Seen));
    hr = CoCreateInstance(&CLSID_DsObjectPicker, NULL, CLSCTX_INPROC_SERVER, &IID_IDsObjectPicker, (PVOID *)&Picker);
    ok(hr == S_OK, "'%S': CoCreateInstance gives 0x%08lx\n", Case->Names, hr);
    if (hr != S_OK)
        return;
    Scope.flType = DSOP_SCOPE_TYPE_TARGET_COMPUTER;
    Scope.flScope = Case->Scope;
    Scope.FilterFlags.flDownlevel = Case->Filter;
    Init.cDsScopeInfos = 1;
    Init.aDsScopeInfos = &Scope;
    Init.flOptions = Case->Options;
    Init.cAttributesToFetch = _countof(Attributes);
    Init.apwzAttributeNames = Attributes;
    hr = Picker->lpVtbl->Initialize(Picker, &Init);
    ok(hr == S_OK, "'%S': Initialize gives 0x%08lx\n", Case->Names, hr);
    if (hr == S_OK)
    {
        hr = Picker->lpVtbl->InvokeDialog(Picker, Owner, &Data);
        ok(hr == Case->Result, "'%S': InvokeDialog gives 0x%08lx and not 0x%08lx\n", Case->Names, hr, Case->Result);
        ok(MainWindow != NULL, "'%S': no window showed up\n", Case->Names);
        ok(!wcscmp(Seen, Case->Windows), "'%S': the windows are '%S' and not '%S'\n", Case->Names, Seen, Case->Windows);
        ok((Data != NULL) == (Case->Result == S_OK), "'%S': the selection is %p\n", Case->Names, Data);
        ok(IsWindowEnabled(Owner), "'%S': the owner stays off\n", Case->Names);
    }
    if (Data != NULL)
    {
        CheckData(Data);
        IDataObject_Release(Data);
    }
    Picker->lpVtbl->Release(Picker);
}

static VOID TestOwner(VOID)
{
    DSOP_SCOPE_INIT_INFO Scope = { sizeof(Scope), DSOP_SCOPE_TYPE_TARGET_COMPUTER, DSOP_SCOPE_FLAG_STARTING_SCOPE };
    DSOP_INIT_INFO Init = { sizeof(Init) };
    IDsObjectPicker *Picker;
    IDataObject *Data = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_DsObjectPicker, NULL, CLSCTX_INPROC_SERVER, &IID_IDsObjectPicker, (PVOID *)&Picker);
    ok(hr == S_OK, "CoCreateInstance gives 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    hr = Picker->lpVtbl->InvokeDialog(Picker, Owner, &Data);
    ok(hr == E_UNEXPECTED, "Not initialized: 0x%08lx\n", hr);
    hr = Picker->lpVtbl->InvokeDialog(Picker, NULL, &Data);
    ok(hr == E_INVALIDARG, "Not initialized and no owner: 0x%08lx\n", hr);
    Scope.FilterFlags.flDownlevel = DOWN_ACCOUNTS;
    Init.cDsScopeInfos = 1;
    Init.aDsScopeInfos = &Scope;
    hr = Picker->lpVtbl->Initialize(Picker, &Init);
    ok(hr == S_OK, "Initialize gives 0x%08lx\n", hr);
    hr = Picker->lpVtbl->InvokeDialog(Picker, NULL, &Data);
    ok(hr == E_INVALIDARG, "No owner: 0x%08lx\n", hr);
    ok(Data == NULL, "No owner: the selection is %p\n", Data);
    Picker->lpVtbl->Release(Picker);
}

static VOID TestStop(VOID)
{
    DSOP_SCOPE_INIT_INFO Scope = { sizeof(Scope), DSOP_SCOPE_TYPE_TARGET_COMPUTER, DSOP_SCOPE_FLAG_STARTING_SCOPE };
    DSOP_INIT_INFO Init = { sizeof(Init) };
    IDsObjectPicker *Picker;
    IDataObject *Data = NULL;
    HRESULT hr;

    if (!is_reactos())
    {
        skip("The messages inside the window of Windows 11 are its own\n");
        return;
    }
    hr = CoCreateInstance(&CLSID_DsObjectPicker, NULL, CLSCTX_INPROC_SERVER, &IID_IDsObjectPicker, (PVOID *)&Picker);
    ok(hr == S_OK, "CoCreateInstance gives 0x%08lx\n", hr);
    if (hr != S_OK)
        return;
    Scope.FilterFlags.flDownlevel = DOWN_ACCOUNTS;
    Init.cDsScopeInfos = 1;
    Init.aDsScopeInfos = &Scope;
    hr = Picker->lpVtbl->Initialize(Picker, &Init);
    ok(hr == S_OK, "Initialize gives 0x%08lx\n", hr);
    if (hr == S_OK)
    {
        Now = &Cases[0];
        Stopping = TRUE;
        hr = Picker->lpVtbl->InvokeDialog(Picker, Owner, &Data);
        ok(hr == S_FALSE, "InvokeDialog gives 0x%08lx\n", hr);
        Stopping = FALSE;
    }
    Picker->lpVtbl->Release(Picker);
}

START_TEST(SelectNames)
{
    WNDCLASSW Class = { 0, DriverProc };
    DWORD Length = _countof(Computer);
    HANDLE Before = NULL, After = NULL;
    HHOOK Hook;
    UINT Index;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    GetComputerNameW(Computer, &Length);
    Class.lpszClassName = L"LntPickerDriver";
    RegisterClassW(&Class);
    Driver = CreateWindowExW(0, Class.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    Owner = CreateWindowExW(0, L"Static", L"Owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 300, 200, NULL, NULL, NULL, NULL);
    Hook = SetWindowsHookExW(WH_CALLWNDPROCRET, WatchDialogs, NULL, GetCurrentThreadId());
    ok(Driver != NULL && Owner != NULL && Hook != NULL, "The windows are %p and %p, the hook %p, error %lu\n", Driver, Owner,
       Hook, GetLastError());
    if (Driver != NULL && Owner != NULL && Hook != NULL)
    {
        GetCurrentActCtx(&Before);
        for (Index = 0; Index < _countof(Cases); Index++)
            TestNames(&Cases[Index]);
        GetCurrentActCtx(&After);
        ok(Before == After, "The activation context was %p and is %p\n", Before, After);
        TestOwner();
        TestStop();
    }
    UnhookWindowsHookEx(Hook);
    DestroyWindow(Owner);
    DestroyWindow(Driver);
    CoUninitialize();
}
