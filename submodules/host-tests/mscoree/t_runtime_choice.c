/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     mscoree.dll starts the installed .NET Framework, and Wine Mono only when that is not installed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include "dll/win32/mscoree/shim.h"

static PEB TestPeb;
#undef NtCurrentPeb
#define NtCurrentPeb() (&TestPeb)
#include "dll/win32/mscoree/shim.c"

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("line %d: check failed: %s\n", __LINE__, #e); } } while (0)
#define FRAMEWORK ((HMODULE)0x1000)
#define MONO ((HMODULE)0x2000)
#define SHELL ((HMODULE)0x3000)
#define FRAMEWORK_PATH L"C:\\Windows\\Microsoft.NET\\Framework64\\v4.0.30319\\mscoreei.dll"

static unsigned Checks, Failures;
static BOOL HasRoot, HasFramework, FrameworkLoads, HasMono, PinWorks;
static LONG FrameworkRefs, MonoRefs, Pins, Registered, Shown, Answer;
static WCHAR ShownPath[MAX_PATH], ShownArguments[64];
static UINT ExitCode;
static jmp_buf Exit;

static VOID WINAPI Register(MSCOREE_STARTED_CALLBACK Started, MSCOREE_VERSION_CALLBACK Version) { Registered++; }
static BOOL WINAPI IsInstalled(VOID) { return HasMono; }
static HRESULT WINAPI FrameworkVersion(VOID) { return 1; }
static HRESULT WINAPI MonoVersion(VOID) { return 2; }
static HINSTANCE WINAPI Execute(HWND Owner, PCWSTR Verb, PCWSTR File, PCWSTR Arguments, PCWSTR Folder, INT Show)
{
    Shown++;
    wcscpy(ShownPath, File);
    wcscpy(ShownArguments, Arguments);
    return (HINSTANCE)42;
}

PVOID MscoreeArchFallback(MSCOREE_KIND Kind, USHORT StackBytes) { return NULL; }
PIMAGE_NT_HEADERS NTAPI RtlImageNtHeader(PVOID Base) { return NULL; }
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Lock) { }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Lock) { }
HANDLE WINAPI GetCurrentProcess(VOID) { return (HANDLE)-1; }
DWORD WINAPI GetLastError(VOID) { return 0; }
BOOL WINAPI IsWow64Process(HANDLE Process, PBOOL Wow64) { *Wow64 = FALSE; return TRUE; }
UINT WINAPI GetWindowsDirectoryW(LPWSTR Path, UINT Count) { wcscpy(Path, L"C:\\Windows"); return 10; }
DWORD WINAPI GetModuleFileNameW(HMODULE Module, LPWSTR Path, DWORD Count) { wcscpy(Path, L"C:\\app.exe"); return 10; }
INT WINAPI LoadStringW(HINSTANCE Instance, UINT Id, LPWSTR Text, INT Count)
{
    CHECK(Id == IDS_NO_RUNTIME);
    wcscpy(Text, L"text");
    return 4;
}
INT WINAPI MessageBoxW(HWND Owner, LPCWSTR Text, LPCWSTR Title, UINT Type)
{
    CHECK((Type & MB_TYPEMASK) == MB_YESNO);
    return Answer;
}
VOID WINAPI ExitProcess(UINT Code) { ExitCode = Code; longjmp(Exit, 1); }
LSTATUS WINAPI RegGetValueW(HKEY Key, LPCWSTR SubKey, LPCWSTR Value, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    if (!HasRoot)
        return ERROR_FILE_NOT_FOUND;
    wcscpy(Data, L"C:\\Windows\\Microsoft.NET\\Framework64\\");
    return ERROR_SUCCESS;
}
DWORD WINAPI GetFileAttributesW(LPCWSTR Path)
{
    CHECK(!wcscmp(Path, FRAMEWORK_PATH));
    return HasFramework ? FILE_ATTRIBUTE_NORMAL : INVALID_FILE_ATTRIBUTES;
}
HMODULE WINAPI LoadLibraryExW(LPCWSTR Name, HANDLE File, DWORD Flags)
{
    if (!wcscmp(Name, FRAMEWORK_PATH))
        return HasFramework && FrameworkLoads ? (FrameworkRefs++, FRAMEWORK) : NULL;
    CHECK(Flags == LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!wcscmp(Name, L"monohost.dll"))
        return (MonoRefs++, MONO);
    CHECK(!wcscmp(Name, L"shell32.dll"));
    return SHELL;
}
BOOL WINAPI FreeLibrary(HMODULE Module)
{
    if (Module == FRAMEWORK)
        FrameworkRefs--;
    else if (Module == MONO)
        MonoRefs--;
    return TRUE;
}
FARPROC WINAPI GetProcAddress(HMODULE Module, LPCSTR Name)
{
    if (Module == FRAMEWORK && !strcmp(Name, "RegisterShimImplCallback"))
        return (FARPROC)Register;
    if (Module == MONO && !strcmp(Name, "MonoHostIsInstalled"))
        return (FARPROC)IsInstalled;
    if (!strcmp(Name, "GetCORVersion"))
        return Module == FRAMEWORK ? (FARPROC)FrameworkVersion : (FARPROC)MonoVersion;
    if (Module == SHELL && !strcmp(Name, "ShellExecuteW"))
        return (FARPROC)Execute;
    return NULL;
}
BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR Name, HMODULE *Module)
{
    CHECK((Flags & GET_MODULE_HANDLE_EX_FLAG_PIN) && Name == (LPCWSTR)MscoreeInstance);
    Pins++;
    return PinWorks;
}

static PVOID Resolve(BOOL Root, BOOL Framework, BOOL Loads, BOOL Mono)
{
    HasRoot = Root;
    HasFramework = Framework;
    FrameworkLoads = Loads;
    HasMono = Mono;
    PinWorks = TRUE;
    MscoreeRuntime = NULL;
    memset((PVOID)MscoreeTargets, 0, sizeof(MscoreeTargets));
    FrameworkRefs = MonoRefs = Pins = Registered = 0;
    return MscoreeResolve(72);
}

static LONG RunExe(LONG Choice)
{
    Answer = Choice;
    Shown = 0;
    ExitCode = 0;
    HasRoot = HasMono = FALSE;
    if (!setjmp(Exit))
        ((INT (WINAPI *)(VOID))MscoreeResolve(138))();
    CHECK(ExitCode == (UINT)CLR_E_SHIM_RUNTIMELOAD);
    return Shown;
}

int main(void)
{
    MscoreeInstance = (HINSTANCE)0x10000;

    CHECK(Resolve(TRUE, TRUE, TRUE, FALSE) == (PVOID)FrameworkVersion);
    CHECK(FrameworkRefs == 1 && Registered == 1 && MonoRefs == 0 && Pins == 0);
    CHECK(Resolve(TRUE, TRUE, TRUE, TRUE) == (PVOID)FrameworkVersion);
    CHECK(FrameworkRefs == 1 && MonoRefs == 0);

    /* Wine Mono writes the install root of the .NET Framework too */
    CHECK(Resolve(TRUE, FALSE, FALSE, TRUE) == (PVOID)MonoVersion);
    CHECK(MonoRefs == 1 && Pins == 1 && Registered == 0 && MscoreeRuntime == MONO);
    CHECK(MscoreeResolve(72) == (PVOID)MonoVersion && MonoRefs == 1);
    CHECK(Resolve(FALSE, FALSE, FALSE, TRUE) == (PVOID)MonoVersion && MonoRefs == 1);

    CHECK(Resolve(FALSE, FALSE, FALSE, FALSE) == NULL);
    CHECK(MonoRefs == 0 && Pins == 0 && MscoreeRuntime == NULL);

    /* A damaged .NET Framework is reported, not run over by the other runtime */
    CHECK(Resolve(TRUE, TRUE, FALSE, TRUE) == NULL);
    CHECK(MonoRefs == 0 && MscoreeRuntime == NULL);

    CHECK(RunExe(IDNO) == 0);
    CHECK(RunExe(IDYES) == 1);
    CHECK(!wcscmp(ShownPath, L"C:\\Windows\\System32\\oobe\\oobe.exe") && !wcscmp(ShownArguments, L"/components"));
    return (printf("%u checks, %u failures\n", Checks, Failures), Failures != 0);
}
