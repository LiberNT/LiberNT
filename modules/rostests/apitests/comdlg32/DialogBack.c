/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that Back in a file dialog goes on past a folder of a server
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <shlobj.h>
#include "../include/uncshare.h"

#define LNT_BACK 201

typedef enum { StepOpened, StepTyped, StepBack } STEP;

static WCHAR Local[MAX_PATH], Share[MAX_PATH], Other[MAX_PATH];
static HWND Dialog;
static ULONG Next;

static const struct { STEP Step; PCWSTR Folder; } Steps[] =
{
    { StepOpened, Local }, { StepTyped, Share }, { StepTyped, Other }, { StepBack, Share }, { StepBack, Local },
};

/* the toolbar with the button for Back, of LiberNT or of Windows */
static BOOL CALLBACK FindBack(HWND Window, LPARAM Parameter)
{
    WCHAR Class[32], Above[32];

    if (!GetClassNameW(Window, Class, ARRAYSIZE(Class)) || wcscmp(Class, TOOLBARCLASSNAMEW) ||
        !GetClassNameW(GetParent(Window), Above, ARRAYSIZE(Above)))
        return TRUE;
    if (SendMessageW(Window, TB_COMMANDTOINDEX, LNT_BACK, 0) != 0 && wcscmp(Above, L"TravelBand"))
        return TRUE;
    *(HWND *)Parameter = Window;
    return FALSE;
}

static VOID GoBack(VOID)
{
    HWND Toolbar = NULL;
    RECT Button = { 0 };
    LPARAM Point;

    EnumChildWindows(Dialog, FindBack, (LPARAM)&Toolbar);
    ok(Toolbar != NULL && SendMessageW(Toolbar, TB_GETITEMRECT, 0, (LPARAM)&Button), "no button for Back\n");
    Point = MAKELPARAM((Button.left + Button.right) / 2, (Button.top + Button.bottom) / 2);
    PostMessageW(Toolbar, WM_LBUTTONDOWN, MK_LBUTTON, Point);
    PostMessageW(Toolbar, WM_LBUTTONUP, 0, Point);
}

static HRESULT STDMETHODCALLTYPE Events_QueryInterface(IFileDialogEvents *This, REFIID Iid, void **Object)
{
    *Object = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IFileDialogEvents))
        return E_NOINTERFACE;
    *Object = This;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE Events_AddRef(IFileDialogEvents *This) { return 2; }
static ULONG STDMETHODCALLTYPE Events_Release(IFileDialogEvents *This) { return 1; }
static HRESULT STDMETHODCALLTYPE Events_OnFileOk(IFileDialogEvents *This, IFileDialog *File) { return S_OK; }
static HRESULT STDMETHODCALLTYPE Events_OnFolderChanging(IFileDialogEvents *This, IFileDialog *File, IShellItem *Folder) { return S_OK; }

static HRESULT STDMETHODCALLTYPE Events_OnFolderChange(IFileDialogEvents *This, IFileDialog *File)
{
    IOleWindow *Window;
    IShellItem *Folder;
    PWSTR Name = NULL;

    if (Next >= ARRAYSIZE(Steps))
        return S_OK;
    if (SUCCEEDED(IFileDialog_QueryInterface(File, &IID_IOleWindow, (void **)&Window)))
    {
        IOleWindow_GetWindow(Window, &Dialog);
        IOleWindow_Release(Window);
    }
    if (SUCCEEDED(IFileDialog_GetFolder(File, &Folder)))
    {
        IShellItem_GetDisplayName(Folder, SIGDN_FILESYSPATH, &Name);
        IShellItem_Release(Folder);
    }
    trace("step %lu shows \"%ls\"\n", Next, Name ? Name : L"");
    ok(Name && !lstrcmpiW(Name, Steps[Next].Folder), "step %lu shows \"%ls\" instead of \"%ls\"\n", Next, Name ? Name : L"", Steps[Next].Folder);
    CoTaskMemFree(Name);
    if (++Next == ARRAYSIZE(Steps))
        PostMessageW(Dialog, WM_COMMAND, IDCANCEL, 0);
    else if (Steps[Next].Step == StepTyped)
    {
        ok(SUCCEEDED(IFileDialog_SetFileName(File, Steps[Next].Folder)), "step %lu: no name\n", Next);
        PostMessageW(Dialog, WM_COMMAND, IDOK, 0);
    }
    else
        GoBack();
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Events_OnSelectionChange(IFileDialogEvents *This, IFileDialog *File) { return S_OK; }
static HRESULT STDMETHODCALLTYPE Events_OnShareViolation(IFileDialogEvents *This, IFileDialog *File, IShellItem *Item, FDE_SHAREVIOLATION_RESPONSE *Response) { return S_OK; }
static HRESULT STDMETHODCALLTYPE Events_OnTypeChange(IFileDialogEvents *This, IFileDialog *File) { return S_OK; }
static HRESULT STDMETHODCALLTYPE Events_OnOverwrite(IFileDialogEvents *This, IFileDialog *File, IShellItem *Item, FDE_OVERWRITE_RESPONSE *Response) { return S_OK; }

static IFileDialogEventsVtbl EventsTable =
{
    Events_QueryInterface, Events_AddRef, Events_Release, Events_OnFileOk, Events_OnFolderChanging, Events_OnFolderChange,
    Events_OnSelectionChange, Events_OnShareViolation, Events_OnTypeChange, Events_OnOverwrite,
};

START_TEST(DialogBack)
{
    IFileDialogEvents Events = { &EventsTable };
    WCHAR Root[MAX_PATH];
    IFileDialog *File;
    IShellItem *Item;
    DWORD Cookie;
    HRESULT Result;

    if (!UncHaveShare(Root, ARRAYSIZE(Root)))
        return;
    StringCchPrintfW(Share, ARRAYSIZE(Share), L"%s\\sub", Root);
    if (GetFileAttributesW(Share) == INVALID_FILE_ATTRIBUTES)
    {
        skip("The share does not open: error %lu\n", GetLastError());
        return;
    }
    GetWindowsDirectoryW(Local, ARRAYSIZE(Local));
    GetSystemDirectoryW(Other, ARRAYSIZE(Other));
    CoInitialize(NULL);
    Result = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileDialog, (void **)&File);
    ok(Result == S_OK, "no dialog: 0x%lx\n", Result);
    if (Result == S_OK)
    {
        Result = SHCreateItemFromParsingName(Local, NULL, &IID_IShellItem, (void **)&Item);
        ok(Result == S_OK, "no folder: 0x%lx\n", Result);
        IFileDialog_SetFolder(File, Item);
        IShellItem_Release(Item);
        ok(IFileDialog_Advise(File, &Events, &Cookie) == S_OK, "no events\n");
        Result = IFileDialog_Show(File, NULL);
        ok(Result == HRESULT_FROM_WIN32(ERROR_CANCELLED), "the dialog ended with 0x%lx\n", Result);
        ok(Next == ARRAYSIZE(Steps), "%lu steps\n", Next);
        IFileDialog_Unadvise(File, Cookie);
        IFileDialog_Release(File);
    }
    CoUninitialize();
}
