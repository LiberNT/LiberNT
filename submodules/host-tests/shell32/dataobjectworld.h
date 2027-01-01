/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The data objects of the shell with items, folders and files that only exist here
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define _PRECOMP_H__
#include <map>
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <ctype.h>
#include <wctype.h>
#define _tcslen wcslen
#define _tcscmp wcscmp
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#define ASSERT(Condition) HOST_CHECK(Condition)
#include <hostcheck.h>
#define _memicmp(First, Second, Size) memcmp(First, Second, Size)

static wchar_t *HostCopyWide(wchar_t *Target, const wchar_t *Source, size_t Count)
{
    return (wchar_t *)memcpy(Target, Source, Count * sizeof(wchar_t));
}

static int HostCountWide(const wchar_t *Format, va_list Arguments)
{
    static wchar_t Text[0x1000];
    va_list Copy;
    int Count;

    /* The caller formats with the same arguments afterwards */
    va_copy(Copy, Arguments);
    Count = _vsnwprintf(Text, _countof(Text), Format, Copy);
    va_end(Copy);
    return Count;
}

#define wmemcpy HostCopyWide
#define _vscwprintf HostCountWide
#define _vscprintf(Format, Arguments) vsnprintf(NULL, 0, Format, Arguments)
#define _vswprintf(Buffer, Format, Arguments) _vsnwprintf(Buffer, 0x1000, Format, Arguments)

inline int HostIntrinsic_InterlockedIncrement(long volatile *Value) { return __atomic_add_fetch(Value, 1, __ATOMIC_SEQ_CST); }
inline int HostIntrinsic_InterlockedDecrement(long volatile *Value) { return __atomic_sub_fetch(Value, 1, __ATOMIC_SEQ_CST); }

#define COBJMACROS
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <shlguid.h>
#include <shellapi.h>
#include <commctrl.h>
#include <strsafe.h>
#include <atlbase.h>
#include <atlcom.h>
#include <atlstr.h>
#include <atlsimpcoll.h>
#include <shlobj_undoc.h>
#include <shlguid_undoc.h>
#include <shlwapi_undoc.h>
#include <undocshell.h>
#include <shellutils.h>
#include <wine/debug.h>
#include "dll/win32/shell32/wine/pidl.h"
#include "dll/win32/shell32/debughlp.h"
#include "dll/win32/shell32/wine/shell32_main.h"

EXTERN_C HRESULT WINAPI SHBindToObject(IShellFolder *Parent, LPCITEMIDLIST Item, IBindCtx *Context, REFIID Id, void **Object);

#define DVASPECT_SHORTNAME 2
#include "dll/win32/shell32/CIDLDataObj.cpp"

static int HostObjects, HostMemory;
static BOOL HostNoMemory;

/* An item list has one item for each part of a path, and the desktop has none */
static LPITEMIDLIST HostList(PCWSTR Path)
{
    const size_t Size = 4 * sizeof(WCHAR) * (wcslen(Path) + 2);
    BYTE *List = (BYTE *)memset(CoTaskMemAlloc(Size), 0, Size), *Next = List;

    while (*Path)
    {
        PCWSTR End = wcschr(Path + 1, L'\\') ? wcschr(Path + 1, L'\\') : Path + wcslen(Path);

        ((SHITEMID *)Next)->cb = (USHORT)(sizeof(USHORT) + (End - Path + 1) * sizeof(WCHAR));
        memcpy(Next + sizeof(USHORT), Path, (End - Path) * sizeof(WCHAR));
        Next += ((SHITEMID *)Next)->cb;
        Path = *End ? End + 1 : End;
    }
    return (LPITEMIDLIST)List;
}

static CStringW HostPath(LPCITEMIDLIST List)
{
    CStringW Path;

    for (; List && List->mkid.cb; List = (LPCITEMIDLIST)((const BYTE *)List + List->mkid.cb))
    {
        if (!Path.IsEmpty())
            Path += L"\\";
        Path += (PCWSTR)((const BYTE *)List + sizeof(USHORT));
    }
    return Path;
}

template <class INTERFACE, const IID *InterfaceId>
class HOST_OBJECT : public INTERFACE
{
public:
    LONG References = 1;

    HOST_OBJECT() { HostObjects++; }
    virtual ~HOST_OBJECT() { HostObjects--; }
    STDMETHODIMP_(ULONG) AddRef() override { return ++References; }
    STDMETHODIMP_(ULONG) Release() override
    {
        const LONG Left = --References;

        if (!Left)
            delete this;
        return Left;
    }
    STDMETHODIMP QueryInterface(REFIID Id, void **Object) override
    {
        *Object = IsEqualIID(Id, *InterfaceId) || IsEqualIID(Id, IID_IUnknown) ? this : NULL;
        if (!*Object)
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
};

/* The names of the formats have the numbers from here on */
#define FIRST_NAME 0xC000
static CStringW HostNames[40];

static CLIPFORMAT HostFormat(PCWSTR Name)
{
    UINT Number = 0;

    while (!HostNames[Number].IsEmpty() && HostNames[Number].CompareNoCase(Name))
        Number++;
    HostNames[Number] = Name;
    return (CLIPFORMAT)(FIRST_NAME + Number);
}

static CStringW HostFormatName(CLIPFORMAT Format)
{
    CStringW Text;

    if (Format == CF_HDROP)
        Text = L"HDROP";
    else if (Format >= FIRST_NAME)
        Text = HostNames[Format - FIRST_NAME];
    else
        Text.Format(L"%u", Format);
    return Text;
}

/* The handle of a block that can move is not the address of its data */
struct HOST_BLOCK
{
    BYTE *Data;
    SIZE_T Size;
    LONG Locks;
};
static std::map<HGLOBAL, HOST_BLOCK> HostBlocks;

static BOOL HostIsFixed(HGLOBAL Block)
{
    return HostBlocks.count(Block) && HostBlocks[Block].Data == Block;
}

/* What an item is follows from its name */
static HRESULT HostGetAttributes(const CStringW &Path, SFGAOF *Attributes)
{
    SFGAOF Known = SFGAO_FILESYSTEM | SFGAO_FOLDER;

    if (Path.Find(L"broken") >= 0)
        return E_ACCESSDENIED;
    if (Path.Find(L"::") >= 0)
        Known = SFGAO_FOLDER;
    else if (Path.Find(L'.') >= 0)
        Known = SFGAO_FILESYSTEM | SFGAO_STREAM;
    *Attributes &= Known;
    return S_OK;
}

/* A file holds its own name, and those with "lost" in it do not exist */
static BOOL HostIsLost(PCWSTR Path)
{
    return wcsstr(Path, L"lost") != NULL;
}

class HOST_FOLDER : public HOST_OBJECT<IShellFolder, &IID_IShellFolder>
{
public:
    CStringW Path;

    HOST_FOLDER(const CStringW &Name) : Path(Name) {}
    STDMETHODIMP ParseDisplayName(HWND, IBindCtx *, LPOLESTR, ULONG *, PIDLIST_RELATIVE *, ULONG *) override { return E_NOTIMPL; }
    STDMETHODIMP EnumObjects(HWND, SHCONTF, IEnumIDList **) override { return E_NOTIMPL; }
    STDMETHODIMP BindToObject(PCUIDLIST_RELATIVE, IBindCtx *, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP BindToStorage(PCUIDLIST_RELATIVE, IBindCtx *, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP CompareIDs(LPARAM, PCUIDLIST_RELATIVE, PCUIDLIST_RELATIVE) override { return E_NOTIMPL; }
    STDMETHODIMP CreateViewObject(HWND, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP GetAttributesOf(UINT Count, PCUITEMID_CHILD_ARRAY Items, SFGAOF *Attributes) override
    {
        HOST_CHECK(Count == 1);
        return HostGetAttributes(HostPath(Items[0]), Attributes);
    }
    STDMETHODIMP GetUIObjectOf(HWND, UINT, PCUITEMID_CHILD_ARRAY, REFIID, UINT *, void **) override { return E_NOTIMPL; }
    STDMETHODIMP GetDisplayNameOf(PCUITEMID_CHILD, SHGDNF, STRRET *) override { return E_NOTIMPL; }
    STDMETHODIMP SetNameOf(HWND, PCUITEMID_CHILD, LPCWSTR, SHGDNF, PITEMID_CHILD *) override { return E_NOTIMPL; }
};

class HOST_STREAM : public HOST_OBJECT<IStream, &IID_IStream>
{
public:
    CStringA Data;
    ULONG Position = 0;
    HRESULT StatResult = S_OK;

    STDMETHODIMP Read(void *Buffer, ULONG Count, ULONG *Done) override
    {
        const ULONG Found = min(Count, (ULONG)Data.GetLength() - Position);

        memcpy(Buffer, (PCSTR)Data + Position, Found);
        Position += Found;
        if (Done)
            *Done = Found;
        return S_OK;
    }
    STDMETHODIMP Write(const void *Buffer, ULONG Count, ULONG *) override
    {
        Data = Data.Left(Position) + CStringA((PCSTR)Buffer, Count);
        Position += Count;
        return S_OK;
    }
    STDMETHODIMP Seek(LARGE_INTEGER Move, DWORD Origin, ULARGE_INTEGER *) override
    {
        HOST_CHECK(Origin == STREAM_SEEK_SET);
        Position = Move.LowPart;
        return S_OK;
    }
    STDMETHODIMP CopyTo(IStream *Target, ULARGE_INTEGER Count, ULARGE_INTEGER *, ULARGE_INTEGER *) override
    {
        const ULONG Found = min(Count.LowPart, (ULONG)Data.GetLength() - Position);
        const HRESULT hr = Target->Write((PCSTR)Data + Position, Found, NULL);

        Position += Found;
        return hr;
    }
    STDMETHODIMP Stat(STATSTG *Info, DWORD) override
    {
        Info->cbSize.QuadPart = Data.GetLength();
        return StatResult;
    }
    STDMETHODIMP SetSize(ULARGE_INTEGER) override { return E_NOTIMPL; }
    STDMETHODIMP Commit(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Revert() override { return E_NOTIMPL; }
    STDMETHODIMP LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Clone(IStream **) override { return E_NOTIMPL; }
};

static IUnknown *HostThread;

extern "C"
{
HINSTANCE shell32_hInstance;

WINBASEAPI VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION) {}
WINBASEAPI VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION) {}
WINBASEAPI BOOL WINAPI GetModuleHandleExW(DWORD, LPCWSTR, HMODULE *Module) { *Module = NULL; return TRUE; }
WINBASEAPI DWORD WINAPI GetCurrentThreadId(VOID) { return 1; }
WINUSERAPI BOOL WINAPI PostThreadMessageW(DWORD, UINT, WPARAM, LPARAM) { return TRUE; }
WINBASEAPI VOID WINAPI RaiseException(DWORD, DWORD, DWORD, const ULONG_PTR *) { abort(); }
ULONG WINAPI CoAddRefServerProcess(void) { return 1; }
ULONG WINAPI CoReleaseServerProcess(void) { return 0; }
int __cdecl ros_dbg_log(enum __wine_debug_class, struct __wine_debug_channel *, const char *, const char *, const int, const char *, ...) { return 1; }

WINBASEAPI HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }
WINBASEAPI LPVOID WINAPI HeapAlloc(HANDLE, DWORD Flags, SIZE_T Size) { return Flags & HEAP_ZERO_MEMORY ? calloc(1, Size) : malloc(Size); }
WINBASEAPI LPVOID WINAPI HeapReAlloc(HANDLE, DWORD, LPVOID Memory, SIZE_T Size) { return realloc(Memory, Size); }
WINBASEAPI BOOL WINAPI HeapFree(HANDLE, DWORD, LPVOID Memory) { free(Memory); return TRUE; }
WINBASEAPI int WINAPI WideCharToMultiByte(UINT, DWORD, LPCWCH Wide, int Count, LPSTR Narrow, int Size, LPCCH, LPBOOL)
{
    if (Count < 0)
        Count = (int)wcslen(Wide) + 1;
    for (int i = 0; i < Count && Size; i++)
        Narrow[i] = (CHAR)Wide[i];
    return Count;
}

WINBASEAPI int WINAPI MultiByteToWideChar(UINT, DWORD, LPCCH Narrow, int Count, LPWSTR Wide, int Size)
{
    if (Count < 0)
        Count = (int)strlen(Narrow) + 1;
    for (int i = 0; i < Count && Size; i++)
        Wide[i] = (BYTE)Narrow[i];
    return Count;
}
WINBASEAPI SIZE_T WINAPI HeapSize(HANDLE, DWORD, LPCVOID) { abort(); }
HRSRC WINAPI FindResourceW(HMODULE, LPCWSTR, LPCWSTR) { return NULL; }
HGLOBAL WINAPI LoadResource(HMODULE, HRSRC) { return NULL; }
DWORD WINAPI SizeofResource(HMODULE, HRSRC) { return 0; }
LPVOID WINAPI LockResource(HGLOBAL) { return NULL; }

LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size)
{
    if (HostNoMemory)
        return NULL;
    HostMemory++;
    return malloc(Size);
}
void WINAPI CoTaskMemFree(LPVOID Memory) { HostMemory -= Memory != NULL; free(Memory); }
LPVOID WINAPI SHAlloc(SIZE_T Size) { return CoTaskMemAlloc(Size); }
void WINAPI SHFree(LPVOID Memory) { CoTaskMemFree(Memory); }

HGLOBAL WINAPI GlobalAlloc(UINT Flags, SIZE_T Size)
{
    HGLOBAL Block;
    BYTE *Data;

    if (HostNoMemory)
        return NULL;
    Data = (BYTE *)malloc(Size);
    memset(Data, Flags & GMEM_ZEROINIT ? 0 : 0xCC, Size);
    Block = Flags & GMEM_MOVEABLE ? malloc(1) : Data;
    HostBlocks[Block] = { Data, Size, 0 };
    return Block;
}
SIZE_T WINAPI GlobalSize(HGLOBAL Block) { return HostBlocks.count(Block) ? HostBlocks[Block].Size : 0; }
LPVOID WINAPI GlobalLock(HGLOBAL Block)
{
    if (!HostBlocks.count(Block))
        return NULL;
    HostBlocks[Block].Locks++;
    return HostBlocks[Block].Data;
}
BOOL WINAPI GlobalUnlock(HGLOBAL Block)
{
    HOST_CHECK(HostBlocks.count(Block) && HostBlocks[Block].Locks-- > 0);
    return TRUE;
}
HGLOBAL WINAPI GlobalFree(HGLOBAL Block)
{
    HOST_CHECK(HostBlocks.count(Block) && (HostIsFixed(Block) || !HostBlocks[Block].Locks));
    if (!HostIsFixed(Block))
        free(HostBlocks[Block].Data);
    HostBlocks.erase(Block);
    free(Block);
    return NULL;
}
void WINAPI ReleaseStgMedium(LPSTGMEDIUM Medium)
{
    if (Medium->tymed == TYMED_HGLOBAL && !Medium->pUnkForRelease && Medium->hGlobal)
        GlobalFree(Medium->hGlobal);
    if (Medium->tymed == TYMED_ISTREAM && Medium->pstm)
        Medium->pstm->Release();
    if (Medium->pUnkForRelease)
        Medium->pUnkForRelease->Release();
    Medium->tymed = TYMED_NULL;
    Medium->pUnkForRelease = NULL;
}
UINT WINAPI RegisterClipboardFormatW(LPCWSTR Name) { return HostFormat(Name); }
UINT WINAPI RegisterClipboardFormatA(LPCSTR Name) { return HostFormat(CStringW(Name)); }
HRESULT WINAPI CreateStreamOnHGlobal(HGLOBAL, BOOL, IStream **Stream) { *Stream = new HOST_STREAM(); return S_OK; }

/* Item lists and their files */
UINT WINAPI ILGetSize(LPCITEMIDLIST List)
{
    LPCITEMIDLIST End = List;

    while (End->mkid.cb)
        End = (LPCITEMIDLIST)((const BYTE *)End + End->mkid.cb);
    return (UINT)((const BYTE *)End - (const BYTE *)List) + sizeof(USHORT);
}
LPITEMIDLIST WINAPI ILClone(LPCITEMIDLIST List)
{
    return List ? (LPITEMIDLIST)memcpy(CoTaskMemAlloc(ILGetSize(List)), List, ILGetSize(List)) : NULL;
}
void WINAPI ILFree(LPITEMIDLIST List) { CoTaskMemFree(List); }
LPITEMIDLIST WINAPI ILFindLastID(LPCITEMIDLIST List)
{
    LPCITEMIDLIST Last = List;

    for (; List->mkid.cb; List = (LPCITEMIDLIST)((const BYTE *)List + List->mkid.cb))
        Last = List;
    return (LPITEMIDLIST)Last;
}
LPITEMIDLIST WINAPI ILCombine(LPCITEMIDLIST First, LPCITEMIDLIST Second)
{
    const UINT Start = First ? ILGetSize(First) - sizeof(USHORT) : 0;
    BYTE *List = (BYTE *)CoTaskMemAlloc(Start + ILGetSize(Second));

    if (List)
    {
        memcpy(List, First, Start);
        memcpy(List + Start, Second, ILGetSize(Second));
    }
    return (LPITEMIDLIST)List;
}
HRESULT WINAPI SHBindToObject(IShellFolder *Parent, LPCITEMIDLIST Item, IBindCtx *, REFIID Id, void **Object)
{
    const CStringW Path = HostPath(Item);

    HOST_CHECK(!Parent && IsEqualIID(Id, IID_IShellFolder));
    *Object = NULL;
    if (Path.Find(L"junk") >= 0)
        return E_INVALIDARG;
    if (Path.Find(L'.') >= 0)
        return E_FAIL;
    *Object = static_cast<IShellFolder *>(new HOST_FOLDER(Path));
    return S_OK;
}
HRESULT WINAPI SHBindToParent(LPCITEMIDLIST Item, REFIID, void **Object, LPCITEMIDLIST *Child)
{
    HOST_CHECK(Item->mkid.cb != 0);
    *Object = static_cast<IShellFolder *>(new HOST_FOLDER(L"parent"));
    *Child = ILFindLastID(Item);
    return S_OK;
}
BOOL WINAPI SHGetPathFromIDListW(LPCITEMIDLIST List, LPWSTR Text)
{
    const CStringW Path = HostPath(List);

    *Text = UNICODE_NULL;
    if (Path.IsEmpty())
        _snwprintf(Text, MAX_PATH, L"C:\\desktop");
    else if (Path.Find(L"::") < 0)
        _snwprintf(Text, MAX_PATH, L"%s", (PCWSTR)Path);
    return *Text != UNICODE_NULL;
}
BOOL WINAPI SHGetPathFromIDListA(LPCITEMIDLIST List, LPSTR Text)
{
    WCHAR Wide[MAX_PATH];

    SHGetPathFromIDListW(List, Wide);
    WideCharToMultiByte(CP_ACP, 0, Wide, -1, Text, MAX_PATH, NULL, NULL);
    return *Text != ANSI_NULL;
}
UINT WINAPI DragQueryFileW(HDROP Block, UINT Number, LPWSTR Text, UINT Size)
{
    const DROPFILES *Drop = (const DROPFILES *)HostBlocks[Block].Data;
    PCWSTR Name = (PCWSTR)((const BYTE *)Drop + Drop->pFiles);
    UINT Count = 0;

    for (; *Name; Name += wcslen(Name) + 1, Count++)
    {
        if (Count == Number)
        {
            _snwprintf(Text, Size, L"%s", Name);
            return (UINT)wcslen(Name);
        }
    }
    return Number == MAXDWORD ? Count : 0;
}
/* The short name of a file is its name with a tilde, a lost file has none */
WINBASEAPI DWORD WINAPI GetShortPathNameW(LPCWSTR Path, LPWSTR Short, DWORD Size)
{
    const CStringW Text = CStringW(Path) + L"~";

    if (HostIsLost(Path))
        return 0;
    _snwprintf(Short, Size, L"%s", (PCWSTR)Text);
    return Text.GetLength();
}
WINBASEAPI BOOL WINAPI GetFileAttributesExW(LPCWSTR Path, GET_FILEEX_INFO_LEVELS, LPVOID Info)
{
    if (HostIsLost(Path))
        return FALSE;
    *(WIN32_FILE_ATTRIBUTE_DATA *)Info = { FILE_ATTRIBUTE_ARCHIVE, { 1, 2 }, { 3, 4 }, { 5, 6 }, 7, (DWORD)wcslen(Path) };
    return TRUE;
}
BOOL WINAPI PathIsDirectoryW(LPCWSTR Path) { return !wcschr(Path, L'.'); }
LPWSTR WINAPI PathFindFileNameW(LPCWSTR Path) { return (LPWSTR)(wcsrchr(Path, L'\\') ? wcsrchr(Path, L'\\') + 1 : Path); }
HRESULT WINAPI SHCreateStreamOnFileEx(LPCWSTR Path, DWORD Mode, DWORD, BOOL Create, IStream *, IStream **Stream)
{
    HOST_STREAM *File;

    HOST_CHECK(Mode == (STGM_READ | STGM_SHARE_DENY_NONE) && !Create);
    *Stream = NULL;
    if (HostIsLost(Path))
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    File = new HOST_STREAM();
    File->Data = CStringA(Path);
    *Stream = File;
    return S_OK;
}
HRESULT WINAPI SHGetThreadRef(IUnknown **Reference)
{
    *Reference = HostThread;
    if (!HostThread)
        return E_NOINTERFACE;
    HostThread->AddRef();
    return S_OK;
}
}

class HOST_MODULE : public CAtlExeModuleT<HOST_MODULE> {} HostModule;
