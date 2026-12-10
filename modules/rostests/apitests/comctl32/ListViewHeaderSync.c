/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which messages list views send to their header and parent while laying out
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

#define MAX_EVENTS 64

#define EV_PARENT_NOTIFY 'P'
#define EV_LIST_NOTIFY 'N'
#define EV_LIST_PAINT 'W'
#define EV_LIST_POSCHANGING 'S'

typedef struct _EVENT
{
    CHAR Kind;
    INT Code;
    BOOL FromHeader;
    DWORD Stage;
} EVENT;

static EVENT Events[MAX_EVENTS];
static INT EventCount;
static HWND ListHeader;
static WNDPROC OldListProc;
static WNDPROC OldHeaderProc;
static INT HeaderMessages;
static INT HeaderGetItemRect;

static void
AddEvent(CHAR Kind, INT Code, BOOL FromHeader, DWORD Stage)
{
    if (EventCount >= MAX_EVENTS)
        return;
    Events[EventCount].Kind = Kind;
    Events[EventCount].Code = Code;
    Events[EventCount].FromHeader = FromHeader;
    Events[EventCount].Stage = Stage;
    EventCount++;
}

static void
DumpEvents(PCSTR Context)
{
    INT i;

    for (i = 0; i < EventCount; i++)
    {
        trace("%s %d: %c code %d header %d stage 0x%lx\n", Context, i, Events[i].Kind,
              Events[i].Code, Events[i].FromHeader, Events[i].Stage);
    }
}

static INT
CountEvents(CHAR Kind)
{
    INT i, Count = 0;

    for (i = 0; i < EventCount; i++)
    {
        if (Events[i].Kind == Kind)
            Count++;
    }
    return Count;
}

static void
CheckEvents(PCSTR Context, const EVENT *Expected, INT ExpectedCount)
{
    BOOL Same = (EventCount == ExpectedCount);
    INT i;

    for (i = 0; Same && i < ExpectedCount; i++)
    {
        Same = Events[i].Kind == Expected[i].Kind && Events[i].Code == Expected[i].Code &&
               Events[i].FromHeader == Expected[i].FromHeader && Events[i].Stage == Expected[i].Stage;
    }
    ok(Same, "%s: unexpected sequence of %d events\n", Context, EventCount);
    if (!Same)
        DumpEvents(Context);
}

static LRESULT CALLBACK
ParentProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_NOTIFY)
    {
        const NMHDR *Hdr = (const NMHDR *)lParam;

        AddEvent(EV_PARENT_NOTIFY, Hdr->code, Hdr->hwndFrom == ListHeader,
                 (Hdr->code == NM_CUSTOMDRAW) ? ((const NMCUSTOMDRAW *)lParam)->dwDrawStage : 0);
    }
    return DefWindowProcA(hWnd, Msg, wParam, lParam);
}

static LRESULT CALLBACK
ListProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_WINDOWPOSCHANGING)
        AddEvent(EV_LIST_POSCHANGING, 0, FALSE, 0);
    else if (Msg == WM_PAINT)
        AddEvent(EV_LIST_PAINT, 0, FALSE, 0);
    else if (Msg == WM_NOTIFY && ((const NMHDR *)lParam)->hwndFrom == ListHeader &&
             ((const NMHDR *)lParam)->code != NM_CUSTOMDRAW)
        AddEvent(EV_LIST_NOTIFY, ((const NMHDR *)lParam)->code, TRUE, 0);
    return CallWindowProcA(OldListProc, hWnd, Msg, wParam, lParam);
}

static LRESULT CALLBACK
HeaderProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_WINDOWPOSCHANGING || Msg == HDM_LAYOUT || Msg == WM_CHILDACTIVATE)
        HeaderMessages++;
    if (Msg == HDM_GETITEMRECT)
        HeaderGetItemRect++;
    return CallWindowProcA(OldHeaderProc, hWnd, Msg, wParam, lParam);
}

static HWND
CreateParent(void)
{
    WNDCLASSA Class = { 0 };

    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleA(NULL);
    Class.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = "ListViewHeaderSyncParent";
    RegisterClassA(&Class);
    return CreateWindowExA(0, Class.lpszClassName, "parent",
                           WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_VISIBLE,
                           0, 0, 100, 100, NULL, NULL, Class.hInstance, NULL);
}

static HWND
CreateList(HWND Parent, DWORD Style)
{
    RECT Rect;
    HWND List;

    GetClientRect(Parent, &Rect);
    List = CreateWindowExA(0, WC_LISTVIEWA, "foo", WS_CHILD | WS_BORDER | WS_VISIBLE | Style,
                           0, 0, Rect.right, Rect.bottom, Parent, NULL, NULL, NULL);
    ok(List != NULL, "CreateWindowExA failed: %lu\n", GetLastError());
    if (List)
        UpdateWindow(List);
    return List;
}

static void
InsertColumn(HWND List)
{
    LVCOLUMNA Column = { 0 };

    Column.mask = LVCF_WIDTH | LVCF_TEXT;
    Column.cx = 100;
    Column.pszText = (LPSTR)"newtext";
    ok(SendMessageA(List, LVM_INSERTCOLUMNA, 0, (LPARAM)&Column) == 0, "LVM_INSERTCOLUMNA failed\n");
}

static void
InsertItem(HWND List, INT Index, PCSTR Text)
{
    LVITEMA Item = { 0 };

    Item.mask = LVIF_TEXT;
    Item.iItem = Index;
    Item.pszText = (LPSTR)Text;
    ok(SendMessageA(List, LVM_INSERTITEMA, 0, (LPARAM)&Item) == Index, "LVM_INSERTITEMA %d failed\n", Index);
}

static void
TestDividerDoubleClick(HWND Parent)
{
    static const EVENT Expected[] =
    {
        { EV_LIST_NOTIFY, HDN_DIVIDERDBLCLICKW, TRUE, 0 },
        { EV_LIST_NOTIFY, HDN_ITEMCHANGINGW, TRUE, 0 },
        { EV_PARENT_NOTIFY, HDN_ITEMCHANGINGA, TRUE, 0 },
        { EV_LIST_NOTIFY, HDN_ITEMCHANGEDW, TRUE, 0 },
        { EV_LIST_PAINT, 0, FALSE, 0 },
        { EV_PARENT_NOTIFY, NM_CUSTOMDRAW, FALSE, CDDS_PREPAINT },
        { EV_LIST_PAINT, 0, FALSE, 0 },
        { EV_PARENT_NOTIFY, NM_CUSTOMDRAW, FALSE, CDDS_PREPAINT },
        { EV_PARENT_NOTIFY, HDN_ITEMCHANGEDA, TRUE, 0 },
        { EV_PARENT_NOTIFY, HDN_DIVIDERDBLCLICKA, TRUE, 0 },
    };
    WCHAR Buffer[100];
    HDITEMW Item = { 0 };
    NMHEADERW Notify = { 0 };
    HWND List;

    List = CreateList(Parent, LVS_REPORT);
    if (!List)
        return;
    InsertColumn(List);
    ListHeader = (HWND)SendMessageW(List, LVM_GETHEADER, 0, 0);
    ok(ListHeader != NULL, "no header\n");
    OldListProc = (WNDPROC)SetWindowLongPtrA(List, GWLP_WNDPROC, (LONG_PTR)ListProc);

    Item.mask = HDI_WIDTH | HDI_ORDER | HDI_TEXT;
    Item.pszText = Buffer;
    Item.cchTextMax = ARRAYSIZE(Buffer);
    ok(SendMessageW(ListHeader, HDM_GETITEMW, 0, (LPARAM)&Item) == 1, "HDM_GETITEMW failed\n");

    SetFocus(List);
    Notify.hdr.hwndFrom = ListHeader;
    Notify.hdr.idFrom = GetWindowLongPtrW(ListHeader, GWLP_ID);
    Notify.hdr.code = HDN_DIVIDERDBLCLICKW;
    Notify.pitem = &Item;
    EventCount = 0;
    ok(SendMessageW(List, WM_NOTIFY, 0, (LPARAM)&Notify) == 0, "WM_NOTIFY returned nonzero\n");
    CheckEvents("divider double click", Expected, ARRAYSIZE(Expected));

    EventCount = 0;
    ok(SendMessageA(List, LVM_SETCOLUMNWIDTH, 0, 60) == TRUE, "LVM_SETCOLUMNWIDTH failed\n");
    CheckEvents("set column width", Expected + 1, ARRAYSIZE(Expected) - 2);

    SetWindowLongPtrA(List, GWLP_WNDPROC, (LONG_PTR)OldListProc);
    ListHeader = NULL;
    DestroyWindow(List);
}

static void
TestStateImageList(HWND Parent)
{
    HIMAGELIST Normal, State;
    HWND List, Header;

    Normal = ImageList_Create(40, 40, 0, 4, 4);
    State = ImageList_Create(40, 40, 0, 4, 4);
    List = CreateList(Parent, LVS_REPORT | LVS_SHAREIMAGELISTS);
    if (!List)
        return;
    Header = (HWND)SendMessageW(List, LVM_GETHEADER, 0, 0);
    ok(Header != NULL, "no header\n");
    OldHeaderProc = (WNDPROC)SetWindowLongPtrA(Header, GWLP_WNDPROC, (LONG_PTR)HeaderProc);

    HeaderMessages = 0;
    SendMessageW(List, LVM_SETIMAGELIST, LVSIL_NORMAL, (LPARAM)Normal);
    ok(HeaderMessages == 0, "normal image list: %d header layout messages\n", HeaderMessages);

    HeaderMessages = 0;
    SendMessageW(List, LVM_SETIMAGELIST, LVSIL_STATE, (LPARAM)State);
    ok(HeaderMessages == 0, "state image list: %d header layout messages\n", HeaderMessages);

    SetWindowLongPtrA(Header, GWLP_WNDPROC, (LONG_PTR)OldHeaderProc);
    DestroyWindow(List);
    ImageList_Destroy(Normal);
    ImageList_Destroy(State);
}

static void
TestItemPosition(HWND Parent)
{
    POINT Pt;
    RECT Rect;
    HWND List, Header;

    List = CreateList(Parent, LVS_REPORT);
    if (!List)
        return;
    Header = (HWND)SendMessageW(List, LVM_GETHEADER, 0, 0);
    OldHeaderProc = (WNDPROC)SetWindowLongPtrA(Header, GWLP_WNDPROC, (LONG_PTR)HeaderProc);
    InsertItem(List, 0, "item");

    HeaderGetItemRect = 0;
    Pt.x = Pt.y = -1;
    ok(SendMessageW(List, LVM_GETITEMPOSITION, 0, (LPARAM)&Pt) == TRUE, "LVM_GETITEMPOSITION failed\n");
    ok(HeaderGetItemRect == 0, "no columns: %d HDM_GETITEMRECT\n", HeaderGetItemRect);

    InsertColumn(List);
    HeaderGetItemRect = 0;
    Pt.x = Pt.y = -1;
    ok(SendMessageW(List, LVM_GETITEMPOSITION, 0, (LPARAM)&Pt) == TRUE, "LVM_GETITEMPOSITION failed\n");
    ok(HeaderGetItemRect == 1, "one column: %d HDM_GETITEMRECT\n", HeaderGetItemRect);
    SetRectEmpty(&Rect);
    ok(SendMessageW(Header, HDM_GETITEMRECT, 0, (LPARAM)&Rect) != 0, "HDM_GETITEMRECT failed\n");
    ok(Pt.x == 2, "x %ld\n", Pt.x);
    ok(Pt.y == Rect.bottom - Rect.top, "y %ld, header height %ld\n", Pt.y, Rect.bottom - Rect.top);

    SetWindowLongPtrA(Header, GWLP_WNDPROC, (LONG_PTR)OldHeaderProc);
    DestroyWindow(List);
}

static void
TestIconInsert(HWND Parent)
{
    static const POINT Moves[] = { { 10, 5 }, { 0, 0 }, { 20, 20 } };
    static const INT MoveItems[] = { 1, 2, 0 };
    RECT View;
    POINT Pt;
    HWND List;
    INT i;

    List = CreateList(Parent, LVS_ICON);
    if (!List)
        return;
    OldListProc = (WNDPROC)SetWindowLongPtrA(List, GWLP_WNDPROC, (LONG_PTR)ListProc);

    EventCount = 0;
    InsertItem(List, 0, "item0");
    InsertItem(List, 1, "item1");
    InsertItem(List, 2, "item2");
    ok(CountEvents(EV_PARENT_NOTIFY) == 3, "inserting icons sent %d notifications\n", CountEvents(EV_PARENT_NOTIFY));
    ok(CountEvents(EV_LIST_POSCHANGING) == 0, "inserting icons resized the list %d times\n", CountEvents(EV_LIST_POSCHANGING));
    ok(!(GetWindowLongW(List, GWL_STYLE) & (WS_HSCROLL | WS_VSCROLL)), "after insert: style 0x%lx\n", GetWindowLongW(List, GWL_STYLE));

    EventCount = 0;
    for (i = 0; i < ARRAYSIZE(Moves); i++)
    {
        ok(SendMessageA(List, LVM_SETITEMPOSITION, MoveItems[i], MAKELPARAM(Moves[i].x, Moves[i].y)) == TRUE,
           "LVM_SETITEMPOSITION failed\n");
        AddEvent('M', i, FALSE, 0);
        ok(SendMessageA(List, LVM_GETITEMPOSITION, MoveItems[i], (LPARAM)&Pt) == TRUE, "LVM_GETITEMPOSITION failed\n");
        ok(Pt.x == Moves[i].x && Pt.y == Moves[i].y, "item %d at %ld,%ld\n", MoveItems[i], Pt.x, Pt.y);
    }
    ok(CountEvents(EV_LIST_POSCHANGING) == 0, "moving icons resized the list %d times\n", CountEvents(EV_LIST_POSCHANGING));
    ok(!(GetWindowLongW(List, GWL_STYLE) & (WS_HSCROLL | WS_VSCROLL)), "after moves: style 0x%lx\n", GetWindowLongW(List, GWL_STYLE));

    SetWindowLongPtrA(List, GWLP_WNDPROC, (LONG_PTR)OldListProc);
    DestroyWindow(List);

    /* TODO: icons get their positions on first query, in the free slots left by moved icons */
    for (i = 0; i < 3; i++)
    {
        List = CreateList(Parent, LVS_ICON);
        if (!List)
            return;
        InsertItem(List, 0, "item0");
        InsertItem(List, 1, "item1");
        InsertItem(List, 2, "item2");
        ok(!(GetWindowLongW(List, GWL_STYLE) & WS_VSCROLL), "case %d: scroll bar after insert\n", i);
        if (i == 0)
            SendMessageW(List, LVM_GETITEMPOSITION, 0, (LPARAM)&Pt);
        else if (i == 1)
            SendMessageW(List, LVM_GETVIEWRECT, 0, (LPARAM)&View);
        else
            SendMessageW(List, LVM_GETITEMRECT, 2, (LPARAM)&View);
        ok(!!(GetWindowLongW(List, GWL_STYLE) & WS_VSCROLL) == (i != 1), "case %d: style 0x%lx\n", i, GetWindowLongW(List, GWL_STYLE));
        DestroyWindow(List);
    }
}

static void
TestAll(void)
{
    HWND Parent;

    Parent = CreateParent();
    ok(Parent != NULL, "CreateWindowExA failed: %lu\n", GetLastError());
    if (!Parent)
        return;

    TestDividerDoubleClick(Parent);
    TestStateImageList(Parent);
    TestItemPosition(Parent);
    TestIconInsert(Parent);

    DestroyWindow(Parent);
}

START_TEST(ListViewHeaderSync)
{
    ACTCTXW Context = { sizeof(Context) };
    WCHAR Path[MAX_PATH], *Separator;
    ULONG_PTR Cookie;
    HANDLE ActCtx;

    InitCommonControls();
    GetModuleFileNameW(NULL, Path, MAX_PATH);
    Separator = wcsrchr(Path, L'\\');
    if (Separator)
        wcscpy(Separator + 1, L"comctl32v5.manifest");
    Context.lpSource = Path;
    ActCtx = CreateActCtxW(&Context);
    if (ActCtx == INVALID_HANDLE_VALUE || !ActivateActCtx(ActCtx, &Cookie))
    {
        skip("comctl32v5.manifest is not next to the test\n");
        return;
    }
    winetest_push_context("version 5");
    TestAll();
    winetest_pop_context();
    DeactivateActCtx(0, Cookie);
    ReleaseActCtx(ActCtx);
}
