/*
 * PROJECT:     LiberNT Disk Cleanup
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Loads, scans and runs the registered cleanup handlers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cleanmgr.h"

#define DEFAULT_PRIORITY 200
#define VOLUME_CACHES L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VolumeCaches"

typedef struct _REQUEST
{
    PCLEANUP_ROUTINE Routine;
    PCLEANUP Cleanup;
    PVOID Context;
    HWND Window;
} REQUEST, *PREQUEST;

typedef struct _PROGRESS_SINK
{
    IEmptyVolumeCacheCallBack Interface;
    PCLEANUP Cleanup;
    DWORD LastTick;
} PROGRESS_SINK, *PPROGRESS_SINK;

static HANDLE Thread;
static DWORD ThreadId;

/* The handlers are apartment threaded, so one thread makes every call to them until they are released */
static DWORD WINAPI
HandlerThread(PVOID Ready)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    MSG Message;

    PeekMessageW(&Message, NULL, WM_USER, WM_USER, PM_NOREMOVE);
    SetEvent(Ready);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
    {
        if (!Message.hwnd && Message.message == WM_APP)
        {
            PREQUEST Request = (PREQUEST)Message.lParam;

            Request->Routine(Request->Cleanup, Request->Context);
            if (Request->Window)
                PostMessageW(Request->Window, WM_CLEANUP_DONE, 0, (LPARAM)Request->Context);
            HeapFree(GetProcessHeap(), 0, Request);
            continue;
        }
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
    if (SUCCEEDED(hr))
        CoUninitialize();
    return 0;
}

BOOL
StartHandlerThread(VOID)
{
    HANDLE Ready = CreateEventW(NULL, TRUE, FALSE, NULL);

    if (!Ready)
        return FALSE;
    Thread = CreateThread(NULL, 0, HandlerThread, Ready, 0, &ThreadId);
    if (Thread)
        WaitForSingleObject(Ready, INFINITE);
    CloseHandle(Ready);
    return Thread != NULL;
}

VOID
StopHandlerThread(VOID)
{
    PostThreadMessageW(ThreadId, WM_QUIT, 0, 0);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

BOOL
QueueToHandlers(PCLEANUP_ROUTINE Routine, PCLEANUP Cleanup, PVOID Context)
{
    PREQUEST Request = HeapAlloc(GetProcessHeap(), 0, sizeof(*Request));

    if (!Request)
        return FALSE;
    Request->Routine = Routine;
    Request->Cleanup = Cleanup;
    Request->Context = Context;
    Request->Window = Cleanup->Window;
    if (PostThreadMessageW(ThreadId, WM_APP, 0, (LPARAM)Request))
        return TRUE;
    HeapFree(GetProcessHeap(), 0, Request);
    return FALSE;
}

static HRESULT STDMETHODCALLTYPE
Callback_QueryInterface(IEmptyVolumeCacheCallBack *This, REFIID Iid, PVOID *Object)
{
    if (!Object)
        return E_POINTER;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IEmptyVolumeCacheCallBack))
    {
        *Object = This;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

/* It lives on the stack of the call it is passed to */
static ULONG STDMETHODCALLTYPE
Callback_AddRef(IEmptyVolumeCacheCallBack *This)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE
Callback_Release(IEmptyVolumeCacheCallBack *This)
{
    return 1;
}

static HRESULT
CallbackResult(PCLEANUP Cleanup)
{
    return ReadAcquire(&Cleanup->Cancelled) ? E_ABORT : S_OK;
}

static HRESULT STDMETHODCALLTYPE
Callback_ScanProgress(IEmptyVolumeCacheCallBack *This, DWORDLONG Used, DWORD Flags, LPCWSTR Status)
{
    return CallbackResult(CONTAINING_RECORD(This, PROGRESS_SINK, Interface)->Cleanup);
}

static HRESULT STDMETHODCALLTYPE
Callback_PurgeProgress(IEmptyVolumeCacheCallBack *This, DWORDLONG Freed, DWORDLONG Left, DWORD Flags, LPCWSTR Status)
{
    PPROGRESS_SINK Callback = CONTAINING_RECORD(This, PROGRESS_SINK, Interface);
    PCLEANUP Cleanup = Callback->Cleanup;
    DWORD Now = GetTickCount();

    if (Cleanup->Total && Now - Callback->LastTick >= 50)
    {
        ULONGLONG Done = min(Cleanup->Done + Freed, Cleanup->Total);

        Callback->LastTick = Now;
        PostMessageW(Cleanup->Window, WM_CLEANUP_PROGRESS, (WPARAM)((double)Done * 1000 / Cleanup->Total), 0);
    }
    return CallbackResult(Cleanup);
}

static const IEmptyVolumeCacheCallBackVtbl CallbackVtbl =
{
    Callback_QueryInterface,
    Callback_AddRef,
    Callback_Release,
    Callback_ScanProgress,
    Callback_PurgeProgress
};

static VOID
InitializeCallback(PPROGRESS_SINK Callback, PCLEANUP Cleanup)
{
    Callback->Interface.lpVtbl = (IEmptyVolumeCacheCallBackVtbl *)&CallbackVtbl;
    Callback->Cleanup = Cleanup;
    Callback->LastTick = GetTickCount();
}

static PWSTR
ReadString(HKEY Key, PCWSTR Name)
{
    DWORD Size = 0;
    PWSTR Text;

    if (RegGetValueW(Key, NULL, Name, RRF_RT_REG_SZ, NULL, NULL, &Size) != ERROR_SUCCESS)
        return NULL;
    /* The size of an expandable string is a guess until it has been expanded */
    Size += MAX_PATH * sizeof(WCHAR);
    Text = CoTaskMemAlloc(Size);
    if (Text && RegGetValueW(Key, NULL, Name, RRF_RT_REG_SZ, NULL, Text, &Size) != ERROR_SUCCESS)
    {
        CoTaskMemFree(Text);
        Text = NULL;
    }
    return Text;
}

static DWORD
ReadNumber(HKEY Key, PCWSTR Name, DWORD Default)
{
    DWORD Value, Size = sizeof(Value);

    if (RegGetValueW(Key, NULL, Name, RRF_RT_DWORD, NULL, &Value, &Size) != ERROR_SUCCESS || Size != sizeof(Value))
        return Default;
    return Value;
}

/* A text the handler did not give comes from its property bag, and without one from the registry */
static VOID
CompleteText(PWSTR *Text, IPropertyBag *Bag, HKEY Key, PCWSTR Name)
{
    WCHAR Resolved[1024];
    VARIANT Value;
    PWSTR Found = NULL;

    if (*Text)
        return;
    if (Bag)
    {
        VariantInit(&Value);
        V_VT(&Value) = VT_BSTR;
        V_BSTR(&Value) = NULL;
        if (IPropertyBag_Read(Bag, Name, &Value, NULL) == S_OK && V_VT(&Value) == VT_BSTR && V_BSTR(&Value))
            SHStrDupW(V_BSTR(&Value), &Found);
        VariantClear(&Value);
    }
    if (!Found)
        Found = ReadString(Key, Name);
    if (Found && Found[0] == L'@' && SUCCEEDED(SHLoadIndirectString(Found, Resolved, _countof(Resolved), NULL)))
    {
        CoTaskMemFree(Found);
        Found = NULL;
        SHStrDupW(Resolved, &Found);
    }
    *Text = Found;
}

static HICON
LoadHandlerIcon(HKEY Key, PCWSTR Class)
{
    WCHAR Path[MAX_PATH + 64];
    PWSTR Text;
    HICON Icon = NULL;

    Text = ReadString(Key, L"IconPath");
    if (!Text)
    {
        HKEY IconKey;

        StringCchPrintfW(Path, _countof(Path), L"CLSID\\%s\\DefaultIcon", Class);
        if (RegOpenKeyExW(HKEY_CLASSES_ROOT, Path, 0, KEY_READ, &IconKey) == ERROR_SUCCESS)
        {
            Text = ReadString(IconKey, NULL);
            RegCloseKey(IconKey);
        }
    }
    if (Text)
    {
        INT Index = PathParseIconLocationW(Text);

        ExtractIconExW(Text, Index, NULL, &Icon, 1);
        CoTaskMemFree(Text);
    }
    if (!Icon)
    {
        SHFILEINFOW Info;

        if (SHGetFileInfoW(L"file", FILE_ATTRIBUTE_NORMAL, &Info, sizeof(Info),
                           SHGFI_ICON | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES))
        {
            Icon = Info.hIcon;
        }
    }
    return Icon;
}

static VOID
FreeHandler(PHANDLER Handler)
{
    if (Handler->Cache)
        IEmptyVolumeCache_Release(Handler->Cache);
    CoTaskMemFree(Handler->Name);
    CoTaskMemFree(Handler->Description);
    CoTaskMemFree(Handler->Button);
    if (Handler->Icon)
        DestroyIcon(Handler->Icon);
    if (Handler->Key)
        RegCloseKey(Handler->Key);
}

static HRESULT
InitializeHandler(PCLEANUP Cleanup, PHANDLER Handler)
{
    IEmptyVolumeCache2 *Cache2;
    IPropertyBag *Bag = NULL;
    PWSTR Class, BagClass;
    CLSID Clsid;
    HRESULT hr;

    Class = ReadString(Handler->Key, NULL);
    if (!Class)
        return E_FAIL;
    hr = CLSIDFromString(Class, &Clsid);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(&Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IEmptyVolumeCache, (PVOID *)&Handler->Cache);
    if (FAILED(hr))
    {
        CoTaskMemFree(Class);
        return hr;
    }

    Handler->Flags = Cleanup->Mode;
    if (SUCCEEDED(IEmptyVolumeCache_QueryInterface(Handler->Cache, &IID_IEmptyVolumeCache2, (PVOID *)&Cache2)))
    {
        hr = IEmptyVolumeCache2_InitializeEx(Cache2, Handler->Key, Cleanup->Root, Handler->KeyName, &Handler->Name,
                                             &Handler->Description, &Handler->Button, &Handler->Flags);
        IEmptyVolumeCache2_Release(Cache2);
    }
    else
    {
        hr = IEmptyVolumeCache_Initialize(Handler->Cache, Handler->Key, Cleanup->Root, &Handler->Name,
                                          &Handler->Description, &Handler->Flags);
    }
    if (hr != S_OK)
    {
        CoTaskMemFree(Class);
        return FAILED(hr) ? hr : E_ABORT;
    }

    BagClass = ReadString(Handler->Key, L"PropertyBag");
    if (BagClass)
    {
        if (SUCCEEDED(CLSIDFromString(BagClass, &Clsid)))
            CoCreateInstance(&Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IPropertyBag, (PVOID *)&Bag);
        CoTaskMemFree(BagClass);
    }
    CompleteText(&Handler->Name, Bag, Handler->Key, L"Display");
    CompleteText(&Handler->Description, Bag, Handler->Key, L"Description");
    CompleteText(&Handler->Button, Bag, Handler->Key, L"AdvancedButtonText");
    if (Bag)
        IPropertyBag_Release(Bag);
    if (!Handler->Name)
        SHStrDupW(Handler->KeyName, &Handler->Name);
    Handler->Icon = LoadHandlerIcon(Handler->Key, Class);
    CoTaskMemFree(Class);
    return Handler->Name ? S_OK : E_OUTOFMEMORY;
}

static VOID
StateName(PCLEANUP Cleanup, PWSTR Name, SIZE_T Size)
{
    if (Cleanup->Profile == NO_PROFILE)
        StringCchCopyW(Name, Size, L"StateFlags");
    else
    {
        /* Four digits, whatever the number: 70000 is stored as 7000 */
        StringCchPrintfW(Name, Size, L"StateFlags%04lu", Cleanup->Profile);
        Name[_countof(L"StateFlags") - 1 + 4] = UNICODE_NULL;
    }
}

static BOOL
IsSelected(PCLEANUP Cleanup, HKEY Key, DWORD Flags)
{
    BOOL Automatic = Cleanup->Profile != NO_PROFILE;
    WCHAR Name[32];
    DWORD State;

    if (Cleanup->Mode & EVCF_OUTOFDISKSPACE)
        return TRUE;
    StateName(Cleanup, Name, _countof(Name));
    State = ReadNumber(Key, Name, MAXDWORD);
    if (State == MAXDWORD && Automatic && !(Cleanup->Mode & EVCF_SETTINGSMODE))
        return FALSE;
    if (State == MAXDWORD)
        return (Flags & (Automatic ? EVCF_ENABLEBYDEFAULT_AUTO : EVCF_ENABLEBYDEFAULT)) != 0;
    return (State & (Automatic ? 2 : 1)) != 0;
}

VOID
SaveSelection(PCLEANUP Cleanup)
{
    WCHAR Name[32];
    ULONG i;

    StateName(Cleanup, Name, _countof(Name));
    for (i = 0; i < Cleanup->Count; i++)
    {
        PHANDLER Handler = &Cleanup->Handlers[i];
        DWORD State = Handler->Selected ? (Cleanup->Profile == NO_PROFILE ? 1 : 2) : 0;

        RegSetValueExW(Handler->Key, Name, 0, REG_DWORD, (const BYTE *)&State, sizeof(State));
    }
}

/* The lower priority is listed first, and equal ones stay in the order of their keys.
 * A profile runs in the order of the keys, as on Windows 11 */
static VOID
InsertHandler(PCLEANUP Cleanup, const HANDLER *Handler)
{
    BOOL Sort = Cleanup->Profile == NO_PROFILE || (Cleanup->Mode & EVCF_SETTINGSMODE);
    ULONG i;

    for (i = Cleanup->Count; Sort && i && Cleanup->Handlers[i - 1].Priority > Handler->Priority; i--)
        Cleanup->Handlers[i] = Cleanup->Handlers[i - 1];
    Cleanup->Handlers[i] = *Handler;
    Cleanup->Count++;
}

static BOOL
IsUpgradeLeftover(PCWSTR KeyName)
{
    static const PCWSTR Names[] =
    {
        L"Previous Installations",
        L"Temporary Setup Files",
        L"Upgrade Discarded Files",
        L"Windows ESD installation files",
        L"Windows Upgrade Log Files"
    };
    ULONG i;

    for (i = 0; i < _countof(Names); i++)
        if (!_wcsicmp(KeyName, Names[i]))
            return TRUE;
    return FALSE;
}

VOID
LoadHandlers(PCLEANUP Cleanup, PVOID Context)
{
    BOOL Settings = (Cleanup->Mode & EVCF_SETTINGSMODE) != 0;
    DWORD Subkeys = 0, i;
    PROGRESS_SINK Callback;
    HKEY Caches;

    InitializeCallback(&Callback, Cleanup);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, VOLUME_CACHES, 0, KEY_READ, &Caches) != ERROR_SUCCESS)
        return;
    RegQueryInfoKeyW(Caches, NULL, NULL, NULL, &Subkeys, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    Cleanup->Handlers = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, max(Subkeys, 1) * sizeof(HANDLER));

    for (i = 0; Cleanup->Handlers && i < Subkeys && !ReadAcquire(&Cleanup->Cancelled); i++)
    {
        HANDLER Handler = { { 0 } };
        DWORD Length = _countof(Handler.KeyName);
        HRESULT hr;

        if (RegEnumKeyExW(Caches, i, Handler.KeyName, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            continue;
        /* This entry belongs to the storage settings: it would delete what the user downloaded */
        if (!_wcsicmp(Handler.KeyName, L"DownloadsFolder"))
            continue;
        if (Cleanup->UpgradeOnly && !IsUpgradeLeftover(Handler.KeyName))
            continue;
        if (RegOpenKeyExW(Caches, Handler.KeyName, 0, KEY_READ | KEY_SET_VALUE, &Handler.Key) != ERROR_SUCCESS &&
            RegOpenKeyExW(Caches, Handler.KeyName, 0, KEY_READ, &Handler.Key) != ERROR_SUCCESS)
        {
            continue;
        }

        hr = InitializeHandler(Cleanup, &Handler);
        if (hr == S_OK && !Settings)
        {
            if (Cleanup->Window)
            {
                PWSTR Name = StrDupW(Handler.Name);

                if (Name && !PostMessageW(Cleanup->Window, WM_CLEANUP_HANDLER, 0, (LPARAM)Name))
                    LocalFree(Name);
            }
            hr = IEmptyVolumeCache_GetSpaceUsed(Handler.Cache, &Handler.Size, &Callback.Interface);
            if (FAILED(hr))
                Handler.Size = 0;
            hr = !Handler.Size && (Handler.Flags & EVCF_DONTSHOWIFZERO) ? S_FALSE : S_OK;
        }
        if (Cleanup->Window)
            PostMessageW(Cleanup->Window, WM_CLEANUP_PROGRESS, (i + 1) * 1000 / Subkeys, 0);
        if (hr != S_OK)
        {
            DWORD Flags = 0;

            if (Handler.Cache)
                IEmptyVolumeCache_Deactivate(Handler.Cache, &Flags);
            FreeHandler(&Handler);
            continue;
        }
        Handler.Priority = ReadNumber(Handler.Key, L"Priority", DEFAULT_PRIORITY);
        Handler.Selected = Cleanup->UpgradeOnly || IsSelected(Cleanup, Handler.Key, Handler.Flags);
        InsertHandler(Cleanup, &Handler);
    }
    RegCloseKey(Caches);
}

static VOID
RunCommand(HKEY Key, PCWSTR Name)
{
    PWSTR Command = ReadString(Key, Name);
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;

    if (!Command)
        return;
    Startup.dwFlags = STARTF_USESHOWWINDOW;
    Startup.wShowWindow = SW_HIDE;
    if (CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    CoTaskMemFree(Command);
}

static VOID
RemoveRegistration(PCWSTR KeyName)
{
    HKEY Caches;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, VOLUME_CACHES, 0, KEY_ALL_ACCESS, &Caches) != ERROR_SUCCESS)
        return;
    RegDeleteTreeW(Caches, KeyName);
    RegCloseKey(Caches);
}

VOID
PurgeHandlers(PCLEANUP Cleanup, PVOID Context)
{
    PROGRESS_SINK Callback;
    ULONG i;

    InitializeCallback(&Callback, Cleanup);
    Cleanup->Total = Cleanup->Done = 0;
    for (i = 0; i < Cleanup->Count; i++)
        if (Cleanup->Handlers[i].Selected)
            Cleanup->Total += Cleanup->Handlers[i].Size;

    for (i = 0; i < Cleanup->Count && !ReadAcquire(&Cleanup->Cancelled); i++)
    {
        PHANDLER Handler = &Cleanup->Handlers[i];
        DWORD Flags = 0;

        if (!Handler->Selected)
            continue;
        if (Cleanup->Window)
        {
            PWSTR Name = StrDupW(Handler->Name);

            if (Name && !PostMessageW(Cleanup->Window, WM_CLEANUP_HANDLER, 0, (LPARAM)Name))
                LocalFree(Name);
        }
        RunCommand(Handler->Key, L"PreCleanupString");
        IEmptyVolumeCache_Purge(Handler->Cache, Handler->Size, &Callback.Interface);
        RunCommand(Handler->Key, L"CleanupString");
        Handler->Purged = TRUE;
        IEmptyVolumeCache_Deactivate(Handler->Cache, &Flags);
        if (Flags & EVCF_REMOVEFROMLIST)
            RemoveRegistration(Handler->KeyName);
        Cleanup->Done += Handler->Size;
        if (Cleanup->Window && Cleanup->Total)
            PostMessageW(Cleanup->Window, WM_CLEANUP_PROGRESS,
                         (WPARAM)((double)Cleanup->Done * 1000 / Cleanup->Total), 0);
    }
}

VOID
ShowHandlerFiles(PCLEANUP Cleanup, PVOID Context)
{
    PHANDLER Handler = Context;
    PROGRESS_SINK Callback;

    InitializeCallback(&Callback, Cleanup);
    if (IEmptyVolumeCache_ShowProperties(Handler->Cache, Cleanup->Window) == S_OK)
        IEmptyVolumeCache_GetSpaceUsed(Handler->Cache, &Handler->Size, &Callback.Interface);
}

VOID
UnloadHandlers(PCLEANUP Cleanup, PVOID Context)
{
    ULONG i;

    for (i = 0; i < Cleanup->Count; i++)
    {
        DWORD Flags = 0;

        if (!Cleanup->Handlers[i].Purged)
            IEmptyVolumeCache_Deactivate(Cleanup->Handlers[i].Cache, &Flags);
        FreeHandler(&Cleanup->Handlers[i]);
    }
    if (Cleanup->Handlers)
        HeapFree(GetProcessHeap(), 0, Cleanup->Handlers);
    Cleanup->Handlers = NULL;
    Cleanup->Count = 0;
}

VOID
SignalDone(PCLEANUP Cleanup, PVOID Context)
{
    SetEvent(Context);
}
