/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The default context menu of the shell with a registry, menus and a clipboard that only exist here
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define _PRECOMP_H__
#include <assert.h>
#include <malloc.h>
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

static size_t HostSpan(const wchar_t *Text, const wchar_t *Set, int In)
{
    size_t Count = 0;

    while (Text[Count] && (wcschr(Set, Text[Count]) != NULL) == In)
        Count++;
    return Count;
}
#define wcsspn(Text, Set) HostSpan(Text, Set, 1)
#define wcscspn(Text, Set) HostSpan(Text, Set, 0)

static wchar_t *wcstok_s(wchar_t *Text, const wchar_t *Separators, wchar_t **Context)
{
    if (!Text)
        Text = *Context;
    if (!Text)
        return NULL;

    Text += wcsspn(Text, Separators);
    wchar_t *End = Text + wcscspn(Text, Separators);
    if (*End)
        *End++ = 0;
    *Context = End;
    return *Text ? Text : NULL;
}

static int HostNumber(const wchar_t *Text)
{
    int Value = 0;

    for (; *Text >= '0' && *Text <= '9'; Text++)
        Value = Value * 10 + *Text - '0';
    return Value;
}
#define _wtoi HostNumber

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
#include <atlcoll.h>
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
#include "dll/win32/shell32/utils.h"

/* What the other files of the module give */
typedef HDSA HDCMA;
typedef struct _DCMENTRY
{
    IContextMenu *pCM;
    UINT idCmdFirst;
    UINT idCmdLast;
} DCMENTRY;
#define DCMA_Create() ( (HDCMA)DSA_Create(sizeof(DCMENTRY), 4) )
#define DCMA_GetEntry(hDCMA, iItem) ( (DCMENTRY*)DSA_GetItemPtr((HDSA)(hDCMA), (iItem)) )
#define VERBKEY_CCHMAX 64
#define CHARS_IN_GUID 39
void DCMA_Destroy(HDCMA hDCMA);
HRESULT DCMA_InvokeCommand(HDCMA hDCMA, CMINVOKECOMMANDINFO *pICI);
UINT DCMA_InsertMenuItems(HDCMA hDCMA, HDCIA hDCIA, LPCITEMIDLIST pidlFolder, IDataObject *pDO, HKEY *pKeys, UINT nKeys, QCMINFO *pQCMI,
                          UINT fCmf, IUnknown *pUnkSite);
PCSTR MapFcidmCmdToVerb(UINT_PTR CmdId);
UINT MapVerbToDfmCmd(LPCSTR verba);
EXTERN_C HRESULT SHELL32_EnumDefaultVerbList(LPCWSTR List, UINT Index, LPWSTR Verb, SIZE_T cchMax);
BOOL WINAPI _InsertMenuItemW(HMENU hMenu, UINT indexMenu, BOOL fByPosition, UINT wID, UINT fType, LPCWSTR dwTypeData, UINT fState);
HRESULT SHGetMenuIdFromMenuMsg(UINT uMsg, LPARAM lParam, UINT *CmdId);
HRESULT SHELL32_ShowPropertiesDialog(IDataObject *pdtobj);
HRESULT SHELL_GetExplorerCommandTitle(HKEY hkVerb, IDataObject *pDataObj, PCIDLIST_ABSOLUTE pidlFolder, PWSTR pszBuf, SIZE_T cchMax);
DWORD DataObj_GetDWORD(IDataObject *pdtobj, UINT cf, DWORD dwDefault);
HRESULT DataObj_SetDWORD(IDataObject *pdtobj, UINT cf, DWORD dwValue);
HRESULT IUnknown_InitializeCommand(IUnknown *pUnk, PCWSTR pszCommandName, IPropertyBag *pPB);
HRESULT InvokeIExecuteCommand(IExecuteCommand *pEC, PCWSTR pszCommandName, IPropertyBag *pPB, IShellItemArray *pSIA,
                              LPCMINVOKECOMMANDINFOEX pICI, IUnknown *pSite);
HRESULT InvokeIExecuteCommandWithDataObject(IExecuteCommand *pEC, PCWSTR pszCommandName, IPropertyBag *pPB, IDataObject *pDO,
                                            LPCMINVOKECOMMANDINFOEX pICI, IUnknown *pSite);
HRESULT CRecyclerDropTarget_CreateInstance(REFIID riid, LPVOID *ppvOut);
HBITMAP CreateMenuItemBitmap(HICON hIcon);
extern "C" BOOL WINAPI PathYetAnotherMakeUniqueName(LPWSTR Buffer, LPCWSTR Path, LPCWSTR Short, LPCWSTR Long);
struct CFSDropTarget
{
    static void SimulateClipboardPaste(IDropTarget *Target, IDataObject *Data, DWORD Keys);
};

#include "dll/win32/shell32/CDefaultContextMenu.cpp"

/* The calls that a test wants to see, in their order */
static CComModule HostModule;
static CStringW HostLog;
static int HostObjects, HostMenus, HostKeysOpen, HostMemory;

static void HostNote(PCWSTR Format, ...)
{
    WCHAR Text[600];
    va_list Arguments;

    va_start(Arguments, Format);
    _vsnwprintf(Text, _countof(Text), Format, Arguments);
    va_end(Arguments);
    if (!HostLog.IsEmpty())
        HostLog += L" ";
    HostLog += Text;
}

static void HostCheckLog(PCWSTR Expected, const char *What)
{
    HOST_CHECK_MSG(HostLog == Expected, "%s: <%s> instead of <%s>", What, (PCSTR)CStringA(HostLog), (PCSTR)CStringA(Expected));
    HostLog.Empty();
}

/* The registry is one sorted list of keys, so that the keys below a key come in the order of their names */
#define HOST_CLASSES L"HKLM\\Software\\Classes"

struct HOST_VALUE
{
    CStringW Name;
    DWORD Type, Size;
    BYTE Data[2400];
};
struct HOST_KEY
{
    CStringW Path;
    CSimpleArray<HOST_VALUE *> Values;
};
static HOST_KEY *HostKeys[200];
static UINT HostKeyCount;

static int HostCompare(PCWSTR First, PCWSTR Second)
{
    for (;; First++, Second++)
    {
        const WCHAR A = *First == L'\\' ? 1 : towupper(*First), B = *Second == L'\\' ? 1 : towupper(*Second);

        if (A != B || !A)
            return A - B;
    }
}

static HOST_KEY *HostFindKey(PCWSTR Path)
{
    for (UINT i = 0; i < HostKeyCount; i++)
    {
        if (!HostCompare(HostKeys[i]->Path, Path))
            return HostKeys[i];
    }
    return NULL;
}

static CStringW HostKeyPath(HKEY Key, PCWSTR SubKey)
{
    CStringW Path = Key == HKEY_LOCAL_MACHINE ? CStringW(L"HKLM") : Key == HKEY_CLASSES_ROOT ? CStringW(HOST_CLASSES) : *(CStringW *)Key;

    if (SubKey && *SubKey)
        Path += CStringW(L"\\") + SubKey;
    return Path;
}

static HOST_KEY *HostMakeKey(const CStringW &Path)
{
    HOST_KEY *Key = HostFindKey(Path);
    UINT i;

    if (Key)
        return Key;
    if (Path.ReverseFind(L'\\') > 0)
        HostMakeKey(Path.Left(Path.ReverseFind(L'\\')));
    assert(HostKeyCount < _countof(HostKeys));
    for (i = HostKeyCount++; i && HostCompare(HostKeys[i - 1]->Path, Path) > 0; i--)
        HostKeys[i] = HostKeys[i - 1];
    Key = HostKeys[i] = new HOST_KEY();
    Key->Path = Path;
    return Key;
}

static HOST_VALUE *HostFindValue(HKEY Handle, PCWSTR SubKey, PCWSTR Name)
{
    HOST_KEY *Key = HostFindKey(HostKeyPath(Handle, SubKey));

    for (int i = 0; Key && i < Key->Values.GetSize(); i++)
    {
        if (!Key->Values[i]->Name.CompareNoCase(Name ? Name : L""))
            return Key->Values[i];
    }
    return NULL;
}

static void HostDropTree(const CStringW &Path)
{
    UINT Left = 0;

    for (UINT i = 0; i < HostKeyCount; i++)
    {
        HOST_KEY *Key = HostKeys[i];
        const CStringW &Name = Key->Path;

        if (_wcsnicmp(Name, Path, Path.GetLength()) || (Name.GetLength() > Path.GetLength() && Name[Path.GetLength()] != L'\\'))
        {
            HostKeys[Left++] = Key;
            continue;
        }
        for (int j = 0; j < Key->Values.GetSize(); j++)
            delete Key->Values[j];
        delete Key;
    }
    HostKeyCount = Left;
}

/* Menus */
struct HOST_MENU;
struct HOST_ITEM
{
    UINT Id, Type, State;
    CStringW Text;
    HOST_MENU *Popup;
    HBITMAP Bitmap;
};
struct HOST_MENU
{
    HOST_ITEM *Items[100];
    int Count;
};

static HOST_MENU *HostMenu(HMENU Menu) { return (HOST_MENU *)Menu; }
static BOOL HostIsSeparator(HMENU Menu, int Index) { return (HostMenu(Menu)->Items[Index]->Type & MFT_SEPARATOR) != 0; }

static HOST_MENU *HostLookUp(HOST_MENU *Menu, UINT Item, BOOL ByPosition, int &Index)
{
    if (!Menu)
        return NULL;
    if (ByPosition)
    {
        Index = (int)Item;
        return Item < (UINT)Menu->Count ? Menu : NULL;
    }
    for (Index = 0; Index < Menu->Count; Index++)
    {
        if (Menu->Items[Index]->Popup)
        {
            int Inner;
            HOST_MENU *Found = HostLookUp(Menu->Items[Index]->Popup, Item, FALSE, Inner);

            if (Found)
            {
                Index = Inner;
                return Found;
            }
        }
        if (Menu->Items[Index]->Id == Item && !(Menu->Items[Index]->Type & MFT_SEPARATOR))
            return Menu;
    }
    return NULL;
}

static HOST_ITEM *HostInsert(HMENU Handle, UINT Position)
{
    HOST_MENU *Menu = HostMenu(Handle);
    int Index = min(Position, (UINT)Menu->Count);

    assert(Menu->Count < (int)_countof(Menu->Items));
    memmove(Menu->Items + Index + 1, Menu->Items + Index, (Menu->Count++ - Index) * sizeof(Menu->Items[0]));
    return Menu->Items[Index] = new HOST_ITEM();
}

static void HostSetItem(HOST_ITEM *Item, LPCMENUITEMINFOW Info)
{
    if (Info->fMask & (MIIM_FTYPE | MIIM_TYPE))
        Item->Type = Info->fType;
    if (Info->fMask & MIIM_ID)
        Item->Id = Info->wID;
    if (Info->fMask & MIIM_STATE)
        Item->State = Info->fState;
    if (Info->fMask & MIIM_SUBMENU)
        Item->Popup = HostMenu(Info->hSubMenu);
    if (Info->fMask & MIIM_BITMAP)
        Item->Bitmap = Info->hbmpItem;
    if ((Info->fMask & (MIIM_STRING | MIIM_TYPE)) && !(Item->Type & MFT_SEPARATOR))
        Item->Text = Info->dwTypeData;
}

/* Objects */
static struct { CLSID Class; IClassFactory *Factory; } HostClasses[10];
static UINT HostClassCount;
static CComPtr<IDataObject> HostClipboard;
static CStringW HostFormats[20];
static DWORD HostError;
static BOOL HostWatch;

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

class HOST_DROP : public HOST_OBJECT<IDropTarget, &IID_IDropTarget>
{
public:
    CStringW Name;

    HOST_DROP(PCWSTR Text) : Name(Text) {}
    STDMETHODIMP DragEnter(IDataObject *, DWORD, POINTL, DWORD *) override { return S_OK; }
    STDMETHODIMP DragOver(DWORD, POINTL, DWORD *) override { return S_OK; }
    STDMETHODIMP DragLeave() override { return S_OK; }
    STDMETHODIMP Drop(IDataObject *, DWORD, POINTL, DWORD *) override { return S_OK; }
};

class HOST_LINK : public HOST_OBJECT<IShellLinkW, &IID_IShellLinkW>, public IPersistStream
{
public:
    STDMETHODIMP_(ULONG) AddRef() override { return HOST_OBJECT::AddRef(); }
    STDMETHODIMP_(ULONG) Release() override { return HOST_OBJECT::Release(); }
    STDMETHODIMP QueryInterface(REFIID Id, void **Object) override
    {
        if (!IsEqualIID(Id, IID_IPersistStream))
            return HOST_OBJECT::QueryInterface(Id, Object);
        *Object = static_cast<IPersistStream *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP GetPath(LPWSTR, INT, WIN32_FIND_DATAW *, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP GetIDList(PIDLIST_ABSOLUTE *) override { return E_NOTIMPL; }
    STDMETHODIMP SetIDList(PCIDLIST_ABSOLUTE List) override;
    STDMETHODIMP GetDescription(LPWSTR, INT) override { return E_NOTIMPL; }
    STDMETHODIMP SetDescription(LPCWSTR) override { return E_NOTIMPL; }
    STDMETHODIMP GetWorkingDirectory(LPWSTR, INT) override { return E_NOTIMPL; }
    STDMETHODIMP SetWorkingDirectory(LPCWSTR) override { return E_NOTIMPL; }
    STDMETHODIMP GetArguments(LPWSTR, INT) override { return E_NOTIMPL; }
    STDMETHODIMP SetArguments(LPCWSTR) override { return E_NOTIMPL; }
    STDMETHODIMP GetHotkey(WORD *) override { return E_NOTIMPL; }
    STDMETHODIMP SetHotkey(WORD) override { return E_NOTIMPL; }
    STDMETHODIMP GetShowCmd(INT *) override { return E_NOTIMPL; }
    STDMETHODIMP SetShowCmd(INT) override { return E_NOTIMPL; }
    STDMETHODIMP GetIconLocation(LPWSTR, INT, INT *) override { return E_NOTIMPL; }
    STDMETHODIMP SetIconLocation(LPCWSTR, INT) override { return E_NOTIMPL; }
    STDMETHODIMP SetRelativePath(LPCWSTR, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Resolve(HWND, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP SetPath(LPCWSTR) override { return E_NOTIMPL; }
    STDMETHODIMP GetClassID(CLSID *) override { return E_NOTIMPL; }
    STDMETHODIMP IsDirty() override { return E_NOTIMPL; }
    STDMETHODIMP Load(IStream *) override { return E_NOTIMPL; }
    STDMETHODIMP Save(IStream *, BOOL) override { HostNote(L"save"); return S_OK; }
    STDMETHODIMP GetSizeMax(ULARGE_INTEGER *) override { return E_NOTIMPL; }
};

extern "C"
{
HINSTANCE shell32_hInstance = (HINSTANCE)0x1000;

WINBASEAPI VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION) {}
WINBASEAPI VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION) {}
WINBASEAPI BOOL WINAPI GetModuleHandleExW(DWORD, LPCWSTR, HMODULE *Module) { *Module = NULL; return TRUE; }
WINBASEAPI DWORD WINAPI GetModuleFileNameW(HMODULE, LPWSTR Name, DWORD Count) { return _snwprintf(Name, Count, L"C:\\test.exe"); }
WINBASEAPI DWORD WINAPI GetCurrentThreadId(VOID) { return 1; }
WINUSERAPI BOOL WINAPI PostThreadMessageW(DWORD, UINT, WPARAM, LPARAM) { return TRUE; }
WINBASEAPI VOID WINAPI RaiseException(DWORD, DWORD, DWORD, const ULONG_PTR *) { abort(); }
ULONG WINAPI CoAddRefServerProcess(void) { return 1; }
ULONG WINAPI CoReleaseServerProcess(void) { return 0; }
int __cdecl ros_dbg_log(enum __wine_debug_class, struct __wine_debug_channel *, const char *, const char *, const int, const char *, ...) { return 1; }
const char * __cdecl wine_dbgstr_wn(const WCHAR *, int) { return ""; }
const char * __cdecl wine_dbg_sprintf(const char *, ...) { return ""; }
const char * __cdecl shdebugstr_guid(const struct _GUID *) { return ""; }
DWORD WINAPI GetLastError(void) { return HostError; }
void WINAPI SetLastError(DWORD Error) { HostError = Error; }

WINBASEAPI HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }
WINBASEAPI LPVOID WINAPI HeapAlloc(HANDLE, DWORD Flags, SIZE_T Size) { return Flags & HEAP_ZERO_MEMORY ? calloc(1, Size) : malloc(Size); }
WINBASEAPI LPVOID WINAPI HeapReAlloc(HANDLE, DWORD, LPVOID Memory, SIZE_T Size) { return realloc(Memory, Size); }
WINBASEAPI BOOL WINAPI HeapFree(HANDLE, DWORD, LPVOID Memory) { free(Memory); return TRUE; }
WINBASEAPI SIZE_T WINAPI HeapSize(HANDLE, DWORD, LPCVOID Memory) { return malloc_usable_size((void *)Memory); }
HGLOBAL WINAPI GlobalAlloc(UINT, SIZE_T Size) { return (HGLOBAL)calloc(1, Size); }
LPVOID WINAPI GlobalLock(HGLOBAL Memory) { return (LPVOID)Memory; }
BOOL WINAPI GlobalUnlock(HGLOBAL) { return TRUE; }
HGLOBAL WINAPI GlobalFree(HGLOBAL Memory) { free((void *)Memory); return NULL; }
LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size) { HostMemory++; return malloc(Size); }
void WINAPI CoTaskMemFree(LPVOID Memory) { HostMemory -= Memory != NULL; free(Memory); }
LPVOID WINAPI SHAlloc(SIZE_T Size) { return CoTaskMemAlloc(Size); }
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
DWORD WINAPI SHAnsiToUnicode(LPCSTR Narrow, LPWSTR Wide, int Count)
{
    const int Size = (int)strlen(Narrow) + 1;

    return Size <= Count ? MultiByteToWideChar(CP_ACP, 0, Narrow, Size, Wide, Count) : 0;
}
int WINAPI SHUnicodeToAnsi(LPCWSTR Wide, LPSTR Narrow, int Count)
{
    const int Size = (int)wcslen(Wide) + 1;

    return Size <= Count ? WideCharToMultiByte(CP_ACP, 0, Wide, Size, Narrow, Count, NULL, NULL) : 0;
}
int WINAPI lstrlenW(LPCWSTR Text) { return (int)wcslen(Text); }
int WINAPI lstrcmpiA(LPCSTR First, LPCSTR Second) { return _stricmp(First, Second); }
int WINAPI lstrcmpiW(LPCWSTR First, LPCWSTR Second) { return _wcsicmp(First, Second); }
LPWSTR WINAPI StrChrW(LPCWSTR Text, WCHAR Find) { return (LPWSTR)wcschr(Text, Find); }

/* The registry */
LSTATUS WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD, REGSAM, PHKEY Result)
{
    const CStringW Path = HostKeyPath(Key, SubKey);

    if (!HostFindKey(Path))
        return ERROR_FILE_NOT_FOUND;
    HostKeysOpen++;
    *Result = (HKEY)new CStringW(Path);
    return ERROR_SUCCESS;
}
LSTATUS WINAPI RegCloseKey(HKEY Key)
{
    if (Key == HKEY_LOCAL_MACHINE || Key == HKEY_CLASSES_ROOT)
        return ERROR_SUCCESS;
    HostKeysOpen--;
    delete (CStringW *)Key;
    return ERROR_SUCCESS;
}
HKEY WINAPI SHRegDuplicateHKey(HKEY Key)
{
    HKEY Copy = NULL;

    RegOpenKeyExW(Key, NULL, 0, 0, &Copy);
    return Copy;
}
LSTATUS WINAPI RegCreateKeyExW(HKEY Key, LPCWSTR SubKey, DWORD, LPWSTR, DWORD, REGSAM, const LPSECURITY_ATTRIBUTES, PHKEY Result, LPDWORD)
{
    HostMakeKey(HostKeyPath(Key, SubKey));
    return RegOpenKeyExW(Key, SubKey, 0, 0, Result);
}
LSTATUS WINAPI RegSetKeyValueW(HKEY Handle, LPCWSTR SubKey, LPCWSTR Name, DWORD Type, LPCVOID Data, DWORD Size)
{
    HOST_KEY *Key = HostMakeKey(HostKeyPath(Handle, SubKey));
    HOST_VALUE *Value = HostFindValue(Handle, SubKey, Name);

    if (!Value)
    {
        Value = new HOST_VALUE();
        Key->Values.Add(Value);
    }
    assert(Size <= sizeof(Value->Data));
    Value->Name = Name ? Name : L"";
    Value->Type = Type;
    Value->Size = Size;
    memcpy(Value->Data, Data, Size);
    return ERROR_SUCCESS;
}
LSTATUS WINAPI RegDeleteTreeW(HKEY Key, LPCWSTR SubKey) { HostDropTree(HostKeyPath(Key, SubKey)); return ERROR_SUCCESS; }
LSTATUS WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    HOST_VALUE *Value = HostFindValue(Key, NULL, Name);
    DWORD Room = Size && Data ? *Size : 0;

    if (!Value)
        return ERROR_FILE_NOT_FOUND;
    if (Type)
        *Type = Value->Type;
    if (Size)
        *Size = Value->Size;
    if (Data && Room < Value->Size)
        return ERROR_MORE_DATA;
    if (Data)
        memcpy(Data, Value->Data, Value->Size);
    return ERROR_SUCCESS;
}
LSTATUS WINAPI RegGetValueW(HKEY Key, LPCWSTR SubKey, LPCWSTR Name, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    HOST_VALUE *Value = HostFindValue(Key, SubKey, Name);
    DWORD Room = Size && Data ? *Size : 0;

    if (!Value)
        return ERROR_FILE_NOT_FOUND;
    if (!(Flags & (Value->Type == REG_SZ ? RRF_RT_REG_SZ : RRF_RT_REG_DWORD)))
        return ERROR_UNSUPPORTED_TYPE;
    if (Type)
        *Type = Value->Type;
    if (Size)
        *Size = Value->Size;
    if (Data && Room < Value->Size)
        return ERROR_MORE_DATA;
    if (Data)
        memcpy(Data, Value->Data, Value->Size);
    return ERROR_SUCCESS;
}
LSTATUS WINAPI RegEnumKeyExW(HKEY Key, DWORD Index, LPWSTR Name, LPDWORD Count, LPDWORD, LPWSTR, LPDWORD, PFILETIME)
{
    const CStringW Path = HostKeyPath(Key, NULL) + L"\\";

    for (UINT i = 0; i < HostKeyCount; i++)
    {
        const CStringW &Found = HostKeys[i]->Path;

        if (_wcsnicmp(Found, Path, Path.GetLength()) || Found.ReverseFind(L'\\') != Path.GetLength() - 1 || Index--)
            continue;
        if (Found.GetLength() - Path.GetLength() >= (int)*Count)
            return ERROR_MORE_DATA;
        *Count = _snwprintf(Name, *Count, L"%s", (PCWSTR)Found + Path.GetLength());
        return ERROR_SUCCESS;
    }
    return ERROR_NO_MORE_ITEMS;
}
LSTATUS WINAPI RegEnumKeyW(HKEY Key, DWORD Index, LPWSTR Name, DWORD Count) { return RegEnumKeyExW(Key, Index, Name, &Count, NULL, NULL, NULL, NULL); }

/* Menus */
HMENU WINAPI CreatePopupMenu(VOID) { HostMenus++; return (HMENU)new HOST_MENU(); }
BOOL WINAPI DeleteMenu(HMENU Handle, UINT Item, UINT Flags);
BOOL WINAPI DestroyMenu(HMENU Menu)
{
    if (!Menu)
        return FALSE;
    while (HostMenu(Menu)->Count)
        DeleteMenu(Menu, 0, MF_BYPOSITION);
    HostMenus--;
    delete HostMenu(Menu);
    return TRUE;
}
BOOL WINAPI RemoveMenu(HMENU Handle, UINT Item, UINT Flags)
{
    int Index;
    HOST_MENU *Menu = HostLookUp(HostMenu(Handle), Item, (Flags & MF_BYPOSITION) != 0, Index);

    if (!Menu)
        return FALSE;
    delete Menu->Items[Index];
    memmove(Menu->Items + Index, Menu->Items + Index + 1, (--Menu->Count - Index) * sizeof(Menu->Items[0]));
    return TRUE;
}
BOOL WINAPI DeleteMenu(HMENU Handle, UINT Item, UINT Flags)
{
    int Index;
    HOST_MENU *Menu = HostLookUp(HostMenu(Handle), Item, (Flags & MF_BYPOSITION) != 0, Index);

    if (!Menu)
        return FALSE;
    if (Menu->Items[Index]->Popup)
        DestroyMenu((HMENU)Menu->Items[Index]->Popup);
    return RemoveMenu((HMENU)Menu, Index, MF_BYPOSITION);
}
int WINAPI GetMenuItemCount(HMENU Menu) { return Menu ? HostMenu(Menu)->Count : -1; }
HMENU WINAPI GetSubMenu(HMENU Menu, int Index) { return Menu && Index < HostMenu(Menu)->Count ? (HMENU)HostMenu(Menu)->Items[Index]->Popup : NULL; }
UINT WINAPI GetMenuItemID(HMENU Menu, int Index)
{
    return !Menu || Index < 0 || Index >= HostMenu(Menu)->Count || HostMenu(Menu)->Items[Index]->Popup ? (UINT)-1 : HostMenu(Menu)->Items[Index]->Id;
}
UINT WINAPI GetMenuState(HMENU Handle, UINT Item, UINT Flags)
{
    int Index;
    HOST_MENU *Menu = HostLookUp(HostMenu(Handle), Item, (Flags & MF_BYPOSITION) != 0, Index);

    return Menu ? Menu->Items[Index]->State | Menu->Items[Index]->Type : (UINT)-1;
}
BOOL WINAPI InsertMenuW(HMENU Menu, UINT Position, UINT Flags, UINT_PTR Id, LPCWSTR Text)
{
    HOST_ITEM *Item;

    HOST_CHECK(Flags & MF_BYPOSITION);
    if (!Menu)
        return FALSE;
    Item = HostInsert(Menu, Position);
    Item->Type = Flags & MF_SEPARATOR;
    Item->Id = (UINT)Id;
    if (!Item->Type)
        Item->Text = Text;
    return TRUE;
}
BOOL WINAPI AppendMenuW(HMENU Menu, UINT Flags, UINT_PTR Id, LPCWSTR Text) { return InsertMenuW(Menu, (UINT)-1, Flags | MF_BYPOSITION, Id, Text); }
BOOL WINAPI InsertMenuItemW(HMENU Handle, UINT Position, BOOL ByPosition, LPCMENUITEMINFOW Info)
{
    HOST_MENU *Menu = HostMenu(Handle);
    int Index = Position;

    if (Menu && !ByPosition)
        Menu = HostLookUp(Menu, Position, FALSE, Index);
    if (!Menu)
        return FALSE;
    HostSetItem(HostInsert((HMENU)Menu, Index), Info);
    return TRUE;
}
BOOL WINAPI SetMenuItemInfoW(HMENU Handle, UINT Item, BOOL ByPosition, LPCMENUITEMINFOW Info)
{
    int Index;
    HOST_MENU *Menu = HostLookUp(HostMenu(Handle), Item, ByPosition, Index);

    if (Menu)
        HostSetItem(Menu->Items[Index], Info);
    return Menu != NULL;
}
BOOL WINAPI GetMenuItemInfoW(HMENU Handle, UINT Item, BOOL ByPosition, LPMENUITEMINFOW Info)
{
    int Index;
    HOST_MENU *Menu = HostLookUp(HostMenu(Handle), Item, ByPosition, Index);

    if (!Menu)
        return FALSE;
    const HOST_ITEM *Found = Menu->Items[Index];

    Info->fType = Info->fMask & (MIIM_FTYPE | MIIM_TYPE) ? Found->Type : Info->fType;
    Info->fState = Info->fMask & MIIM_STATE ? Found->State : Info->fState;
    Info->wID = Info->fMask & MIIM_ID ? Found->Id : Info->wID;
    Info->hSubMenu = Info->fMask & MIIM_SUBMENU ? (HMENU)Found->Popup : Info->hSubMenu;
    Info->hbmpItem = Info->fMask & MIIM_BITMAP ? Found->Bitmap : Info->hbmpItem;
    if (Info->fMask & (MIIM_STRING | MIIM_TYPE))
    {
        if (Info->dwTypeData && Info->cch)
            StringCchCopyW(Info->dwTypeData, Info->cch, Found->Text);
        Info->cch = Found->Text.GetLength();
    }
    return TRUE;
}
UINT WINAPI GetMenuDefaultItem(HMENU Menu, UINT ByPosition, UINT Flags)
{
    for (int i = 0; Menu && i < HostMenu(Menu)->Count; i++)
    {
        const HOST_ITEM *Item = HostMenu(Menu)->Items[i];

        if (Item->State & MFS_DEFAULT)
            return !(Flags & GMDI_USEDISABLED) && (Item->State & MFS_DISABLED) ? (UINT)-1 : ByPosition ? i : Item->Id;
    }
    return (UINT)-1;
}
BOOL WINAPI SetMenuDefaultItem(HMENU Menu, UINT Item, UINT ByPosition)
{
    HOST_ITEM *Found = NULL;

    for (int i = 0; i < HostMenu(Menu)->Count; i++)
    {
        HOST_ITEM *Next = HostMenu(Menu)->Items[i];

        Next->State &= ~MFS_DEFAULT;
        if (!Found && !(Next->Type & MFT_SEPARATOR) && (ByPosition ? (UINT)i : Next->Id) == Item)
            Found = Next;
    }
    if (Found)
        Found->State |= MFS_DEFAULT;
    return Found != NULL;
}
HMENU WINAPI LoadMenuW(HINSTANCE, LPCWSTR Name)
{
    static const struct { UINT Id; PCWSTR Text; } Items[] =
    {
        { 0 }, { IDM_CUT, L"Cu&t" }, { IDM_COPY, L"&Copy" }, { IDM_INSERT, L"Paste" }, { 0 }, { IDM_CREATELINK, L"Create &shortcut" },
        { IDM_DELETE, L"&Delete" }, { IDM_RENAME, L"Rena&me" }, { 0 }, { IDM_PROPERTIES, L"P&roperties" },
    };
    HMENU Menu = CreatePopupMenu(), Popup = CreatePopupMenu();

    HOST_CHECK(Name == MAKEINTRESOURCEW(MENU_SHV_FILE));
    HostInsert(Menu, 0)->Popup = HostMenu(Popup);
    for (UINT i = 0; i < _countof(Items); i++)
        AppendMenuW(Popup, Items[i].Id ? MF_STRING : MF_SEPARATOR, Items[i].Id, Items[i].Text);
    return Menu;
}

/* An array of the common controls */
struct _DSA
{
    INT Count, Size;
    BYTE *Items[20];
};
HDSA WINAPI DSA_Create(INT Size, INT) { return new _DSA { 0, Size }; }
LPVOID WINAPI DSA_GetItemPtr(HDSA Array, INT Index) { return Index >= 0 && Index < Array->Count ? Array->Items[Index] : NULL; }
INT WINAPI DSA_InsertItem(HDSA Array, INT, LPVOID Item)
{
    assert(Array->Count < (INT)_countof(Array->Items));
    Array->Items[Array->Count] = (BYTE *)memcpy(malloc(Array->Size), Item, Array->Size);
    return Array->Count++;
}
BOOL WINAPI DSA_Destroy(HDSA Array)
{
    while (Array->Count)
        free(Array->Items[--Array->Count]);
    delete Array;
    return TRUE;
}

/* Strings of the module */
int WINAPI LoadStringW(HINSTANCE, UINT Id, LPWSTR Text, int Count)
{
    static const struct { UINT Id; PCWSTR Text; } Strings[] =
    {
        { IDS_OPEN_VERB, L"&Open" }, { IDS_EXPLORE_VERB, L"E&xplore" }, { IDS_OPEN_NEW_WINDOW_VERB, L"Open in n&ew window" },
        { IDS_EDIT_VERB, L"Edit" }, { IDS_PRINT_VERB, L"Print" }, { IDS_RUNAS_VERB, L"Run as..." }, { IDS_FIND_VERB, L"Find" },
        { IDS_OPEN, L"&Open" }, { IDS_NEWFOLDER, L"New folder" }, { IDS_LNK_FILE, L"Shortcut" }, { IDS_PROPERTIES, L"P&roperties" },
    };

    for (UINT i = 0; i < _countof(Strings); i++)
    {
        if (Strings[i].Id == Id)
            return _snwprintf(Text, Count, L"%s", Strings[i].Text);
    }
    return 0;
}
HRSRC WINAPI FindResourceW(HMODULE, LPCWSTR, LPCWSTR) { return NULL; }
HGLOBAL WINAPI LoadResource(HMODULE, HRSRC) { return NULL; }
DWORD WINAPI SizeofResource(HMODULE, HRSRC) { return 0; }
LPVOID WINAPI LockResource(HGLOBAL) { return NULL; }
LSTATUS WINAPI RegLoadMUIStringW(HKEY Key, LPCWSTR Name, LPWSTR Text, DWORD Size, LPDWORD, DWORD, LPCWSTR)
{
    HOST_VALUE *Value = HostFindValue(Key, NULL, Name);

    if (!Value || Value->Type != REG_SZ)
        return ERROR_FILE_NOT_FOUND;
    if (*(PCWSTR)Value->Data == L'@')
        return ERROR_FILE_NOT_FOUND;
    return SUCCEEDED(StringCbCopyW(Text, Size, (PCWSTR)Value->Data)) ? ERROR_SUCCESS : ERROR_MORE_DATA;
}
HRESULT WINAPI SHLoadIndirectString(LPCWSTR, LPWSTR, UINT, void **) { return E_FAIL; }
WCHAR WINAPI SHStripMneumonicW(LPWSTR Text)
{
    PWSTR Target = Text;

    for (; *Text; Text++)
    {
        if (*Text != L'&')
            *Target++ = *Text;
    }
    *Target = UNICODE_NULL;
    return UNICODE_NULL;
}
int WINAPI StringFromGUID2(REFGUID Id, LPOLESTR Text, int Count)
{
    return _snwprintf(Text, Count, L"{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", (UINT)Id.Data1, Id.Data2, Id.Data3, Id.Data4[0], Id.Data4[1],
                      Id.Data4[2], Id.Data4[3], Id.Data4[4], Id.Data4[5], Id.Data4[6], Id.Data4[7]) + 1;
}
HRESULT WINAPI IIDFromString(LPCOLESTR Text, LPIID Id)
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
/* This one takes the name of a class as well */
HRESULT WINAPI CLSIDFromString(LPCOLESTR Text, LPCLSID Id)
{
    WCHAR Class[60];
    DWORD Size = sizeof(Class);

    if (IIDFromString(Text, Id) == S_OK)
        return S_OK;
    if (RegGetValueW(HKEY_CLASSES_ROOT, CStringW(Text) + L"\\CLSID", NULL, RRF_RT_REG_SZ, NULL, Class, &Size))
        return CO_E_CLASSSTRING;
    return IIDFromString(Class, Id);
}

/* Item lists: every item is a name, and the ones that start with a drive have a path */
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
    const UINT Head = First ? ILGetSize(First) - sizeof(USHORT) : 0, Tail = Second ? ILGetSize(Second) : 0;
    BYTE *List;

    if (!First || !Second)
        return ILClone(First ? First : Second);
    List = (BYTE *)CoTaskMemAlloc(Head + Tail);
    memcpy(List, First, Head);
    memcpy(List + Head, Second, Tail);
    return (LPITEMIDLIST)List;
}
}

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

STDMETHODIMP HOST_LINK::SetIDList(PCIDLIST_ABSOLUTE List)
{
    HostNote(L"link:%s", (PCWSTR)HostPath(List));
    return S_OK;
}

extern "C"
{
BOOL WINAPI SHGetPathFromIDListW(LPCITEMIDLIST List, LPWSTR Text)
{
    const CStringW Path = HostPath(List);

    *Text = UNICODE_NULL;
    if (Path.GetLength() < 2 || Path[1] != L':')
        return FALSE;
    _snwprintf(Text, MAX_PATH, L"%s", (PCWSTR)Path);
    return TRUE;
}
HRESULT WINAPI SHILCreateFromPathW(LPCWSTR Path, LPITEMIDLIST *List, DWORD *) { *List = HostList(Path); return S_OK; }
BOOL _ILIsDesktop(LPCITEMIDLIST List) { return !List || !List->mkid.cb; }
BOOL _ILIsPidlSimple(LPCITEMIDLIST List) { return !List->mkid.cb || !((LPCITEMIDLIST)((const BYTE *)List + List->mkid.cb))->mkid.cb; }
BOOL _ILIsMyComputer(LPCITEMIDLIST List) { return HostPath(List) == L"PC"; }
BOOL _ILIsDrive(LPCITEMIDLIST List) { return HostPath(List).Right(1) == L":"; }
LPPIDLDATA _ILGetDataPointer(LPCITEMIDLIST List) { return (LPPIDLDATA)List->mkid.abID; }
PITEMID_CHILD *_ILCopyaPidl(PCUITEMID_CHILD_ARRAY Items, UINT Count)
{
    PITEMID_CHILD *Copy = (PITEMID_CHILD *)CoTaskMemAlloc((Count + 1) * sizeof(*Copy));

    for (UINT i = 0; i < Count; i++)
        Copy[i] = (PITEMID_CHILD)ILClone(Items[i]);
    return Copy;
}
void _ILFreeaPidl(LPITEMIDLIST *Items, UINT Count)
{
    for (UINT i = 0; Items && i < Count; i++)
        ILFree(Items[i]);
    CoTaskMemFree(Items);
}

/* Objects */
HRESULT WINAPI OleInitialize(LPVOID) { return S_OK; }
void WINAPI OleUninitialize(void) {}
HRESULT WINAPI CoRegisterClassObject(REFCLSID Class, LPUNKNOWN Factory, DWORD, DWORD, LPDWORD Cookie)
{
    HostClasses[HostClassCount].Class = Class;
    HostClasses[HostClassCount].Factory = static_cast<IClassFactory *>(Factory);
    *Cookie = ++HostClassCount;
    return S_OK;
}
HRESULT WINAPI CoRevokeClassObject(DWORD Cookie) { HostClasses[Cookie - 1].Factory = NULL; return S_OK; }
HRESULT WINAPI CoCreateInstance(REFCLSID Class, LPUNKNOWN Outer, DWORD, REFIID Id, LPVOID *Object)
{
    *Object = NULL;
    if (IsEqualCLSID(Class, CLSID_ShellLink))
    {
        *Object = static_cast<IShellLinkW *>(new HOST_LINK());
        return S_OK;
    }
    if (Class.Data1 == 1)
    {
        *Object = static_cast<IDropTarget *>(new HOST_DROP(L"verb"));
        return S_OK;
    }
    for (UINT i = 0; i < HostClassCount; i++)
    {
        if (HostClasses[i].Factory && IsEqualCLSID(HostClasses[i].Class, Class))
            return HostClasses[i].Factory->CreateInstance(Outer, Id, Object);
    }
    return REGDB_E_CLASSNOTREG;
}
HRESULT WINAPI SHCoCreateInstance(LPCWSTR, const CLSID *Class, LPUNKNOWN Outer, REFIID Id, LPVOID *Object) { return CoCreateInstance(*Class, Outer, 0, Id, Object); }
HRESULT WINAPI SHExtCoCreateInstance(LPCWSTR, const CLSID *Class, LPUNKNOWN Outer, REFIID Id, LPVOID *Object) { return CoCreateInstance(*Class, Outer, 0, Id, Object); }
HRESULT WINAPI IUnknown_SetSite(IUnknown *Object, IUnknown *Site)
{
    CComPtr<IObjectWithSite> Client;

    return Object && SUCCEEDED(Object->QueryInterface(IID_IObjectWithSite, (void **)&Client)) ? Client->SetSite(Site) : E_FAIL;
}
HRESULT WINAPI IUnknown_QueryService(IUnknown *Object, REFGUID Service, REFIID Id, LPVOID *Result)
{
    CComPtr<IServiceProvider> Provider;

    *Result = NULL;
    return Object && SUCCEEDED(Object->QueryInterface(IID_IServiceProvider, (void **)&Provider)) ? Provider->QueryService(Service, Id, Result) : E_FAIL;
}
HRESULT WINAPI SHForwardContextMenuMsg(IUnknown *Object, UINT Message, WPARAM Wide, LPARAM Long, LRESULT *Result, BOOL AllowSecond)
{
    CComPtr<IContextMenu3> Third;
    CComPtr<IContextMenu2> Second;

    if (SUCCEEDED(Object->QueryInterface(IID_IContextMenu3, (void **)&Third)))
        return Third->HandleMenuMsg2(Message, Wide, Long, Result);
    if (AllowSecond && SUCCEEDED(Object->QueryInterface(IID_IContextMenu2, (void **)&Second)))
        return Second->HandleMenuMsg(Message, Wide, Long);
    return E_NOTIMPL;
}
UINT WINAPI RegisterClipboardFormatW(LPCWSTR Name)
{
    UINT i = 0;

    while (!HostFormats[i].IsEmpty() && HostFormats[i] != Name)
        i++;
    assert(i + 1 < _countof(HostFormats));
    HostFormats[i] = Name;
    return 0xC000 + i;
}
UINT WINAPI RegisterClipboardFormatA(LPCSTR Name) { return RegisterClipboardFormatW(CStringW(Name)); }
int WINAPI GetClipboardFormatNameW(UINT Format, LPWSTR Name, int Count) { return _snwprintf(Name, Count, L"%s", (PCWSTR)HostFormats[Format - 0xC000]); }
void WINAPI ReleaseStgMedium(LPSTGMEDIUM Medium) { GlobalFree(Medium->hGlobal); }
HRESULT WINAPI OleSetClipboard(LPDATAOBJECT Data) { HostClipboard = Data; return S_OK; }
HRESULT WINAPI OleIsCurrentClipboard(LPDATAOBJECT Data) { return Data && HostClipboard == Data ? S_OK : S_FALSE; }
HRESULT WINAPI OleGetClipboard(LPDATAOBJECT *Data) { return HostClipboard ? HostClipboard->QueryInterface(IID_IDataObject, (void **)Data) : CLIPBRD_E_BAD_DATA; }
BOOL WINAPI SHSimulateDrop(IDropTarget *Target, IDataObject *Data, DWORD Keys, PPOINTL Point, DWORD *)
{
    HostNote(L"drop:%s/%d/%u/%d", (PCWSTR)static_cast<HOST_DROP *>(Target)->Name, Data != NULL, Keys, Point ? (int)Point->x : -1);
    return TRUE;
}

/* The shell */
DWORD WINAPI SHRestricted(RESTRICTIONS Policy) { return Policy == REST_NORUN; }
void WINAPI SHChangeNotify(LONG Event, UINT, LPCVOID First, LPCVOID) { HostNote(L"notify:%x/%s", (UINT)Event, (PCWSTR)First); }
int WINAPI SHCreateDirectory(HWND, LPCWSTR Path) { HostNote(L"create:%s", Path); return wcsstr(Path, L"full") ? ERROR_DISK_FULL : ERROR_SUCCESS; }
BOOL WINAPI PathYetAnotherMakeUniqueName(LPWSTR Buffer, LPCWSTR Path, LPCWSTR, LPCWSTR Long) { return _snwprintf(Buffer, MAX_PATH, L"%s\\%s", Path, Long) > 0; }
BOOL WINAPI PathRemoveFileSpecW(LPWSTR Path)
{
    PWSTR End = wcsrchr(Path, L'\\');

    if (End)
        End[End == Path + 2] = UNICODE_NULL;
    return End != NULL;
}
LPWSTR WINAPI PathFindFileNameW(LPCWSTR Path) { return (LPWSTR)(wcsrchr(Path, L'\\') ? wcsrchr(Path, L'\\') + 1 : Path); }
LPWSTR WINAPI PathAddBackslashW(LPWSTR Path)
{
    const size_t Length = wcslen(Path);

    if (Path[Length - 1] != L'\\')
        StringCchCatW(Path, MAX_PATH, L"\\");
    return Path + wcslen(Path);
}
int WINAPI PathParseIconLocationW(LPWSTR Path)
{
    PWSTR Comma = wcschr(Path, L',');

    if (!Comma)
        return 0;
    *Comma = UNICODE_NULL;
    return -(int)(Comma[2] - L'0');
}
UINT WINAPI ExtractIconExW(LPCWSTR Path, int Index, HICON *, HICON *Small, UINT)
{
    *Small = wcsstr(Path, L"icon") ? (HICON)(ULONG_PTR)(0x100 - Index) : NULL;
    return *Small != NULL;
}
BOOL WINAPI DestroyIcon(HICON) { HostObjects--; return TRUE; }
BOOL WINAPI DeleteObject(HGDIOBJ) { HostObjects--; return TRUE; }
HMONITOR WINAPI MonitorFromPoint(POINT, DWORD) { return (HMONITOR)7; }
HRESULT WINAPI SHGetFolderPathW(HWND, int, HANDLE, DWORD, LPWSTR Path) { return StringCchCopyW(Path, MAX_PATH, L"C:\\Desktop"); }
HRESULT WINAPI DisplayNameOfW(IShellFolder *, LPCITEMIDLIST Item, DWORD, LPWSTR Text, UINT Count) { return StringCchPrintfW(Text, Count, L"Disk (%s)", (PCWSTR)HostPath(Item)); }
int WINAPIV ShellMessageBoxW(HINSTANCE, HWND, LPCWSTR, LPCWSTR, UINT, ...) { HostNote(L"ask"); return IDYES; }
UINT WINAPI GetTempFileNameW(LPCWSTR Path, LPCWSTR Prefix, UINT, LPWSTR Name) { return _snwprintf(Name, MAX_PATH, L"%s%s1.tmp", Path, Prefix); }
BOOL WINAPI DeleteFileW(LPCWSTR Path) { HostNote(L"erase:%s", Path); return TRUE; }
BOOL WINAPI MoveFileW(LPCWSTR, LPCWSTR Path)
{
    HostNote(L"name:%s", Path);
    HostError = wcsstr(Path, L"(X") ? ERROR_ACCESS_DENIED : ERROR_ALREADY_EXISTS;
    return wcsstr(Path, L"(3)") != NULL;
}
HRESULT WINAPI SHCreateStreamOnFileW(LPCWSTR Path, DWORD, IStream **) { return wcscmp(Path, L"C:\\Desktop\\lnk1.tmp") ? E_FAIL : S_OK; }
HRESULT WINAPI SHCreatePropertyBagOnRegKey(HKEY, LPCWSTR, DWORD, REFIID, void **Bag) { *Bag = NULL; return E_NOTIMPL; }
HRESULT WINAPI SHCreateShellItemArrayFromDataObject(IDataObject *, REFIID, void **Array) { *Array = NULL; return E_NOTIMPL; }
HRESULT WINAPI SHCreateShellItemArrayFromIDLists(UINT, PCIDLIST_ABSOLUTE_ARRAY, IShellItemArray **Array) { *Array = NULL; return E_NOTIMPL; }

/* A verb of a class can be run when it has a command */
BOOL WINAPI ShellExecuteExW(LPSHELLEXECUTEINFOW Info)
{
    if (HostWatch)
    {
        HostNote(L"run:%s/%s/%s/%s/%s/%x", Info->lpVerb, Info->lpFile ? Info->lpFile : L"", Info->lpDirectory ? Info->lpDirectory : L"",
                 Info->lpParameters ? Info->lpParameters : L"", (PCWSTR)HostPath((LPCITEMIDLIST)Info->lpIDList), (UINT)Info->fMask);
    }
    HostError = ERROR_NO_ASSOCIATION;
    return HostFindKey(HostKeyPath(Info->hkeyClass, CStringW(L"shell\\") + Info->lpVerb + L"\\command")) != NULL;
}

/* What the old file takes from the shell in addition */
void WINAPI SHFree(LPVOID Memory) { CoTaskMemFree(Memory); }
void WINAPI OutputDebugStringA(LPCSTR) {}
HRESULT WINAPI SHCreateStdEnumFmtEtc(UINT, const FORMATETC *, IEnumFORMATETC **) { return E_NOTIMPL; }
DWORD WINAPI GetVersion(void) { return 0x0A; }
SIZE_T WINAPI GlobalSize(HGLOBAL Memory) { return malloc_usable_size((void *)Memory); }
UINT WINAPI Shell_MergeMenus(HMENU Target, HMENU Source, UINT Index, UINT Add, UINT Last, ULONG)
{
    UINT Next = Add;

    for (int i = GetMenuItemCount(Source) - 1; i >= 0; i--)
    {
        const HOST_ITEM *Item = HostMenu(Source)->Items[i];

        if (!(Item->Type & MFT_SEPARATOR) && Item->Id + Add > Last)
            continue;
        InsertMenuW(Target, Index, MF_BYPOSITION | Item->Type, Item->Type ? 0 : Item->Id + Add, Item->Text);
        Next = max(Next, Item->Id + Add + 1);
    }
    return Next;
}
}

HRESULT SHELL_InitializeExtension(REFCLSID Class, PCIDLIST_ABSOLUTE Folder, IDataObject *Data, HKEY Key, REFIID Id, void **Object)
{
    CComPtr<IShellExtInit> Init;
    HRESULT hr = CoCreateInstance(Class, NULL, 0, IID_IShellExtInit, (void **)&Init);

    *Object = NULL;
    if (SUCCEEDED(hr))
        hr = Init->Initialize(Folder, Data, Key);
    return SUCCEEDED(hr) ? Init->QueryInterface(Id, Object) : hr;
}
HRESULT SHELL_GetExplorerCommandTitle(HKEY, IDataObject *, PCIDLIST_ABSOLUTE, PWSTR, SIZE_T) { return E_FAIL; }
HRESULT SHELL32_ShowPropertiesDialog(IDataObject *Data) { HostNote(L"dialog:%d", Data != NULL); return S_OK; }
DWORD DataObj_GetDWORD(IDataObject *Data, UINT Format, DWORD Default)
{
    FORMATETC Etc = { (CLIPFORMAT)Format, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM Medium = {};
    DWORD Value;

    if (FAILED(Data->GetData(&Etc, &Medium)))
        return Default;
    Value = *(DWORD *)Medium.hGlobal;
    ReleaseStgMedium(&Medium);
    return Value;
}
HRESULT DataObj_SetDWORD(IDataObject *Data, UINT Format, DWORD Value)
{
    FORMATETC Etc = { (CLIPFORMAT)Format, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM Medium = {};

    Medium.tymed = TYMED_HGLOBAL;
    Medium.hGlobal = GlobalAlloc(0, sizeof(Value));
    *(DWORD *)Medium.hGlobal = Value;
    return Data->SetData(&Etc, &Medium, TRUE);
}
HRESULT IUnknown_InitializeCommand(IUnknown *, PCWSTR, IPropertyBag *) { return S_OK; }
HRESULT InvokeIExecuteCommand(IExecuteCommand *, PCWSTR, IPropertyBag *, IShellItemArray *, LPCMINVOKECOMMANDINFOEX, IUnknown *) { return E_NOTIMPL; }
HRESULT InvokeIExecuteCommandWithDataObject(IExecuteCommand *, PCWSTR, IPropertyBag *, IDataObject *, LPCMINVOKECOMMANDINFOEX, IUnknown *) { return E_NOTIMPL; }
HRESULT CRecyclerDropTarget_CreateInstance(REFIID, LPVOID *Target) { *Target = static_cast<IDropTarget *>(new HOST_DROP(L"recycler")); return S_OK; }
HBITMAP CreateMenuItemBitmap(HICON Icon) { HostObjects += 2; return (HBITMAP)Icon; }
void CFSDropTarget::SimulateClipboardPaste(IDropTarget *Target, IDataObject *, DWORD Keys)
{
    HostNote(L"paste:%s/%u", (PCWSTR)static_cast<HOST_DROP *>(Target)->Name, Keys);
}
namespace ShellFrame
{
BOOL SetMenuVerbGlyph(HMENU Menu, UINT, BOOL ByPosition, LPCWSTR Verb)
{
    HOST_CHECK(Menu && !ByPosition);
    return !_wcsicmp(Verb, L"glyph");
}
}
