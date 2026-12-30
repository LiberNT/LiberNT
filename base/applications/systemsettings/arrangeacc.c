/*
 * PROJECT:     LiberNT System Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The accessible object of the display arrangement picture, with one child for each tile
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <windows.h>
#include <oleacc.h>
#include "arrangectl.h"

typedef struct _ARRANGE_ACCESSIBLE
{
    IAccessible IAccessible_iface;
    LONG References;
    HWND Window;
    IAccessible *Standard;
} ARRANGE_ACCESSIBLE;

static ARRANGE_ACCESSIBLE *
ArrangeAccessibleFrom(IAccessible *This)
{
    return CONTAINING_RECORD(This, ARRANGE_ACCESSIBLE, IAccessible_iface);
}

static HRESULT
ArrangeAccessibleLayout(IAccessible *This, ARRANGE_LAYOUT *Layout)
{
    return SendMessageW(ArrangeAccessibleFrom(This)->Window, ACM_GETLAYOUT, 0, (LPARAM)Layout) ? S_OK : CO_E_OBJNOTCONNECTED;
}

LONG
ArrangeAccessibleChild(const ARRANGE_LAYOUT *Layout, LONG Index)
{
    LONG Child = CHILDID_SELF;
    ULONG i;

    if (Index < 0 || (ULONG)Index >= Layout->Count)
        return CHILDID_SELF;
    Index = (LONG)ArrangeControlLeader(Layout, (ULONG)Index);
    for (i = 0; i <= (ULONG)Index; i++)
        Child += ArrangeControlLeader(Layout, i) == i;
    return Child;
}

static LONG
ArrangeAccessibleCount(const ARRANGE_LAYOUT *Layout)
{
    LONG Count = 0;
    ULONG i;

    for (i = 0; i < Layout->Count; i++)
        Count += ArrangeControlLeader(Layout, i) == i;
    return Count;
}

/* *Index is -1 for the picture itself */
static HRESULT
ArrangeAccessibleFind(IAccessible *This, const VARIANT *Child, ARRANGE_LAYOUT *Layout, LONG *Index)
{
    HRESULT Result;
    ULONG i;

    *Index = -1;
    if (V_VT(Child) != VT_I4)
        return E_INVALIDARG;
    Result = ArrangeAccessibleLayout(This, Layout);
    if (FAILED(Result) || V_I4(Child) == CHILDID_SELF)
        return Result;
    for (i = 0; i < Layout->Count; i++)
    {
        if (ArrangeControlLeader(Layout, i) == i && ArrangeAccessibleChild(Layout, (LONG)i) == V_I4(Child))
        {
            *Index = (LONG)i;
            return S_OK;
        }
    }
    return E_INVALIDARG;
}

static BOOL
ArrangeAccessibleHasFocus(IAccessible *This)
{
    HWND Window = ArrangeAccessibleFrom(This)->Window;
    GUITHREADINFO Info;

    Info.cbSize = sizeof(Info);
    return GetGUIThreadInfo(GetWindowThreadProcessId(Window, NULL), &Info) && Info.hwndFocus == Window;
}

static VOID
ArrangeAccessibleVariant(VARIANT *Variant, LONG Value)
{
    V_VT(Variant) = VT_I4;
    V_I4(Variant) = Value;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_QueryInterface(IAccessible *This, REFIID Id, void **Object)
{
    if (Object == NULL)
        return E_POINTER;
    if (!IsEqualIID(Id, &IID_IUnknown) && !IsEqualIID(Id, &IID_IDispatch) && !IsEqualIID(Id, &IID_IAccessible))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    *Object = This;
    IAccessible_AddRef(This);
    return S_OK;
}

static ULONG STDMETHODCALLTYPE
ArrangeAccessible_AddRef(IAccessible *This)
{
    return InterlockedIncrement(&ArrangeAccessibleFrom(This)->References);
}

static ULONG STDMETHODCALLTYPE
ArrangeAccessible_Release(IAccessible *This)
{
    ARRANGE_ACCESSIBLE *Accessible = ArrangeAccessibleFrom(This);
    LONG References = InterlockedDecrement(&Accessible->References);

    if (References == 0)
    {
        IAccessible_Release(Accessible->Standard);
        HeapFree(GetProcessHeap(), 0, Accessible);
    }
    return References;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_GetTypeInfoCount(IAccessible *This, UINT *Count)
{
    UNREFERENCED_PARAMETER(This);
    if (Count == NULL)
        return E_INVALIDARG;
    *Count = 1;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_GetTypeInfo(IAccessible *This, UINT Index, LCID Locale, ITypeInfo **Info)
{
    ITypeLib *Library;
    HRESULT Result;

    UNREFERENCED_PARAMETER(This);
    if (Info == NULL)
        return E_INVALIDARG;
    *Info = NULL;
    if (Index != 0)
        return DISP_E_BADINDEX;
    Result = LoadRegTypeLib(&LIBID_Accessibility, 1, 1, Locale, &Library);
    if (FAILED(Result))
        return Result;
    Result = ITypeLib_GetTypeInfoOfGuid(Library, &IID_IAccessible, Info);
    ITypeLib_Release(Library);
    return Result;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_GetIDsOfNames(IAccessible *This, REFIID Id, LPOLESTR *Names, UINT Count, LCID Locale, DISPID *Ids)
{
    ITypeInfo *Info;
    HRESULT Result;

    if (!IsEqualIID(Id, &IID_NULL))
        return DISP_E_UNKNOWNINTERFACE;
    Result = ArrangeAccessible_GetTypeInfo(This, 0, Locale, &Info);
    if (FAILED(Result))
        return Result;
    Result = DispGetIDsOfNames(Info, Names, Count, Ids);
    ITypeInfo_Release(Info);
    return Result;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_Invoke(IAccessible *This, DISPID Member, REFIID Id, LCID Locale, WORD Flags, DISPPARAMS *Parameters,
                         VARIANT *Result, EXCEPINFO *Exception, UINT *Argument)
{
    ITypeInfo *Info;
    HRESULT Status;

    if (!IsEqualIID(Id, &IID_NULL))
        return DISP_E_UNKNOWNINTERFACE;
    Status = ArrangeAccessible_GetTypeInfo(This, 0, Locale, &Info);
    if (FAILED(Status))
        return Status;
    Status = DispInvoke(This, Info, Member, Flags, Parameters, Result, Exception, Argument);
    ITypeInfo_Release(Info);
    return Status;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_get_accParent(IAccessible *This, IDispatch **Parent)
{
    return IAccessible_get_accParent(ArrangeAccessibleFrom(This)->Standard, Parent);
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_get_accChildCount(IAccessible *This, LONG *Count)
{
    ARRANGE_LAYOUT Layout;
    HRESULT Result;

    if (Count == NULL)
        return E_INVALIDARG;
    *Count = 0;
    Result = ArrangeAccessibleLayout(This, &Layout);
    if (SUCCEEDED(Result))
        *Count = ArrangeAccessibleCount(&Layout);
    return Result;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_get_accChild(IAccessible *This, VARIANT Child, IDispatch **Object)
{
    ARRANGE_LAYOUT Layout;
    HRESULT Result;
    LONG Index;

    if (Object == NULL)
        return E_INVALIDARG;
    *Object = NULL;
    Result = ArrangeAccessibleFind(This, &Child, &Layout, &Index);
    if (FAILED(Result))
        return Result;
    if (Index < 0)
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_get_accName(IAccessible *This, VARIANT Child, BSTR *Name)
{
    ARRANGE_LAYOUT Layout;
    WCHAR Text[256];
    HRESULT Result;
    LONG Index;

    if (Name == NULL)
        return E_INVALIDARG;
    *Name = NULL;
    Result = ArrangeAccessibleFind(This, &Child, &Layout, &Index);
    if (FAILED(Result))
        return Result;
    if (Index < 0)
        return IAccessible_get_accName(ArrangeAccessibleFrom(This)->Standard, Child, Name);
    if (!SendMessageW(ArrangeAccessibleFrom(This)->Window, ACM_GETTILENAME, MAKEWPARAM(Index, ARRAYSIZE(Text)), (LPARAM)Text))
        return S_FALSE;
    *Name = SysAllocString(Text);
    return *Name ? S_OK : E_OUTOFMEMORY;
}

static HRESULT
ArrangeAccessibleNoString(IAccessible *This, const VARIANT *Child, BSTR *String)
{
    ARRANGE_LAYOUT Layout;
    HRESULT Result;
    LONG Index;

    if (String == NULL)
        return E_INVALIDARG;
    *String = NULL;
    Result = ArrangeAccessibleFind(This, Child, &Layout, &Index);
    return FAILED(Result) ? Result : S_FALSE;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_get_accValue(IAccessible *This, VARIANT Child, BSTR *Value)
{
    return ArrangeAccessibleNoString(This, &Child, Value);
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_get_accDescription(IAccessible *This, VARIANT Child, BSTR *Description)
{
    return ArrangeAccessibleNoString(This, &Child, Description);
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_get_accRole(IAccessible *This, VARIANT Child, VARIANT *Role)
{
    ARRANGE_LAYOUT Layout;
    HRESULT Result;
    LONG Index;

    if (Role == NULL)
        return E_INVALIDARG;
    V_VT(Role) = VT_EMPTY;
    Result = ArrangeAccessibleFind(This, &Child, &Layout, &Index);
    if (SUCCEEDED(Result))
        ArrangeAccessibleVariant(Role, Index < 0 ? ROLE_SYSTEM_LIST : ROLE_SYSTEM_LISTITEM);
    return Result;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_get_accState(IAccessible *This, VARIANT Child, VARIANT *State)
{
    ARRANGE_LAYOUT Layout;
    HRESULT Result;
    LONG Index, Bits = STATE_SYSTEM_FOCUSABLE | STATE_SYSTEM_SELECTABLE;

    if (State == NULL)
        return E_INVALIDARG;
    V_VT(State) = VT_EMPTY;
    Result = ArrangeAccessibleFind(This, &Child, &Layout, &Index);
    if (FAILED(Result))
        return Result;
    if (Index < 0)
        return IAccessible_get_accState(ArrangeAccessibleFrom(This)->Standard, Child, State);
    if (Index == Layout.Selected)
        Bits |= STATE_SYSTEM_SELECTED | (ArrangeAccessibleHasFocus(This) ? STATE_SYSTEM_FOCUSED : 0);
    ArrangeAccessibleVariant(State, Bits);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_get_accHelp(IAccessible *This, VARIANT Child, BSTR *Help)
{
    return ArrangeAccessibleNoString(This, &Child, Help);
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_get_accHelpTopic(IAccessible *This, BSTR *File, VARIANT Child, LONG *Topic)
{
    if (Topic == NULL)
        return E_INVALIDARG;
    *Topic = 0;
    return ArrangeAccessibleNoString(This, &Child, File);
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_get_accKeyboardShortcut(IAccessible *This, VARIANT Child, BSTR *Shortcut)
{
    return ArrangeAccessibleNoString(This, &Child, Shortcut);
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_get_accFocus(IAccessible *This, VARIANT *Child)
{
    ARRANGE_LAYOUT Layout;
    HRESULT Result;

    if (Child == NULL)
        return E_INVALIDARG;
    V_VT(Child) = VT_EMPTY;
    Result = ArrangeAccessibleLayout(This, &Layout);
    if (FAILED(Result))
        return Result;
    if (!ArrangeAccessibleHasFocus(This))
        return S_FALSE;
    ArrangeAccessibleVariant(Child, ArrangeAccessibleChild(&Layout, Layout.Selected));
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_get_accSelection(IAccessible *This, VARIANT *Child)
{
    ARRANGE_LAYOUT Layout;
    HRESULT Result;

    if (Child == NULL)
        return E_INVALIDARG;
    V_VT(Child) = VT_EMPTY;
    Result = ArrangeAccessibleLayout(This, &Layout);
    if (FAILED(Result))
        return Result;
    if (Layout.Selected < 0)
        return S_FALSE;
    ArrangeAccessibleVariant(Child, ArrangeAccessibleChild(&Layout, Layout.Selected));
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_get_accDefaultAction(IAccessible *This, VARIANT Child, BSTR *Action)
{
    return ArrangeAccessibleNoString(This, &Child, Action);
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_accSelect(IAccessible *This, LONG Flags, VARIANT Child)
{
    ARRANGE_LAYOUT Layout;
    HRESULT Result;
    LONG Index;

    Result = ArrangeAccessibleFind(This, &Child, &Layout, &Index);
    if (FAILED(Result))
        return Result;
    if (Index < 0)
        return IAccessible_accSelect(ArrangeAccessibleFrom(This)->Standard, Flags, Child);
    if (Flags == SELFLAG_NONE || (Flags & ~(SELFLAG_TAKEFOCUS | SELFLAG_TAKESELECTION)))
        return E_INVALIDARG;
    /* The focus goes to the selected tile, so one does not move without the other */
    if (!SendMessageW(ArrangeAccessibleFrom(This)->Window, ACM_SELECTTILE, Index, (Flags & SELFLAG_TAKEFOCUS) != 0))
        return S_FALSE;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_accLocation(IAccessible *This, LONG *Left, LONG *Top, LONG *Width, LONG *Height, VARIANT Child)
{
    HWND Window = ArrangeAccessibleFrom(This)->Window;
    ARRANGE_LAYOUT Layout;
    HRESULT Result;
    LONG Index;
    RECT Tile;

    if (Left == NULL || Top == NULL || Width == NULL || Height == NULL)
        return E_INVALIDARG;
    *Left = *Top = *Width = *Height = 0;
    Result = ArrangeAccessibleFind(This, &Child, &Layout, &Index);
    if (FAILED(Result))
        return Result;
    if (Index < 0)
        return IAccessible_accLocation(ArrangeAccessibleFrom(This)->Standard, Left, Top, Width, Height, Child);
    if (!SendMessageW(Window, ACM_GETTILERECT, Index, (LPARAM)&Tile))
        return S_FALSE;
    MapWindowPoints(Window, NULL, (POINT *)&Tile, 2);
    *Left = Tile.left;
    *Top = Tile.top;
    *Width = Tile.right - Tile.left;
    *Height = Tile.bottom - Tile.top;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_accNavigate(IAccessible *This, LONG Direction, VARIANT Start, VARIANT *End)
{
    ARRANGE_LAYOUT Layout;
    HRESULT Result;
    LONG Index, Count, Child;

    if (End == NULL)
        return E_INVALIDARG;
    V_VT(End) = VT_EMPTY;
    Result = ArrangeAccessibleFind(This, &Start, &Layout, &Index);
    if (FAILED(Result))
        return Result;
    if (Index < 0 && Direction != NAVDIR_FIRSTCHILD && Direction != NAVDIR_LASTCHILD)
        return IAccessible_accNavigate(ArrangeAccessibleFrom(This)->Standard, Direction, Start, End);
    Count = ArrangeAccessibleCount(&Layout);
    if (Direction == NAVDIR_FIRSTCHILD || Direction == NAVDIR_LASTCHILD)
        Child = Index >= 0 ? 0 : Direction == NAVDIR_FIRSTCHILD ? 1 : Count;
    else if (Direction == NAVDIR_NEXT || Direction == NAVDIR_PREVIOUS)
        Child = V_I4(&Start) + (Direction == NAVDIR_NEXT ? 1 : -1);
    else
        return DISP_E_MEMBERNOTFOUND;
    if (Child < 1 || Child > Count)
        return S_FALSE;
    ArrangeAccessibleVariant(End, Child);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_accHitTest(IAccessible *This, LONG Left, LONG Top, VARIANT *Child)
{
    HWND Window = ArrangeAccessibleFrom(This)->Window;
    POINT Point = { Left, Top };
    ARRANGE_LAYOUT Layout;
    HRESULT Result;
    RECT Client;
    LONG Index;

    if (Child == NULL)
        return E_INVALIDARG;
    V_VT(Child) = VT_EMPTY;
    Result = ArrangeAccessibleLayout(This, &Layout);
    if (FAILED(Result))
        return Result;
    if (!ScreenToClient(Window, &Point) || !GetClientRect(Window, &Client) || !PtInRect(&Client, Point))
        return S_FALSE;
    Index = (LONG)SendMessageW(Window, ACM_HITTILE, 0, (LPARAM)&Point);
    ArrangeAccessibleVariant(Child, ArrangeAccessibleChild(&Layout, Index));
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_accDoDefaultAction(IAccessible *This, VARIANT Child)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(Child);
    return DISP_E_MEMBERNOTFOUND;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_put_accName(IAccessible *This, VARIANT Child, BSTR Name)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(Name);
    return DISP_E_MEMBERNOTFOUND;
}

static HRESULT STDMETHODCALLTYPE
ArrangeAccessible_put_accValue(IAccessible *This, VARIANT Child, BSTR Value)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(Value);
    return DISP_E_MEMBERNOTFOUND;
}

static const IAccessibleVtbl ArrangeAccessibleVtbl =
{
    ArrangeAccessible_QueryInterface,
    ArrangeAccessible_AddRef,
    ArrangeAccessible_Release,
    ArrangeAccessible_GetTypeInfoCount,
    ArrangeAccessible_GetTypeInfo,
    ArrangeAccessible_GetIDsOfNames,
    ArrangeAccessible_Invoke,
    ArrangeAccessible_get_accParent,
    ArrangeAccessible_get_accChildCount,
    ArrangeAccessible_get_accChild,
    ArrangeAccessible_get_accName,
    ArrangeAccessible_get_accValue,
    ArrangeAccessible_get_accDescription,
    ArrangeAccessible_get_accRole,
    ArrangeAccessible_get_accState,
    ArrangeAccessible_get_accHelp,
    ArrangeAccessible_get_accHelpTopic,
    ArrangeAccessible_get_accKeyboardShortcut,
    ArrangeAccessible_get_accFocus,
    ArrangeAccessible_get_accSelection,
    ArrangeAccessible_get_accDefaultAction,
    ArrangeAccessible_accSelect,
    ArrangeAccessible_accLocation,
    ArrangeAccessible_accNavigate,
    ArrangeAccessible_accHitTest,
    ArrangeAccessible_accDoDefaultAction,
    ArrangeAccessible_put_accName,
    ArrangeAccessible_put_accValue
};

LRESULT
ArrangeAccessibleObject(HWND Window, WPARAM wParam)
{
    ARRANGE_ACCESSIBLE *Accessible;
    LRESULT Result;

    Accessible = (ARRANGE_ACCESSIBLE *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Accessible));
    if (Accessible == NULL)
        return 0;
    Accessible->IAccessible_iface.lpVtbl = (IAccessibleVtbl *)&ArrangeAccessibleVtbl;
    Accessible->References = 1;
    Accessible->Window = Window;
    if (FAILED(CreateStdAccessibleObject(Window, OBJID_CLIENT, &IID_IAccessible, (void **)&Accessible->Standard)))
    {
        HeapFree(GetProcessHeap(), 0, Accessible);
        return 0;
    }
    Result = LresultFromObject(&IID_IAccessible, wParam, (IUnknown *)&Accessible->IAccessible_iface);
    IAccessible_Release(&Accessible->IAccessible_iface);
    return Result;
}
