/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The copy and move menu of the shell with menus, folders and a dialog that only exist here
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define _PRECOMP_H__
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
#include "dll/win32/shell32/shresdef.h"

EXTERN_C HRESULT WINAPI SHBindToObject(IShellFolder *Parent, LPCITEMIDLIST Item, IBindCtx *Context, REFIID Id, void **Object);
EXTERN_C HRESULT WINAPI CFSDropTarget_CreateInstance(LPWSTR Path, REFIID Id, LPVOID *Object);
HRESULT SHGetNameAndFlagsW(LPCITEMIDLIST Item, DWORD Form, LPWSTR Text, UINT Count, DWORD *Attributes);
HRESULT DataObject_GetHIDACount(IDataObject *Object);
PIDLIST_ABSOLUTE SHELL_CIDA_ILCloneFull(const CIDA *Items, UINT Index);
PIDLIST_ABSOLUTE SHELL_DataObject_ILCloneFullItem(IDataObject *Object, UINT Index);

#include "dll/win32/shell32/CCopyMoveToMenu.h"
#include "dll/win32/shell32/CCopyMoveToMenu.cpp"

#define DIALOG ((HWND)0x100)
#define OWNER ((HWND)0x200)
#define MENU ((HMENU)0x300)
#define DRIVES L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"
#define DOCUMENTS L"C:\\documents"

/* The calls that matter, in their order */
static CStringW HostLog;
static int HostObjects, HostMemory;

static void HostNote(PCWSTR Format, ...)
{
    WCHAR Text[300];
    va_list Arguments;

    va_start(Arguments, Format);
    _vsnwprintf(Text, _countof(Text), Format, Arguments);
    va_end(Arguments);
    if (!HostLog.IsEmpty())
        HostLog += L" ";
    HostLog += Text;
}

static void HostCheckText(const CStringW &Found, PCWSTR Expected, const char *What, UINT Number)
{
    HOST_CHECK_MSG(Found == Expected, "%s %u: <%s> instead of <%s>", What, Number, (PCSTR)CStringA(Found), (PCSTR)CStringA(Expected));
}

static void HostCheckLog(PCWSTR Expected, const char *What, UINT Number)
{
    HostCheckText(HostLog, Expected, What, Number);
    HostLog.Empty();
}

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

/* The items that are copied: names in one folder */
class HOST_ITEMS : public HOST_OBJECT<IDataObject, &IID_IDataObject>
{
public:
    CStringW Folder;
    UINT Count;

    HOST_ITEMS(PCWSTR Parent, UINT Items) : Folder(Parent), Count(Items) {}
    STDMETHODIMP GetData(FORMATETC *, STGMEDIUM *) override { return DV_E_FORMATETC; }
    STDMETHODIMP GetDataHere(FORMATETC *, STGMEDIUM *) override { return E_NOTIMPL; }
    STDMETHODIMP QueryGetData(FORMATETC *) override { return DV_E_FORMATETC; }
    STDMETHODIMP GetCanonicalFormatEtc(FORMATETC *, FORMATETC *) override { return E_NOTIMPL; }
    STDMETHODIMP SetData(FORMATETC *, STGMEDIUM *, BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP EnumFormatEtc(DWORD, IEnumFORMATETC **) override { return E_NOTIMPL; }
    STDMETHODIMP DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override { return E_NOTIMPL; }
    STDMETHODIMP DUnadvise(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP EnumDAdvise(IEnumSTATDATA **) override { return E_NOTIMPL; }
};

/* The effects a folder allows to items that enter it and to those that move over it */
struct HOST_TARGET
{
    PCWSTR Path;
    DWORD Enter, Over;
    HRESULT Entered, Moved, Dropped;
};
static const HOST_TARGET HostTargets[] =
{
    { L"C:\\from", 3, 3 }, { L"C:\\to", 3, 3 }, { DOCUMENTS, 3, 3 }, { L"\\server\\share", 3, 3 }, { L"D:\\drive", DROPEFFECT_COPY, 3 },
    { L"C:\\copies", DROPEFFECT_COPY, DROPEFFECT_COPY }, { L"C:\\never" }, { L"C:\\broken", 3, 3, E_ACCESSDENIED },
    { L"C:\\later", 0, 3, S_OK, E_ACCESSDENIED }, { L"C:\\full", 3, 3, S_OK, S_OK, E_OUTOFMEMORY },
};

class HOST_DROP : public HOST_OBJECT<IDropTarget, &IID_IDropTarget>, public IObjectWithSite
{
public:
    const HOST_TARGET &Target;
    IUnknown *Site = NULL;

    HOST_DROP(const HOST_TARGET &Folder) : Target(Folder) {}
    ~HOST_DROP() { HOST_CHECK(!Site); }
    STDMETHODIMP_(ULONG) AddRef() override { return HOST_OBJECT::AddRef(); }
    STDMETHODIMP_(ULONG) Release() override { return HOST_OBJECT::Release(); }
    STDMETHODIMP QueryInterface(REFIID Id, void **Object) override
    {
        if (!IsEqualIID(Id, IID_IObjectWithSite))
            return HOST_OBJECT::QueryInterface(Id, Object);
        *Object = static_cast<IObjectWithSite *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP SetSite(IUnknown *Object) override { Site = Object; return S_OK; }
    STDMETHODIMP GetSite(REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP DragEnter(IDataObject *Items, DWORD Keys, POINTL, DWORD *Effect) override
    {
        HOST_CHECK(Items != NULL);
        HostNote(L"enter:%u/%u", Keys, *Effect);
        *Effect &= Target.Enter;
        return Target.Entered;
    }
    STDMETHODIMP DragOver(DWORD Keys, POINTL, DWORD *Effect) override
    {
        HostNote(L"over:%u/%u", Keys, *Effect);
        *Effect &= Target.Over;
        return Target.Moved;
    }
    STDMETHODIMP DragLeave() override { HostNote(L"leave"); return S_OK; }
    STDMETHODIMP Drop(IDataObject *Items, DWORD Keys, POINTL, DWORD *Effect) override
    {
        HOST_CHECK(Items != NULL);
        HostNote(Site ? L"drop:%u/%u/site" : L"drop:%u/%u", Keys, *Effect);
        *Effect = DROPEFFECT_NONE;
        return Target.Dropped;
    }
};

static SFGAOF HostAttributes;
static HRESULT HostAttributeResult;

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
    STDMETHODIMP CreateViewObject(HWND Window, REFIID Id, void **Object) override
    {
        HOST_CHECK(IsEqualIID(Id, IID_IDropTarget) && (Window == DIALOG || Window == OWNER));
        *Object = NULL;
        for (UINT i = 0; i < _countof(HostTargets) && !*Object; i++)
        {
            if (Path == HostTargets[i].Path)
                *Object = static_cast<IDropTarget *>(new HOST_DROP(HostTargets[i]));
        }
        return *Object ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP GetAttributesOf(UINT, PCUITEMID_CHILD_ARRAY Items, SFGAOF *Attributes) override
    {
        if (*Attributes & SFGAO_VALIDATE)
            return HostPath(Items[0]) == L"gone" ? HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) : S_OK;
        *Attributes &= HostAttributes;
        return HostAttributeResult;
    }
    STDMETHODIMP GetUIObjectOf(HWND Window, UINT Count, PCUITEMID_CHILD_ARRAY, REFIID Id, UINT *, void **Object) override
    {
        HOST_CHECK(IsEqualIID(Id, IID_IDataObject) && Window == OWNER);
        *Object = static_cast<IDataObject *>(new HOST_ITEMS(Path, Count));
        return S_OK;
    }
    STDMETHODIMP GetDisplayNameOf(PCUITEMID_CHILD Item, SHGDNF Form, STRRET *Name) override
    {
        const CStringW Text = HostPath(Item);
        const size_t Size = (Text.GetLength() + 1) * sizeof(WCHAR);

        HOST_CHECK(Form == (SHGDN_INFOLDER | SHGDN_FORPARSING));
        if (Text == L"unnamed")
            return E_FAIL;
        Name->uType = STRRET_WSTR;
        Name->pOleStr = (LPWSTR)memcpy(CoTaskMemAlloc(Size), (PCWSTR)Text, Size);
        return S_OK;
    }
    STDMETHODIMP SetNameOf(HWND, PCUITEMID_CHILD, LPCWSTR, SHGDNF, PITEMID_CHILD *) override { return E_NOTIMPL; }
};

/* The one value of the registry is the last folder */
static BYTE HostLast[400];
static ULONG HostLastSize;

class HOST_STREAM : public HOST_OBJECT<IStream, &IID_IStream>
{
public:
    ULONG Position = 0;

    STDMETHODIMP Read(void *Buffer, ULONG Count, ULONG *Done) override
    {
        *Done = min(Count, HostLastSize - Position);
        memcpy(Buffer, HostLast + Position, *Done);
        Position += *Done;
        return S_OK;
    }
    STDMETHODIMP Write(const void *Buffer, ULONG Count, ULONG *) override
    {
        assert(Position + Count <= sizeof(HostLast));
        memcpy(HostLast + Position, Buffer, Count);
        Position += Count;
        HostLastSize = Position;
        return S_OK;
    }
    STDMETHODIMP Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER *) override { return E_NOTIMPL; }
    STDMETHODIMP SetSize(ULARGE_INTEGER) override { return E_NOTIMPL; }
    STDMETHODIMP CopyTo(IStream *, ULARGE_INTEGER, ULARGE_INTEGER *, ULARGE_INTEGER *) override { return E_NOTIMPL; }
    STDMETHODIMP Commit(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Revert() override { return E_NOTIMPL; }
    STDMETHODIMP LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Stat(STATSTG *, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Clone(IStream **) override { return E_NOTIMPL; }
};

static void HostSetLast(PCWSTR Path)
{
    LPITEMIDLIST List = HostList(Path);

    HostLastSize = ILGetSize(List);
    memcpy(HostLast, List, HostLastSize);
    CoTaskMemFree(List);
}

class HOST_FILTER_SITE : public HOST_OBJECT<IFolderFilterSite, &IID_IFolderFilterSite>
{
public:
    CComPtr<IUnknown> Filter;

    STDMETHODIMP SetFilter(IUnknown *Object) override { Filter = Object; return S_OK; }
};

/* What the user does in the dialog, what the folder hears of it, and whether the button is on afterwards */
struct HOST_STEP
{
    BOOL Typed;
    PCWSTR Text;
    BOOL Button;
    PCWSTR Log;
};

static struct
{
    const HOST_STEP *Steps;
    UINT StepCount, Opened, Flags;
    PCWSTR Answer;
    CStringW Title, Caption, Button, Typed, First, Expanded;
    BOOL Enabled, Posted, PostedValue, Filtered;
    SUBCLASSPROC Procedure;
    DWORD_PTR Context;
    BFFCALLBACK Callback;
    LPARAM Parameter;
}
HostDialog;

static void HostChangeText(PCWSTR Text)
{
    HostDialog.Typed = Text;
    if (HostDialog.Procedure)
        HostDialog.Procedure(DIALOG, WM_COMMAND, MAKEWPARAM(IDC_BROWSE_FOR_FOLDER_FOLDER_TEXT, EN_CHANGE), 0, 0, HostDialog.Context);
}

/* The name goes into the edit box first, then the program hears of the selection, and then the dialog turns the button on */
static void HostSelect(LPCITEMIDLIST Folder)
{
    HostChangeText(L"name");
    HostDialog.Callback(DIALOG, BFFM_SELCHANGED, (LPARAM)Folder, HostDialog.Parameter);
    HostDialog.Enabled = TRUE;
    if (HostDialog.Posted)
        HostDialog.Enabled = HostDialog.PostedValue;
    HostDialog.Posted = FALSE;
}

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

LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size) { HostMemory++; return malloc(Size); }
void WINAPI CoTaskMemFree(LPVOID Memory) { HostMemory -= Memory != NULL; free(Memory); }

/* The text of a string of the module is its number, and the titles have a place for the name */
HRSRC WINAPI FindResourceW(HMODULE, LPCWSTR Name, LPCWSTR) { return (HRSRC)Name; }
HGLOBAL WINAPI LoadResource(HMODULE, HRSRC Block) { return (HGLOBAL)Block; }
DWORD WINAPI SizeofResource(HMODULE, HRSRC) { return 16 * 40 * sizeof(WCHAR); }
LPVOID WINAPI LockResource(HGLOBAL Block)
{
    static WCHAR Image[16 * 40];
    WCHAR *Next = Image;

    for (UINT i = 0; i < 16; i++)
    {
        const UINT Id = ((UINT)(UINT_PTR)Block - 1) * 16 + i;

        *Next = (WCHAR)_snwprintf(Next + 1, 38, Id == IDS_COPYTOTITLE || Id == IDS_MOVETOTITLE ? L"%u for '%%s'" : L"%u", Id);
        Next += *Next + 1;
    }
    return Image;
}

/* Item lists */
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
BOOL WINAPI ILIsEqual(LPCITEMIDLIST First, LPCITEMIDLIST Second) { return HostPath(First) == HostPath(Second); }
LPITEMIDLIST WINAPI ILFindLastID(LPCITEMIDLIST List)
{
    LPCITEMIDLIST Last = List;

    for (; List->mkid.cb; List = (LPCITEMIDLIST)((const BYTE *)List + List->mkid.cb))
        Last = List;
    return (LPITEMIDLIST)Last;
}
BOOL WINAPI ILRemoveLastID(LPITEMIDLIST List)
{
    if (!List || !List->mkid.cb)
        return FALSE;
    ILFindLastID(List)->mkid.cb = 0;
    return TRUE;
}
LPITEMIDLIST WINAPI ILCreateFromPathW(LPCWSTR Path) { return HostList(Path); }
LPITEMIDLIST WINAPI SHCloneSpecialIDList(HWND, INT Folder, BOOL)
{
    HOST_CHECK(Folder == CSIDL_DRIVES || Folder == CSIDL_PERSONAL);
    return HostList(Folder == CSIDL_DRIVES ? DRIVES : DOCUMENTS);
}
HRESULT WINAPI ILLoadFromStreamEx(IStream *Stream, PIDLIST_RELATIVE *List)
{
    ULONG Done;

    *List = (PIDLIST_RELATIVE)CoTaskMemAlloc(sizeof(HostLast));
    Stream->Read(*List, sizeof(HostLast), &Done);
    if (Done)
        return S_OK;
    CoTaskMemFree(*List);
    *List = NULL;
    return E_FAIL;
}
HRESULT WINAPI ILSaveToStream(IStream *Stream, LPCITEMIDLIST List) { return Stream->Write(List, ILGetSize(List), NULL); }
IStream *WINAPI SHOpenRegStream2W(HKEY Key, LPCWSTR SubKey, LPCWSTR Value, DWORD Mode)
{
    HOST_CHECK(Key == HKEY_CURRENT_USER && CStringW(Value) == L"LastFolder" && (Mode == STGM_READ || Mode == STGM_WRITE));
    HOST_CHECK(CStringW(SubKey) == L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\CopyMoveTo");
    return Mode == STGM_READ && !HostLastSize ? NULL : new HOST_STREAM();
}
HRESULT WINAPI SHBindToObject(IShellFolder *Parent, LPCITEMIDLIST Item, IBindCtx *, REFIID Id, void **Object)
{
    const CStringW Path = HostPath(Item);

    HOST_CHECK(!Parent && IsEqualIID(Id, IID_IShellFolder));
    *Object = Path == L"C:\\gone" ? NULL : static_cast<IShellFolder *>(new HOST_FOLDER(Path));
    return *Object ? S_OK : HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
}
HRESULT WINAPI SHBindToParent(LPCITEMIDLIST Item, REFIID, void **Object, LPCITEMIDLIST *Child)
{
    *Object = static_cast<IShellFolder *>(new HOST_FOLDER(L"parent"));
    *Child = ILFindLastID(Item);
    return S_OK;
}
HRESULT WINAPI StrRetToBufW(STRRET *Text, PCUITEMID_CHILD, LPWSTR Buffer, UINT Count)
{
    _snwprintf(Buffer, Count, L"%s", Text->pOleStr);
    CoTaskMemFree(Text->pOleStr);
    return S_OK;
}
HRESULT WINAPI CLSIDFromString(LPCOLESTR Text, LPCLSID Id)
{
    CStringA Narrow(Text);
    UINT Part[11];

    if (sscanf(Narrow, "{%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x}", &Part[0], &Part[1], &Part[2], &Part[3], &Part[4], &Part[5], &Part[6],
               &Part[7], &Part[8], &Part[9], &Part[10]) != 11)
        return CO_E_CLASSSTRING;
    Id->Data1 = Part[0];
    Id->Data2 = (USHORT)Part[1];
    Id->Data3 = (USHORT)Part[2];
    for (UINT i = 0; i < 8; i++)
        Id->Data4[i] = (BYTE)Part[3 + i];
    return S_OK;
}
void WINAPI SHAddToRecentDocs(UINT Type, LPCVOID Item)
{
    HOST_CHECK(Type == SHARD_PIDL);
    HostNote(L"recent:%s", (PCWSTR)HostPath((LPCITEMIDLIST)Item));
}

/* Objects */
HRESULT WINAPI IUnknown_SetSite(IUnknown *Object, IUnknown *Site)
{
    CComPtr<IObjectWithSite> Client;

    return SUCCEEDED(Object->QueryInterface(IID_IObjectWithSite, (void **)&Client)) ? Client->SetSite(Site) : E_FAIL;
}
HRESULT WINAPI IUnknown_EnableModeless(IUnknown *, BOOL Enable)
{
    HostNote(Enable ? L"on" : L"off");
    return S_OK;
}
HRESULT SHELL_InitializeExtension(REFCLSID Class, PCIDLIST_ABSOLUTE Folder, IDataObject *Items, HKEY, REFIID Id, void **Object)
{
    CComObject<CCopyToMenu> *Copy;
    CComObject<CMoveToMenu> *Move;
    CComPtr<IShellExtInit> Init;
    HRESULT hr;

    if (IsEqualCLSID(Class, CLSID_CopyToMenu))
        hr = CComObject<CCopyToMenu>::CreateInstance(&Copy), Init = Copy;
    else
        hr = CComObject<CMoveToMenu>::CreateInstance(&Move), Init = Move;
    HOST_CHECK(hr == S_OK);
    hr = Init->Initialize(Folder, Items, NULL);
    return SUCCEEDED(hr) ? Init->QueryInterface(Id, Object) : hr;
}

/* Menus */
BOOL WINAPI InsertMenuW(HMENU Menu, UINT Position, UINT Flags, UINT_PTR Id, LPCWSTR Text)
{
    if (Menu)
        HostNote(L"insert:%u/%x/%u/%s", Position, Flags, (UINT)Id, Text);
    return Menu != NULL;
}
BOOL WINAPI InsertMenuItemW(HMENU Menu, UINT Position, BOOL ByPosition, LPCMENUITEMINFOW Item)
{
    if (Menu)
        HostNote(L"insert:%u/%x/%u/%s", Position, ByPosition ? MF_BYPOSITION : 0, Item->wID, Item->dwTypeData ? Item->dwTypeData : L"");
    return Menu != NULL;
}
BOOL WINAPI GetMenuItemInfoW(HMENU, UINT, BOOL, LPMENUITEMINFOW) { return FALSE; }
DWORD WINAPI GetLastError(void) { return 0; }

/* The dialog */
BOOL WINAPI SetWindowTextW(HWND Window, LPCWSTR Text)
{
    HOST_CHECK(Window == DIALOG);
    HostDialog.Caption = Text;
    return TRUE;
}
BOOL WINAPI SetWindowSubclass(HWND Window, SUBCLASSPROC Procedure, UINT_PTR, DWORD_PTR Context)
{
    HOST_CHECK(Window == DIALOG && !HostDialog.Procedure);
    HostDialog.Procedure = Procedure;
    HostDialog.Context = Context;
    return TRUE;
}
BOOL WINAPI RemoveWindowSubclass(HWND, SUBCLASSPROC Procedure, UINT_PTR)
{
    HOST_CHECK(HostDialog.Procedure == Procedure);
    HostDialog.Procedure = NULL;
    return TRUE;
}
LRESULT WINAPI DefSubclassProc(HWND, UINT, WPARAM, LPARAM) { return 0; }
UINT WINAPI GetDlgItemTextW(HWND, int Id, LPWSTR Text, int Count)
{
    HOST_CHECK(Id == IDC_BROWSE_FOR_FOLDER_FOLDER_TEXT);
    _snwprintf(Text, Count, L"%s", (PCWSTR)HostDialog.Typed);
    return HostDialog.Typed.GetLength();
}
BOOL WINAPI StrTrimW(LPWSTR Text, LPCWSTR Characters)
{
    CStringW Whole(Text);

    Whole.Trim(Characters);
    memcpy(Text, (PCWSTR)Whole, (Whole.GetLength() + 1) * sizeof(WCHAR));
    return TRUE;
}
BOOL WINAPI PathIsRelativeW(LPCWSTR Path) { return *Path != L'\\' && (!*Path || Path[1] != L':'); }
BOOL WINAPI PathIsDirectoryW(LPCWSTR Path) { return CStringW(Path) != L"C:\\gone" && !wcschr(Path, L'.'); }
BOOL WINAPI PathIsNetworkPathW(LPCWSTR Path) { return *Path == L'\\'; }
LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM Wide, LPARAM Long)
{
    HOST_CHECK(Window == DIALOG && !Wide);
    switch (Message)
    {
        case BFFM_ENABLEOK:
            HostDialog.Enabled = Long != 0;
            break;
        case BFFM_SETOKTEXT:
            HostDialog.Button = (PCWSTR)Long;
            break;
        case BFFM_SETEXPANDED:
            HostDialog.Expanded = HostPath((LPCITEMIDLIST)Long);
            break;
        case BFFM_SETSELECTIONW:
            HostDialog.First = HostPath((LPCITEMIDLIST)Long);
            HostSelect((LPCITEMIDLIST)Long);
            break;
        default:
            HOST_CHECK_MSG(FALSE, "message %x", Message);
    }
    return 0;
}
BOOL WINAPI PostMessageW(HWND Window, UINT Message, WPARAM, LPARAM Long)
{
    HOST_CHECK(Window == DIALOG && Message == BFFM_ENABLEOK);
    HostDialog.Posted = TRUE;
    HostDialog.PostedValue = Long != 0;
    return TRUE;
}
LPITEMIDLIST WINAPI SHBrowseForFolderW(LPBROWSEINFOW Info)
{
    HOST_FILTER_SITE *Site = new HOST_FILTER_SITE();
    CStringW Before;

    HOST_CHECK(Info->hwndOwner == OWNER && !Info->pidlRoot);
    HostNote(L"dialog");
    Before = HostLog;
    HostDialog.Opened++;
    HostDialog.Title = Info->lpszTitle;
    HostDialog.Flags = Info->ulFlags;
    HostDialog.Callback = Info->lpfn;
    HostDialog.Parameter = Info->lParam;
    HostDialog.First.Empty();
    Info->lpfn(DIALOG, BFFM_IUNKNOWN, (LPARAM)static_cast<IUnknown *>(Site), Info->lParam);
    HostDialog.Filtered = Site->Filter != NULL;
    Info->lpfn(DIALOG, BFFM_INITIALIZED, 0, Info->lParam);
    for (UINT i = 0; i < HostDialog.StepCount; i++)
    {
        const HOST_STEP &Step = HostDialog.Steps[i];
        LPITEMIDLIST List = Step.Text ? HostList(Step.Text) : NULL;

        HostLog.Empty();
        if (Step.Typed)
            HostChangeText(Step.Text);
        else
            HostSelect(List);
        CoTaskMemFree(List);
        HOST_CHECK_MSG(HostDialog.Enabled == Step.Button, "step %u: button %d", i, HostDialog.Enabled);
        HostCheckLog(Step.Log, "step", i);
    }
    Info->lpfn(DIALOG, BFFM_IUNKNOWN, 0, Info->lParam);
    if (HostDialog.Procedure)
        HostDialog.Procedure(DIALOG, WM_NCDESTROY, 0, 0, 0, HostDialog.Context);
    HOST_CHECK(!HostDialog.Procedure);
    Site->Release();
    HostLog = Before;
    return HostDialog.Answer ? HostList(HostDialog.Answer) : NULL;
}
}

HRESULT SHGetNameAndFlagsW(LPCITEMIDLIST Item, DWORD Form, LPWSTR Text, UINT Count, DWORD *)
{
    HOST_CHECK(Form == SHGDN_INFOLDER || Form == SHGDN_FORPARSING);
    _snwprintf(Text, Count, L"%s", (PCWSTR)HostPath(Form == SHGDN_INFOLDER ? ILFindLastID(Item) : Item));
    return S_OK;
}
HRESULT DataObject_GetHIDACount(IDataObject *Object) { return static_cast<HOST_ITEMS *>(Object)->Count; }
PIDLIST_ABSOLUTE SHELL_DataObject_ILCloneFullItem(IDataObject *Object, UINT Index)
{
    static const PCWSTR Names[] = { L"\\a.txt", L"\\b.txt", L"\\c.txt" };
    HOST_ITEMS *Items = static_cast<HOST_ITEMS *>(Object);

    return Index < Items->Count ? HostList(Items->Folder.IsEmpty() ? CStringW() : Items->Folder + Names[Index]) : NULL;
}

namespace ShellFrame
{
BOOL SetMenuVerbGlyph(HMENU Menu, UINT Item, BOOL ByPosition, LPCWSTR Verb)
{
    HOST_CHECK(Menu && !ByPosition);
    HostNote(L"glyph:%u/%s", Item, Verb);
    return TRUE;
}
}
