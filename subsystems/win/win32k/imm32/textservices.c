/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Input contexts of IMM programs served by the text services framework
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "imm_private.h"
#include "textservices.h"

WINE_DEFAULT_DEBUG_CHANNEL(imm);

#define TEXT_SERVICES_MODULE L"\\msctfime.ime"
#define TEXT_SERVICES_UI_CLASS L"MSCTFIME UI"

/* The state of a thread, kept in its TLS slot */
#define THREAD_SERVICES_STARTED 0x1 /* msctf has a thread manager in the thread */
#define THREAD_SERVICES_ACTIVE 0x2  /* the input contexts of the thread are served by the module */

BOOLEAN NTAPI RtlIsThreadWithinLoaderCallout(void);

typedef struct _TEXT_SERVICES
{
    HMODULE Module;
    HRESULT (WINAPI *CtfImeInquireExW)(IMEINFO *, WCHAR *, DWORD, HKL);
    HRESULT (WINAPI *CtfImeCreateThreadMgr)(void);
    HRESULT (WINAPI *CtfImeDestroyThreadMgr)(void);
    HRESULT (WINAPI *CtfImeCreateInputContext)(HIMC);
    HRESULT (WINAPI *CtfImeDestroyInputContext)(HIMC);
    HRESULT (WINAPI *CtfImeSetActiveContextAlways)(HIMC, BOOL, HWND, HKL);
    BOOL (WINAPI *CtfImeSelectEx)(HIMC, BOOL, HKL);
    HRESULT (WINAPI *CtfImeProcessCicHotkey)(HIMC, UINT, LPARAM);
    LRESULT (WINAPI *CtfImeDispatchDefImeMessage)(HWND, UINT, WPARAM, LPARAM);
    HRESULT (WINAPI *CtfImeGetGuidAtom)(HIMC, DWORD, DWORD *);
    BOOL (WINAPI *CtfImeIsGuidMapEnable)(HIMC);
    BOOL (WINAPI *ImeProcessKey)(HIMC, UINT, LPARAM, const BYTE *);
    UINT (WINAPI *ImeToAsciiEx)(UINT, UINT, const BYTE *, TRANSMSGLIST *, UINT, HIMC);
    BOOL (WINAPI *NotifyIME)(HIMC, DWORD, DWORD, DWORD);
} TEXT_SERVICES;

static TEXT_SERVICES *TextServices;
static DWORD ThreadStateIndex = TLS_OUT_OF_INDEXES;

static UINT_PTR GetThreadServices(void)
{
    return (UINT_PTR)TlsGetValue(ThreadStateIndex);
}

static void SetThreadServices(UINT_PTR Flag, BOOL Set)
{
    UINT_PTR State = GetThreadServices();

    TlsSetValue(ThreadStateIndex, (void *)(Set ? State | Flag : State & ~Flag));
}

BOOL TextServicesInitialize(void)
{
    ThreadStateIndex = TlsAlloc();
    return ThreadStateIndex != TLS_OUT_OF_INDEXES;
}

void TextServicesUninitialize(void)
{
    TlsFree(ThreadStateIndex);
    ThreadStateIndex = TLS_OUT_OF_INDEXES;
}

/* The module frees what it holds of a thread that ends, in its own notification */
void TextServicesForgetThread(void)
{
    TlsSetValue(ThreadStateIndex, NULL);
}

BOOL TextServicesActive(void)
{
    return (GetThreadServices() & THREAD_SERVICES_ACTIVE) != 0;
}

static BOOL LoadEntry(HMODULE Module, const char *Name, void *Entry)
{
    FARPROC Function = GetProcAddress(Module, Name);

    if (!Function)
        WARN("no %s in the text service module\n", Name);
    memcpy(Entry, &Function, sizeof(Function));
    return Function != NULL;
}

static BOOL LoadTextServices(void)
{
    WCHAR Path[MAX_PATH];
    TEXT_SERVICES *Services;
    UINT Length;

    if (TextServices)
        return TRUE;

    Length = GetSystemDirectoryW(Path, ARRAY_SIZE(Path));
    if (!Length || Length + ARRAY_SIZE(TEXT_SERVICES_MODULE) > ARRAY_SIZE(Path))
        return FALSE;
    wcscpy(Path + Length, TEXT_SERVICES_MODULE);

    Services = calloc(1, sizeof(*Services));
    if (!Services)
        return FALSE;
    Services->Module = LoadLibraryW(Path);
    if (!Services->Module)
    {
        WARN("cannot load %s, error %lu\n", debugstr_w(Path), GetLastError());
        free(Services);
        return FALSE;
    }

#define LOAD_ENTRY(Name) LoadEntry(Services->Module, #Name, &Services->Name)
    if (!LOAD_ENTRY(CtfImeInquireExW) || !LOAD_ENTRY(CtfImeCreateThreadMgr) || !LOAD_ENTRY(CtfImeDestroyThreadMgr) ||
        !LOAD_ENTRY(CtfImeCreateInputContext) || !LOAD_ENTRY(CtfImeDestroyInputContext) ||
        !LOAD_ENTRY(CtfImeSetActiveContextAlways) || !LOAD_ENTRY(CtfImeSelectEx) || !LOAD_ENTRY(CtfImeProcessCicHotkey) ||
        !LOAD_ENTRY(CtfImeDispatchDefImeMessage) || !LOAD_ENTRY(CtfImeGetGuidAtom) || !LOAD_ENTRY(CtfImeIsGuidMapEnable) ||
        !LOAD_ENTRY(ImeProcessKey) || !LOAD_ENTRY(ImeToAsciiEx) || !LOAD_ENTRY(NotifyIME) ||
        InterlockedCompareExchangePointer((void **)&TextServices, Services, NULL) != NULL)
    {
        FreeLibrary(Services->Module);
        free(Services);
    }
#undef LOAD_ENTRY
    return TextServices != NULL;
}

static BOOL HasSid(WELL_KNOWN_SID_TYPE Type)
{
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(Sid);
    BOOL Member = FALSE;

    return CreateWellKnownSid(Type, NULL, Sid, &Size) && CheckTokenMembership(NULL, Sid, &Member) && Member;
}

static BOOL InsideLoader(void)
{
    const TEB *Teb = NtCurrentTeb();
    const RTL_CRITICAL_SECTION *LoaderLock = (const RTL_CRITICAL_SECTION *)Teb->Peb->LoaderLock;

    return RtlIsThreadWithinLoaderCallout() || LoaderLock->OwningThread == Teb->ClientId.UniqueThread;
}

/***********************************************************************
 *      CtfImmIsCiceroEnabled (IMM32.@)
 */
BOOL WINAPI CtfImmIsCiceroEnabled(void)
{
    static LONG Enabled = -1;
    DWORD Value = 0, Size = sizeof(Value);

    if (Enabled < 0)
    {
        RegGetValueW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\CTF\\SystemShared", L"CUAS", RRF_RT_REG_DWORD, NULL,
                     &Value, &Size);
        InterlockedExchange(&Enabled, Value != 0);
    }
    return Enabled;
}

/* Serve the input contexts of the thread; the result tells whether this call has started it */
BOOL TextServicesActivate(void)
{
    if (TextServicesActive() || InsideLoader() || !CtfImmIsCiceroEnabled() || !CtfImmIsComStartedInThread())
        return FALSE;
    if (!HasSid(WinInteractiveSid) && !HasSid(WinLocalSystemSid))
        return FALSE;
    if (!LoadTextServices() || TextServices->CtfImeCreateThreadMgr() != S_OK)
        return FALSE;

    SetThreadServices(THREAD_SERVICES_ACTIVE, TRUE);
    return TRUE;
}

static BOOL CALLBACK ForgetContext(HIMC Context, LPARAM Param)
{
    CLIENTIMC *Client = ImmLockClientImc(Context);

    if (Client)
    {
        Client->bCtfIme = FALSE;
        ImmUnlockClientImc(Client);
    }
    return TRUE;
}

/* The module leaves every input context of the thread, and none may come back to it meanwhile */
BOOL TextServicesDeactivate(void)
{
    if (!TextServicesActive())
        return FALSE;

    SetThreadServices(THREAD_SERVICES_ACTIVE, FALSE);
    TextServices->CtfImeDestroyThreadMgr();
    ImmEnumInputContext(0, ForgetContext, 0);
    return TRUE;
}

void TextServicesAttachContext(HIMC Context, CLIENTIMC *Client)
{
    if (Client->bCtfIme || !TextServicesActive() ||
        NtUserQueryInputContext(Context, NtUserInputContextThreadId) != GetCurrentThreadId())
        return;

    /* The module locks the context, which comes here again */
    Client->bCtfIme = TRUE;
    if (TextServices->CtfImeCreateInputContext(Context) != S_OK)
    {
        Client->bCtfIme = FALSE;
        return;
    }
    TextServicesSelectLayout(Context, GetKeyboardLayout(0));
}

void TextServicesDetachContext(HIMC Context, CLIENTIMC *Client)
{
    if (!Client->bCtfIme || !TextServicesActive())
        return;

    TextServices->CtfImeDestroyInputContext(Context);
    Client->bCtfIme = FALSE;
}

void TextServicesSelectLayout(HIMC Context, HKL Layout)
{
    if (TextServicesActive())
        TextServices->CtfImeSelectEx(Context, TRUE, Layout);
}

void TextServicesSetActiveContext(HIMC Context, BOOL Active, HWND Window)
{
    if (TextServicesActive())
        TextServices->CtfImeSetActiveContextAlways(Context, Active, Window, GetKeyboardLayout(0));
}

BOOL TextServicesProcessKey(HIMC Context, UINT VirtualKey, LPARAM KeyData, const BYTE *KeyState)
{
    return TextServicesActive() && TextServices->ImeProcessKey(Context, VirtualKey, KeyData, KeyState);
}

BOOL TextServicesProcessHotKey(HIMC Context, UINT VirtualKey, LPARAM KeyData)
{
    return TextServicesActive() && CtfImmIsCiceroStartedInThread() &&
           TextServices->CtfImeProcessCicHotkey(Context, VirtualKey, KeyData) != 0;
}

UINT TextServicesTranslateKey(HIMC Context, UINT VirtualKey, UINT ScanCode, const BYTE *KeyState, TRANSMSGLIST *Messages)
{
    if (!TextServicesActive())
        return 0;
    return TextServices->ImeToAsciiEx(VirtualKey, ScanCode, KeyState, Messages, 0, Context);
}

BOOL TextServicesNotify(HIMC Context, DWORD Action, DWORD Index, DWORD Value)
{
    return TextServicesActive() && TextServices->NotifyIME(Context, Action, Index, Value);
}

DWORD TextServicesProperty(HKL Layout)
{
    WCHAR Class[64];
    IMEINFO Info;

    memset(&Info, 0, sizeof(Info));
    if (!TextServicesActive() || FAILED(TextServices->CtfImeInquireExW(&Info, Class, 0, Layout)))
        return 0;
    return Info.fdwProperty;
}

HMODULE TextServicesUiClass(const WCHAR **Class)
{
    if (!TextServicesActive())
        return NULL;
    *Class = TEXT_SERVICES_UI_CLASS;
    return TextServices->Module;
}

/***********************************************************************
 *      CtfImmIsCiceroStartedInThread (IMM32.@)
 */
BOOL WINAPI CtfImmIsCiceroStartedInThread(void)
{
    return (GetThreadServices() & THREAD_SERVICES_STARTED) != 0;
}

/***********************************************************************
 *      CtfImmSetCiceroStartInThread (IMM32.@)
 */
void WINAPI CtfImmSetCiceroStartInThread(BOOL Started)
{
    SetThreadServices(THREAD_SERVICES_STARTED, Started);
}

/***********************************************************************
 *      CtfImmTIMActivate (IMM32.@)
 */
HRESULT WINAPI TextInputActivate(HKL Layout, DWORD Flags)
{
    TRACE("layout %p, flags %#lx\n", Layout, Flags);

    /* TODO: the flags of a thread manager that a program asks for itself */
    ImmStartTextServices();
    return S_OK;
}

/***********************************************************************
 *      CtfImmLastEnabledWndDestroy (IMM32.@)
 */
HRESULT WINAPI CtfImmLastEnabledWndDestroy(BOOL Create)
{
    if (Create)
        ImmStartTextServices();
    else
        ImmStopTextServices();
    return S_OK;
}

/***********************************************************************
 *      CtfImmDispatchDefImeMessage (IMM32.@)
 */
LRESULT WINAPI CtfImmDispatchDefImeMessage(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (!TextServicesActive() || InsideLoader())
        return 0;
    return TextServices->CtfImeDispatchDefImeMessage(Window, Message, WParam, LParam);
}

/***********************************************************************
 *      CtfImmGetGuidAtom (IMM32.@)
 */
HRESULT WINAPI CtfImmGetGuidAtom(HIMC Context, BYTE Attribute, DWORD *Atom)
{
    if (!Atom)
        return E_FAIL;
    *Atom = 0;
    if (!Context || !TextServicesActive())
        return E_FAIL;
    return TextServices->CtfImeGetGuidAtom(Context, Attribute, Atom);
}

/***********************************************************************
 *      CtfImmIsGuidMapEnable (IMM32.@)
 */
BOOL WINAPI CtfImmIsGuidMapEnable(HIMC Context)
{
    if (!NtUserQueryInputContext(Context, NtUserInputContextThreadId))
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    return TextServicesActive() && TextServices->CtfImeIsGuidMapEnable(Context);
}
