/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the page and the editor for the permissions of an object
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <apitest.h>
#define COBJMACROS
#include <ole2.h>
#include <commctrl.h>
#include <objsel.h>
#include <aclui.h>
#include <sddl.h>
#include <strsafe.h>

#ifndef SI_VIEW_ONLY
#define SI_VIEW_ONLY 0x00400000L
#endif
#ifndef SI_PERMS_ELEVATION_REQUIRED
#define SI_PERMS_ELEVATION_REQUIRED 0x01000000L
#endif

#define ID_LIST         1000
#define ID_ADVANCED     1005
#define ID_ADD          1001
#define ID_REMOVE       1002
#define ID_EDIT         1003
#define ID_CHECKS       1004
#define ID_LABEL        1008
#define ID_ALLOW        1009
#define ID_UNAVAILABLE  1012
#define ID_GROUPS       1013
#define ID_NAME         1015
#define ID_LONG_LABEL   6024
#define ID_CLICK_EDIT   6027
#define ID_NOBODY       6040
#define ID_SHEET_TABS   0x3020
#define ID_PICK_PLACE   233
#define ID_PICK_NAMES   214
#define ID_PICK_CHECK   235
#define ID_SHEET_APPLY  0x3021

#define WM_PAGE_READY   (WM_APP + 1)
#define WM_BOX_READY    (WM_APP + 2)

static const GUID IID_Info1 = { 0x965fc360, 0x16ff, 0x11d0, { 0x91, 0xcb, 0x00, 0xaa, 0x00, 0xbb, 0xb7, 0x23 } };
static const GUID IID_Info3 = { 0xe2cdc9cc, 0x31bd, 0x4f8f, { 0x8c, 0x8b, 0xb6, 0x41, 0xaf, 0x51, 0x6a, 0x1a } };

typedef struct _INFO3
{
    const struct _INFO3_VTABLE *Table;
} INFO3;

typedef struct _INFO3_VTABLE
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(INFO3 *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(INFO3 *);
    ULONG (STDMETHODCALLTYPE *Release)(INFO3 *);
    HRESULT (STDMETHODCALLTYPE *GetFullResourceName)(INFO3 *, LPWSTR *);
    HRESULT (STDMETHODCALLTYPE *OpenElevatedEditor)(INFO3 *, HWND, SI_PAGE_TYPE);
} INFO3_VTABLE;

typedef void (*SCRIPT)(HWND Page, HWND Sheet);

typedef struct _OBJECT
{
    ISecurityInformation Info;
    INFO3 Info3;
    LONG References;
    BOOL HasInfo3;
    DWORD Flags;
    PCWSTR Sddl;
    PCWSTR FullName;
    PCWSTR Server;
    PCWSTR Picked;          /* the names to type into the window of Add, or nothing to close it */
    ULONG Pickers;
    HRESULT GetResult;
    HRESULT SetResult;
    HRESULT EditorResult;
    SCRIPT Scripts[2];      /* of the page, and of the editor that it opens */
    ULONG Shown;
    char Calls[200];
    SECURITY_DESCRIPTOR_CONTROL Control;
    WCHAR Saved[400];
} OBJECT;

typedef struct _BOX
{
    PCWSTR Text;            /* what has to be in it */
    INT Answer;
} BOX;

static OBJECT *Current;
static HWND Helper, WaitingPage;
static BOX Boxes[4];
static ULONG BoxCount, BoxNext;
static WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1];
static WNDPROC ListProc;

static SI_ACCESS FileRights[] =
{
    { &GUID_NULL, 0x1f01ff, L"Full control", SI_ACCESS_GENERAL | SI_ACCESS_SPECIFIC },
    { &GUID_NULL, 0x1301bf, L"Modify", SI_ACCESS_GENERAL },
    { &GUID_NULL, 0x1200a9, L"Read & execute", SI_ACCESS_GENERAL },
    { &GUID_NULL, 0x1200a9, L"List folder contents", SI_ACCESS_CONTAINER },
    { &GUID_NULL, 0x120089, L"Read", SI_ACCESS_GENERAL },
    { &GUID_NULL, 0x100116, L"Write", SI_ACCESS_GENERAL },
    { &GUID_NULL, 0x1000a0, L"Traverse", SI_ACCESS_SPECIFIC },
};

#define OICI (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE)
static SI_ACCESS FolderRights[] =
{
    { &GUID_NULL, 0x1f01ff, L"Full control", SI_ACCESS_GENERAL | SI_ACCESS_SPECIFIC | OICI },
    { &GUID_NULL, 0x1301bf, L"Modify", SI_ACCESS_GENERAL | OICI },
    { &GUID_NULL, 0x1200a9, L"Read & execute", SI_ACCESS_GENERAL | OICI },
    { &GUID_NULL, 0x1200a9, L"List folder contents", SI_ACCESS_CONTAINER | CONTAINER_INHERIT_ACE },
    { &GUID_NULL, 0x120089, L"Read", SI_ACCESS_GENERAL | OICI },
    { &GUID_NULL, 0x100116, L"Write", SI_ACCESS_GENERAL | OICI },
    { &GUID_NULL, 0x1000a0, L"Traverse", SI_ACCESS_SPECIFIC },
};

static void Called(const char *Format, ...)
{
    size_t Length = strlen(Current->Calls);
    va_list Args;

    va_start(Args, Format);
    StringCchVPrintfA(Current->Calls + Length, ARRAYSIZE(Current->Calls) - Length, Format, Args);
    va_end(Args);
}

/* THE OBJECT *****************************************************************/

static HRESULT STDMETHODCALLTYPE InfoQuery(ISecurityInformation *This, REFIID Iid, void **Out)
{
    *Out = NULL;
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_Info1))
        *Out = &Current->Info;
    else if (IsEqualGUID(Iid, &IID_Info3) && Current->HasInfo3)
        *Out = &Current->Info3;
    if (*Out == NULL)
        return E_NOINTERFACE;
    Current->References++;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE InfoAddRef(ISecurityInformation *This)
{
    return ++Current->References;
}

static ULONG STDMETHODCALLTYPE InfoRelease(ISecurityInformation *This)
{
    return --Current->References;
}

static HRESULT STDMETHODCALLTYPE InfoGetObject(ISecurityInformation *This, PSI_OBJECT_INFO Info)
{
    memset(Info, 0, sizeof(*Info));
    Info->dwFlags = Current->Flags;
    Info->pszObjectName = (LPWSTR)L"Thing";
    Info->pszServerName = (LPWSTR)Current->Server;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE InfoGetSecurity(ISecurityInformation *This, SECURITY_INFORMATION What,
                                                 PSECURITY_DESCRIPTOR *Descriptor, BOOL Default)
{
    Called("get %lx %d;", What, Default);
    *Descriptor = NULL;
    if (FAILED(Current->GetResult) || Current->Sddl == NULL)
        return Current->GetResult;
    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(Current->Sddl, SDDL_REVISION_1, Descriptor, NULL),
       "%s: error %lu\n", wine_dbgstr_w(Current->Sddl), GetLastError());
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE InfoSetSecurity(ISecurityInformation *This, SECURITY_INFORMATION What,
                                                 PSECURITY_DESCRIPTOR Descriptor)
{
    BOOL Present = FALSE, Defaulted;
    size_t Length = 0;
    DWORD Revision, i;
    PACE_HEADER Ace;
    PACL Acl = NULL;
    LPWSTR Sid;

    Called("set %lx;", What);
    GetSecurityDescriptorControl(Descriptor, &Current->Control, &Revision);
    ok(GetSecurityDescriptorDacl(Descriptor, &Present, &Acl, &Defaulted) && Present, "no list\n");
    Current->Saved[0] = 0;
    for (i = 0; Acl != NULL && i < Acl->AceCount && GetAce(Acl, i, (void **)&Ace); i++)
    {
        ConvertSidToStringSidW(&((PACCESS_ALLOWED_ACE)Ace)->SidStart, &Sid);
        StringCchPrintfW(Current->Saved + Length, ARRAYSIZE(Current->Saved) - Length, L"(%u %x %lx %s)", Ace->AceType,
                         Ace->AceFlags, ((PACCESS_ALLOWED_ACE)Ace)->Mask, Sid);
        Length = wcslen(Current->Saved);
        LocalFree(Sid);
    }
    return Current->SetResult;
}

static HRESULT STDMETHODCALLTYPE InfoGetRights(ISecurityInformation *This, const GUID *Type, DWORD Flags,
                                               PSI_ACCESS *Access, ULONG *Count, ULONG *Default)
{
    *Access = (Current->Flags & SI_CONTAINER) ? FolderRights : FileRights;
    *Count = ARRAYSIZE(FileRights);
    *Default = 2;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE InfoMap(ISecurityInformation *This, const GUID *Type, UCHAR *AceFlags, ACCESS_MASK *Mask)
{
    static GENERIC_MAPPING Mapping = { 0x120089, 0x120116, 0x1200a0, 0x1f01ff };

    MapGenericMask(Mask, &Mapping);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE InfoGetInherit(ISecurityInformation *This, PSI_INHERIT_TYPE *Types, ULONG *Count)
{
    return E_NOTIMPL;
}

/* the list changes when a name is found: this wakes up the one who waits for it */
static LRESULT CALLBACK ListWatch(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    LRESULT Result = CallWindowProcW(ListProc, Window, Message, wParam, lParam);

    if (Message == LVM_SETITEMW || Message == LVM_SETITEMTEXTW || Message == LVM_SETITEMA || Message == LVM_SETITEMTEXTA ||
        Message == LVM_INSERTITEMW || Message == LVM_REDRAWITEMS || Message == LVM_SORTITEMS || Message == LVM_UPDATE)
        PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
    return Result;
}

static HRESULT STDMETHODCALLTYPE InfoCallback(ISecurityInformation *This, HWND Window, UINT Message, SI_PAGE_TYPE Type)
{
    Called("%x%s;", Message, Window != NULL ? "w" : "");
    ok(Type == SI_PAGE_PERM, "page %x\n", Type);
    if (Message == PSPCB_SI_INITDIALOG)
    {
        PostMessageW(Helper, WM_PAGE_READY, 0, (LPARAM)Window);
        ListProc = (WNDPROC)SetWindowLongPtrW(GetDlgItem(Window, ID_LIST), GWLP_WNDPROC, (LONG_PTR)ListWatch);
    }
    return S_OK;
}

static ISecurityInformationVtbl InfoTable =
{
    InfoQuery, InfoAddRef, InfoRelease, InfoGetObject, InfoGetSecurity, InfoSetSecurity, InfoGetRights, InfoMap,
    InfoGetInherit, InfoCallback
};

static HRESULT STDMETHODCALLTYPE Info3Query(INFO3 *This, REFIID Iid, void **Out)
{
    return InfoQuery(&Current->Info, Iid, Out);
}

static ULONG STDMETHODCALLTYPE Info3AddRef(INFO3 *This)
{
    return ++Current->References;
}

static ULONG STDMETHODCALLTYPE Info3Release(INFO3 *This)
{
    return --Current->References;
}

static HRESULT STDMETHODCALLTYPE Info3GetName(INFO3 *This, LPWSTR *Name)
{
    if (Current->FullName == NULL)
        return E_FAIL;
    *Name = (LPWSTR)Current->FullName;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Info3Open(INFO3 *This, HWND Window, SI_PAGE_TYPE Type)
{
    Called("editor%s %x;", Window != NULL ? "w" : "", Type);
    return Current->EditorResult;
}

static const INFO3_VTABLE Info3Table = { Info3Query, Info3AddRef, Info3Release, Info3GetName, Info3Open };

/* WHAT IS ON THE SCREEN ******************************************************/

static PCWSTR TextOf(HWND Page, UINT Id)
{
    static WCHAR Text[4][600];
    static ULONG Next;
    PWCHAR Buffer = Text[Next++ % 4], To = Buffer, From;

    Buffer[0] = 0;
    SendDlgItemMessageW(Page, Id, WM_GETTEXT, ARRAYSIZE(Text[0]), (LPARAM)Buffer);
    for (From = Buffer; *From != 0; From++)
    {
        if (*From != '&')
            *To++ = *From;
    }
    *To = 0;
    return Buffer;
}

static BOOL Shows(HWND Page, UINT Id)
{
    HWND Control = GetDlgItem(Page, Id);

    return Control != NULL && IsWindowVisible(Control);
}

#define check_shown(Page, Id, Expected) \
    ok(Shows(Page, Id) == (Expected), "control %u: shown %d\n", Id, Shows(Page, Id))

/* two marks for each line: X and - for boxes, x and . for grey ones, V and _ for a page that only shows */
static const char *BoxesOf(HWND Page)
{
    static char Marks[2][64];
    static ULONG Next;
    char *Buffer = Marks[Next++ % 2], *To = Buffer;
    HWND List = GetDlgItem(Page, ID_CHECKS), Box;
    WCHAR Class[32];
    UINT Line, Column;
    RECT Rect;

    for (Line = 0; Line < 16; Line++)
    {
        for (Column = 1; Column <= 2; Column++)
        {
            Box = GetDlgItem(List, 4 * Line + Column);
            if (Box == NULL)
                continue;
            GetClassNameW(Box, Class, ARRAYSIZE(Class));
            GetWindowRect(Box, &Rect);
            if (_wcsicmp(Class, L"Button") != 0)
                *To++ = (GetWindowLongW(Box, GWL_STYLE) & WS_VISIBLE) && Rect.right > Rect.left ? 'V' : '_';
            else if (SendMessageW(Box, BM_GETCHECK, 0, 0) == BST_CHECKED)
                *To++ = IsWindowEnabled(Box) ? 'X' : 'x';
            else
                *To++ = IsWindowEnabled(Box) ? '-' : '.';
        }
    }
    *To = 0;
    return Buffer;
}

#define check_boxes(Page, Expected) \
    ok(!strcmp(BoxesOf(Page), Expected), "boxes %s, expected %s\n", BoxesOf(Page), Expected)

static PCWSTR ItemText(HWND Page, INT Item)
{
    static WCHAR Text[300];
    LVITEMW Get = { LVIF_TEXT };

    Text[0] = 0;
    Get.pszText = Text;
    Get.cchTextMax = ARRAYSIZE(Text);
    SendDlgItemMessageW(Page, ID_LIST, LVM_GETITEMTEXTW, Item, (LPARAM)&Get);
    return Text;
}

static INT ItemCount(HWND Page)
{
    return (INT)SendDlgItemMessageW(Page, ID_LIST, LVM_GETITEMCOUNT, 0, 0);
}

static INT Selected(HWND Page)
{
    return (INT)SendDlgItemMessageW(Page, ID_LIST, LVM_GETNEXTITEM, -1, LVNI_SELECTED);
}

/* Add is there for those who can choose an account */
static BOOL CanPick(void)
{
    DSOP_SCOPE_INIT_INFO Scope = { sizeof(Scope), DSOP_SCOPE_TYPE_TARGET_COMPUTER, DSOP_SCOPE_FLAG_STARTING_SCOPE };
    DSOP_INIT_INFO Init = { sizeof(Init) };
    IDsObjectPicker *Picker;
    HRESULT hr;

    Scope.FilterFlags.flDownlevel = DSOP_DOWNLEVEL_FILTER_USERS;
    Init.cDsScopeInfos = 1;
    Init.aDsScopeInfos = &Scope;
    hr = CoCreateInstance(&CLSID_DsObjectPicker, NULL, CLSCTX_INPROC_SERVER, &IID_IDsObjectPicker, (void **)&Picker);
    if (FAILED(hr))
        return FALSE;
    hr = Picker->lpVtbl->Initialize(Picker, &Init);
    Picker->lpVtbl->Release(Picker);
    return SUCCEEDED(hr);
}

#define WINDOW_LIMIT 600000        /* longer than a wait for names */
static ULONGLONG WaitMs = 300000;  /* only a test that fails waits this long, and only once */

static void WaitForNames(HWND Page, INT Count)
{
    ULONGLONG End = GetTickCount64() + WaitMs, Now;
    MSG Message;
    INT Item;

    if (!GetDlgItem(Page, ID_LIST))
    {
        ok(FALSE, "the page has no list\n");
        return;
    }
    for (;;)
    {
        for (Item = 0; Item < ItemCount(Page); Item++)
        {
            if (!wcsncmp(ItemText(Page, Item), L"S-1-", 4))
                break;
        }
        if (Item != 0 && Item == ItemCount(Page))
        {
            ok(Item == Count, "%d items, not %d\n", Item, Count);
            return;
        }
        /* the names may come in sent messages, which GetMessage would handle without returning */
        Now = GetTickCount64();
        if (Now >= End ||
            MsgWaitForMultipleObjectsEx(0, NULL, (DWORD)(End - Now), QS_ALLINPUT, MWMO_INPUTAVAILABLE) != WAIT_OBJECT_0)
        {
            ok(FALSE, "the names of %d items do not come\n", ItemCount(Page));
            WaitMs = 0;
            return;
        }
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
}

static PCWSTR ServerPlace;

/* the groups that every computer has are shown with the name of the computer */
#define check_item(Page, Item, Name, Builtin) check_item_(__LINE__, Page, Item, Name, Builtin)
static void check_item_(int Line, HWND Page, INT Item, PCWSTR Name, BOOL Builtin)
{
    WCHAR Expected[100];

    if (Builtin)
        StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"%s (%s\\%s)", Name, Current->Server != NULL ? ServerPlace : Computer, Name);
    else
        StringCchCopyW(Expected, ARRAYSIZE(Expected), Name);
    ok_(__FILE__, Line)(!wcscmp(ItemText(Page, Item), Expected), "item %d is %s, expected %s\n", Item,
                        wine_dbgstr_w(ItemText(Page, Item)), wine_dbgstr_w(Expected));
}

/* a name that is too long for one line has another label */
#define check_label(Page, Name) check_label_(__LINE__, Page, Name)
static void check_label_(int Line, HWND Page, PCWSTR Name)
{
    HWND Label = GetDlgItem(Page, ID_LABEL);
    WCHAR Expected[100] = L"Permissions";
    HGDIOBJ Old;
    SIZE Size;
    RECT Rect;
    BOOL Long;
    HDC Dc;
    UINT Id;

    if (Name != NULL)
        StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"Permissions for %s", Name);
    GetClientRect(Label, &Rect);
    Dc = GetDC(Label);
    Old = SelectObject(Dc, (HGDIOBJ)SendMessageW(Label, WM_GETFONT, 0, 0));
    GetTextExtentPoint32W(Dc, Expected, lstrlenW(Expected), &Size);
    SelectObject(Dc, Old);
    ReleaseDC(Label, Dc);
    Long = Size.cx > Rect.right;
    Id = Long ? ID_LONG_LABEL : ID_LABEL;
    ok_(__FILE__, Line)(Shows(Page, Id) && !Shows(Page, Long ? ID_LABEL : ID_LONG_LABEL),
                        "labels shown %d %d\n", Shows(Page, ID_LABEL), Shows(Page, ID_LONG_LABEL));
    ok_(__FILE__, Line)(!wcscmp(TextOf(Page, Id), Expected), "label %s, expected %s\n", wine_dbgstr_w(TextOf(Page, Id)),
                        wine_dbgstr_w(Expected));
}

/* WHAT THE USER DOES *********************************************************/

static void Select(HWND Page, INT Item)
{
    LVITEMW Set = { 0 };

    Set.state = Set.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    SendDlgItemMessageW(Page, ID_LIST, LVM_SETITEMSTATE, Item, (LPARAM)&Set);
}

static void ClickBox(HWND Page, UINT Line, BOOL Deny)
{
    SendDlgItemMessageW(GetDlgItem(Page, ID_CHECKS), 4 * Line + (Deny ? 2 : 1), BM_CLICK, 0, 0);
}

static void Press(HWND Page, UINT Id)
{
    SendDlgItemMessageW(Page, Id, BM_CLICK, 0, 0);
}

static void PressSheet(HWND Sheet, INT Button)
{
    SendMessageW(Sheet, PSM_PRESSBUTTON, Button, 0);
}

static BOOL CanApply(HWND Sheet)
{
    return IsWindowEnabled(GetDlgItem(Sheet, ID_SHEET_APPLY));
}

static void ExpectBox(PCWSTR Text, INT Answer)
{
    Boxes[BoxCount].Text = Text;
    Boxes[BoxCount++].Answer = Answer;
}

static HWND OpenPicker;

static void AnswerBox(HWND Box)
{
    WCHAR Text[1200] = L"", Part[700], *From, *To;
    HWND Child;

    for (Child = GetWindow(Box, GW_CHILD); Child != NULL; Child = GetWindow(Child, GW_HWNDNEXT))
    {
        Part[0] = 0;
        SendMessageW(Child, WM_GETTEXT, ARRAYSIZE(Part), (LPARAM)Part);
        StringCchCatW(Text, ARRAYSIZE(Text), Part);
        StringCchCatW(Text, ARRAYSIZE(Text), L"|");
    }
    for (From = To = Text; *From != 0; From++)
    {
        if (*From != '\r')
            *To++ = *From;
    }
    *To = 0;
    ok(BoxNext < BoxCount, "a box nobody expected: %s\n", wine_dbgstr_w(Text));
    if (BoxNext >= BoxCount)
    {
        PostMessageW(Box, WM_COMMAND, GetDlgItem(Box, IDNO) != NULL ? IDNO : IDCANCEL, 0);
        if (OpenPicker != NULL)
            PostMessageW(OpenPicker, WM_COMMAND, IDCANCEL, 0);
        return;
    }
    ok(wcsstr(Text, Boxes[BoxNext].Text) != NULL, "box %s, expected %s\n", wine_dbgstr_w(Text),
       wine_dbgstr_w(Boxes[BoxNext].Text));
    PostMessageW(Box, WM_COMMAND, Boxes[BoxNext++].Answer, 0);
}

static void AnswerPicker(HWND Picker)
{
    WCHAR Place[100] = L"";

    Current->Pickers++;
    OpenPicker = Picker;
    GetDlgItemTextW(Picker, ID_PICK_PLACE, Place, ARRAYSIZE(Place));
    ok(!_wcsicmp(Place, Current->Server != NULL ? Current->Server : Computer), "the names are from %s\n", wine_dbgstr_w(Place));
    if (Current->Picked != NULL)
        SetDlgItemTextW(Picker, ID_PICK_NAMES, Current->Picked);
    PostMessageW(Picker, WM_COMMAND, Current->Picked != NULL ? IDOK : IDCANCEL, 0);
}

static LRESULT CALLBACK HelperProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HWND Page = (HWND)lParam;
    SCRIPT Script;


    switch (Message)
    {
        case WM_PAGE_READY:
            /* a box came up before the sheet is shown */
            if (!IsWindowVisible(GetParent(Page)))
            {
                WaitingPage = Page;
                return 0;
            }
            Script = Current->Shown < ARRAYSIZE(Current->Scripts) ? Current->Scripts[Current->Shown] : NULL;
            Current->Shown++;
            ok(Script != NULL, "page %lu\n", Current->Shown);
            if (Script != NULL)
                Script(Page, GetParent(Page));
            else
                PressSheet(GetParent(Page), PSBTN_CANCEL);
            return 0;

        case WM_BOX_READY:
            /* a window without controls is the sheet, which Windows 11 still makes while the page waits for something */
            if (GetDlgItem((HWND)lParam, ID_PICK_NAMES) != NULL && GetDlgItem((HWND)lParam, ID_PICK_CHECK) != NULL)
                AnswerPicker((HWND)lParam);
            else if (GetWindow((HWND)lParam, GW_CHILD) != NULL && GetDlgItem((HWND)lParam, ID_SHEET_TABS) == NULL)
                AnswerBox((HWND)lParam);
            return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* what is posted while a window is made arrives when its message loop runs */
static LRESULT CALLBACK CreateHook(int Code, WPARAM wParam, LPARAM lParam)
{
    HWND Window = (HWND)wParam;
    WCHAR Class[16];

    if (Code == HCBT_CREATEWND && !(((CBT_CREATEWNDW *)lParam)->lpcs->style & WS_CHILD) &&
        GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !wcscmp(Class, L"#32770"))
        PostMessageW(Helper, WM_BOX_READY, 0, (LPARAM)Window);
    if (Code == HCBT_DESTROYWND && Window == OpenPicker)
        OpenPicker = NULL;
    if (Code == HCBT_DESTROYWND && WaitingPage != NULL && GetClassNameW(Window, Class, ARRAYSIZE(Class)) &&
        !wcscmp(Class, L"#32770"))
    {
        PostMessageW(Helper, WM_PAGE_READY, 0, (LPARAM)WaitingPage);
        WaitingPage = NULL;
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static void Prepare(OBJECT *Object, DWORD Flags, PCWSTR Sddl, SCRIPT Script)
{
    memset(Object, 0, sizeof(*Object));
    Object->Info.lpVtbl = &InfoTable;
    Object->Info3.Table = &Info3Table;
    Object->References = 1;
    Object->Flags = Flags;
    Object->Sddl = Sddl;
    Object->Scripts[0] = Script;
    Object->HasInfo3 = (Flags & SI_VIEW_ONLY) != 0;
    Object->FullName = L"C:\\Folder\\Thing";
    Current = Object;
    BoxCount = BoxNext = 0;
}

static BOOL Hung;

static BOOL CALLBACK CancelWindow(HWND Window, LPARAM lParam)
{
    if (GetDlgItem(Window, ID_SHEET_TABS) != NULL)
        PostMessageW(Window, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
    else if (IsWindowVisible(Window))
        PostMessageW(Window, WM_COMMAND, IDCANCEL, 0);
    return TRUE;
}

/* the windows on top of a window go first, so this comes again until the call returns */
static void CALLBACK EndWindows(HWND Window, UINT Message, UINT_PTR Id, DWORD Time)
{
    ok(Hung, "the page is still open after %d ms\n", WINDOW_LIMIT);
    Hung = TRUE;
    SetTimer(Window, Id, 1000, EndWindows);
    EnumThreadWindows(GetCurrentThreadId(), CancelWindow, 0);
}

static BOOL LimitWindows(int Line)
{
    ok_(__FILE__, Line)(!Hung, "not shown, because an earlier page did not end\n");
    if (Hung)
        return FALSE;
    ok_(__FILE__, Line)(SetTimer(Helper, 1, WINDOW_LIMIT, EndWindows) != 0, "error %lu\n", GetLastError());
    return TRUE;
}

#define Edit(Expected) Edit_(__LINE__, Expected)
static void Edit_(int Line, INT Expected)
{
    INT Result;

    if (!LimitWindows(Line))
        return;
    Result = EditSecurity(NULL, &Current->Info);
    KillTimer(Helper, 1);
    ok_(__FILE__, Line)(Result == Expected, "EditSecurity returned %d, expected %d\n", Result, Expected);
    ok_(__FILE__, Line)(Current->References == 1, "%ld references\n", Current->References);
    ok_(__FILE__, Line)(BoxNext == BoxCount, "%lu boxes of %lu\n", BoxNext, BoxCount);
}

#define Show() Show_(__LINE__)
static void Show_(int Line)
{
    PROPSHEETHEADERW Header = { sizeof(Header) };
    HPROPSHEETPAGE Page;

    if (!LimitWindows(Line))
        return;
    Page = CreateSecurityPage(&Current->Info);
    ok_(__FILE__, Line)(Page != NULL, "error %lu\n", GetLastError());
    if (Page == NULL)
    {
        KillTimer(Helper, 1);
        return;
    }
    Header.dwFlags = PSH_NOCONTEXTHELP;
    Header.pszCaption = L"Test";
    Header.nPages = 1;
    Header.phpage = &Page;
    PropertySheetW(&Header);
    KillTimer(Helper, 1);
    ok_(__FILE__, Line)(Current->References == 1, "%ld references\n", Current->References);
    ok_(__FILE__, Line)(BoxNext == BoxCount, "%lu boxes of %lu\n", BoxNext, BoxCount);
}

#define check_calls(Expected) \
    ok(!strcmp(Current->Calls, Expected), "calls %s, expected %s\n", Current->Calls, Expected)

#define check_saved(Expected) \
    ok(!wcscmp(Current->Saved, Expected), "saved %s, expected %s\n", wine_dbgstr_w(Current->Saved), \
       wine_dbgstr_w(Expected))

/* THE TESTS ******************************************************************/

#define TWO    L"O:BAG:BAD:P(A;;0x1f01ff;;;WD)(A;;0x1200a9;;;BG)"
#define FOUR   L"O:BAG:BAD:P(A;;0x1f01ff;;;WD)(A;;0x1200a9;;;BG)(A;;0x4;;;AU)(A;;0x1f01ff;;;CO)"
#define EVERY  L"(0 0 1f01ff S-1-1-0)"
#define GUESTS L"S-1-5-32-546)"

static void ScriptList(HWND Page, HWND Sheet)
{
    WCHAR Title[100] = L"";

    GetWindowTextW(Sheet, Title, ARRAYSIZE(Title));
    ok(!wcscmp(Title, L"Permissions for Thing"), "title %s\n", wine_dbgstr_w(Title));
    ok(GetFocus() == GetDlgItem(Page, ID_LIST), "focus on %d\n", GetDlgCtrlID(GetFocus()));
    WaitForNames(Page, 4);
    ok(ItemCount(Page) == 4, "%d items\n", ItemCount(Page));
    check_item(Page, 0, L"Everyone", FALSE);
    check_item(Page, 1, L"CREATOR OWNER", FALSE);
    check_item(Page, 2, L"Authenticated Users", FALSE);
    check_item(Page, 3, L"Guests", TRUE);
    ok(Selected(Page) == 0, "%d is selected\n", Selected(Page));
    ok(!CanApply(Sheet), "Apply is enabled\n");

    check_shown(Page, ID_GROUPS, TRUE);
    check_shown(Page, ID_LIST, TRUE);
    check_shown(Page, ID_ADD, TRUE);
    check_shown(Page, ID_REMOVE, TRUE);
    check_shown(Page, ID_ALLOW, TRUE);
    check_shown(Page, ID_CHECKS, TRUE);
    check_shown(Page, ID_ADVANCED, FALSE);
    check_shown(Page, ID_NAME, FALSE);
    check_shown(Page, ID_EDIT, FALSE);
    check_shown(Page, ID_CLICK_EDIT, FALSE);
    check_shown(Page, ID_NOBODY, FALSE);
    check_shown(Page, ID_UNAVAILABLE, FALSE);

    check_boxes(Page, "X-X-X-X-X-");
    Select(Page, 1);
    check_boxes(Page, "X-X-X-X-X-");
    Select(Page, 2);
    check_boxes(Page, "----------");
    check_label(Page, L"Authenticated Users");
    Select(Page, 3);
    check_boxes(Page, "----X-X---");
    check_label(Page, L"Guests");
    PressSheet(Sheet, PSBTN_CANCEL);
}

static PCSTR ExpectedBoxes;

static void ScriptBoxes(HWND Page, HWND Sheet)
{
    BOOL Changes = !(Current->Flags & SI_READONLY);

    Select(Page, 1);
    check_boxes(Page, ExpectedBoxes);
    ok(IsWindowEnabled(GetDlgItem(Page, ID_ADD)) == (Changes && CanPick()), "Add\n");
    ok(IsWindowEnabled(GetDlgItem(Page, ID_REMOVE)) == Changes, "Remove\n");
    PressSheet(Sheet, PSBTN_CANCEL);
}

static void Test_Boxes(void)
{
    static const struct
    {
        DWORD Flags;
        PCWSTR Sddl;
        PCSTR Boxes;
    } Tests[] =
    {
        { 0, TWO, "----X-X---" },
        { SI_ADVANCED, TWO, "----X-X---.." },
        { SI_READONLY, TWO, "....x.x..." },
        { SI_READONLY | SI_ADVANCED, TWO, "....x.x....." },
        { SI_NO_ACL_PROTECT, TWO, "----X-X---" },
        { SI_CONTAINER, TWO, "------------" },
        { SI_CONTAINER | SI_ADVANCED, TWO, "------------x." },
        { SI_CONTAINER, L"D:P(A;OICI;0x1f01ff;;;WD)(A;OICI;0x1200a9;;;BG)", "----X-X-X---" },
        { 0, L"D:P(A;;0x1f01ff;;;WD)(A;;0xf01ff;;;BG)", "----------" },
        { 0, L"D:P(D;;0xf01ff;;;BG)(A;;0x1f01ff;;;WD)", "----------" },
        { 0, L"D:AI(A;ID;0x1f01ff;;;WD)(A;ID;0x1200a9;;;BG)", "----x-x---" },
    };
    OBJECT Object;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%lu", i);
        Prepare(&Object, Tests[i].Flags, Tests[i].Sddl, ScriptBoxes);
        ExpectedBoxes = Tests[i].Boxes;
        Edit(1);
        check_calls("0;2;401w;get 4 0;1;");
        winetest_pop_context();
    }
}

static void ScriptOk(HWND Page, HWND Sheet)
{
    PressSheet(Sheet, PSBTN_OK);
}

static void ScriptAllow(HWND Page, HWND Sheet)
{
    Select(Page, 1);
    ClickBox(Page, 4, FALSE);
    check_boxes(Page, "----X-X-X-");
    ok(CanApply(Sheet), "Apply is disabled\n");
    PressSheet(Sheet, PSBTN_OK);
    if (Current->SetResult == S_FALSE)
        PostMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
}

static void ScriptAllowAndBack(HWND Page, HWND Sheet)
{
    Select(Page, 1);
    ClickBox(Page, 4, FALSE);
    ClickBox(Page, 4, FALSE);
    check_boxes(Page, "----X-X---");
    ok(CanApply(Sheet), "Apply is disabled\n");
    PressSheet(Sheet, PSBTN_OK);
}

static void ScriptApplyTwice(HWND Page, HWND Sheet)
{
    Select(Page, 1);
    ClickBox(Page, 4, FALSE);
    PressSheet(Sheet, PSBTN_APPLYNOW);
    WaitForNames(Page, 2);
    ok(!CanApply(Sheet), "Apply is enabled\n");
    ok(Selected(Page) == 1, "%d is selected\n", Selected(Page));
    PressSheet(Sheet, PSBTN_OK);
}

static void ScriptRetry(HWND Page, HWND Sheet)
{
    Select(Page, 1);
    ClickBox(Page, 4, FALSE);
    PressSheet(Sheet, PSBTN_OK);
    ok(CanApply(Sheet), "Apply is disabled\n");
    check_boxes(Page, "----X-X-X-");
    PressSheet(Sheet, PSBTN_OK);
}

static void ScriptDeny(HWND Page, HWND Sheet)
{
    Select(Page, 1);
    ClickBox(Page, 4, TRUE);
    check_boxes(Page, "----X-X--X");
    PressSheet(Sheet, PSBTN_OK);
    if (Boxes[0].Answer == IDNO)
        PostMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
}

static void ScriptAllowFolder(HWND Page, HWND Sheet)
{
    Select(Page, 1);
    ClickBox(Page, 5, FALSE);
    check_boxes(Page, "----X-X-X-X-");
    PressSheet(Sheet, PSBTN_OK);
}

static void Test_Save(void)
{
    OBJECT Object;

    Prepare(&Object, 0, TWO, ScriptOk);
    Edit(2);
    check_calls("0;2;401w;get 4 0;1;");

    Prepare(&Object, 0, TWO, ScriptAllow);
    Edit(2);
    check_calls("0;2;401w;get 4 0;set 4;1;");
    ok(Object.Control == (SE_DACL_PROTECTED | SE_DACL_AUTO_INHERIT_REQ | SE_DACL_PRESENT), "control %x\n", Object.Control);
    check_saved(EVERY L"(0 0 1201bf " GUESTS);

    Prepare(&Object, 0, L"D:(A;;0x1f01ff;;;WD)(A;;0x1200a9;;;BG)", ScriptAllow);
    Edit(2);
    ok(Object.Control == (SE_DACL_AUTO_INHERIT_REQ | SE_DACL_PRESENT), "control %x\n", Object.Control);
    check_saved(EVERY L"(0 0 1201bf " GUESTS);

    Prepare(&Object, 0, TWO, ScriptAllowAndBack);
    Edit(2);
    check_calls("0;2;401w;get 4 0;set 4;1;");
    check_saved(EVERY L"(0 0 1200a9 " GUESTS);

    Prepare(&Object, 0, TWO, ScriptApplyTwice);
    Edit(2);
    check_calls("0;2;401w;get 4 0;set 4;get 4 0;1;");

    Prepare(&Object, 0, TWO, ScriptDeny);
    ExpectBox(L"You are setting a deny permissions entry. Deny entries take precedence over allow entries.", IDYES);
    Edit(2);
    check_calls("0;2;401w;get 4 0;set 4;1;");
    check_saved(L"(1 0 100116 " GUESTS EVERY L"(0 0 1200a9 " GUESTS);

    Prepare(&Object, 0, TWO, ScriptDeny);
    ExpectBox(L"You are setting a deny permissions entry.", IDNO);
    Edit(1);
    check_calls("0;2;401w;get 4 0;1;");

    Prepare(&Object, SI_CONTAINER, L"D:P(A;OICI;0x1f01ff;;;WD)(A;OICI;0x1200a9;;;BG)", ScriptAllowFolder);
    Edit(2);
    check_saved(L"(0 3 1f01ff S-1-1-0)(0 3 1201bf " GUESTS);

    Prepare(&Object, 0, TWO, ScriptRetry);
    Object.SetResult = E_ACCESSDENIED;
    ExpectBox(L"Unable to save permission changes on Thing.\n\nAccess is denied.", IDRETRY);
    ExpectBox(L"Unable to save permission changes on Thing.", IDCANCEL);
    Edit(2);
    check_calls("0;2;401w;get 4 0;set 4;set 4;1;");

    /* the object has told the user itself */
    Prepare(&Object, 0, TWO, ScriptAllow);
    Object.SetResult = S_FALSE;
    Edit(1);
    check_calls("0;2;401w;get 4 0;set 4;1;");
}

static void ScriptRemove(HWND Page, HWND Sheet)
{
    WaitForNames(Page, 3);
    Select(Page, 1);
    check_item(Page, 1, L"Administrators", TRUE);
    Press(Page, ID_REMOVE);
    ok(ItemCount(Page) == 2 && Selected(Page) == 1, "%d items, %d is selected\n", ItemCount(Page), Selected(Page));
    check_item(Page, 1, L"Guests", TRUE);
    check_boxes(Page, "----X-X---");
    Press(Page, ID_REMOVE);
    ok(ItemCount(Page) == 1 && Selected(Page) == 0, "%d items, %d is selected\n", ItemCount(Page), Selected(Page));
    check_label(Page, L"Everyone");
    Press(Page, ID_REMOVE);
    ok(ItemCount(Page) == 0, "%d items\n", ItemCount(Page));
    check_boxes(Page, "..........");
    check_label(Page, NULL);
    ok(!IsWindowEnabled(GetDlgItem(Page, ID_REMOVE)), "Remove is enabled\n");
    ok(CanApply(Sheet), "Apply is disabled\n");
    PressSheet(Sheet, PSBTN_OK);
}

static void ScriptRemoveInherited(HWND Page, HWND Sheet)
{
    WaitForNames(Page, 2);
    Select(Page, 1);
    Press(Page, ID_REMOVE);
    ok(ItemCount(Page) == 2 && Selected(Page) == 1, "%d items, %d is selected\n", ItemCount(Page), Selected(Page));
    ok(!CanApply(Sheet), "Apply is enabled\n");
    PressSheet(Sheet, PSBTN_OK);
}

static void Test_Remove(void)
{
    WCHAR Text[300];
    OBJECT Object;

    Prepare(&Object, 0, L"D:P(A;;0x1f01ff;;;WD)(A;;0x1200a9;;;BG)(A;;0x1f01ff;;;BA)", ScriptRemove);
    ExpectBox(L"You have denied all users access to Thing. No one will be able to access Thing and only the owner will be "
              L"able to change the permissions.\n\nDo you want to continue?", IDYES);
    Edit(2);
    check_calls("0;2;401w;get 4 0;set 4;1;");
    check_saved(L"");

    StringCchPrintfW(Text, ARRAYSIZE(Text), L"You can't remove Guests (%s\\Guests) because this object is inheriting "
                     L"permissions from its parent.", Computer);
    Prepare(&Object, 0, L"D:AI(A;ID;0x1f01ff;;;WD)(A;ID;0x1200a9;;;BG)", ScriptRemoveInherited);
    ExpectBox(Text, IDCANCEL);
    Edit(2);
    check_calls("0;2;401w;get 4 0;1;");
}

static BOOL PressAdd(HWND Page, HWND Sheet)
{
    Press(Page, ID_ADD);
    ok(Current->Pickers == 1, "%lu windows to choose from\n", Current->Pickers);
    if (Current->Pickers == 0)
        PressSheet(Sheet, PSBTN_CANCEL);
    return Current->Pickers != 0;
}

static void ScriptAdd(HWND Page, HWND Sheet)
{
    WaitForNames(Page, 2);
    if (!PressAdd(Page, Sheet))
        return;
    WaitForNames(Page, 4);
    check_item(Page, 0, L"Administrators", TRUE);
    check_item(Page, 1, L"Everyone", FALSE);
    check_item(Page, 2, L"Guests", TRUE);
    check_item(Page, 3, L"SYSTEM", FALSE);
    ok(CanApply(Sheet), "Apply is disabled\n");
    ok(!wcsncmp(ItemText(Page, Selected(Page)), L"SYSTEM", 6), "%s is selected\n", wine_dbgstr_w(ItemText(Page, Selected(Page))));
    check_label(Page, L"SYSTEM");
    check_boxes(Page, Current->Flags & SI_CONTAINER ? "----X-X-X---" : "----X-X---");
    PressSheet(Sheet, PSBTN_OK);
}

static void ScriptAddKnown(HWND Page, HWND Sheet)
{
    WaitForNames(Page, 2);
    if (!PressAdd(Page, Sheet))
        return;
    ok(ItemCount(Page) == 2, "%d items\n", ItemCount(Page));
    ok(Selected(Page) == (Current->Picked != NULL ? 1 : 0), "%d is selected\n", Selected(Page));
    ok(!CanApply(Sheet), "Apply is enabled\n");
    PressSheet(Sheet, PSBTN_OK);
}

static void ScriptAddAndRemove(HWND Page, HWND Sheet)
{
    WaitForNames(Page, 2);
    if (!PressAdd(Page, Sheet))
        return;
    WaitForNames(Page, 3);
    check_label(Page, L"SYSTEM");
    Press(Page, ID_REMOVE);
    ok(ItemCount(Page) == 2, "%d items\n", ItemCount(Page));
    PressSheet(Sheet, PSBTN_OK);
}

static void CheckSavedEntries(PCWSTR Expected)
{
    WCHAR Entry[200];
    PCWSTR End;

    ok(wcslen(Current->Saved) == wcslen(Expected), "saved %s\n", wine_dbgstr_w(Current->Saved));
    for (; (End = wcschr(Expected, L')')) != NULL; Expected = End + 1)
    {
        lstrcpynW(Entry, Expected, (INT)(End - Expected) + 2);
        ok(wcsstr(Current->Saved, Entry) != NULL, "%s is not in %s\n", wine_dbgstr_w(Entry), wine_dbgstr_w(Current->Saved));
    }
}

static void ScriptNames(HWND Page, HWND Sheet)
{
    WaitForNames(Page, 2);
    check_item(Page, 0, L"Everyone", FALSE);
    check_item(Page, 1, L"Guests", TRUE);
    PressSheet(Sheet, PSBTN_CANCEL);
}

static BOOL IsServer(PCWSTR Name)
{
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(Sid), Length = 100;
    WCHAR Domain[100];
    SID_NAME_USE Use;

    return LookupAccountNameW(Name, L"Everyone", Sid, &Size, Domain, &Length, &Use);
}

static void Test_Add(void)
{
    OBJECT Object;

    Prepare(&Object, 0, TWO, ScriptAdd);
    Object.Picked = L"Administrators; SYSTEM";
    Edit(2);
    check_calls("0;2;401w;get 4 0;set 4;1;");
    CheckSavedEntries(L"(0 0 1200a9 S-1-5-18)(0 0 1200a9 S-1-5-32-544)" EVERY L"(0 0 1200a9 " GUESTS);

    Prepare(&Object, SI_CONTAINER, L"D:P(A;OICI;0x1f01ff;;;WD)(A;OICI;0x1200a9;;;BG)", ScriptAdd);
    Object.Picked = L"Administrators; SYSTEM";
    Edit(2);
    CheckSavedEntries(L"(0 3 1200a9 S-1-5-18)(0 3 1200a9 S-1-5-32-544)(0 3 1f01ff S-1-1-0)(0 3 1200a9 " GUESTS);

    Prepare(&Object, 0, TWO, ScriptAddKnown);
    Object.Picked = L"Guests";
    Edit(2);
    check_calls("0;2;401w;get 4 0;1;");

    Prepare(&Object, 0, TWO, ScriptAddKnown);
    Edit(2);
    check_calls("0;2;401w;get 4 0;1;");

    Prepare(&Object, 0, TWO, ScriptAddAndRemove);
    Object.Picked = L"SYSTEM";
    Edit(2);
    check_calls("0;2;401w;get 4 0;set 4;1;");
    check_saved(EVERY L"(0 0 1200a9 " GUESTS);

    ServerPlace = IsServer(L"127.0.0.1") ? Computer : L"127";
    Prepare(&Object, 0, TWO, ScriptNames);
    Object.Server = L"127.0.0.1";
    Edit(1);

    if (!IsServer(Object.Server))
    {
        skip("This computer is not a server\n");
        return;
    }
    Prepare(&Object, 0, TWO, ScriptAdd);
    Object.Picked = L"Administrators; SYSTEM";
    Object.Server = L"127.0.0.1";
    Edit(2);
    CheckSavedEntries(L"(0 0 1200a9 S-1-5-18)(0 0 1200a9 S-1-5-32-544)" EVERY L"(0 0 1200a9 " GUESTS);
}

static PCWSTR ExpectedText;

static void ScriptUnavailable(HWND Page, HWND Sheet)
{
    BOOL Named = Current->GetResult == E_ACCESSDENIED;

    check_shown(Page, ID_UNAVAILABLE, TRUE);
    ok(wcsstr(TextOf(Page, ID_UNAVAILABLE), ExpectedText) != NULL, "%s\n", wine_dbgstr_w(TextOf(Page, ID_UNAVAILABLE)));
    check_shown(Page, ID_NAME, Named);
    check_shown(Page, ID_GROUPS, FALSE);
    check_shown(Page, ID_LIST, FALSE);
    check_shown(Page, ID_ADD, FALSE);
    check_shown(Page, ID_REMOVE, FALSE);
    check_shown(Page, ID_EDIT, FALSE);
    check_shown(Page, ID_CHECKS, FALSE);
    check_shown(Page, ID_ALLOW, FALSE);
    check_shown(Page, ID_LABEL, FALSE);
    check_shown(Page, ID_NOBODY, FALSE);
    PressSheet(Sheet, PSBTN_CANCEL);
}

static void Test_Unavailable(void)
{
    static const WCHAR Failed[] = L"The requested security information is either unavailable or can't be displayed.";
    static const struct
    {
        DWORD Flags;
        BOOL NoInfo3;
        BOOL NoName;
        HRESULT Result;
        PCWSTR Text;
        PCSTR Calls;
    } Tests[] =
    {
        { 0, FALSE, FALSE, E_FAIL, Failed, "0;2;401w;get 4 0;1;" },
        { SI_VIEW_ONLY, FALSE, FALSE, E_FAIL, Failed, "0;2;401w;get 4 0;1;" },
        { SI_VIEW_ONLY, FALSE, FALSE, E_ACCESSDENIED,
          L"You do not have permission to view or edit this object's permission settings.", "0;2;401w;get 4 0;1;" },
        { SI_VIEW_ONLY, TRUE, FALSE, S_OK, L"ISecurityInformation3 interface is not implemented.", "0;2;401w;1;" },
        { SI_VIEW_ONLY, FALSE, TRUE, S_OK, L"Full object name is empty.", "0;2;401w;1;" },
        { SI_VIEW_ONLY | SI_READONLY, FALSE, FALSE, S_OK, L"Invalid combination of display options.", "0;2;401w;1;" },
        { SI_PERMS_ELEVATION_REQUIRED, FALSE, FALSE, S_OK, L"Invalid combination of display options.", "0;2;401w;1;" },
    };
    OBJECT Object;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%lu", i);
        Prepare(&Object, Tests[i].Flags, TWO, ScriptUnavailable);
        ExpectedText = Tests[i].Text;
        Object.GetResult = Tests[i].Result;
        if (Tests[i].NoInfo3)
            Object.HasInfo3 = FALSE;
        if (Tests[i].NoName)
            Object.FullName = NULL;
        Show();
        check_calls(Tests[i].Calls);
        winetest_pop_context();
    }
}

static void ScriptNobody(HWND Page, HWND Sheet)
{
    BOOL View = (Current->Flags & SI_VIEW_ONLY) != 0;

    check_shown(Page, ID_NOBODY, TRUE);
    check_shown(Page, ID_LIST, FALSE);
    check_shown(Page, ID_UNAVAILABLE, FALSE);
    ok(!wcsncmp(TextOf(Page, ID_NOBODY), ExpectedText, wcslen(ExpectedText)), "%s\n", wine_dbgstr_w(TextOf(Page, ID_NOBODY)));
    check_label(Page, NULL);
    check_boxes(Page, View ? "__________" : "..........");
    check_shown(Page, ID_EDIT, View);
    ok(!IsWindowEnabled(GetDlgItem(Page, ID_REMOVE)), "Remove is enabled\n");
    PressSheet(Sheet, PSBTN_CANCEL);
}

static void Test_Nobody(void)
{
    static const WCHAR Everything[] = L"No permissions have been assigned for this object.\r\n\r\nWarning: this is a potential "
                                      L"security risk because anyone who can access this object can take ownership of it.";
    static const WCHAR Nothing[] = L"No groups or users have permission to access this object. However, the owner of this "
                                   L"object can assign permissions.";
    static const struct
    {
        DWORD Flags;
        PCWSTR Sddl;
        PCWSTR Text;
    } Tests[] =
    {
        { 0, NULL, Everything },
        { 0, L"O:BAG:BA", Everything },
        { 0, L"O:BAG:BAD:NO_ACCESS_CONTROL", Everything },
        { SI_VIEW_ONLY, L"O:BAG:BAD:NO_ACCESS_CONTROL", Everything },
        { 0, L"O:BAG:BAD:P", Nothing },
        { SI_VIEW_ONLY, L"O:BAG:BAD:P", Nothing },
    };
    OBJECT Object;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%lu", i);
        Prepare(&Object, Tests[i].Flags, Tests[i].Sddl, ScriptNobody);
        ExpectedText = Tests[i].Text;
        Show();
        winetest_pop_context();
    }
}

static void ScriptReadDenied(HWND Page, HWND Sheet)
{
    check_shown(Page, ID_UNAVAILABLE, FALSE);
    check_shown(Page, ID_ADD, TRUE);
    ok(IsWindowEnabled(GetDlgItem(Page, ID_ADD)) == CanPick(), "Add\n");
    ok(!IsWindowEnabled(GetDlgItem(Page, ID_REMOVE)), "Remove is enabled\n");
    PressSheet(Sheet, PSBTN_CANCEL);
}

static void ScriptReordered(HWND Page, HWND Sheet)
{
    Select(Page, 1);
    check_boxes(Page, "----------");
    ClickBox(Page, 4, FALSE);
    check_boxes(Page, "--------X-");
    PressSheet(Sheet, PSBTN_OK);
}

static void ScriptNotReordered(HWND Page, HWND Sheet)
{
    ok(!IsWindowEnabled(GetDlgItem(Page, ID_ADD)), "Add is enabled\n");
    ok(!IsWindowEnabled(GetDlgItem(Page, ID_REMOVE)), "Remove is enabled\n");
    Select(Page, 0);
    check_boxes(Page, "x.x.x.x.x.");
    PressSheet(Sheet, PSBTN_CANCEL);
}

static void Test_Prompts(void)
{
    static const WCHAR Wrong[] = L"O:BAG:BAD:P(A;;0x1f01ff;;;WD)(D;;0x116;;;BG)";
    OBJECT Object;

    Prepare(&Object, 0, TWO, ScriptReadDenied);
    Object.GetResult = E_ACCESSDENIED;
    ExpectBox(L"You do not have permission to view the current permission settings for Thing, but you can make permission "
              L"changes.", IDCANCEL);
    Edit(1);

    Prepare(&Object, 0, Wrong, ScriptReordered);
    ExpectBox(L"The permissions on Thing are incorrectly ordered, which may cause some entries to be ineffective.", IDOK);
    ExpectBox(L"You are setting a deny permissions entry.", IDYES);
    Edit(2);
    check_saved(L"(1 0 116 " GUESTS EVERY L"(0 0 100116 " GUESTS);

    Prepare(&Object, 0, Wrong, ScriptNotReordered);
    ExpectBox(L"The permissions on Thing are incorrectly ordered", IDCANCEL);
    Edit(1);
    check_calls("0;2;401w;get 4 0;1;");
}

static void ScriptView(HWND Page, HWND Sheet)
{
    check_shown(Page, ID_EDIT, TRUE);
    check_shown(Page, ID_CLICK_EDIT, TRUE);
    check_shown(Page, ID_ADD, FALSE);
    check_shown(Page, ID_REMOVE, FALSE);
    check_shown(Page, ID_NAME, TRUE);
    ok(!wcscmp(TextOf(Page, ID_NAME), L"\x202A" L"C:\\Folder\\Thing"), "name %s\n", wine_dbgstr_w(TextOf(Page, ID_NAME)));
    WaitForNames(Page, 4);
    check_item(Page, 0, L"Authenticated Users", FALSE);
    check_item(Page, 1, L"CREATOR OWNER", FALSE);
    check_item(Page, 2, L"Everyone", FALSE);
    check_item(Page, 3, L"Guests", TRUE);
    Select(Page, 1);
    check_boxes(Page, "V_V_V_V_V_");
    Select(Page, 3);
    check_boxes(Page, "____V_V___");
    check_label(Page, L"Guests");
    Press(Page, ID_EDIT);
    PressSheet(Sheet, PSBTN_CANCEL);
}

static void ScriptEditorOfView(HWND Page, HWND Sheet)
{
    WaitForNames(Page, 4);
    check_shown(Page, ID_EDIT, FALSE);
    check_shown(Page, ID_ADD, TRUE);
    check_shown(Page, ID_NAME, TRUE);
    check_item(Page, 0, L"Everyone", FALSE);
    check_boxes(Page, "X-X-X-X-X-");
    PressSheet(Sheet, PSBTN_CANCEL);
}

static void Test_View(void)
{
    OBJECT Object;

    Prepare(&Object, SI_VIEW_ONLY, FOUR, ScriptView);
    Object.Scripts[1] = ScriptEditorOfView;
    Show();
    check_calls("0;2;401w;get 4 0;0;2;401w;get 4 0;1;get 4 0;1;");
    ok(Object.Shown == 2, "%lu pages\n", Object.Shown);

    Prepare(&Object, SI_VIEW_ONLY | SI_PERMS_ELEVATION_REQUIRED, FOUR, ScriptView);
    Show();
    check_calls("0;2;401w;get 4 0;editorw 0;get 4 0;1;");

    Prepare(&Object, SI_VIEW_ONLY | SI_PERMS_ELEVATION_REQUIRED, FOUR, ScriptView);
    Object.EditorResult = E_FAIL;
    ExpectBox(L"Can't open access control editor. Unspecified error", IDCANCEL);
    Show();
    check_calls("0;2;401w;get 4 0;editorw 0;get 4 0;1;");

    Prepare(&Object, SI_VIEW_ONLY, L"D:P(A;;0x1f01ff;;;WD)(D;;0x100116;;;BG)", ScriptOk);
    ExpectBox(L"The permissions on Thing are incorrectly ordered, which may cause some entries to be ineffective.", IDCANCEL);
    Show();
}

static void ScriptOddAccounts(HWND Page, HWND Sheet)
{
    WaitForNames(Page, 5);
    check_item(Page, 0, L"ALL APPLICATION PACKAGES", FALSE);
    check_item(Page, 1, L"CREATOR OWNER", FALSE);
    check_item(Page, 2, L"SYSTEM", FALSE);
    check_item(Page, 3, L"Account Unknown(S-1-5-21-1-2-3-1234)", FALSE);
    check_item(Page, 4, L"Administrators", TRUE);
    Select(Page, 1);
    Select(Page, 0);
    check_label(Page, L"ALL APPLICATION PACKAGES");
    PressSheet(Sheet, PSBTN_CANCEL);
}

static void Test_Accounts(void)
{
    OBJECT Object;

    Prepare(&Object, 0, FOUR, ScriptList);
    Edit(1);
    check_calls("0;2;401w;get 4 0;1;");

    Prepare(&Object, 0, L"D:P(A;;0x1f01ff;;;CO)(A;;0x1f01ff;;;SY)(A;;0x1f01ff;;;S-1-5-21-1-2-3-1234)(A;;0x1f01ff;;;AC)"
            L"(A;;0x1f01ff;;;BA)", ScriptOddAccounts);
    Edit(1);
}

START_TEST(SecurityPage)
{
    static const struct
    {
        PCSTR Name;
        void (*Test)(void);
    } Tests[] =
    {
        { "accounts", Test_Accounts },
        { "boxes", Test_Boxes },
        { "save", Test_Save },
        { "remove", Test_Remove },
        { "add", Test_Add },
        { "unavailable", Test_Unavailable },
        { "nobody", Test_Nobody },
        { "prompts", Test_Prompts },
        { "view", Test_View },
    };
    DWORD Length = ARRAYSIZE(Computer);
    WNDCLASSW Class = { 0 };
    HHOOK Hook;
    ULONG i;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    InitCommonControls();
    GetComputerNameW(Computer, &Length);
    Class.lpfnWndProc = HelperProc;
    Class.lpszClassName = L"SecurityPageTest";
    RegisterClassW(&Class);
    Helper = CreateWindowW(Class.lpszClassName, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    Hook = SetWindowsHookExW(WH_CBT, CreateHook, NULL, GetCurrentThreadId());
    ok(Helper != NULL && Hook != NULL, "error %lu\n", GetLastError());

    ok(CreateSecurityPage(NULL) == NULL, "a page of nothing\n");
    for (i = 0; Helper != NULL && Hook != NULL && i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%s", Tests[i].Name);
        Tests[i].Test();
        winetest_pop_context();
    }

    UnhookWindowsHookEx(Hook);
    DestroyWindow(Helper);
    CoUninitialize();
}
