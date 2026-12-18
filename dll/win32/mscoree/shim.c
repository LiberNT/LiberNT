/*
 * PROJECT:     LiberNT .NET Framework shim
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Load the installed .NET runtime and bind the shim exports to it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shim.h"

#include <winreg.h>
#include <winuser.h>
#include <objbase.h>
#include <strsafe.h>
#include <rpcproxy.h>

#define NDEBUG
#include <debug.h>

static const MSCOREE_ENTRY MscoreeEntries[MSCOREE_ORDINAL_LIMIT] =
{
#define MSCOREE_EXPORT(Name, Ordinal, StackBytes, Kind) [Ordinal] = { #Name, StackBytes, MSCOREE_KIND_##Kind },
#include "exports.h"
#undef MSCOREE_EXPORT
};

typedef VOID (WINAPI *MSCOREE_STARTED_CALLBACK)(VOID);
typedef VOID (WINAPI *MSCOREE_VERSION_CALLBACK)(PCWSTR Version);
typedef VOID (WINAPI *MSCOREE_REGISTER_CALLBACKS)(MSCOREE_STARTED_CALLBACK Started, MSCOREE_VERSION_CALLBACK Version);
typedef VOID (WINAPI *MSCOREE_REGISTER_CLEANUP)(MSCOREE_STARTED_CALLBACK Started);
typedef VOID (WINAPI *MSCOREE_SET_INSTANCE)(HINSTANCE Instance);
typedef BOOL (WINAPI *MSCOREE_MONO_INSTALLED)(VOID);
typedef VOID (WINAPI *MSCOREE_ON_DLLMAIN)(HMODULE Runtime, DWORD Reason, PVOID Reserved);

static PVOID volatile MscoreeTargets[MSCOREE_ORDINAL_LIMIT];
static HMODULE volatile MscoreeRuntime;
static MSCOREE_ON_DLLMAIN MscoreeOnDllMain;
static CRITICAL_SECTION MscoreeLock;
static HINSTANCE MscoreeInstance;
static LONG volatile MscoreeRuntimeStarted;
static PWSTR volatile MscoreeRuntimeVersion;

static PCWSTR MscoreeInstallRootValue(VOID)
{
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(NtCurrentPeb()->ImageBaseAddress);

    if (Headers && Headers->FileHeader.Machine == IMAGE_FILE_MACHINE_ARM64)
        return L"InstallRootArm64";
    return L"InstallRoot";
}

static VOID WINAPI MscoreeStartedCallback(VOID)
{
    InterlockedExchange(&MscoreeRuntimeStarted, TRUE);
}

static VOID WINAPI MscoreeVersionCallback(PCWSTR Version)
{
    SIZE_T Size;
    PWSTR Copy, Previous;

    if (!Version)
        return;
    Size = (wcslen(Version) + 1) * sizeof(WCHAR);
    Copy = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Copy)
        return;
    RtlCopyMemory(Copy, Version, Size);
    /* TODO: nothing in the shim consumes the reported runtime version yet */
    Previous = InterlockedExchangePointer((PVOID volatile *)&MscoreeRuntimeVersion, Copy);
    if (Previous)
        HeapFree(GetProcessHeap(), 0, Previous);
}

static BOOL MscoreeRegisterRuntime(HMODULE Module)
{
    MSCOREE_REGISTER_CALLBACKS Register;
    MSCOREE_REGISTER_CLEANUP RegisterCleanup;
    MSCOREE_SET_INSTANCE SetInstance;

    Register = (MSCOREE_REGISTER_CALLBACKS)GetProcAddress(Module, "RegisterShimImplCallback");
    RegisterCleanup = (MSCOREE_REGISTER_CLEANUP)GetProcAddress(Module, "RegisterShimImplCleanupCallback");
    SetInstance = (MSCOREE_SET_INSTANCE)GetProcAddress(Module, "SetShellShimInstance");
    if (!Register && !RegisterCleanup)
        return FALSE;

    if (SetInstance)
        SetInstance(MscoreeInstance);
    if (Register)
        Register(MscoreeStartedCallback, MscoreeVersionCallback);
    else
        RegisterCleanup(MscoreeStartedCallback);
    MscoreeOnDllMain = (MSCOREE_ON_DLLMAIN)GetProcAddress(Module, "OnShimDllMainCalled");
    return TRUE;
}

static BOOL MscoreeGetRuntimePath(PWSTR Path, DWORD Count)
{
    DWORD Size = Count * sizeof(WCHAR);
    SIZE_T Length;

    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\.NETFramework", MscoreeInstallRootValue(),
                     RRF_RT_REG_SZ, NULL, Path, &Size) != ERROR_SUCCESS)
    {
        return FALSE;
    }
    Length = wcslen(Path);
    if (Length && Path[Length - 1] != L'\\' && FAILED(StringCchCatW(Path, Count, L"\\")))
        return FALSE;
    return SUCCEEDED(StringCchCatW(Path, Count, MSCOREE_RUNTIME_VERSION L"\\mscoreei.dll"));
}

static HMODULE MscoreeLoadFramework(PCWSTR Path)
{
    HMODULE Module;

    Module = LoadLibraryExW(Path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!Module)
        DPRINT1("The .NET Framework runtime %S cannot be loaded (error %lu)\n", Path, GetLastError());
    return Module;
}

static HMODULE MscoreeLoadMono(VOID)
{
    MSCOREE_MONO_INSTALLED IsInstalled;
    HMODULE Module;

    Module = LoadLibraryExW(L"monohost.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!Module)
        return NULL;
    IsInstalled = (MSCOREE_MONO_INSTALLED)GetProcAddress(Module, "MonoHostIsInstalled");
    ASSERT(IsInstalled != NULL);
    if (IsInstalled && IsInstalled())
        return Module;
    FreeLibrary(Module);
    return NULL;
}

static BOOL MscoreePin(VOID)
{
    HMODULE Self;

    return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                              (PCWSTR)MscoreeInstance, &Self);
}

static HMODULE MscoreeLoadRuntime(VOID)
{
    WCHAR Path[MAX_PATH];
    HMODULE Module, Published;
    BOOL Framework, Registered = FALSE;

    Module = ReadPointerAcquire((PVOID volatile *)&MscoreeRuntime);
    if (Module)
        return Module;

    Framework = MscoreeGetRuntimePath(Path, RTL_NUMBER_OF(Path)) &&
                GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
    Module = Framework ? MscoreeLoadFramework(Path) : MscoreeLoadMono();
    if (!Module)
        return NULL;

    EnterCriticalSection(&MscoreeLock);
    Published = MscoreeRuntime;
    if (!Published && (Framework ? MscoreeRegisterRuntime(Module) : MscoreePin()))
    {
        WritePointerRelease((PVOID volatile *)&MscoreeRuntime, Module);
        Published = Module;
        Registered = TRUE;
    }
    LeaveCriticalSection(&MscoreeLock);

    if (!Registered)
        FreeLibrary(Module);
    ASSERT(!Published || Published == ReadPointerAcquire((PVOID volatile *)&MscoreeRuntime));
    return Published;
}

static VOID MscoreeShowComponents(VOID)
{
    typedef HINSTANCE (WINAPI *MSCOREE_SHELL_EXECUTE)(HWND, PCWSTR, PCWSTR, PCWSTR, PCWSTR, INT);
    MSCOREE_SHELL_EXECUTE Execute;
    WCHAR Path[MAX_PATH];
    BOOL Wow64 = FALSE;
    HMODULE Shell;
    UINT Length;

    Length = GetWindowsDirectoryW(Path, RTL_NUMBER_OF(Path));
    if (!Length || Length >= RTL_NUMBER_OF(Path))
        return;
    IsWow64Process(GetCurrentProcess(), &Wow64);
    if (FAILED(StringCchCatW(Path, RTL_NUMBER_OF(Path),
                             Wow64 ? L"\\Sysnative\\oobe\\oobe.exe" : L"\\System32\\oobe\\oobe.exe")))
    {
        return;
    }
    Shell = LoadLibraryExW(L"shell32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    Execute = Shell ? (MSCOREE_SHELL_EXECUTE)GetProcAddress(Shell, "ShellExecuteW") : NULL;
    if (!Execute || (INT_PTR)Execute(NULL, L"runas", Path, L"/components", NULL, SW_SHOWNORMAL) <= 32)
        DPRINT1("The component list %S did not open (error %lu)\n", Path, GetLastError());
}

static INT WINAPI MscoreeExeMainWithoutRuntime(VOID)
{
    WCHAR Title[MAX_PATH], Text[512];

    if (!GetModuleFileNameW(NULL, Title, RTL_NUMBER_OF(Title)))
        Title[0] = UNICODE_NULL;
    if (!LoadStringW(MscoreeInstance, IDS_NO_RUNTIME, Text, RTL_NUMBER_OF(Text)))
        Text[0] = UNICODE_NULL;
    if (MessageBoxW(NULL, Text, Title, MB_YESNO | MB_ICONERROR) == IDYES)
        MscoreeShowComponents();
    /* FIXME: the exit code of a managed program started without a runtime is not settled */
    ExitProcess((UINT)CLR_E_SHIM_RUNTIMELOAD);
}

static HRESULT WINAPI MscoreeClassObjectWithoutRuntime(REFCLSID Clsid, REFIID Iid, PVOID *Object)
{
    UNREFERENCED_PARAMETER(Clsid);
    UNREFERENCED_PARAMETER(Iid);

    if (Object)
        *Object = NULL;
    return CLASS_E_CLASSNOTAVAILABLE;
}

static VOID WINAPI MscoreeExitProcessWithoutRuntime(INT ExitCode)
{
    ExitProcess((UINT)ExitCode);
}

PVOID WINAPI MscoreeResolve(ULONG Ordinal)
{
    const MSCOREE_ENTRY *Entry;
    HMODULE Runtime;
    PVOID Target;

    ASSERT(Ordinal < MSCOREE_ORDINAL_LIMIT);
    Entry = &MscoreeEntries[Ordinal];
    ASSERT(Entry->Name != NULL);

    Target = ReadPointerAcquire(&MscoreeTargets[Ordinal]);
    if (Target)
        return Target;

    Runtime = MscoreeLoadRuntime();
    if (Runtime)
    {
        Target = (PVOID)GetProcAddress(Runtime, Entry->Name);
        if (Target)
        {
            InterlockedExchangePointer(&MscoreeTargets[Ordinal], Target);
            return Target;
        }
        DPRINT1("The runtime does not export %s\n", Entry->Name);
    }

    switch (Entry->Kind)
    {
        case MSCOREE_KIND_EXE:
            return (PVOID)MscoreeExeMainWithoutRuntime;
        case MSCOREE_KIND_CLASS:
            return (PVOID)MscoreeClassObjectWithoutRuntime;
        case MSCOREE_KIND_EXIT:
            return (PVOID)MscoreeExitProcessWithoutRuntime;
        default:
            ASSERT(Entry->Kind == MSCOREE_KIND_ERROR || Entry->Kind == MSCOREE_KIND_ZERO);
            return MscoreeArchFallback(Entry->Kind, Entry->StackBytes);
    }
}

HRESULT WINAPI MscoreeOrdinal24(PVOID First, PVOID Second)
{
    typedef HRESULT (WINAPI *MSCOREE_ORDINAL24)(PVOID, PVOID);
    MSCOREE_ORDINAL24 Target;
    HMODULE Runtime;

    Runtime = MscoreeLoadRuntime();
    if (!Runtime)
    {
        /* FIXME: a runtime that is installed but cannot be loaded gives CLR_E_SHIM_RUNTIMEEXPORT */
        return E_NOTIMPL;
    }
    if (ReadAcquire(&MscoreeRuntimeStarted))
        return CLR_E_SHIM_RUNTIMEEXPORT;
    Target = (MSCOREE_ORDINAL24)GetProcAddress(Runtime, MAKEINTRESOURCEA(24));
    if (!Target)
        return CLR_E_SHIM_RUNTIMEEXPORT;
    return Target(First, Second);
}

HRESULT WINAPI _CorValidateImage(PVOID *ImageBase, LPCWSTR FileName)
{
    PIMAGE_NT_HEADERS Headers;
    ULONG Size;

    UNREFERENCED_PARAMETER(FileName);

    if (!ImageBase || !*ImageBase)
        return STATUS_INVALID_PARAMETER;
    Headers = RtlImageNtHeader(*ImageBase);
    if (!Headers)
        return STATUS_INVALID_IMAGE_FORMAT;
    if (!RtlImageDirectoryEntryToData(*ImageBase, TRUE, IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR, &Size) ||
        Size < sizeof(IMAGE_COR20_HEADER))
    {
        return STATUS_INVALID_IMAGE_FORMAT;
    }
    /* TODO: rewrite the mapped header of an IL-only PE32 image loaded in a 64-bit process */
    return STATUS_SUCCESS;
}

VOID WINAPI _CorImageUnloading(PVOID ImageBase)
{
    UNREFERENCED_PARAMETER(ImageBase);
}

HRESULT WINAPI DllRegisterServer(VOID)
{
    return __wine_register_resources();
}

HRESULT WINAPI DllUnregisterServer(VOID)
{
    return __wine_unregister_resources();
}

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, PVOID Reserved)
{
    HMODULE Runtime;

    if (Reason == DLL_PROCESS_ATTACH)
    {
        MscoreeInstance = Instance;
        InitializeCriticalSection(&MscoreeLock);
        return TRUE;
    }

    Runtime = ReadPointerAcquire((PVOID volatile *)&MscoreeRuntime);
    if (Runtime && MscoreeOnDllMain)
        MscoreeOnDllMain(Runtime, Reason, Reserved);
    if (Reason == DLL_PROCESS_DETACH)
    {
        if (Runtime)
            FreeLibrary(Runtime);
        DeleteCriticalSection(&MscoreeLock);
    }
    return TRUE;
}
