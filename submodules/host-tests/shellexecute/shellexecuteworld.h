/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The complete start of programs with a registry, processes, messages and objects that only exist here
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The links of the tests run in their own world, which has a simpler idea of these functions */
#define ShellExecuteExW HostWorldExecute
#define GetFullPathNameW HostWorldFullPath
#define SHGetNameFromIDList HostWorldName
#define SHGetFolderPathW HostWorldFolder
#define PathIsFileSpecW HostWorldFileSpec
#define SHELL_GetUIObjectOfAbsoluteItem HostWorldObject
#include "submodules/host-tests/shelllink/shelllinkworld.h"
#undef ShellExecuteExW
#undef GetFullPathNameW
#undef SHGetNameFromIDList
#undef SHGetFolderPathW
#undef PathIsFileSpecW
#undef SHELL_GetUIObjectOfAbsoluteItem

#include <commdlg.h>
#include <ddeml.h>
#include <pathcch.h>
#include <regstr.h>
#include <shobjidl.h>
#include <userenv.h>
#undef ShellExecute
#undef DECLSPEC_HOTPATCH
#define DECLSPEC_HOTPATCH

EXTERN_C BOOL WINAPI ShellExecuteExW(LPSHELLEXECUTEINFOW Info);
EXTERN_C WINBASEAPI DWORD WINAPI GetFullPathNameW(LPCWSTR Path, DWORD Count, LPWSTR Target, LPWSTR *Name);
EXTERN_C HRESULT WINAPI SHGetNameFromIDList(PCIDLIST_ABSOLUTE List, SIGDN Form, PWSTR *Name);
EXTERN_C HRESULT WINAPI SHGetFolderPathW(HWND Window, int Folder, HANDLE Token, DWORD Flags, LPWSTR Path);
EXTERN_C BOOL WINAPI PathIsFileSpecW(LPCWSTR Path);
EXTERN_C HINSTANCE WINAPI WOWShellExecute(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, INT, void *);
EXTERN_C HRESULT SHELL_GetUIObjectOfAbsoluteItem(HWND Window, PCIDLIST_ABSOLUTE Item, REFIID Interface, void **Object);
EXTERN_C HRESULT InvokeIExecuteCommand(IExecuteCommand *, PCWSTR, IPropertyBag *, IShellItemArray *, LPCMINVOKECOMMANDINFOEX, IUnknown *);
HRESULT SHCoInitializeAnyApartment(VOID);

#define CHARS_IN_GUID 39
#define PROBE L"C:\\programs\\probe.exe"
#define HANDLER_TEXT L"{11111111-0000-0000-0000-000000000001}"
#define DELEGATE_TEXT L"{11111111-0000-0000-0000-000000000002}"
#define HOOK_TEXT L"{11111111-0000-0000-0000-000000000003}"
#define OBJECT_TEXT L"{11111111-0000-0000-0000-000000000004}"

/* The registry: values with the path of their key. A key is there when a value is in it or below it */
struct HOST_ENTRY
{
    CStringW Key, Name, Text;
    DWORD Type;
};

static HOST_ENTRY HostEntries[128];
static UINT HostEntryCount;
static CStringW HostKeys[64];
static UINT HostOpenKeys;

static void HostSet(PCWSTR Key, PCWSTR Name, PCWSTR Text, DWORD Type = REG_SZ)
{
    HOST_ENTRY *Entry = &HostEntries[HostEntryCount++];

    assert(HostEntryCount <= _countof(HostEntries));
    Entry->Key = Key;
    Entry->Name = Name;
    Entry->Text = Text;
    Entry->Type = Type;
}

static void HostSetVerb(PCWSTR Class, PCWSTR Verb, PCWSTR Command, DWORD Type = REG_SZ)
{
    HostSet(L"HKCR\\" + CStringW(Class) + L"\\shell\\" + Verb + L"\\command", L"", Command, Type);
}

static BOOL HostKeyPath(HKEY Key, PCWSTR SubKey, CStringW &Path)
{
    if (Key == HKEY_CLASSES_ROOT)
        Path = L"HKCR";
    else if (Key == HKEY_LOCAL_MACHINE)
        Path = L"HKLM";
    else if (Key == HKEY_CURRENT_USER)
        Path = L"HKCU";
    else if ((UINT_PTR)Key - 1 < _countof(HostKeys) && !HostKeys[(UINT_PTR)Key - 1].IsEmpty())
        Path = HostKeys[(UINT_PTR)Key - 1];
    else
        return FALSE;
    if (SubKey && *SubKey)
        Path += L"\\" + CStringW(SubKey);
    while (Path[Path.GetLength() - 1] == L'\\')
        Path = Path.Left(Path.GetLength() - 1);
    return TRUE;
}

/* The next part of an entry below the key, or nothing */
static BOOL HostBelow(const HOST_ENTRY &Entry, const CStringW &Path, CStringW &Part)
{
    const int Length = Path.GetLength();
    int End;

    if (Entry.Key.GetLength() <= Length || _wcsnicmp(Entry.Key, Path, Length) || Entry.Key[Length] != L'\\')
        return FALSE;
    Part = Entry.Key.Mid(Length + 1);
    End = Part.Find(L'\\');
    if (End >= 0)
        Part = Part.Left(End);
    return TRUE;
}

static LONG HostOpen(HKEY Key, PCWSTR SubKey, CStringW &Path)
{
    CStringW Part;

    if (!HostKeyPath(Key, SubKey, Path))
        return ERROR_INVALID_HANDLE;
    if (Path.Find(L'\\') < 0)
        return ERROR_SUCCESS;
    for (UINT i = 0; i < HostEntryCount; i++)
    {
        if (!HostEntries[i].Key.CompareNoCase(Path) || HostBelow(HostEntries[i], Path, Part))
            return ERROR_SUCCESS;
    }
    return ERROR_FILE_NOT_FOUND;
}

static LONG HostRead(HKEY Key, PCWSTR SubKey, PCWSTR Name, BOOL Expand, DWORD *Type, void *Data, DWORD *Size)
{
    CStringW Path, Text;
    const DWORD Room = Size ? *Size : 0;
    LONG Error = HostOpen(Key, SubKey, Path);
    DWORD Needed;

    if (Error)
        return Error;
    for (UINT i = 0; i < HostEntryCount; i++)
    {
        if (HostEntries[i].Key.CompareNoCase(Path) || HostEntries[i].Name.CompareNoCase(Name ? Name : L""))
            continue;
        Text = HostEntries[i].Text;
        if (Expand && HostEntries[i].Type == REG_EXPAND_SZ)
        {
            Needed = ExpandEnvironmentStringsW(HostEntries[i].Text, NULL, 0);
            ExpandEnvironmentStringsW(HostEntries[i].Text, Text.GetBuffer(Needed), Needed);
            Text.ReleaseBuffer();
        }
        if (Type)
            *Type = Expand ? REG_SZ : HostEntries[i].Type;
        Needed = (Text.GetLength() + 1) * sizeof(WCHAR);
        if (Size)
            *Size = Needed;
        if (!Data)
            return ERROR_SUCCESS;
        if (Room < Needed)
            return ERROR_MORE_DATA;
        memcpy(Data, (PCWSTR)Text, Needed);
        return ERROR_SUCCESS;
    }
    return ERROR_FILE_NOT_FOUND;
}

/* What the starts of a test did */
struct HOST_START
{
    UINT Count;
    CStringW Program, CommandLine, Directory, Title, SearchPath, User, Domain;
    BOOL HasProgram;
    DWORD Flags, StartFlags, LogonFlags;
    WORD Show;
    HANDLE Input, Output;
};

static HOST_START HostStart;
static DWORD HostStartError, HostLogonError;
static UINT HostOpenHandles, HostWaits;
static BOOL HostElevated, HostMaximize, HostNoSearchPath, HostSearchPolicy;

/* The dialog that asks for an account */
static UINT HostDialogs, HostErrorBoxes;
static INT_PTR HostDialogAnswer;
static BOOL HostDialogOther;
static PCWSTR HostDialogName;

/* A program that takes messages */
static PCWSTR HostListener, HostListenerTopic;
static BOOL HostListenerStarts;
static UINT HostConversations;
static CStringW HostDdeText;

/* Objects */
static UINT HostDelegates, HostInvokes, HostHooks, HostChoices, HostBinds;
static CStringW HostDelegateVerb, HostDelegateParameters, HostInvokeVerb, HostInvokeParameters, HostInvokeDirectory, HostChosenFile;
static HRESULT HostDelegateResult, HostInvokeResult, HostChoiceResult, HostHookResult;
static void (*HostInvokeAction)();
static HINSTANCE HostHookInstance;
static BOOL HostHooksAllowed;
static UINT HostShared;

/* The program that calls, and how it ended */
static BOOL HostRunDll;
static ULONG HostCompatibility;
struct HOST_EXIT { UINT Code; };

static void HostResetStart()
{
    HostStart = HOST_START();
    HostStartError = HostLogonError = 0;
    HostWaits = HostDialogs = HostErrorBoxes = HostConversations = 0;
    HostDelegates = HostInvokes = HostHooks = HostChoices = HostBinds = 0;
    HostExecutes = HostMessages = 0;
    HostDdeText = HostDelegateVerb = HostDelegateParameters = HostInvokeVerb = HostInvokeParameters = L"";
    HostInvokeDirectory = HostChosenFile = L"";
    HostMessage[0] = 0;
}

static void HostResetWorld()
{
    HostReset();
    HostResetStart();
    HostEntryCount = HostMenuItems = 0;
    HostListener = HostListenerTopic = HostDialogName = NULL;
    HostListenerStarts = HostElevated = HostMaximize = HostNoSearchPath = HostSearchPolicy = HostHooksAllowed = HostDialogOther = FALSE;
    HostDialogAnswer = IDCANCEL;
    HostDelegateResult = HostInvokeResult = S_OK;
    HostInvokeAction = NULL;
    HostChoiceResult = E_FAIL;
    HostHookResult = S_FALSE;
    HostHookInstance = NULL;
    HostVirtualAttributes = SFGAO_FOLDER;
    HostRunDll = FALSE;
    HostCompatibility = 0;
    HostAdd(L"C:\\current", FILE_ATTRIBUTE_DIRECTORY);
    HostAdd(L"C:\\programs", FILE_ATTRIBUTE_DIRECTORY);
    HostAdd(L"C:\\Windows\\explorer.exe");
    HostAdd(PROBE);
}

/* A menu whose first command is the default one, and whose second one has the verb "second" */
class HostHandler : public IShellExtInit, public IObjectWithSite, public IContextMenu
{
public:
    LONG References = 1;

    HostHandler() { HostObjects++; }
    ~HostHandler() { HostObjects--; }
    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (IsEqualIID(Interface, IID_IShellExtInit) || IsEqualIID(Interface, IID_IUnknown))
            *Object = static_cast<IShellExtInit *>(this);
        else if (IsEqualIID(Interface, IID_IObjectWithSite))
            *Object = static_cast<IObjectWithSite *>(this);
        else if (IsEqualIID(Interface, IID_IContextMenu))
            *Object = static_cast<IContextMenu *>(this);
        else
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
    STDMETHODIMP Initialize(PCIDLIST_ABSOLUTE Folder, IDataObject *Object, HKEY Key) override { return S_OK; }
    STDMETHODIMP SetSite(IUnknown *Site) override { return S_OK; }
    STDMETHODIMP GetSite(REFIID Interface, void **Site) override { return E_NOTIMPL; }
    STDMETHODIMP QueryContextMenu(HMENU Menu, UINT Index, UINT First, UINT Last, UINT Flags) override
    {
        MENUITEMINFOW Item = { sizeof(Item) };

        HostMenuItems = 0;
        Item.wID = First;
        Item.fState = MFS_DEFAULT;
        Item.dwTypeData = const_cast<PWSTR>(L"First text");
        InsertMenuItemW(Menu, 0, TRUE, &Item);
        Item.wID = First + 1;
        Item.fState = 0;
        Item.dwTypeData = const_cast<PWSTR>(L"Second text");
        InsertMenuItemW(Menu, 1, TRUE, &Item);
        return MAKE_HRESULT(SEVERITY_SUCCESS, 0, 2);
    }
    STDMETHODIMP InvokeCommand(LPCMINVOKECOMMANDINFO Info) override
    {
        const CMINVOKECOMMANDINFOEX *Wide = (const CMINVOKECOMMANDINFOEX *)Info;

        HostInvokes++;
        if (Info->cbSize == sizeof(*Wide) && (Info->fMask & CMIC_MASK_UNICODE))
        {
            if (IS_INTRESOURCE(Wide->lpVerbW))
                HostInvokeVerb.Format(L"#%d", (int)(ULONG_PTR)Wide->lpVerbW);
            else
                HostInvokeVerb = Wide->lpVerbW;
            HostInvokeParameters = Wide->lpParametersW;
            HostInvokeDirectory = Wide->lpDirectoryW;
        }
        else if (IS_INTRESOURCE(Info->lpVerb))
        {
            HostInvokeVerb.Format(L"#%d", (int)(ULONG_PTR)Info->lpVerb);
        }
        else
        {
            HostInvokeVerb = CStringW(Info->lpVerb);
        }
        if (HostInvokeAction)
            HostInvokeAction();
        return HostInvokeResult;
    }
    STDMETHODIMP GetCommandString(UINT_PTR Command, UINT Type, UINT *Reserved, LPSTR Name, UINT Count) override
    {
        HOST_CHECK(Type == GCS_VERBW);
        return StringCchCopyW((PWSTR)Name, Count, Command ? L"second" : L"first");
    }
};

class HostParent : public HostObject<IShellFolder>
{
public:
    STDMETHODIMP ParseDisplayName(HWND, LPBC, LPOLESTR, ULONG *, PIDLIST_RELATIVE *, ULONG *) override { return E_NOTIMPL; }
    STDMETHODIMP EnumObjects(HWND, SHCONTF, IEnumIDList **) override { return E_NOTIMPL; }
    STDMETHODIMP BindToObject(PCUIDLIST_RELATIVE, LPBC, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP BindToStorage(PCUIDLIST_RELATIVE, LPBC, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP CompareIDs(LPARAM, PCUIDLIST_RELATIVE, PCUIDLIST_RELATIVE) override { return E_NOTIMPL; }
    STDMETHODIMP CreateViewObject(HWND, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP GetAttributesOf(UINT, PCUITEMID_CHILD_ARRAY, SFGAOF *) override { return E_NOTIMPL; }
    STDMETHODIMP GetUIObjectOf(HWND, UINT, PCUITEMID_CHILD_ARRAY, REFIID, UINT *, void **Object) override
    {
        *Object = static_cast<IContextMenu *>(new HostHandler);
        return S_OK;
    }
    STDMETHODIMP GetDisplayNameOf(PCUITEMID_CHILD, SHGDNF, STRRET *) override { return E_NOTIMPL; }
    STDMETHODIMP SetNameOf(HWND, PCUITEMID_CHILD, LPCWSTR, SHGDNF, PITEMID_CHILD *) override { return E_NOTIMPL; }
};

class HostData : public HostObject<IDataObject>
{
public:
    WCHAR Path[MAX_PATH];

    HostData(PCIDLIST_ABSOLUTE Item) { HostPath(Item, Path, _countof(Path)); }
    STDMETHODIMP GetData(FORMATETC *Format, STGMEDIUM *Medium) override
    {
        /* DragQueryFileW of the link world takes a path */
        if (Format->cfFormat != CF_HDROP)
            return DV_E_FORMATETC;
        Medium->hGlobal = Path;
        return S_OK;
    }
    STDMETHODIMP GetDataHere(FORMATETC *, STGMEDIUM *) override { return E_NOTIMPL; }
    STDMETHODIMP QueryGetData(FORMATETC *) override { return E_NOTIMPL; }
    STDMETHODIMP GetCanonicalFormatEtc(FORMATETC *, FORMATETC *) override { return E_NOTIMPL; }
    STDMETHODIMP SetData(FORMATETC *, STGMEDIUM *, BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP EnumFormatEtc(DWORD, IEnumFORMATETC **) override { return E_NOTIMPL; }
    STDMETHODIMP DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override { return E_NOTIMPL; }
    STDMETHODIMP DUnadvise(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP EnumDAdvise(IEnumSTATDATA **) override { return E_NOTIMPL; }
};

class HostItems : public HostObject<IShellItemArray>
{
public:
    STDMETHODIMP BindToHandler(IBindCtx *, REFGUID, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP GetPropertyStore(GETPROPERTYSTOREFLAGS, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP GetPropertyDescriptionList(REFPROPERTYKEY, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP GetAttributes(SIATTRIBFLAGS, SFGAOF, SFGAOF *) override { return E_NOTIMPL; }
    STDMETHODIMP GetCount(DWORD *) override { return E_NOTIMPL; }
    STDMETHODIMP GetItemAt(DWORD, IShellItem **) override { return E_NOTIMPL; }
    STDMETHODIMP EnumItems(IEnumShellItems **) override { return E_NOTIMPL; }
};

class HostDelegate : public HostObject<IExecuteCommand>
{
public:
    STDMETHODIMP SetKeyState(DWORD) override { return S_OK; }
    STDMETHODIMP SetParameters(LPCWSTR) override { return S_OK; }
    STDMETHODIMP SetPosition(POINT) override { return S_OK; }
    STDMETHODIMP SetShowWindow(int) override { return S_OK; }
    STDMETHODIMP SetNoShowUI(BOOL) override { return S_OK; }
    STDMETHODIMP SetDirectory(LPCWSTR) override { return S_OK; }
    STDMETHODIMP Execute() override { return S_OK; }
};

class HostHook : public HostObject<IShellExecuteHookW>
{
public:
    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = IsEqualIID(Interface, IID_IShellExecuteHookW) ? this : NULL;
        return *Object ? (AddRef(), S_OK) : E_NOINTERFACE;
    }
    STDMETHODIMP Execute(LPSHELLEXECUTEINFOW Info) override
    {
        HostHooks++;
        if (HostHookResult != S_FALSE)
            Info->hInstApp = HostHookInstance;
        return HostHookResult;
    }
};

/* That of the host library has characters of four bytes */
static size_t HostSpan(PCWSTR Text, PCWSTR Ends)
{
    size_t Count = 0;

    while (Text[Count] && !wcschr(Ends, Text[Count]))
        Count++;
    return Count;
}
#define wcscspn HostSpan

#include "shellexecutewindows.h"

#include "dll/win32/shell32/execute/arguments.cpp"
#include "dll/win32/shell32/execute/association.cpp"
#include "dll/win32/shell32/execute/commandline.cpp"
#include "dll/win32/shell32/execute/dde.cpp"
#include "dll/win32/shell32/execute/execute.cpp"
#include "dll/win32/shell32/execute/exports.cpp"
#include "dll/win32/shell32/execute/link.cpp"
#include "dll/win32/shell32/execute/menuverbs.cpp"
#include "dll/win32/shell32/execute/process.cpp"
#include "dll/win32/shell32/execute/template.cpp"

static CStringW Repeat(WCHAR Character, int Count)
{
    CStringW Text;
    PWSTR Buffer = Text.GetBuffer(Count);

    for (int i = 0; i < Count; i++)
        Buffer[i] = Character;
    Text.ReleaseBufferSetLength(Count);
    return Text;
}

/* One request. The fields that a test does not care about stay empty */
struct HOST_REQUEST : SHELLEXECUTEINFOW
{
    HOST_REQUEST(PCWSTR File, ULONG Mask = 0)
    {
        ZeroMemory(this, sizeof(*this));
        cbSize = sizeof(SHELLEXECUTEINFOW);
        fMask = SEE_MASK_FLAG_NO_UI | Mask;
        lpFile = File;
        nShow = SW_SHOWNORMAL;
    }

    /* Runs it and checks the error, the instance and that nothing is left open */
    BOOL Run(DWORD Error, UINT Instance)
    {
        const UINT Keys = HostOpenKeys, Objects = HostObjects;
        BOOL Started;
        DWORD Found;

        HostResetStart();
        HostLastError = 0;
        Started = ShellExecuteExW(this);
        Found = GetLastError();
        HOST_CHECK_MSG(Started == !Error && (Started || Found == Error) && (UINT)(UINT_PTR)hInstApp == Instance,
                       "%s: %d, error %#x, instance %u instead of error %#x, instance %u",
                       (PCSTR)CStringA(lpFile).Left(80), Started, Found, (UINT)(UINT_PTR)hInstApp, Error, Instance);
        HOST_CHECK_MSG(HostOpenKeys == Keys, "%s: %u keys left open", (PCSTR)CStringA(lpFile).Left(80), HostOpenKeys - Keys);
        HOST_CHECK_MSG(HostObjects == Objects, "%s: %u objects left", (PCSTR)CStringA(lpFile).Left(80), HostObjects - Objects);
        return Started;
    }

    BOOL Run() { return Run(ERROR_SUCCESS, 42); }
};

static void HostCheckText(const CStringW &Found, PCWSTR Expected, const char *What, int Line)
{
    HOST_CHECK_MSG(Found == Expected, "line %d, %s: <%s> instead of <%s>", Line, What, (PCSTR)CStringA(Found).Left(200),
                   (PCSTR)CStringA(Expected).Left(200));
}

#define CHECK_TEXT(Found, Expected) HostCheckText(Found, Expected, #Found, __LINE__)
#define CHECK_LINE(Expected) do { HOST_CHECK(HostStart.Count == 1); CHECK_TEXT(HostStart.CommandLine, Expected); } while (0)

/* Runs all tests, or the one that the command line names */
struct HOST_TEST
{
    const char *Name;
    void (*Run)();
};

template <UINT Count>
static int HostRunTests(const HOST_TEST (&Tests)[Count], int Arguments, char **Values)
{
    for (UINT i = 0; i < Count; i++)
    {
        if (Arguments < 2 || !strcmp(Values[1], Tests[i].Name))
            Tests[i].Run();
    }
    return HOST_CHECK_DONE();
}
