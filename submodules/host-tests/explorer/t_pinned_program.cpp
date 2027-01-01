/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A pinned program is started with exactly the arguments of its link
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ctype.h>
#include <limits.h>
#include <wctype.h>

#define NOMINMAX
#include <specstrings.h>
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#define __MINGW_ATTRIB_PURE

static int HostMemicmp(const void *First, const void *Second, size_t Count) { return memcmp(First, Second, Count); }
static int HostCountWide(const wchar_t *Format, va_list Arguments)
{
    static wchar_t Text[0x20000];
    va_list Copy;
    int Count;

    /* The caller formats with the same arguments afterwards */
    va_copy(Copy, Arguments);
    Count = _vsnwprintf(Text, sizeof(Text) / sizeof(Text[0]), Format, Copy);
    va_end(Copy);
    return Count;
}
static int HostCount(const char *, va_list) { return -1; }

#define _memicmp HostMemicmp
#define _tcslen wcslen
#define _tcscmp wcscmp
#define _vscwprintf HostCountWide
#define _vscprintf HostCount
#define _vswprintf(Buffer, Format, Arguments) _vsnwprintf(Buffer, 0x20000, Format, Arguments)
#define min(First, Second) ((First) < (Second) ? (First) : (Second))
#define max(First, Second) ((First) > (Second) ? (First) : (Second))

inline int HostIntrinsic_InterlockedIncrement(long volatile *Value) { return __atomic_add_fetch(Value, 1, __ATOMIC_SEQ_CST); }
inline int HostIntrinsic_InterlockedDecrement(long volatile *Value) { return __atomic_sub_fetch(Value, 1, __ATOMIC_SEQ_CST); }

#include "base/shell/explorer/precomp.h"
#include "base/shell/explorer/taskbarpin.cpp"
#include <hostcheck.h>

static const PROPERTYKEY ArgumentsKey =
    { { 0x436f2667, 0x14e2, 0x4feb, { 0xb3, 0x0a, 0x14, 0x6c, 0x53, 0xb5, 0xb6, 0x74 } }, 100 };

/* The link file that is loaded, and what was started */
static PCWSTR LinkArguments;
static DWORD LinkFlags;
static LONG Links;
static BOOL NeedsElevation;
static UINT Processes, Executes;
static WCHAR Command[0x10000], Parameters[0x10000];

class TestLink : public IShellLinkW, public IPersistFile, public IPropertyStore, public IShellLinkDataList
{
    LONG References = 1;

public:
    TestLink() { Links++; }
    virtual ~TestLink() { Links--; }

    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (IsEqualIID(Interface, IID_IShellLinkW))
            *Object = static_cast<IShellLinkW *>(this);
        else if (IsEqualIID(Interface, IID_IPersistFile))
            *Object = static_cast<IPersistFile *>(this);
        else if (IsEqualIID(Interface, IID_IPropertyStore))
            *Object = static_cast<IPropertyStore *>(this);
        else if (IsEqualIID(Interface, IID_IShellLinkDataList))
            *Object = static_cast<IShellLinkDataList *>(this);
        if (!*Object)
            return E_NOINTERFACE;
        References++;
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++References; }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Left = --References;

        if (!Left)
            delete this;
        return Left;
    }

    STDMETHODIMP GetClassID(CLSID *) override { return E_NOTIMPL; }
    STDMETHODIMP IsDirty() override { return S_FALSE; }
    STDMETHODIMP Load(LPCOLESTR, DWORD) override { return S_OK; }
    STDMETHODIMP Save(LPCOLESTR, BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP SaveCompleted(LPCOLESTR) override { return S_OK; }
    STDMETHODIMP GetCurFile(LPOLESTR *) override { return E_NOTIMPL; }

    STDMETHODIMP GetPath(LPWSTR Path, int Count, WIN32_FIND_DATAW *, DWORD) override
    {
        return StringCchCopyW(Path, Count, L"C:\\program.exe");
    }
    /* A string that starts with an at sign names a resource, and there is none */
    STDMETHODIMP GetArguments(LPWSTR Buffer, int Count) override
    {
        Buffer[0] = 0;
        if (LinkArguments && LinkArguments[0] == L'@')
            return E_FAIL;
        StringCchCopyW(Buffer, Count, LinkArguments ? LinkArguments : L"");
        return S_OK;
    }
    STDMETHODIMP GetWorkingDirectory(LPWSTR Buffer, int) override { Buffer[0] = 0; return S_OK; }
    STDMETHODIMP GetShowCmd(int *Show) override { *Show = SW_SHOWMAXIMIZED; return S_OK; }
    STDMETHODIMP GetIDList(PIDLIST_ABSOLUTE *) override { return E_NOTIMPL; }
    STDMETHODIMP SetIDList(PCIDLIST_ABSOLUTE) override { return E_NOTIMPL; }
    STDMETHODIMP GetDescription(LPWSTR, int) override { return E_NOTIMPL; }
    STDMETHODIMP SetDescription(LPCWSTR) override { return E_NOTIMPL; }
    STDMETHODIMP SetWorkingDirectory(LPCWSTR) override { return E_NOTIMPL; }
    STDMETHODIMP SetArguments(LPCWSTR) override { return E_NOTIMPL; }
    STDMETHODIMP GetHotkey(WORD *) override { return E_NOTIMPL; }
    STDMETHODIMP SetHotkey(WORD) override { return E_NOTIMPL; }
    STDMETHODIMP SetShowCmd(int) override { return E_NOTIMPL; }
    STDMETHODIMP GetIconLocation(LPWSTR, int, int *) override { return E_NOTIMPL; }
    STDMETHODIMP SetIconLocation(LPCWSTR, int) override { return E_NOTIMPL; }
    STDMETHODIMP SetRelativePath(LPCWSTR, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Resolve(HWND, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP SetPath(LPCWSTR) override { return E_NOTIMPL; }

    STDMETHODIMP GetCount(DWORD *) override { return E_NOTIMPL; }
    STDMETHODIMP GetAt(DWORD, PROPERTYKEY *) override { return E_NOTIMPL; }
    STDMETHODIMP GetValue(REFPROPERTYKEY Key, PROPVARIANT *Value) override
    {
        memset(Value, 0, sizeof(*Value));
        if (!LinkArguments || !IsEqualIID(Key.fmtid, ArgumentsKey.fmtid) || Key.pid != ArgumentsKey.pid)
            return S_OK;
        Value->vt = VT_LPWSTR;
        Value->pwszVal = (PWSTR)malloc((wcslen(LinkArguments) + 1) * sizeof(WCHAR));
        memcpy(Value->pwszVal, LinkArguments, (wcslen(LinkArguments) + 1) * sizeof(WCHAR));
        return S_OK;
    }
    STDMETHODIMP SetValue(REFPROPERTYKEY, REFPROPVARIANT) override { return E_NOTIMPL; }
    STDMETHODIMP Commit() override { return E_NOTIMPL; }

    STDMETHODIMP AddDataBlock(void *) override { return E_NOTIMPL; }
    STDMETHODIMP CopyDataBlock(DWORD, void **) override { return E_NOTIMPL; }
    STDMETHODIMP RemoveDataBlock(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP GetFlags(DWORD *Flags) override { *Flags = LinkFlags; return S_OK; }
    STDMETHODIMP SetFlags(DWORD) override { return E_NOTIMPL; }
};

extern "C"
{
WINBASEAPI VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION) { }
WINBASEAPI VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION) { }
WINBASEAPI BOOL WINAPI GetModuleHandleExW(DWORD, LPCWSTR, HMODULE *Module) { *Module = NULL; return TRUE; }
WINBASEAPI VOID WINAPI OutputDebugStringA(LPCSTR) { }
WINBASEAPI DWORD WINAPI GetLastError(VOID) { return ERROR_ELEVATION_REQUIRED; }
WINBASEAPI HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }
WINBASEAPI LPVOID WINAPI HeapAlloc(HANDLE, DWORD, SIZE_T Size) { return malloc(Size); }
WINBASEAPI LPVOID WINAPI HeapReAlloc(HANDLE, DWORD, LPVOID Memory, SIZE_T Size) { return realloc(Memory, Size); }
WINBASEAPI BOOL WINAPI HeapFree(HANDLE, DWORD, LPVOID Memory) { free(Memory); return TRUE; }
WINBASEAPI BOOL WINAPI CloseHandle(HANDLE) { return TRUE; }
WINBASEAPI DWORD WINAPI ExpandEnvironmentStringsW(LPCWSTR Source, LPWSTR Target, DWORD Count)
{
    StringCchCopyW(Target, Count, Source);
    return (DWORD)wcslen(Source) + 1;
}
WINBASEAPI DWORD WINAPI GetFullPathNameW(LPCWSTR Path, DWORD Count, LPWSTR Target, LPWSTR *)
{
    StringCchCopyW(Target, Count, Path);
    return (DWORD)wcslen(Path);
}
WINBASEAPI DWORD WINAPI GetLongPathNameW(LPCWSTR Path, LPWSTR Target, DWORD Count)
{
    StringCchCopyW(Target, Count, Path);
    return (DWORD)wcslen(Path);
}
WINBASEAPI DWORD WINAPI GetFileAttributesW(LPCWSTR) { return FILE_ATTRIBUTE_ARCHIVE; }
LPWSTR WINAPI PathRemoveBackslashW(LPWSTR Path) { return Path + wcslen(Path); }
LPWSTR WINAPI PathFindExtensionW(LPCWSTR Path) { return (LPWSTR)(wcsrchr(Path, L'.') ? wcsrchr(Path, L'.') : Path + wcslen(Path)); }
int WINAPI lstrcmpiW(LPCWSTR First, LPCWSTR Second) { return _wcsicmp(First, Second); }
HRESULT WINAPI PropVariantClear(PROPVARIANT *Value)
{
    if (Value->vt == VT_LPWSTR)
        free(Value->pwszVal);
    memset(Value, 0, sizeof(*Value));
    return S_OK;
}
HRESULT WINAPI CoCreateInstance(REFCLSID, LPUNKNOWN, DWORD, REFIID Interface, LPVOID *Object)
{
    TestLink *Link = new TestLink;
    HRESULT hr = Link->QueryInterface(Interface, Object);

    Link->Release();
    return hr;
}
WINBASEAPI BOOL WINAPI CreateProcessW(LPCWSTR, LPWSTR CommandLine, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES, BOOL, DWORD, LPVOID,
                                      LPCWSTR, LPSTARTUPINFOW Startup, LPPROCESS_INFORMATION Process)
{
    if (NeedsElevation)
        return FALSE;
    Processes++;
    HOST_CHECK(Startup->wShowWindow == SW_SHOWMAXIMIZED);
    StringCchCopyW(Command, _countof(Command), CommandLine);
    Process->hProcess = (HANDLE)5;
    return TRUE;
}
WINBOOL WINAPI ShellExecuteExW(SHELLEXECUTEINFOW *Info)
{
    Executes++;
    HOST_CHECK(!wcscmp(Info->lpVerb, L"runas") && !wcscmp(Info->lpFile, L"C:\\program.exe"));
    StringCchCopyW(Parameters, _countof(Parameters), Info->lpParameters ? Info->lpParameters : L"(none)");
    Info->hProcess = (HANDLE)6;
    return TRUE;
}
}

static void CheckLaunch(PCWSTR Arguments, HRESULT Expected)
{
    static WCHAR Whole[0x10000];

    LinkArguments = Arguments;
    StringCchPrintfW(Whole, _countof(Whole), L"\"C:\\program.exe\"%s%s", Arguments && *Arguments ? L" " : L"", Arguments ? Arguments : L"");
    for (UINT i = 0; i < 3; i++)
    {
        HANDLE Process = NULL;
        HRESULT hr;

        /* Started as it is, asked for elevation by the link, and by the program */
        LinkFlags = i == 1 ? SLDF_RUNAS_USER : 0;
        NeedsElevation = i == 2;
        Processes = Executes = 0;
        Command[0] = Parameters[0] = 0;
        hr = TaskbarPin_Launch(L"C:\\pins\\a.lnk", NULL, &Process);
        HOST_CHECK_MSG(hr == Expected, "way %u: result %x", i, (unsigned)hr);
        if (FAILED(Expected))
        {
            HOST_CHECK(!Processes && !Executes && !Process);
            continue;
        }
        HOST_CHECK(Processes == !i && Executes == !!i && Process == (HANDLE)(ULONG_PTR)(i ? 6 : 5));
        if (!i)
            HOST_CHECK(!wcscmp(Command, Whole));
        else
            HOST_CHECK(!wcscmp(Parameters, Arguments && *Arguments ? Arguments : L"(none)"));
    }
    HOST_CHECK(!Links);
}

int main()
{
    static WCHAR Long[40001];

    CheckLaunch(NULL, S_OK);
    CheckLaunch(L"", S_OK);
    CheckLaunch(L"-x \"two words\"", S_OK);
    CheckLaunch(L"@list.rsp", S_OK);
    CheckLaunch(L"@list.rsp more", S_OK);
    CheckLaunch(L"@shell32.dll,-1", S_OK);
    for (UINT i = 0; i < _countof(Long) - 1; i++)
        Long[i] = L'a' + i % 26;
    CheckLaunch(Long + 10000, S_OK);
    /* No command line has room for these */
    CheckLaunch(Long, HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE));
    return HOST_CHECK_DONE();
}
