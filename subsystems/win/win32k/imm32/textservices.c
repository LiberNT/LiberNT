/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Connect the input contexts of imm32.dll to the text services framework
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "imm_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(imm);

#define IMM_KEY L"Software\\Microsoft\\Windows NT\\CurrentVersion\\IMM"
#define CTF_KEY L"Software\\Microsoft\\CTF"
#define CTF_SHARED_KEY L"Software\\Microsoft\\CTF\\SystemShared"
#define APP_COMPAT_NO_TEXT_SERVICES 0x100

#define THREAD_STARTED 0x1
#define THREAD_ACTIVE 0x2
#define THREAD_DISABLED 0x4

static DWORD ThreadFlagsIndex = TLS_OUT_OF_INDEXES;
static BOOL ProcessDisabled;
static BOOL Available;
static struct text_services Services;

static DWORD ThreadFlags(void)
{
    DWORD Error = GetLastError();
    DWORD Flags = (DWORD)(ULONG_PTR)TlsGetValue(ThreadFlagsIndex);

    SetLastError(Error);
    return Flags;
}

static void ChangeThreadFlags(DWORD Clear, DWORD Set)
{
    TlsSetValue(ThreadFlagsIndex, (void *)(ULONG_PTR)((ThreadFlags() & ~Clear) | Set));
}

static DWORD ReadSetting(HKEY Root, const WCHAR *Key, const WCHAR *Name, DWORD Default)
{
    DWORD Value, Size = sizeof(Value);

    return RegGetValueW(Root, Key, Name, RRF_RT_REG_DWORD, NULL, &Value, &Size) ? Default : Value;
}

static BOOL LoadFunctions(HMODULE Module)
{
#define LOAD_FUNCPTR(Name)                                                    \
    if (!(Services.Name = (void *)GetProcAddress(Module, #Name)))             \
    {                                                                         \
        WARN("Can't find function %s in the text services IME\n", #Name);     \
        return FALSE;                                                         \
    }

    LOAD_FUNCPTR(CtfImeCreateThreadMgr);
    LOAD_FUNCPTR(CtfImeDestroyThreadMgr);
    LOAD_FUNCPTR(CtfImeCreateInputContext);
    LOAD_FUNCPTR(CtfImeDestroyInputContext);
    LOAD_FUNCPTR(CtfImeSetActiveContextAlways);
    LOAD_FUNCPTR(CtfImeProcessCicHotkey);
    LOAD_FUNCPTR(CtfImeInquireExW);
    LOAD_FUNCPTR(CtfImeSelectEx);
    LOAD_FUNCPTR(CtfImeEscapeEx);
    LOAD_FUNCPTR(CtfImeGetGuidAtom);
    LOAD_FUNCPTR(CtfImeIsGuidMapEnable);
    LOAD_FUNCPTR(ImeConfigure);
    LOAD_FUNCPTR(ImeProcessKey);
    LOAD_FUNCPTR(ImeToAsciiEx);
    LOAD_FUNCPTR(ImeSetCompositionString);
    LOAD_FUNCPTR(NotifyIME);
#undef LOAD_FUNCPTR
    return TRUE;
}

static BOOL WINAPI LoadServices(INIT_ONCE *Once, void *Parameter, void **Context)
{
    WCHAR File[MAX_PATH], Path[MAX_PATH];
    DWORD Size = sizeof(File);
    UINT Length;

    if (ReadSetting(HKEY_LOCAL_MACHINE, IMM_KEY, L"DontLoadCTFIME", 0) ||
        !ReadSetting(HKEY_LOCAL_MACHINE, CTF_SHARED_KEY, L"CUAS", 0) ||
        (NtCurrentTeb()->Peb->AppCompatFlags.QuadPart & APP_COMPAT_NO_TEXT_SERVICES))
    {
        return TRUE;
    }
    if (RegGetValueW(HKEY_LOCAL_MACHINE, IMM_KEY, L"IME File", RRF_RT_REG_SZ, NULL, File, &Size))
        return TRUE;
    Length = GetSystemDirectoryW(Path, ARRAY_SIZE(Path));
    if (!Length || Length + 1 + wcslen(File) >= ARRAY_SIZE(Path))
        return TRUE;
    Path[Length] = '\\';
    wcscpy(Path + Length + 1, File);
    if (!(Services.Module = LoadLibraryW(Path)))
    {
        WARN("Failed to load %s\n", debugstr_w(Path));
        return TRUE;
    }
    if (!(Available = LoadFunctions(Services.Module)))
        FreeLibrary(Services.Module);
    return TRUE;
}

const struct text_services *get_text_services(void)
{
    static INIT_ONCE Once = INIT_ONCE_STATIC_INIT;
    DWORD Error = GetLastError();

    InitOnceExecuteOnce(&Once, LoadServices, NULL, NULL);
    SetLastError(Error);
    return Available ? &Services : NULL;
}

BOOL text_services_attach(void)
{
    return (ThreadFlagsIndex = TlsAlloc()) != TLS_OUT_OF_INDEXES;
}

void text_services_detach(void)
{
    TlsFree(ThreadFlagsIndex);
}

BOOL text_services_active(void)
{
    return (ThreadFlags() & THREAD_ACTIVE) != 0;
}

static BOOL InsideLoader(void)
{
    return RtlIsThreadWithinLoaderCallout() ||
           ((RTL_CRITICAL_SECTION *)NtCurrentTeb()->Peb->LoaderLock)->OwningThread ==
           NtCurrentTeb()->ClientId.UniqueThread;
}

HRESULT text_services_activate(void)
{
    const struct text_services *Table;
    HRESULT Result;

    if ((ThreadFlags() & (THREAD_ACTIVE | THREAD_DISABLED)) || InsideLoader())
        return S_OK;
    if (ProcessDisabled || ReadSetting(HKEY_CURRENT_USER, CTF_KEY, L"Disable Thread Input Manager", 0))
    {
        ChangeThreadFlags(0, THREAD_DISABLED);
        return S_OK;
    }
    if (!CtfImmIsComStartedInThread() || !(Table = get_text_services()))
        return S_OK;
    Result = Table->CtfImeCreateThreadMgr();
    if (Result == S_OK)
        ChangeThreadFlags(0, THREAD_ACTIVE);
    return Result;
}

HRESULT text_services_deactivate(void)
{
    HRESULT Result;

    if (!text_services_active())
        return S_OK;
    Result = Services.CtfImeDestroyThreadMgr();
    if (SUCCEEDED(Result))
        ChangeThreadFlags(THREAD_ACTIVE, 0);
    return Result;
}

BOOL WINAPI text_services_configure(HKL Layout, HWND Window, DWORD Mode, void *Data)
{
    return text_services_active() ? Services.ImeConfigure(Layout, Window, Mode, Data)
                                  : ImeConfigure(Layout, Window, Mode, Data);
}

BOOL WINAPI text_services_process_key(HIMC Context, UINT Key, LPARAM LParam, const BYTE *State)
{
    return text_services_active() ? Services.ImeProcessKey(Context, Key, LParam, State)
                                  : ImeProcessKey(Context, Key, LParam, (BYTE *)State);
}

UINT WINAPI text_services_to_ascii_ex(UINT Key, UINT Scan, const BYTE *State, TRANSMSGLIST *Messages, UINT Flags,
                                      HIMC Context)
{
    return text_services_active() ? Services.ImeToAsciiEx(Key, Scan, State, Messages, Flags, Context)
                                  : ImeToAsciiEx(Key, Scan, (BYTE *)State, Messages, Flags, Context);
}

BOOL WINAPI text_services_set_composition_string(HIMC Context, DWORD Index, const void *Composition,
                                                 DWORD CompositionLength, const void *Reading, DWORD ReadingLength)
{
    if (text_services_active() &&
        Services.ImeSetCompositionString(Context, Index, Composition, CompositionLength, Reading, ReadingLength))
    {
        return TRUE;
    }
    return ImeSetCompositionString(Context, Index, Composition, CompositionLength, Reading, ReadingLength);
}

BOOL WINAPI text_services_notify_ime(HIMC Context, DWORD Action, DWORD Index, DWORD Value)
{
    if (text_services_active())
    {
        if (Services.NotifyIME(Context, Action, Index, Value))
            return TRUE;
        if (Action != NI_COMPOSITIONSTR)
            return FALSE;
    }
    return NotifyIME(Context, Action, Index, Value);
}

BOOL text_services_process_hotkey(HIMC Context, UINT Key, LPARAM LParam)
{
    return CtfImmIsCiceroStartedInThread() && text_services_active() &&
           Services.CtfImeProcessCicHotkey(Context, Key, LParam);
}

BOOL WINAPI CtfImmIsCiceroEnabled(void)
{
    return get_text_services() != NULL;
}

BOOL WINAPI CtfImmIsCiceroStartedInThread(void)
{
    return (ThreadFlags() & THREAD_STARTED) != 0;
}

void WINAPI CtfImmSetCiceroStartInThread(BOOL Started)
{
    ChangeThreadFlags(THREAD_STARTED, Started ? THREAD_STARTED : 0);
}

BOOL WINAPI CtfImmIsTextFrameServiceDisabled(void)
{
    return (ThreadFlags() & THREAD_DISABLED) != 0;
}

BOOL WINAPI ImmDisableTextFrameService(DWORD Thread)
{
    HRESULT Result;

    TRACE("thread %#lx\n", Thread);

    if (Thread == (DWORD)-1)
        ProcessDisabled = TRUE;
    if ((Thread && !ProcessDisabled) || CtfImmIsTextFrameServiceDisabled())
        return TRUE;
    ChangeThreadFlags(0, THREAD_DISABLED);
    if (!text_services_active())
        return TRUE;
    Result = text_services_deactivate();
    if (SUCCEEDED(Result))
        CtfImmCoUninitialize();
    return Result == S_OK;
}

HRESULT WINAPI CtfImmLastEnabledWndDestroy(BOOL Create)
{
    HRESULT Result = Create ? text_services_activate() : text_services_deactivate();

    if (!Create)
        CtfImmCoUninitialize();
    return Result;
}

HRESULT WINAPI TextInputActivate(DWORD Flags, HKL Layout)
{
    TRACE("flags %#lx, layout %p\n", Flags, Layout);

    imm_coinit_thread();
    return text_services_activate();
}

HRESULT WINAPI CtfImmGetGuidAtom(HIMC Context, BYTE Attribute, DWORD *Atom)
{
    if (!Atom)
        return E_FAIL;
    *Atom = 0;
    if (!text_services_active() || IS_IME_HKL(GetKeyboardLayout(0)))
        return E_FAIL;
    return Services.CtfImeGetGuidAtom(Context, Attribute, Atom);
}

BOOL WINAPI CtfImmIsGuidMapEnable(HIMC Context)
{
    if (!NtUserQueryInputContext(Context, NtUserInputContextThreadId))
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    return text_services_active() && !IS_IME_HKL(GetKeyboardLayout(0)) && Services.CtfImeIsGuidMapEnable(Context);
}
