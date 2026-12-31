/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check SHGetNameFromIDList when the file-system name allocation fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include "dll/win32/windows.storage/wine/pidl.c"
#include <hostkernel32.h>
#include <hostwine.h>

static BOOL FailBind, FailAlloc, NoPath;
static LONG Allocations, Lookups, Blocks, Binds, Folders;

#include <pshpack1.h>
/* A folder of the desktop and an item in it */
static const struct { USHORT FolderSize; BYTE FolderId; USHORT ItemSize; BYTE ItemId; USHORT End; } Item = { 3, 'F', 3, 'I', 0 };
#include <poppack.h>

static HRESULT STDMETHODCALLTYPE BindFolder(IShellFolder *Folder, PCUIDLIST_RELATIVE List, IBindCtx *Context, REFIID Interface, void **Object)
{
    HOST_CHECK(ILGetSize(List) == 5 && List->mkid.abID[0] == 'F');
    ++Binds;
    if (FailBind)
        return E_FAIL;
    ++Folders;
    *Object = Folder;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE GetAttributes(IShellFolder *Folder, UINT Count, PCUITEMID_CHILD_ARRAY Items, SFGAOF *Attributes)
{
    HOST_CHECK(Count == 1 && Items[0] == (PCUITEMID_CHILD)&Item.ItemSize);
    ++Lookups;
    *Attributes = NoPath ? 0 : SFGAO_FILESYSTEM;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE GetName(IShellFolder *Folder, PCUITEMID_CHILD Child, SHGDNF Flags, STRRET *Name)
{
    HOST_CHECK(Child == (PCUITEMID_CHILD)&Item.ItemSize);
    Name->uType = STRRET_CSTR;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE ReleaseFolder(IShellFolder *Folder) { return --Folders; }

static IShellFolderVtbl Table =
{
    .Release = ReleaseFolder, .BindToObject = BindFolder, .GetAttributesOf = GetAttributes, .GetDisplayNameOf = GetName
};
static IShellFolder Desktop = { &Table };

HRESULT WINAPI SHGetDesktopFolder(IShellFolder **Folder)
{
    ++Folders;
    *Folder = &Desktop;
    return S_OK;
}

HRESULT WINAPI StrRetToBufW(LPSTRRET Name, LPCITEMIDLIST Child, LPWSTR Path, UINT Capacity)
{
    HOST_CHECK(Name->uType == STRRET_CSTR && Capacity == MAX_PATH);
    lstrcpyW(Path, L"X");
    return S_OK;
}

LPVOID WINAPI SHAlloc(SIZE_T Size) { ++Blocks; return malloc(Size); }
void WINAPI SHFree(LPVOID Memory)
{
    if (Memory)
        --Blocks;
    free(Memory);
}
void pdump(LPCITEMIDLIST List) { }

LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size)
{
    ++Allocations;
    HOST_CHECK(Size >= MAX_PATH * sizeof(WCHAR));
    if (FailAlloc)
        return NULL;
    ++Blocks;
    return malloc(Size);
}

void WINAPI CoTaskMemFree(LPVOID Memory)
{
    if (Memory)
        --Blocks;
    free(Memory);
}

HRESULT WINAPI UrlCreateFromPathW(LPCWSTR Path, LPWSTR Url, LPDWORD Length, DWORD Reserved)
{
    lstrcpyW(Url, Path);
    return S_FALSE;
}

static void CheckName(SIGDN Kind, HRESULT Expected)
{
    BOOL PathFirst = Kind == SIGDN_URL;
    PWSTR Name = (PWSTR)&Item;

    Allocations = Lookups = Binds = 0;
    HOST_CHECK(SHGetNameFromIDList((PCIDLIST_ABSOLUTE)&Item, Kind, &Name) == Expected);
    HOST_CHECK(Folders == 0);
    HOST_CHECK(Binds == 1 + Lookups);
    HOST_CHECK(Allocations == (!FailBind && !(PathFirst && NoPath)));
    HOST_CHECK(Lookups == (!FailBind && !(!PathFirst && FailAlloc)));
    if (SUCCEEDED(Expected))
    {
        HOST_CHECK(Blocks == 1 && Name && !lstrcmpW(Name, L"X"));
        CoTaskMemFree(Name);
    }
    else
    {
        HOST_CHECK(Name == NULL);
    }
    HOST_CHECK(Blocks == 0);
}

int main(void)
{
    CheckName(SIGDN_FILESYSPATH, S_OK);
    CheckName(SIGDN_URL, S_OK);
    FailAlloc = TRUE;
    CheckName(SIGDN_FILESYSPATH, E_OUTOFMEMORY);
    CheckName(SIGDN_URL, E_OUTOFMEMORY);
    FailAlloc = FALSE;
    NoPath = TRUE;
    CheckName(SIGDN_FILESYSPATH, E_INVALIDARG);
    CheckName(SIGDN_URL, E_NOTIMPL);
    NoPath = FALSE;
    FailBind = TRUE;
    CheckName(SIGDN_FILESYSPATH, E_FAIL);
    CheckName(SIGDN_URL, E_FAIL);
    return HOST_CHECK_DONE();
}
