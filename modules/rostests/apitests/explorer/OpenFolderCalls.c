/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a thread that opens a folder window still answers COM calls
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <ndk/rtlfuncs.h>
#include <apitest_iathook.h>
#include <browseui_undoc.h>
#include "boundedchild.h"

/* Only a hang uses up this limit, which turns it into a failure */
#define HANG_LIMIT_MS 30000
#define WM_CALL_IS_POSTED (WM_APP + 1)

static HANDLE Prepared, Go, Posted, WindowReady;
static HWND CallerWindow;
static IStream *Stream;
static DWORD OpeningThread;
static BOOL Opening, CallPosted, Answered, AnsweredWhileOpening, IgnoresCalls;
static HRESULT CallResult = E_PENDING;

static ULONG_PTR RealPostMessageW, RealCreateEventW, RealMsgWaitForMultipleObjects;

static HRESULT STDMETHODCALLTYPE
Object_QueryInterface(IClassFactory *This, REFIID Iid, void **Object)
{
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IClassFactory))
    {
        *Object = This;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE
Object_AddRef(IClassFactory *This)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE
Object_Release(IClassFactory *This)
{
    return 1;
}

static HRESULT STDMETHODCALLTYPE
Object_CreateInstance(IClassFactory *This, IUnknown *Outer, REFIID Iid, void **Object)
{
    Answered = TRUE;
    AnsweredWhileOpening = Opening && !IgnoresCalls;
    if (WindowReady)
        SetEvent(WindowReady);
    *Object = NULL;
    return CLASS_E_CLASSNOTAVAILABLE;
}

static HRESULT STDMETHODCALLTYPE
Object_LockServer(IClassFactory *This, BOOL Lock)
{
    return S_OK;
}

static IClassFactoryVtbl ObjectVtbl = { Object_QueryInterface, Object_AddRef, Object_Release, Object_CreateInstance,
                                        Object_LockServer };
static IClassFactory Object = { &ObjectVtbl };

static LRESULT CALLBACK
CallerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_CALL_IS_POSTED)
    {
        SetEvent(Posted);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
CallerThread(PVOID Parameter)
{
    IClassFactory *Proxy = NULL;
    IUnknown *Instance = NULL;
    HRESULT Initialized = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    CallerWindow = CreateWindowExW(0, L"OpenFolderCaller", NULL, WS_POPUP, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    CallResult = CoGetInterfaceAndReleaseStream(Stream, &IID_IClassFactory, (void **)&Proxy);
    SetEvent(Prepared);
    if (Proxy)
    {
        if (WaitForSingleObject(Go, HANG_LIMIT_MS) == WAIT_OBJECT_0)
            CallResult = IClassFactory_CreateInstance(Proxy, NULL, &IID_IUnknown, (void **)&Instance);
        IClassFactory_Release(Proxy);
    }
    if (CallerWindow)
        DestroyWindow(CallerWindow);
    if (SUCCEEDED(Initialized))
        CoUninitialize();
    return 0;
}

static HANDLE WINAPI
HookCreateEventW(LPSECURITY_ATTRIBUTES Attributes, BOOL Manual, BOOL Set, LPCWSTR Name)
{
    HANDLE Event = ((HANDLE (WINAPI *)(LPSECURITY_ATTRIBUTES, BOOL, BOOL, LPCWSTR))RealCreateEventW)(Attributes, Manual,
                                                                                                  Set, Name);
    DWORD Error = GetLastError();

    if (Event && Name && GetCurrentThreadId() == OpeningThread && !WindowReady)
        DuplicateHandle(GetCurrentProcess(), Event, GetCurrentProcess(), &WindowReady, EVENT_MODIFY_STATE, FALSE, 0);
    SetLastError(Error);
    return Event;
}

static BOOL WINAPI
HookPostMessageW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    DWORD Process;

    if (GetCurrentThreadId() != OpeningThread || Message != WM_EXPLORER_OPEN_NEW_WINDOW || !WindowReady || Opening)
        return ((BOOL (WINAPI *)(HWND, UINT, WPARAM, LPARAM))RealPostMessageW)(Window, Message, wParam, lParam);
    GetWindowThreadProcessId(Window, &Process);
    SHFreeShared((HANDLE)lParam, Process);
    Opening = TRUE;
    /* The caller handles this message only while it waits for the answer to its call */
    if (SendNotifyMessageW(CallerWindow, WM_CALL_IS_POSTED, 0, 0))
    {
        SetEvent(Go);
        CallPosted = WaitForSingleObject(Posted, HANG_LIMIT_MS) == WAIT_OBJECT_0;
    }
    if (!CallPosted)
        SetEvent(WindowReady);
    return TRUE;
}

static DWORD WINAPI
HookMsgWaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Timeout, DWORD Mask)
{
    if (GetCurrentThreadId() == OpeningThread && Opening && !(Mask & QS_POSTMESSAGE))
    {
        IgnoresCalls = TRUE;
        SetEvent(WindowReady);
    }
    return ((DWORD (WINAPI *)(DWORD, const HANDLE *, BOOL, DWORD, DWORD))RealMsgWaitForMultipleObjects)(Count, Handles,
                                                                                                        All, Timeout,
                                                                                                        Mask);
}

static void
OpenFolder(void)
{
    SHELLEXECUTEINFOW Execute = { sizeof(Execute), SEE_MASK_INVOKEIDLIST | SEE_MASK_FLAG_NO_UI };
    WCHAR Folder[MAX_PATH];

    GetWindowsDirectoryW(Folder, _countof(Folder));
    Execute.nShow = SW_SHOWNORMAL;
    Execute.lpIDList = ILCreateFromPathW(Folder);
    ok(Execute.lpIDList != NULL, "The folder has no ID list\n");
    if (!Execute.lpIDList)
        return;
    ok(ShellExecuteExW(&Execute), "The folder was not opened, error %lu\n", GetLastError());
    ILFree(Execute.lpIDList);
    ok(Opening, "The shell was not asked for a folder window\n");
    ok(CallPosted, "The call was not posted to the opening thread\n");
    ok(AnsweredWhileOpening, "The thread that waits for the folder window does not answer COM calls\n");
    Opening = FALSE;
}

static BOOL
CallWhileOpening(void)
{
    APTTYPE Apartment = APTTYPE_CURRENT;
    APTTYPEQUALIFIER Qualifier;
    HANDLE Caller;
    HRESULT Result;
    DWORD Index;

    Result = CoGetApartmentType(&Apartment, &Qualifier);
    ok(Result == S_OK && (Apartment == APTTYPE_STA || Apartment == APTTYPE_MAINSTA),
       "The thread is not in a single-threaded apartment: 0x%08lx, type %d\n", Result, Apartment);
    Result = CoMarshalInterThreadInterfaceInStream(&IID_IClassFactory, (IUnknown *)&Object, &Stream);
    ok(Result == S_OK, "The object could not be marshaled: 0x%08lx\n", Result);
    if (FAILED(Result))
        return TRUE;
    Caller = CreateThread(NULL, 0, CallerThread, NULL, 0, NULL);
    ok(Caller != NULL, "The calling thread was not created, error %lu\n", GetLastError());
    if (!Caller)
    {
        CoReleaseMarshalData(Stream);
        IStream_Release(Stream);
        return TRUE;
    }

    Result = CoWaitForMultipleHandles(0, HANG_LIMIT_MS, 1, &Prepared, &Index);
    ok(Result == S_OK && CallResult == S_OK, "The calling thread got no proxy: 0x%08lx, 0x%08lx\n", Result, CallResult);
    ok(CallerWindow != NULL, "The calling thread has no window\n");
    if (Result == S_OK && CallResult == S_OK && CallerWindow)
        OpenFolder();
    SetEvent(Go);
    Result = CoWaitForMultipleHandles(0, HANG_LIMIT_MS, 1, &Caller, &Index);
    ok(Result == S_OK, "The calling thread did not end: 0x%08lx\n", Result);
    ok(Answered && CallResult == CLASS_E_CLASSNOTAVAILABLE, "The call ended with 0x%08lx\n", CallResult);
    CloseHandle(Caller);
    return Result == S_OK;
}

static BOOL
RunWithHooks(HMODULE Frame)
{
    BOOL CallerEnded = TRUE;

    if (RedirectIat(Frame, "kernel32.dll", "CreateEventW", (ULONG_PTR)HookCreateEventW, &RealCreateEventW) &&
        RedirectIat(Frame, "user32.dll", "PostMessageW", (ULONG_PTR)HookPostMessageW, &RealPostMessageW) &&
        RedirectIat(Frame, "user32.dll", "MsgWaitForMultipleObjects", (ULONG_PTR)HookMsgWaitForMultipleObjects,
                    &RealMsgWaitForMultipleObjects))
    {
        CallerEnded = CallWhileOpening();
    }
    else
    {
        skip("explorerframe.dll does not ask the shell for a folder window this way\n");
    }
    if (!CallerEnded)
        return FALSE;
    if (RealMsgWaitForMultipleObjects)
        RestoreIat(Frame, "user32.dll", "MsgWaitForMultipleObjects", RealMsgWaitForMultipleObjects);
    if (RealPostMessageW)
        RestoreIat(Frame, "user32.dll", "PostMessageW", RealPostMessageW);
    if (RealCreateEventW)
        RestoreIat(Frame, "kernel32.dll", "CreateEventW", RealCreateEventW);
    return TRUE;
}

static void
RunScenario(void)
{
    WNDCLASSW Class = { 0 };
    HMODULE Frame = LoadLibraryW(L"explorerframe.dll");
    HRESULT Initialized;
    BOOL CallerEnded = TRUE;
    ATOM Atom;

    if (!Frame)
    {
        skip("explorerframe.dll is missing\n");
        return;
    }
    OpeningThread = GetCurrentThreadId();
    Initialized = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(Initialized == S_OK, "CoInitializeEx returned 0x%08lx\n", Initialized);
    Class.lpfnWndProc = CallerProc;
    Class.lpszClassName = L"OpenFolderCaller";
    Atom = RegisterClassW(&Class);
    ok(Atom != 0, "The window class was not registered, error %lu\n", GetLastError());
    Prepared = CreateEventW(NULL, TRUE, FALSE, NULL);
    Go = CreateEventW(NULL, TRUE, FALSE, NULL);
    Posted = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Prepared && Go && Posted, "The events were not created, error %lu\n", GetLastError());

    if (SUCCEEDED(Initialized) && Atom && Prepared && Go && Posted)
        CallerEnded = RunWithHooks(Frame);
    /* The calling thread still uses all of this, and the end of the process ends both */
    if (!CallerEnded)
        return;

    if (WindowReady)
        CloseHandle(WindowReady);
    if (Posted)
        CloseHandle(Posted);
    if (Go)
        CloseHandle(Go);
    if (Prepared)
        CloseHandle(Prepared);
    if (Atom)
        UnregisterClassW(Class.lpszClassName, NULL);
    if (SUCCEEDED(Initialized))
        CoUninitialize();
    FreeLibrary(Frame);
}

START_TEST(OpenFolderCalls)
{
    char **Arguments;
    DWORD Failures = 0;

    if (winetest_get_mainargs(&Arguments) > 2)
    {
        RunScenario();
        return;
    }
    if (!GetShellWindow())
    {
        skip("No shell is running\n");
        return;
    }
    ok(RunBoundedChild(L"OpenFolderCalls", L"scenario", 0, 4 * HANG_LIMIT_MS, &Failures), "The scenario did not end\n");
    ok(Failures == 0, "The scenario ended with %lu\n", Failures);
}
