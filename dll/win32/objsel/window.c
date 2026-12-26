/*
 * PROJECT:     LiberNT Object Picker
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The windows of the object picker
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "picker.h"
#include "resource.h"

#define WM_ANSWERS (WM_APP + 1)
#define STATUS_TIMER 1
#define STATUS_DELAY 500
#define MAX_ANCHORS 12

#define MOVE_X 1
#define MOVE_Y 2
#define SIZE_X 4
#define SIZE_Y 8

#define ALL_KINDS (PICK_USERS | PICK_GROUPS | PICK_WELL_KNOWN)

typedef struct _ANCHOR {
    INT Id;
    UINT Edges;
} ANCHOR;

typedef struct _LAYOUT {
    const ANCHOR *Anchors;
    UINT Count;
    SIZE Client;
    SIZE Smallest;
    RECT Places[MAX_ANCHORS];
} LAYOUT, *PLAYOUT;

typedef struct _TOKEN {
    LIST_ENTRY Entry;
    PWSTR Text;
    ULONG Kinds;
    PPICKER_ACCOUNT Account;    /* NULL until the name is found */
} TOKEN, *PTOKEN;

typedef struct _PICKER_WINDOW {
    PPICKER Picker;
    HWND Window;
    LAYOUT Layout;
    LIST_ENTRY Tokens;
    LIST_ENTRY Known;           /* accounts whose text in the box needs no search */
    PPICKER_JOB Job;
    BOOL Finish;
    PLIST_ENTRY Result;
} PICKER_WINDOW, *PPICKER_WINDOW;

typedef struct _NOT_FOUND {
    PPICKER Picker;
    PCWSTR Name;
    DWORD Error;
    PWSTR Corrected;
} NOT_FOUND, *PNOT_FOUND;

typedef struct _MULTIPLE {
    PPICKER Picker;
    PCWSTR Name;
    PLIST_ENTRY Found;
    LIST_ENTRY Chosen;
} MULTIPLE, *PMULTIPLE;

typedef struct _LOCATIONS {
    PPICKER Picker;
    LAYOUT Layout;
} LOCATIONS, *PLOCATIONS;

typedef struct _ADVANCED {
    PPICKER Picker;
    PCWSTR Title;
    HWND Window;
    LAYOUT Layout;
    PPICKER_JOB Job;
    LIST_ENTRY Found;
    LIST_ENTRY Chosen;
} ADVANCED, *PADVANCED;

typedef struct _MESSAGE {
    PCWSTR Title;
    PCWSTR Text;
} MESSAGE;

static PWSTR
TextLoad(UINT Id, ...)
{
    PWSTR Format, Text = NULL, Copy;
    PCWSTR Resource;
    va_list Arguments;
    INT Length = LoadStringW(PickerInstance, Id, (PWSTR)&Resource, 0);

    Format = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (Length + 1) * sizeof(WCHAR));
    if (Format == NULL)
        return NULL;
    memcpy(Format, Resource, Length * sizeof(WCHAR));
    va_start(Arguments, Id);
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_STRING, Format, 0, 0, (PWSTR)&Text, 0, &Arguments);
    va_end(Arguments);
    HeapFree(GetProcessHeap(), 0, Format);
    Copy = Text != NULL ? TextCopy(Text) : NULL;
    LocalFree(Text);
    return Copy;
}

static VOID
TextFree(PWSTR Text)
{
    HeapFree(GetProcessHeap(), 0, Text);
}

static VOID
SetText(HWND Window, INT Id, PWSTR Text)
{
    HWND Control = Id != 0 ? GetDlgItem(Window, Id) : Window;

    if (Text != NULL)
        SetWindowTextW(Control, Text);
    TextFree(Text);
}

static PWSTR
GetText(HWND Control)
{
    INT Length = GetWindowTextLengthW(Control);
    PWSTR Text = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (Length + 1) * sizeof(WCHAR));

    if (Text != NULL)
        GetWindowTextW(Control, Text, Length + 1);
    return Text;
}

static INT_PTR
RunDialog(UINT Id, HWND Owner, DLGPROC Procedure, PVOID Context)
{
    HRSRC Resource = FindResourceW(PickerInstance, MAKEINTRESOURCEW(Id), RT_DIALOG);
    DWORD Size = Resource != NULL ? SizeofResource(PickerInstance, Resource) : 0;
    PVOID Template = Size != 0 ? HeapAlloc(GetProcessHeap(), 0, Size) : NULL;
    WCHAR Mirror[2] = L"";
    INT_PTR Result;

    if (Template == NULL)
        return -1;
    memcpy(Template, LockResource(LoadResource(PickerInstance, Resource)), Size);
    LoadStringW(PickerInstance, IDS_RIGHT_TO_LEFT, Mirror, _countof(Mirror));
    /* the extended style of a DLGTEMPLATEEX follows its version, signature and help id */
    if (Mirror[0] == L'1')
        ((DWORD *)Template)[2] |= WS_EX_LAYOUTRTL | WS_EX_RTLREADING;
    Result = DialogBoxIndirectParamW(PickerInstance, Template, Owner, Procedure, (LPARAM)Context);
    HeapFree(GetProcessHeap(), 0, Template);
    return Result;
}

static VOID
LayoutStart(PLAYOUT Layout, HWND Window, const ANCHOR *Anchors, UINT Count)
{
    RECT Client, Frame;
    UINT Index;

    ASSERT(Count <= MAX_ANCHORS);
    Layout->Anchors = Anchors;
    Layout->Count = Count;
    GetClientRect(Window, &Client);
    GetWindowRect(Window, &Frame);
    Layout->Client.cx = Client.right;
    Layout->Client.cy = Client.bottom;
    Layout->Smallest.cx = Frame.right - Frame.left;
    Layout->Smallest.cy = Frame.bottom - Frame.top;
    for (Index = 0; Index < Count; Index++)
    {
        GetWindowRect(GetDlgItem(Window, Anchors[Index].Id), &Layout->Places[Index]);
        MapWindowPoints(NULL, Window, (POINT *)&Layout->Places[Index], 2);
    }
}

static VOID
LayoutSize(const LAYOUT *Layout, HWND Window)
{
    const RECT *Place;
    RECT Client;
    INT Wider, Higher;
    UINT Index, Edges;

    GetClientRect(Window, &Client);
    Wider = Client.right - Layout->Client.cx;
    Higher = Client.bottom - Layout->Client.cy;
    for (Index = 0; Index < Layout->Count; Index++)
    {
        Place = &Layout->Places[Index];
        Edges = Layout->Anchors[Index].Edges;
        SetWindowPos(GetDlgItem(Window, Layout->Anchors[Index].Id), NULL, Place->left + (Edges & MOVE_X ? Wider : 0),
                     Place->top + (Edges & MOVE_Y ? Higher : 0), Place->right - Place->left + (Edges & SIZE_X ? Wider : 0),
                     Place->bottom - Place->top + (Edges & SIZE_Y ? Higher : 0), SWP_NOZORDER | SWP_NOACTIVATE);
    }
    InvalidateRect(Window, NULL, TRUE);
}

static VOID
LayoutLimit(const LAYOUT *Layout, MINMAXINFO *Limits)
{
    Limits->ptMinTrackSize.x = Layout->Smallest.cx;
    Limits->ptMinTrackSize.y = Layout->Smallest.cy;
}

static INT_PTR CALLBACK
MessageProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    const MESSAGE *Content;

    if (Message == WM_INITDIALOG)
    {
        Content = (const MESSAGE *)lParam;
        SetWindowTextW(Window, Content->Title);
        SetDlgItemTextW(Window, IDC_MESSAGE_TEXT, Content->Text);
        SendDlgItemMessageW(Window, IDC_MESSAGE_ICON, STM_SETICON, (WPARAM)LoadIconW(NULL, IDI_ERROR), 0);
        SetText(Window, IDOK, TextLoad(IDS_BUTTON_CLOSE));
        return TRUE;
    }
    if (Message == WM_COMMAND && (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL))
    {
        EndDialog(Window, IDOK);
        return TRUE;
    }
    return FALSE;
}

static VOID
ShowMessage(HWND Owner, PWSTR Text)
{
    PWSTR Title = GetText(Owner);
    MESSAGE Content = { Title != NULL ? Title : L"", Text };

    if (Text != NULL)
        RunDialog(IDD_MESSAGE, Owner, MessageProc, &Content);
    else
        MessageBeep(MB_ICONERROR);
    TextFree(Title);
    TextFree(Text);
}

static VOID
ShowFailure(HWND Owner, UINT Id, PCWSTR Place, DWORD Error)
{
    PWSTR Reason = NULL;

    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Error, 0,
                   (PWSTR)&Reason, 0, NULL);
    ShowMessage(Owner, TextLoad(Id, Place, Reason != NULL ? Reason : L""));
    LocalFree(Reason);
}

static VOID
ShowPlace(PPICKER Picker, HWND Window)
{
    SetText(Window, IDC_TYPES_TEXT, TextLoad(IDS_KINDS + Picker->Chosen));
    SetDlgItemTextW(Window, IDC_LOCATION_TEXT, Picker->Place.Name);
}

static VOID
LabelPlace(PPICKER Picker, HWND Window)
{
    SetText(Window, IDC_LABEL_TYPES, TextLoad(IDS_LABEL_TYPES));
    SetText(Window, IDC_TYPES, TextLoad(IDS_BUTTON_TYPES));
    SetText(Window, IDC_LABEL_LOCATION, TextLoad(IDS_LABEL_LOCATION));
    SetText(Window, IDC_LOCATIONS, TextLoad(IDS_BUTTON_LOCATIONS));
    SetText(Window, IDOK, TextLoad(IDS_BUTTON_OK));
    SetText(Window, IDCANCEL, TextLoad(IDS_BUTTON_CANCEL));
    ShowPlace(Picker, Window);
}

static INT
KindImage(ULONG Kind)
{
    return Kind == PICK_USERS ? 0 : 1;
}

static HIMAGELIST
KindImages(HWND Window)
{
    static const INT Icons[] = { IDI_USER, IDI_GROUP };
    INT Size = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForWindow(Window));
    HIMAGELIST Images = ImageList_Create(Size, Size, ILC_COLOR32 | ILC_MASK, _countof(Icons), 0);
    HICON Icon;
    UINT Index;

    for (Index = 0; Images != NULL && Index < _countof(Icons); Index++)
    {
        Icon = LoadImageW(PickerInstance, MAKEINTRESOURCEW(Icons[Index]), IMAGE_ICON, Size, Size, 0);
        if (Icon == NULL)
            continue;
        ImageList_AddIcon(Images, Icon);
        DestroyIcon(Icon);
    }
    return Images;
}

static VOID
ListStart(HWND List, BOOL Multiple)
{
    LVCOLUMNW Column = { LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM };
    RECT Client;
    UINT Index;

    if (!Multiple)
        SetWindowLongW(List, GWL_STYLE, GetWindowLongW(List, GWL_STYLE) | LVS_SINGLESEL);
    ListView_SetExtendedListViewStyle(List, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    ListView_SetImageList(List, KindImages(List), LVSIL_SMALL);
    GetClientRect(List, &Client);
    Column.cx = (Client.right - GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(List))) / 2;
    for (Index = 0; Index < 2; Index++)
    {
        Column.iSubItem = Index;
        Column.pszText = TextLoad(Index == 0 ? IDS_COLUMN_NAME : IDS_COLUMN_FOLDER);
        SendMessageW(List, LVM_INSERTCOLUMNW, Index, (LPARAM)&Column);
        TextFree(Column.pszText);
    }
}

static VOID
ListFill(HWND List, PLIST_ENTRY Accounts)
{
    LVITEMW Item = { LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM };
    PPICKER_ACCOUNT Account;
    PLIST_ENTRY Next;

    SendMessageW(List, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(List);
    for (Next = Accounts->Flink; Next != Accounts; Next = Next->Flink)
    {
        Account = CONTAINING_RECORD(Next, PICKER_ACCOUNT, Entry);
        Item.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM;
        Item.iSubItem = 0;
        Item.iItem = ListView_GetItemCount(List);
        Item.pszText = Account->Name;
        Item.iImage = KindImage(Account->Kind);
        Item.lParam = (LPARAM)Account;
        Item.iItem = (INT)SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item);
        Item.mask = LVIF_TEXT;
        Item.iSubItem = 1;
        Item.pszText = Account->Folder;
        SendMessageW(List, LVM_SETITEMW, 0, (LPARAM)&Item);
    }
    SendMessageW(List, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(List, NULL, TRUE);
}

static VOID
ListChosen(HWND List, PLIST_ENTRY Chosen)
{
    LVITEMW Item = { LVIF_PARAM };
    PPICKER_ACCOUNT Account;

    Item.iItem = -1;
    while ((Item.iItem = ListView_GetNextItem(List, Item.iItem, LVNI_SELECTED)) >= 0)
    {
        SendMessageW(List, LVM_GETITEMW, 0, (LPARAM)&Item);
        Account = AccountCopy((PPICKER_ACCOUNT)Item.lParam);
        if (Account != NULL)
            InsertTailList(Chosen, &Account->Entry);
    }
}

static INT_PTR CALLBACK
TypesProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    static const ULONG Kinds[] = { PICK_WELL_KNOWN, PICK_GROUPS, PICK_USERS };
    HWND List = GetDlgItem(Window, IDC_TYPE_LIST);
    PPICKER Picker = (PPICKER)GetWindowLongPtrW(Window, DWLP_USER);
    LVCOLUMNW Column = { LVCF_WIDTH };
    LVITEMW Item = { LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM };
    ULONG Chosen;
    RECT Client;
    UINT Index;

    switch (Message)
    {
        case WM_INITDIALOG:
            Picker = (PPICKER)lParam;
            SetWindowLongPtrW(Window, DWLP_USER, lParam);
            SetText(Window, 0, TextLoad(IDS_TYPES_TITLE));
            SetText(Window, IDC_LABEL_TOP, TextLoad(IDS_TYPES_TOP));
            SetText(Window, IDC_LABEL_LIST, TextLoad(IDS_TYPES_LIST));
            SetText(Window, IDOK, TextLoad(IDS_BUTTON_OK));
            SetText(Window, IDCANCEL, TextLoad(IDS_BUTTON_CANCEL));
            ListView_SetExtendedListViewStyle(List, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT);
            ListView_SetImageList(List, KindImages(List), LVSIL_SMALL);
            GetClientRect(List, &Client);
            Column.cx = Client.right;
            SendMessageW(List, LVM_INSERTCOLUMNW, 0, (LPARAM)&Column);
            for (Index = 0; Index < _countof(Kinds); Index++)
            {
                if (!(Picker->Kinds & Kinds[Index]))
                    continue;
                Item.iItem = ListView_GetItemCount(List);
                Item.pszText = TextLoad(IDS_KINDS + Kinds[Index]);
                Item.iImage = KindImage(Kinds[Index]);
                Item.lParam = Kinds[Index];
                Item.iItem = (INT)SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item);
                ListView_SetCheckState(List, Item.iItem, (Picker->Chosen & Kinds[Index]) != 0);
                TextFree(Item.pszText);
            }
            ListView_SetItemState(List, 0, LVIS_FOCUSED | LVIS_SELECTED, LVIS_FOCUSED | LVIS_SELECTED);
            SetFocus(List);
            return FALSE;

        case WM_NOTIFY:
        case WM_COMMAND:
            if (Message == WM_NOTIFY ? ((NMHDR *)lParam)->code != LVN_ITEMCHANGED : LOWORD(wParam) != IDOK)
            {
                if (Message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)
                    EndDialog(Window, IDCANCEL);
                return Message == WM_COMMAND;
            }
            Item.mask = LVIF_PARAM;
            for (Index = 0, Chosen = 0; Index < (UINT)ListView_GetItemCount(List); Index++)
            {
                Item.iItem = Index;
                SendMessageW(List, LVM_GETITEMW, 0, (LPARAM)&Item);
                if (ListView_GetCheckState(List, Index) == 1)
                    Chosen |= (ULONG)Item.lParam;
            }
            EnableWindow(GetDlgItem(Window, IDOK), Chosen != 0);
            if (Message == WM_COMMAND && Chosen != 0)
            {
                Picker->Chosen = Chosen;
                EndDialog(Window, IDOK);
            }
            return TRUE;
    }
    return FALSE;
}

static INT_PTR CALLBACK
LocationsProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    static const ANCHOR Anchors[] = {
        { IDC_LOCATION_TREE, SIZE_X | SIZE_Y }, { IDOK, MOVE_X | MOVE_Y }, { IDCANCEL, MOVE_X | MOVE_Y },
        { IDC_GRIP, MOVE_X | MOVE_Y },
    };
    PLOCATIONS Context = (PLOCATIONS)GetWindowLongPtrW(Window, DWLP_USER);
    HWND Tree = GetDlgItem(Window, IDC_LOCATION_TREE);
    TVINSERTSTRUCTW Insert = { TVI_ROOT, TVI_LAST };

    if (Message == WM_INITDIALOG)
    {
        Context = (PLOCATIONS)lParam;
        SetText(Window, 0, TextLoad(IDS_LOCATIONS_TITLE));
        SetText(Window, IDC_LABEL_TOP, TextLoad(IDS_LOCATIONS_TOP));
        SetText(Window, IDC_LABEL_LIST, TextLoad(IDS_LOCATIONS_LIST));
        SetText(Window, IDOK, TextLoad(IDS_BUTTON_OK));
        SetText(Window, IDCANCEL, TextLoad(IDS_BUTTON_CANCEL));
        Insert.item.mask = TVIF_TEXT;
        Insert.item.pszText = Context->Picker->Place.Name;
        TreeView_SelectItem(Tree, (HTREEITEM)SendMessageW(Tree, TVM_INSERTITEMW, 0, (LPARAM)&Insert));
        LayoutStart(&Context->Layout, Window, Anchors, _countof(Anchors));
        SetWindowLongPtrW(Window, DWLP_USER, lParam);
        SetFocus(Tree);
        return FALSE;
    }
    if (Message == WM_SIZE && Context != NULL && wParam != SIZE_MINIMIZED)
    {
        LayoutSize(&Context->Layout, Window);
        return TRUE;
    }
    if (Message == WM_GETMINMAXINFO && Context != NULL)
    {
        LayoutLimit(&Context->Layout, (MINMAXINFO *)lParam);
        return TRUE;
    }
    if (Message == WM_COMMAND && (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL))
    {
        EndDialog(Window, LOWORD(wParam));
        return TRUE;
    }
    return FALSE;
}

static BOOL
PlaceCommand(PPICKER Picker, HWND Window, UINT Command)
{
    LOCATIONS Locations = { Picker };

    if (Command == IDC_TYPES)
        RunDialog(IDD_TYPES, Window, TypesProc, Picker);
    else if (Command == IDC_LOCATIONS)
        RunDialog(IDD_LOCATIONS, Window, LocationsProc, &Locations);
    else
        return FALSE;
    ShowPlace(Picker, Window);
    return TRUE;
}

static VOID
NotFoundUpdate(HWND Window)
{
    static const INT Controls[] = { IDC_LABEL_TYPES, IDC_TYPES_TEXT, IDC_TYPES, IDC_LABEL_LOCATION, IDC_LOCATION_TEXT,
                                    IDC_LOCATIONS, IDC_LABEL_NAMES, IDC_CORRECTED };
    BOOL Correct = IsDlgButtonChecked(Window, IDC_CORRECT) == BST_CHECKED;
    UINT Index;

    for (Index = 0; Index < _countof(Controls); Index++)
        EnableWindow(GetDlgItem(Window, Controls[Index]), Correct);
    EnableWindow(GetDlgItem(Window, IDOK), !Correct || GetWindowTextLengthW(GetDlgItem(Window, IDC_CORRECTED)) != 0);
}

static INT_PTR CALLBACK
NotFoundProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    PNOT_FOUND Context = (PNOT_FOUND)GetWindowLongPtrW(Window, DWLP_USER);

    switch (Message)
    {
        case WM_INITDIALOG:
            Context = (PNOT_FOUND)lParam;
            SetWindowLongPtrW(Window, DWLP_USER, lParam);
            SetText(Window, 0, TextLoad(IDS_NOT_FOUND_TITLE));
            SetText(Window, IDC_NOT_FOUND_TEXT,
                    TextLoad(Context->Error == ERROR_NO_SUCH_DOMAIN ? IDS_OTHER_PLACE : IDS_NOT_FOUND, Context->Name));
            SetText(Window, IDC_CORRECT, TextLoad(IDS_CORRECT));
            SetText(Window, IDC_REMOVE, TextLoad(IDS_REMOVE, Context->Name));
            SetText(Window, IDC_LABEL_NAMES, TextLoad(IDS_LABEL_NAME));
            LabelPlace(Context->Picker, Window);
            SetDlgItemTextW(Window, IDC_CORRECTED, Context->Name);
            CheckRadioButton(Window, IDC_CORRECT, IDC_REMOVE, IDC_CORRECT);
            NotFoundUpdate(Window);
            SendDlgItemMessageW(Window, IDC_CORRECTED, EM_SETSEL, 0, -1);
            SetFocus(GetDlgItem(Window, IDC_CORRECTED));
            return FALSE;

        case WM_COMMAND:
            if (PlaceCommand(Context->Picker, Window, LOWORD(wParam)))
                return TRUE;
            switch (LOWORD(wParam))
            {
                case IDC_CORRECT:
                case IDC_REMOVE:
                case IDC_CORRECTED:
                    NotFoundUpdate(Window);
                    return TRUE;

                case IDOK:
                    if (IsDlgButtonChecked(Window, IDC_REMOVE) == BST_CHECKED)
                    {
                        EndDialog(Window, IDC_REMOVE);
                        return TRUE;
                    }
                    Context->Corrected = GetText(GetDlgItem(Window, IDC_CORRECTED));
                    EndDialog(Window, Context->Corrected != NULL ? IDC_CORRECT : IDCANCEL);
                    return TRUE;

                case IDCANCEL:
                    EndDialog(Window, IDCANCEL);
                    return TRUE;
            }
    }
    return FALSE;
}

static BOOL
ListNotify(HWND Window, INT List, const NMHDR *Header)
{
    if (Header->idFrom != (UINT_PTR)List)
        return FALSE;
    if (Header->code == LVN_ITEMCHANGED)
        EnableWindow(GetDlgItem(Window, IDOK), ListView_GetSelectedCount(Header->hwndFrom) != 0);
    if (Header->code == NM_DBLCLK && ListView_GetSelectedCount(Header->hwndFrom) != 0)
        PostMessageW(Window, WM_COMMAND, IDOK, 0);
    return TRUE;
}

static INT_PTR CALLBACK
MultipleProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    PMULTIPLE Context = (PMULTIPLE)GetWindowLongPtrW(Window, DWLP_USER);
    HWND List = GetDlgItem(Window, IDC_MATCHES);
    LVFINDINFOW Find = { LVFI_STRING };
    INT Exact;

    switch (Message)
    {
        case WM_INITDIALOG:
            Context = (PMULTIPLE)lParam;
            SetWindowLongPtrW(Window, DWLP_USER, lParam);
            SetText(Window, 0, TextLoad(IDS_MULTIPLE_TITLE));
            SetText(Window, IDC_MULTIPLE_TEXT, TextLoad(IDS_MULTIPLE, Context->Name));
            SetText(Window, IDC_LABEL_LIST, TextLoad(IDS_MATCHES));
            SetText(Window, IDOK, TextLoad(IDS_BUTTON_OK));
            SetText(Window, IDCANCEL, TextLoad(IDS_BUTTON_CANCEL));
            ListStart(List, (Context->Picker->Options & DSOP_FLAG_MULTISELECT) != 0);
            ListFill(List, Context->Found);
            Find.psz = Context->Name;
            Exact = ListView_FindItem(List, -1, &Find);
            if (Exact >= 0)
                ListView_SetItemState(List, Exact, LVIS_FOCUSED | LVIS_SELECTED, LVIS_FOCUSED | LVIS_SELECTED);
            EnableWindow(GetDlgItem(Window, IDOK), Exact >= 0);
            SetFocus(List);
            return FALSE;

        case WM_NOTIFY:
            return ListNotify(Window, IDC_MATCHES, (NMHDR *)lParam);

        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK)
                ListChosen(List, &Context->Chosen);
            else if (LOWORD(wParam) != IDCANCEL)
                return FALSE;
            EndDialog(Window, IsListEmpty(&Context->Chosen) ? IDCANCEL : IDOK);
            return TRUE;
    }
    return FALSE;
}

static VOID
AdvancedBusy(PADVANCED Context, BOOL Busy)
{
    EnableWindow(GetDlgItem(Context->Window, IDC_FIND_NOW), !Busy);
    EnableWindow(GetDlgItem(Context->Window, IDC_TYPES), !Busy);
    EnableWindow(GetDlgItem(Context->Window, IDC_LOCATIONS), !Busy);
    EnableWindow(GetDlgItem(Context->Window, IDC_STOP), Busy);
}

static VOID
AdvancedFind(PADVANCED Context)
{
    PICKER_QUESTION Question = { NULL, Context->Picker->Chosen };

    if (Context->Job != NULL)
        return;
    ListView_DeleteAllItems(GetDlgItem(Context->Window, IDC_RESULTS));
    AccountsFree(&Context->Found);
    EnableWindow(GetDlgItem(Context->Window, IDOK), FALSE);
    Context->Job = JobStart(Context->Window, WM_ANSWERS, &Context->Picker->Place, &Question, 1);
    if (Context->Job == NULL)
    {
        ShowMessage(Context->Window, TextLoad(IDS_NO_MEMORY));
        return;
    }
    AdvancedBusy(Context, TRUE);
    SetText(Context->Window, IDC_STATUS, TextLoad(IDS_SEARCHING));
    SetFocus(GetDlgItem(Context->Window, IDC_STOP));
}

static VOID
AdvancedStop(PADVANCED Context)
{
    if (Context->Job == NULL)
        return;
    JobClose(Context->Job);
    Context->Job = NULL;
    AdvancedBusy(Context, FALSE);
    SetDlgItemTextW(Context->Window, IDC_STATUS, L"");
    SetFocus(GetDlgItem(Context->Window, IDC_FIND_NOW));
}

static VOID
AdvancedAnswers(PADVANCED Context)
{
    HWND List = GetDlgItem(Context->Window, IDC_RESULTS);
    PPICKER_QUESTION Answer = JobAnswers(Context->Job);
    DWORD Error = Answer->Error;

    while (!IsListEmpty(&Answer->Found))
        InsertTailList(&Context->Found, RemoveHeadList(&Answer->Found));
    AdvancedStop(Context);
    ListFill(List, &Context->Found);
    SetText(Context->Window, IDC_STATUS, TextLoad(IDS_FOUND, (ULONG_PTR)ListView_GetItemCount(List)));
    SetFocus(List);
    if (Error != ERROR_SUCCESS)
        ShowFailure(Context->Window, IDS_CANNOT_LIST, Context->Picker->Place.Name, Error);
}

static INT_PTR CALLBACK
AdvancedProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    static const ANCHOR Anchors[] = {
        { IDC_TYPES_TEXT, SIZE_X }, { IDC_TYPES, MOVE_X }, { IDC_LOCATION_TEXT, SIZE_X }, { IDC_LOCATIONS, MOVE_X },
        { IDC_STATUS, SIZE_X }, { IDC_RESULTS, SIZE_X | SIZE_Y }, { IDOK, MOVE_X | MOVE_Y }, { IDCANCEL, MOVE_X | MOVE_Y },
        { IDC_GRIP, MOVE_X | MOVE_Y },
    };
    PADVANCED Context = (PADVANCED)GetWindowLongPtrW(Window, DWLP_USER);

    if (Message != WM_INITDIALOG && Context == NULL)
        return FALSE;
    switch (Message)
    {
        case WM_INITDIALOG:
            Context = (PADVANCED)lParam;
            Context->Window = Window;
            SetText(Window, 0, TextLoad(IDS_ADVANCED_TITLE, Context->Title));
            LabelPlace(Context->Picker, Window);
            SetText(Window, IDC_FIND_NOW, TextLoad(IDS_BUTTON_FIND));
            SetText(Window, IDC_STOP, TextLoad(IDS_BUTTON_STOP));
            SetText(Window, IDC_LABEL_LIST, TextLoad(IDS_RESULTS));
            ListStart(GetDlgItem(Window, IDC_RESULTS), (Context->Picker->Options & DSOP_FLAG_MULTISELECT) != 0);
            EnableWindow(GetDlgItem(Window, IDOK), FALSE);
            AdvancedBusy(Context, FALSE);
            LayoutStart(&Context->Layout, Window, Anchors, _countof(Anchors));
            SetWindowLongPtrW(Window, DWLP_USER, lParam);
            SetFocus(GetDlgItem(Window, IDC_FIND_NOW));
            return FALSE;

        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED)
                LayoutSize(&Context->Layout, Window);
            return TRUE;

        case WM_GETMINMAXINFO:
            LayoutLimit(&Context->Layout, (MINMAXINFO *)lParam);
            return TRUE;

        case WM_ANSWERS:
            if (Context->Job != NULL && (WPARAM)Context->Job == wParam)
                AdvancedAnswers(Context);
            return TRUE;

        case WM_NOTIFY:
            return ListNotify(Window, IDC_RESULTS, (NMHDR *)lParam);

        case WM_COMMAND:
            if (PlaceCommand(Context->Picker, Window, LOWORD(wParam)))
                return TRUE;
            switch (LOWORD(wParam))
            {
                case IDC_FIND_NOW:
                    AdvancedFind(Context);
                    return TRUE;

                case IDC_STOP:
                    AdvancedStop(Context);
                    return TRUE;

                case IDOK:
                    ListChosen(GetDlgItem(Window, IDC_RESULTS), &Context->Chosen);
                    if (!IsListEmpty(&Context->Chosen))
                        EndDialog(Window, IDOK);
                    return TRUE;

                case IDCANCEL:
                    EndDialog(Window, IDCANCEL);
                    return TRUE;
            }
            return FALSE;

        case WM_DESTROY:
            if (Context->Job != NULL)
                JobClose(Context->Job);
            Context->Job = NULL;
            return FALSE;
    }
    return FALSE;
}

static PWSTR
AccountText(const PICKER_ACCOUNT *Account)
{
    SIZE_T Length = wcslen(Account->Folder) + wcslen(Account->Name) + 2;
    PWSTR Text = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));

    if (Text != NULL)
        StringCchPrintfW(Text, Length, L"%s%s%s", Account->Folder, Account->Folder[0] != UNICODE_NULL ? L"\\" : L"", Account->Name);
    return Text;
}

static VOID
TokenFree(PTOKEN Token)
{
    if (Token->Account != NULL)
        AccountFree(Token->Account);
    TextFree(Token->Text);
    HeapFree(GetProcessHeap(), 0, Token);
}

static VOID
TokensFree(PLIST_ENTRY Tokens)
{
    while (!IsListEmpty(Tokens))
        TokenFree(CONTAINING_RECORD(RemoveHeadList(Tokens), TOKEN, Entry));
}

static PTOKEN
TokenCreate(PWSTR Text, ULONG Kinds, PPICKER_ACCOUNT Account)
{
    PTOKEN Token = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Token));

    if (Token == NULL || Text == NULL)
    {
        TextFree(Text);
        HeapFree(GetProcessHeap(), 0, Token);
        if (Account != NULL)
            AccountFree(Account);
        return NULL;
    }
    Token->Text = Text;
    Token->Kinds = Kinds;
    Token->Account = Account;
    return Token;
}

static PPICKER_ACCOUNT
KnownAccount(PPICKER_WINDOW Context, PCWSTR Text)
{
    PPICKER_ACCOUNT Account;
    PLIST_ENTRY Next;
    PWSTR Shown;
    BOOL Same;

    for (Next = Context->Known.Flink; Next != &Context->Known; Next = Next->Flink)
    {
        Account = CONTAINING_RECORD(Next, PICKER_ACCOUNT, Entry);
        Shown = AccountText(Account);
        Same = Shown != NULL && CompareStringOrdinal(Shown, -1, Text, -1, TRUE) == CSTR_EQUAL;
        TextFree(Shown);
        if (Same)
            return AccountCopy(Account);
    }
    return NULL;
}

static VOID
MarkNames(PPICKER_WINDOW Context)
{
    HWND Names = GetDlgItem(Context->Window, IDC_NAMES);
    CHARFORMAT2W Format = { sizeof(Format) };
    GETTEXTLENGTHEX Measure = { GTL_NUMCHARS | GTL_PRECISE, 1200 };
    GETTEXTEX Read = { 0, GT_DEFAULT, 1200 };
    CHARRANGE Before, Range;
    PWSTR Text, Start, End, First, Last;
    PPICKER_ACCOUNT Account;
    LRESULT Length = SendMessageW(Names, EM_GETTEXTLENGTHEX, (WPARAM)&Measure, 0);
    LPARAM Events;
    WCHAR Kept;

    Text = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (Length + 1) * sizeof(WCHAR));
    if (Text == NULL)
        return;
    Read.cb = (Length + 1) * sizeof(WCHAR);
    SendMessageW(Names, EM_GETTEXTEX, (WPARAM)&Read, (LPARAM)Text);
    Events = SendMessageW(Names, EM_SETEVENTMASK, 0, 0);
    SendMessageW(Names, WM_SETREDRAW, FALSE, 0);
    SendMessageW(Names, EM_EXGETSEL, 0, (LPARAM)&Before);
    for (Start = Text; Start != NULL; Start = End)
    {
        End = wcschr(Start, L';');
        Last = End != NULL ? End++ : Start + wcslen(Start);
        for (First = Start; First < Last && iswspace(*First); First++)
            ;
        while (Last > First && iswspace(Last[-1]))
            Last--;
        if (First == Last)
            continue;
        Kept = *Last;
        *Last = UNICODE_NULL;
        Account = KnownAccount(Context, First);
        *Last = Kept;
        Range.cpMin = First - Text;
        Range.cpMax = Last - Text;
        SendMessageW(Names, EM_EXSETSEL, 0, (LPARAM)&Range);
        SendMessageW(Names, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&Format);
        if (!(Format.dwMask & CFM_UNDERLINE) || !(Format.dwEffects & CFE_UNDERLINE) != (Account == NULL))
        {
            Format.dwMask = CFM_UNDERLINE;
            Format.dwEffects = Account != NULL ? CFE_UNDERLINE : 0;
            SendMessageW(Names, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&Format);
        }
        if (Account != NULL)
            AccountFree(Account);
    }
    SendMessageW(Names, EM_EXSETSEL, 0, (LPARAM)&Before);
    SendMessageW(Names, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(Names, NULL, TRUE);
    SendMessageW(Names, EM_SETEVENTMASK, 0, Events);
    HeapFree(GetProcessHeap(), 0, Text);
}

static UINT
ReadTokens(PPICKER_WINDOW Context)
{
    PWSTR Text = GetText(GetDlgItem(Context->Window, IDC_NAMES)), Start, End, Last;
    PTOKEN Token;
    UINT Count = 0;

    TokensFree(&Context->Tokens);
    for (Start = Text; Start != NULL; Start = End)
    {
        End = wcschr(Start, L';');
        if (End != NULL)
            *End++ = UNICODE_NULL;
        while (iswspace(*Start))
            Start++;
        Last = Start + wcslen(Start);
        while (Last > Start && iswspace(Last[-1]))
            *--Last = UNICODE_NULL;
        if (*Start == UNICODE_NULL)
            continue;
        Token = TokenCreate(TextCopy(Start), Context->Picker->Chosen, KnownAccount(Context, Start));
        if (Token == NULL)
            break;
        InsertTailList(&Context->Tokens, &Token->Entry);
        Count++;
    }
    TextFree(Text);
    return Count;
}

static VOID
RemoveDoubles(PPICKER_WINDOW Context)
{
    PLIST_ENTRY Next, Other, After;
    PTOKEN First, Second;

    for (Next = Context->Tokens.Flink; Next != &Context->Tokens; Next = Next->Flink)
    {
        First = CONTAINING_RECORD(Next, TOKEN, Entry);
        for (Other = Next->Flink; First->Account != NULL && Other != &Context->Tokens; Other = After)
        {
            After = Other->Flink;
            Second = CONTAINING_RECORD(Other, TOKEN, Entry);
            if (Second->Account == NULL || !EqualSid(First->Account->Sid, Second->Account->Sid))
                continue;
            RemoveEntryList(Other);
            TokenFree(Second);
        }
    }
}

static VOID
WriteTokens(PPICKER_WINDOW Context)
{
    HWND Names = GetDlgItem(Context->Window, IDC_NAMES);
    CHARFORMAT2W Format = { sizeof(Format) };
    CHARRANGE Range = { 0, 0 };
    PPICKER_ACCOUNT Account;
    PLIST_ENTRY Next;
    LPARAM Events;
    PTOKEN Token;
    PWSTR Shown;

    Events = SendMessageW(Names, EM_SETEVENTMASK, 0, 0);
    Format.dwMask = CFM_UNDERLINE;
    SendMessageW(Names, WM_SETREDRAW, FALSE, 0);
    SetWindowTextW(Names, L"");
    for (Next = Context->Tokens.Flink; Next != &Context->Tokens; Next = Next->Flink)
    {
        Token = CONTAINING_RECORD(Next, TOKEN, Entry);
        Shown = Token->Account != NULL ? AccountText(Token->Account) : NULL;
        Format.dwEffects = 0;
        SendMessageW(Names, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&Format);
        if (Next != Context->Tokens.Flink)
            SendMessageW(Names, EM_REPLACESEL, FALSE, (LPARAM)L"; ");
        Format.dwEffects = Shown != NULL ? CFE_UNDERLINE : 0;
        SendMessageW(Names, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&Format);
        SendMessageW(Names, EM_REPLACESEL, FALSE, (LPARAM)(Shown != NULL ? Shown : Token->Text));
        Account = Shown != NULL ? KnownAccount(Context, Shown) : NULL;
        if (Account == NULL && Shown != NULL)
        {
            Account = AccountCopy(Token->Account);
            if (Account != NULL)
                InsertTailList(&Context->Known, &Account->Entry);
        }
        else if (Account != NULL)
        {
            AccountFree(Account);
        }
        TextFree(Shown);
        Range.cpMin = Range.cpMax = GetWindowTextLengthW(Names);
        SendMessageW(Names, EM_EXSETSEL, 0, (LPARAM)&Range);
    }
    Format.dwEffects = 0;
    SendMessageW(Names, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&Format);
    SendMessageW(Names, EM_SETEVENTMASK, 0, Events);
    SendMessageW(Names, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(Names, NULL, TRUE);
}

static VOID
UpdateButtons(PPICKER_WINDOW Context)
{
    BOOL Free = Context->Job == NULL, Names = Free && GetWindowTextLengthW(GetDlgItem(Context->Window, IDC_NAMES)) != 0;

    EnableWindow(GetDlgItem(Context->Window, IDOK), Names);
    EnableWindow(GetDlgItem(Context->Window, IDC_CHECK_NAMES), Names);
    EnableWindow(GetDlgItem(Context->Window, IDC_ADVANCED), Free);
    EnableWindow(GetDlgItem(Context->Window, IDC_TYPES), Free);
    EnableWindow(GetDlgItem(Context->Window, IDC_LOCATIONS), Free);
    SendDlgItemMessageW(Context->Window, IDC_NAMES, EM_SETREADONLY, !Free, 0);
}

static VOID
CloseJob(PPICKER_WINDOW Context)
{
    if (Context->Job == NULL)
        return;
    JobClose(Context->Job);
    Context->Job = NULL;
    KillTimer(Context->Window, STATUS_TIMER);
    SetDlgItemTextW(Context->Window, IDC_STATUS, L"");
}

static VOID
NamesChecked(PPICKER_WINDOW Context)
{
    PLIST_ENTRY Next;
    PTOKEN Token;

    RemoveDoubles(Context);
    WriteTokens(Context);
    UpdateButtons(Context);
    if (!Context->Finish || IsListEmpty(&Context->Tokens))
    {
        SetFocus(GetDlgItem(Context->Window, IDC_NAMES));
        return;
    }
    for (Next = Context->Tokens.Flink; Next != &Context->Tokens; Next = Next->Flink)
    {
        Token = CONTAINING_RECORD(Next, TOKEN, Entry);
        ASSERT(Token->Account != NULL);
        InsertTailList(Context->Result, &Token->Account->Entry);
        Token->Account = NULL;
    }
    EndDialog(Context->Window, IDOK);
}

static VOID
AskTokens(PPICKER_WINDOW Context)
{
    PICKER_QUESTION *Questions;
    PLIST_ENTRY Next;
    PTOKEN Token;
    UINT Count = 0;

    for (Next = Context->Tokens.Flink; Next != &Context->Tokens; Next = Next->Flink)
        Count += CONTAINING_RECORD(Next, TOKEN, Entry)->Account == NULL;
    if (Count == 0)
    {
        NamesChecked(Context);
        return;
    }
    Questions = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Count * sizeof(*Questions));
    for (Next = Context->Tokens.Flink, Count = 0; Questions != NULL && Next != &Context->Tokens; Next = Next->Flink)
    {
        Token = CONTAINING_RECORD(Next, TOKEN, Entry);
        if (Token->Account != NULL)
            continue;
        Questions[Count].Name = Token->Text;
        Questions[Count++].Kinds = Token->Kinds;
    }
    if (Questions != NULL)
        Context->Job = JobStart(Context->Window, WM_ANSWERS, &Context->Picker->Place, Questions, Count);
    HeapFree(GetProcessHeap(), 0, Questions);
    if (Context->Job == NULL)
        ShowMessage(Context->Window, TextLoad(IDS_NO_MEMORY));
    else
        SetTimer(Context->Window, STATUS_TIMER, STATUS_DELAY, NULL);
    UpdateButtons(Context);
}

static BOOL
TakeAccounts(PPICKER_WINDOW Context, PTOKEN Token, PLIST_ENTRY Accounts)
{
    PLIST_ENTRY Place = Token->Entry.Flink;
    PPICKER_ACCOUNT Account;
    PTOKEN New;

    while (!IsListEmpty(Accounts))
    {
        Account = CONTAINING_RECORD(RemoveHeadList(Accounts), PICKER_ACCOUNT, Entry);
        if (Token->Account == NULL)
        {
            Token->Account = Account;
            continue;
        }
        New = TokenCreate(TextCopy(Account->Name), Account->Kind, Account);
        if (New == NULL)
            return FALSE;
        InsertTailList(Place, &New->Entry);
    }
    return Token->Account != NULL;
}

/* returns FALSE when the user stops */
static BOOL
TakeAnswer(PPICKER_WINDOW Context, PTOKEN Token, PPICKER_QUESTION Answer, PBOOL Again)
{
    NOT_FOUND NotFound = { Context->Picker, Token->Text, Answer->Error };
    MULTIPLE Multiple = { Context->Picker, Token->Text, &Answer->Found };
    BOOL Taken;

    if (IsListEmpty(&Answer->Found) && Answer->Error != ERROR_SUCCESS && Answer->Error != ERROR_NO_SUCH_DOMAIN)
    {
        ShowFailure(Context->Window, IDS_NO_ANSWER, Context->Picker->Place.Name, Answer->Error);
        return FALSE;
    }
    if (IsListEmpty(&Answer->Found))
    {
        switch (RunDialog(IDD_NOT_FOUND, Context->Window, NotFoundProc, &NotFound))
        {
            case IDC_REMOVE:
                RemoveEntryList(&Token->Entry);
                TokenFree(Token);
                return FALSE;

            case IDC_CORRECT:
                TextFree(Token->Text);
                Token->Text = NotFound.Corrected;
                Token->Kinds = Context->Picker->Chosen;
                *Again = TRUE;
                return TRUE;
        }
        return FALSE;
    }
    if (Answer->Found.Flink->Flink == &Answer->Found)
        return TakeAccounts(Context, Token, &Answer->Found);
    InitializeListHead(&Multiple.Chosen);
    if (RunDialog(IDD_MULTIPLE, Context->Window, MultipleProc, &Multiple) != IDOK)
        return FALSE;
    Taken = TakeAccounts(Context, Token, &Multiple.Chosen);
    AccountsFree(&Multiple.Chosen);
    return Taken;
}

static VOID
TakeAnswers(PPICKER_WINDOW Context)
{
    PPICKER_QUESTION Answer = JobAnswers(Context->Job);
    PPICKER_JOB Job = Context->Job;
    BOOL Again = FALSE, Go = TRUE;
    PLIST_ENTRY Next, After;
    PTOKEN Token;

    Context->Job = NULL;
    KillTimer(Context->Window, STATUS_TIMER);
    SetDlgItemTextW(Context->Window, IDC_STATUS, L"");
    for (Next = Context->Tokens.Flink; Go && Next != &Context->Tokens; Next = After)
    {
        After = Next->Flink;
        Token = CONTAINING_RECORD(Next, TOKEN, Entry);
        if (Token->Account == NULL)
            Go = TakeAnswer(Context, Token, Answer++, &Again);
    }
    JobClose(Job);
    ShowPlace(Context->Picker, Context->Window);
    if (Go && Again)
    {
        AskTokens(Context);
        return;
    }
    if (Go)
    {
        NamesChecked(Context);
        return;
    }
    WriteTokens(Context);
    UpdateButtons(Context);
    SetFocus(GetDlgItem(Context->Window, IDC_NAMES));
}

static VOID
CheckNames(PPICKER_WINDOW Context, BOOL Finish)
{
    UINT Count;

    if (Context->Job != NULL)
        return;
    Count = ReadTokens(Context);
    if (Count > 1 && !(Context->Picker->Options & DSOP_FLAG_MULTISELECT))
    {
        ShowMessage(Context->Window, TextLoad(IDS_ONE_NAME));
        SetFocus(GetDlgItem(Context->Window, IDC_NAMES));
        return;
    }
    Context->Finish = Finish;
    AskTokens(Context);
}

static VOID
ShowAdvanced(PPICKER_WINDOW Context)
{
    PWSTR Title = GetText(Context->Window);
    ADVANCED Advanced = { Context->Picker, Title != NULL ? Title : L"" };
    PPICKER_ACCOUNT Account;
    PTOKEN Token;
    INT_PTR Result;

    InitializeListHead(&Advanced.Found);
    InitializeListHead(&Advanced.Chosen);
    Result = RunDialog(IDD_ADVANCED, Context->Window, AdvancedProc, &Advanced);
    TextFree(Title);
    ShowPlace(Context->Picker, Context->Window);
    AccountsFree(&Advanced.Found);
    if (Result == IDOK)
    {
        ReadTokens(Context);
        if (!(Context->Picker->Options & DSOP_FLAG_MULTISELECT))
            TokensFree(&Context->Tokens);
        while (!IsListEmpty(&Advanced.Chosen))
        {
            Account = CONTAINING_RECORD(RemoveHeadList(&Advanced.Chosen), PICKER_ACCOUNT, Entry);
            if (Account->Sid[0] != 0)
            {
                Token = TokenCreate(TextCopy(Account->Name), Account->Kind, Account);
            }
            else
            {
                Token = TokenCreate(AccountText(Account), Account->Kind, NULL);
                AccountFree(Account);
            }
            if (Token != NULL)
                InsertTailList(&Context->Tokens, &Token->Entry);
        }
        Context->Finish = FALSE;
        AskTokens(Context);
    }
    AccountsFree(&Advanced.Chosen);
}

static VOID
SetTitle(PPICKER_WINDOW Context)
{
    ULONG Kinds = Context->Picker->Kinds;
    UINT Id = Kinds == PICK_USERS ? IDS_SELECT_USERS : Kinds == PICK_GROUPS ? IDS_SELECT_GROUPS : IDS_SELECT_BOTH;

    if (!(Context->Picker->Options & DSOP_FLAG_MULTISELECT))
        Id += IDS_SELECT_USER - IDS_SELECT_USERS;
    SetText(Context->Window, 0, TextLoad(Id));
}

static INT_PTR CALLBACK
PickerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    static const ANCHOR Anchors[] = {
        { IDC_TYPES_TEXT, SIZE_X }, { IDC_TYPES, MOVE_X }, { IDC_LOCATION_TEXT, SIZE_X }, { IDC_LOCATIONS, MOVE_X },
        { IDC_NAMES, SIZE_X | SIZE_Y }, { IDC_CHECK_NAMES, MOVE_X }, { IDC_ADVANCED, MOVE_Y }, { IDC_STATUS, SIZE_X | MOVE_Y },
        { IDOK, MOVE_X | MOVE_Y }, { IDCANCEL, MOVE_X | MOVE_Y }, { IDC_GRIP, MOVE_X | MOVE_Y },
    };
    PPICKER_WINDOW Context = (PPICKER_WINDOW)GetWindowLongPtrW(Window, DWLP_USER);

    if (Message != WM_INITDIALOG && Context == NULL)
        return FALSE;
    switch (Message)
    {
        case WM_INITDIALOG:
            Context = (PPICKER_WINDOW)lParam;
            Context->Window = Window;
            SetTitle(Context);
            LabelPlace(Context->Picker, Window);
            SetText(Window, IDC_LABEL_NAMES, TextLoad(IDS_LABEL_NAMES));
            SetText(Window, IDC_CHECK_NAMES, TextLoad(IDS_BUTTON_CHECK));
            SetText(Window, IDC_ADVANCED, TextLoad(IDS_BUTTON_ADVANCED));
            SendDlgItemMessageW(Window, IDC_NAMES, EM_SETEVENTMASK, 0, ENM_CHANGE);
            SendDlgItemMessageW(Window, IDC_NAMES, EM_SETTEXTMODE, TM_RICHTEXT | TM_MULTILEVELUNDO, 0);
            LayoutStart(&Context->Layout, Window, Anchors, _countof(Anchors));
            SetWindowLongPtrW(Window, DWLP_USER, lParam);
            UpdateButtons(Context);
            SetFocus(GetDlgItem(Window, IDC_NAMES));
            return FALSE;

        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED)
                LayoutSize(&Context->Layout, Window);
            return TRUE;

        case WM_GETMINMAXINFO:
            LayoutLimit(&Context->Layout, (MINMAXINFO *)lParam);
            return TRUE;

        case WM_TIMER:
            KillTimer(Window, STATUS_TIMER);
            if (Context->Job != NULL)
                SetText(Window, IDC_STATUS, TextLoad(IDS_CHECKING));
            return TRUE;

        case WM_ANSWERS:
            if (Context->Job != NULL && (WPARAM)Context->Job == wParam)
                TakeAnswers(Context);
            return TRUE;

        case WM_COMMAND:
            if (PlaceCommand(Context->Picker, Window, LOWORD(wParam)))
                return TRUE;
            switch (LOWORD(wParam))
            {
                case IDC_NAMES:
                    if (HIWORD(wParam) == EN_CHANGE)
                    {
                        MarkNames(Context);
                        UpdateButtons(Context);
                    }
                    return TRUE;

                case IDC_CHECK_NAMES:
                    CheckNames(Context, FALSE);
                    return TRUE;

                case IDC_ADVANCED:
                    ShowAdvanced(Context);
                    return TRUE;

                case IDOK:
                    CheckNames(Context, TRUE);
                    return TRUE;

                case IDCANCEL:
                    EndDialog(Window, IDCANCEL);
                    return TRUE;
            }
            return FALSE;

        case WM_DESTROY:
            CloseJob(Context);
            return FALSE;
    }
    return FALSE;
}

HRESULT
PickerShow(PPICKER Picker, HWND Owner, PLIST_ENTRY Accounts)
{
    INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES };
    HMODULE RichEdit = LoadLibraryExW(L"msftedit.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    PICKER_WINDOW Context = { Picker };
    ACTCTXW Activation = { sizeof(Activation) };
    ULONG_PTR Cookie = 0;
    HANDLE Styles;
    BOOL Active;
    INT_PTR Result;

    if (RichEdit == NULL)
        return HRESULT_FROM_WIN32(GetLastError());
    Activation.dwFlags = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID;
    Activation.hModule = PickerInstance;
    Activation.lpResourceName = MAKEINTRESOURCEW(ISOLATIONAWARE_MANIFEST_RESOURCE_ID);
    Styles = CreateActCtxW(&Activation);
    Active = Styles != INVALID_HANDLE_VALUE && ActivateActCtx(Styles, &Cookie);
    InitCommonControlsEx(&Controls);
    InitializeListHead(&Context.Tokens);
    InitializeListHead(&Context.Known);
    Context.Result = Accounts;
    Result = RunDialog(IDD_PICKER, Owner, PickerProc, &Context);
    if (Active)
        DeactivateActCtx(0, Cookie);
    if (Styles != INVALID_HANDLE_VALUE)
        ReleaseActCtx(Styles);
    TokensFree(&Context.Tokens);
    AccountsFree(&Context.Known);
    FreeLibrary(RichEdit);
    if (Result == IDOK)
        return S_OK;
    return Result == IDCANCEL ? S_FALSE : E_FAIL;
}
