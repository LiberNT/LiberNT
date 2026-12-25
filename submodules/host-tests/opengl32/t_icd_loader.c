/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ICD loader selects, registers, binds and frees the installable client driver of a DC
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../../../dll/opengl/opengl32/icdload.c"

#include <stdio.h>
#include <stdlib.h>

#define ESCAPE_DC ((HDC)(ULONG_PTR)0x5678)
#define WDDM_DC ((HDC)(ULONG_PTR)0x9abc)
#define DRIVERS_KEY ((HKEY)(ULONG_PTR)0x1001)
#define ICD_KEY ((HKEY)(ULONG_PTR)0x1002)
#define ICD_MODULE ((HMODULE)(ULONG_PTR)0x7000)
#define WDDM_ADAPTER ((D3DKMT_HANDLE)0x40)

static const WCHAR *EscapeName;
static const WCHAR *RegisteredDll;
static const char *MissingEntryPoint;
static BOOL LoadFails;
static LONG LockDepth, MaxLockDepth;
static ULONG LoadCalls, FreeCalls, CloseCalls, ValidateCalls, CallbackCount;
static ULONG ValidatedVersion;
static WCHAR LoadedDll[MAX_PATH];
static PROC Callbacks[16];
static int Checks, Failures;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function, const int Line, const char *Format, ...) { return 0; }
DWORD WINAPI GetCurrentThreadId(VOID) { return 1; }
HWND WINAPI WindowFromDC(HDC hdc) { return NULL; }
HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)(ULONG_PTR)0x10; }
INT APIENTRY GdiDescribePixelFormat(HDC hdc, INT ipfd, UINT cjpfd, PPIXELFORMATDESCRIPTOR ppfd) { return 0; }

VOID WINAPI
EnterCriticalSection(LPCRITICAL_SECTION Section)
{
    if (++LockDepth > MaxLockDepth)
        MaxLockDepth = LockDepth;
}

VOID WINAPI
LeaveCriticalSection(LPCRITICAL_SECTION Section)
{
    --LockDepth;
}

LPVOID WINAPI
HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    PVOID Block = malloc(Size);

    if (Block != NULL)
        memset(Block, (Flags & HEAP_ZERO_MEMORY) ? 0 : 0xcc, Size);
    return Block;
}

BOOL WINAPI
HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block)
{
    free(Block);
    return TRUE;
}

LPWSTR WINAPI
lstrcpynW(LPWSTR Destination, LPCWSTR Source, int Count)
{
    int Index;

    for (Index = 0; Index + 1 < Count && Source[Index] != UNICODE_NULL; Index++)
        Destination[Index] = Source[Index];
    if (Count > 0)
        Destination[Index] = UNICODE_NULL;
    return Destination;
}

int WINAPI
ExtEscape(HDC hdc, int Escape, int InputSize, LPCSTR Input, int OutputSize, LPSTR Output)
{
    ULONG *Versions = (ULONG *)Output;

    if (hdc != ESCAPE_DC)
        return 0;
    if (Escape == QUERYESCSUPPORT)
        return *(const DWORD *)Input == OPENGL_GETINFO;
    if (Escape != OPENGL_GETINFO || *(const DWORD *)Input != OPENGL_GETINFO_DRVNAME ||
        OutputSize < (int)(2 * sizeof(ULONG) + (wcslen(EscapeName) + 1) * sizeof(WCHAR)))
    {
        return 0;
    }
    Versions[0] = 1;
    Versions[1] = 1;
    wcscpy((WCHAR *)(Versions + 2), EscapeName);
    return 1;
}

LSTATUS WINAPI
RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Access, PHKEY Result)
{
    if (Key == HKEY_LOCAL_MACHINE && _wcsicmp(SubKey, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\OpenGLDrivers") == 0)
    {
        *Result = DRIVERS_KEY;
        return ERROR_SUCCESS;
    }
    if (Key == DRIVERS_KEY)
    {
        *Result = ICD_KEY;
        return ERROR_SUCCESS;
    }
    return ERROR_FILE_NOT_FOUND;
}

LSTATUS WINAPI
RegCloseKey(HKEY Key)
{
    return ERROR_SUCCESS;
}

static LSTATUS
ReadValue(LPCWSTR Name, DWORD *Type, PVOID Data, DWORD *Size)
{
    DWORD Number = (_wcsicmp(Name, L"Flags") == 0) ? 0 : 1;
    const VOID *Source = &Number;
    DWORD Needed = sizeof(Number);

    *Type = REG_DWORD;
    if (_wcsicmp(Name, L"DLL") == 0)
    {
        if (RegisteredDll == NULL)
            return ERROR_FILE_NOT_FOUND;
        *Type = REG_SZ;
        Source = RegisteredDll;
        Needed = (DWORD)((wcslen(RegisteredDll) + 1) * sizeof(WCHAR));
    }
    else if (_wcsicmp(Name, L"Version") != 0 && _wcsicmp(Name, L"DriverVersion") != 0 && _wcsicmp(Name, L"Flags") != 0)
    {
        return ERROR_FILE_NOT_FOUND;
    }
    if (Data != NULL && *Size < Needed)
        return ERROR_MORE_DATA;
    if (Data != NULL)
        memcpy(Data, Source, Needed);
    *Size = Needed;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI
RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    DWORD ValueType;
    LSTATUS Error;

    if (Key != ICD_KEY)
        return ERROR_FILE_NOT_FOUND;
    Error = ReadValue(Name, &ValueType, Data, Size);
    if (Type != NULL)
        *Type = ValueType;
    return Error;
}

LSTATUS WINAPI
RegGetValueW(HKEY Key, LPCWSTR SubKey, LPCWSTR Name, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    DWORD ValueType;
    LSTATUS Error;

    if (Key != DRIVERS_KEY || SubKey == NULL)
        return ERROR_FILE_NOT_FOUND;
    Error = ReadValue(Name, &ValueType, Data, Size);
    if (Error == ERROR_SUCCESS &&
        !((ValueType == REG_SZ && (Flags & RRF_RT_REG_SZ)) || (ValueType == REG_DWORD && (Flags & RRF_RT_REG_DWORD))))
    {
        Error = ERROR_UNSUPPORTED_TYPE;
    }
    if (Type != NULL)
        *Type = ValueType;
    return Error;
}

static BOOL WINAPI
ValidateVersion(ULONG Version)
{
    ++ValidateCalls;
    ValidatedVersion = Version;
    return TRUE;
}

static VOID WINAPI
SetCallbackProcs(INT Count, PROC *Procs)
{
    CallbackCount = (ULONG)Count;
    if (Count > 0 && Count <= (INT)ARRAYSIZE(Callbacks))
        memcpy(Callbacks, Procs, Count * sizeof(PROC));
}

static INT WINAPI
EntryPoint(VOID)
{
    return 0;
}

HMODULE WINAPI
LoadLibraryW(LPCWSTR Name)
{
    ++LoadCalls;
    lstrcpynW(LoadedDll, Name, ARRAYSIZE(LoadedDll));
    return LoadFails ? NULL : ICD_MODULE;
}

DWORD WINAPI
GetLastError(VOID)
{
    return ERROR_MOD_NOT_FOUND;
}

FARPROC WINAPI
GetProcAddress(HMODULE Module, LPCSTR Name)
{
    if (Module != ICD_MODULE)
        return NULL;
    if (strcmp(Name, "DrvValidateVersion") == 0)
        return (FARPROC)ValidateVersion;
    if (strcmp(Name, "DrvSetCallbackProcs") == 0)
        return (FARPROC)SetCallbackProcs;
    if (strncmp(Name, "DrvPresentBuffers", 17) == 0)
        return NULL;
    if (MissingEntryPoint != NULL && strcmp(Name, MissingEntryPoint) == 0)
        return NULL;
    return (FARPROC)EntryPoint;
}

BOOL WINAPI
FreeLibrary(HMODULE Module)
{
    if (Module == ICD_MODULE)
        ++FreeCalls;
    return TRUE;
}

NTSTATUS APIENTRY
D3DKMTOpenAdapterFromHdc(D3DKMT_OPENADAPTERFROMHDC *OpenAdapter)
{
    if (OpenAdapter->hDc != WDDM_DC)
        return STATUS_NOT_SUPPORTED;
    OpenAdapter->hAdapter = WDDM_ADAPTER;
    OpenAdapter->AdapterLuid.LowPart = 0x77;
    OpenAdapter->AdapterLuid.HighPart = 0;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY
D3DKMTQueryAdapterInfo(const D3DKMT_QUERYADAPTERINFO *QueryInfo)
{
    D3DKMT_OPENGLINFO *OpenGlInfo = QueryInfo->pPrivateDriverData;

    if (QueryInfo->hAdapter != WDDM_ADAPTER || QueryInfo->Type != KMTQAITYPE_UMOPENGLINFO ||
        QueryInfo->PrivateDriverDataSize < sizeof(*OpenGlInfo))
    {
        return STATUS_INVALID_PARAMETER;
    }
    wcscpy(OpenGlInfo->UmdOpenGlIcdFileName, L"wddmicd.dll");
    OpenGlInfo->Version = 2;
    OpenGlInfo->Flags = 0;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY
D3DKMTCloseAdapter(const D3DKMT_CLOSEADAPTER *CloseAdapter)
{
    if (CloseAdapter->hAdapter == WDDM_ADAPTER)
        ++CloseCalls;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY
D3DKMTEnumAdapters2(const D3DKMT_ENUMADAPTERS2 *EnumAdapters)
{
    return STATUS_NOT_SUPPORTED;
}

static BOOL
IsBound(const struct ICD_Data *Data)
{
    return Data->hModule == ICD_MODULE &&
           (FARPROC)Data->DrvCopyContext == (FARPROC)EntryPoint &&
           (FARPROC)Data->DrvSwapLayerBuffers == (FARPROC)EntryPoint;
}

static VOID
TestEscapeDriver(VOID)
{
    struct ICD_Data *Data, *Again;
    LUID Luid = { 1, 1 };
    BOOL LuidValid = TRUE;

    EscapeName = L"TESTICD";
    RegisteredDll = L"testicd.dll";
    Data = IntGetIcdData(ESCAPE_DC, &Luid, &LuidValid);
    CHECK(Data != NULL);
    CHECK(LockDepth == 0);
    CHECK(LoadCalls == 1);
    CHECK(_wcsicmp(LoadedDll, L"testicd.dll") == 0);
    CHECK(!LuidValid);
    CHECK(Luid.LowPart == 0 && Luid.HighPart == 0);
    CHECK(ValidateCalls == 1);
    CHECK(ValidatedVersion == 1);
    CHECK(CallbackCount == 9);
    CHECK(Callbacks[0] == (PROC)wglSetCurrentValue);
    CHECK(Callbacks[1] == (PROC)wglGetCurrentValue);
    CHECK(Callbacks[2] == (PROC)wglGetDHGLRC);
    CHECK(Callbacks[3] == NULL);
    CHECK(Callbacks[4] == (PROC)wglPresentBuffers);
    CHECK(Callbacks[5] == (PROC)wglGetAdapterLuid);
    CHECK(Callbacks[8] == (PROC)wglSubmitPresentToRedirectionSurface);
    if (Data == NULL)
        return;
    CHECK(IsBound(Data));
    CHECK((FARPROC)Data->DrvSetContext == (FARPROC)EntryPoint);
    CHECK(Data->DrvPresentBuffers == NULL);
    CHECK(Data->DrvPresentBuffers2 == NULL);
    CHECK(Data->ProcTable == NULL);
    CHECK(Data->PreferGpuSurface == 0);
    CHECK(_wcsicmp(Data->DriverName, L"TESTICD") == 0);

    Again = IntGetIcdData(ESCAPE_DC, NULL, NULL);
    CHECK(Again == Data);
    CHECK(LoadCalls == 1);
    CHECK(LockDepth == 0);
}

static VOID
TestLongDriverName(VOID)
{
    static WCHAR Name[MAX_PATH + 1];
    struct ICD_Data *Data;
    ULONG Index;

    for (Index = 0; Index < MAX_PATH; Index++)
        Name[Index] = L'N';
    Name[MAX_PATH] = UNICODE_NULL;
    EscapeName = Name;
    RegisteredDll = L"testicd.dll";
    Data = IntGetIcdData(ESCAPE_DC, NULL, NULL);
    CHECK(Data == NULL || IsBound(Data));
    CHECK(LockDepth == 0);
}

static VOID
TestRefusedDrivers(VOID)
{
    ULONG Loads = LoadCalls, Frees = FreeCalls;

    EscapeName = L"NODLL";
    RegisteredDll = NULL;
    CHECK(IntGetIcdData(ESCAPE_DC, NULL, NULL) == NULL);
    CHECK(LoadCalls == Loads);
    CHECK(LockDepth == 0);

    EscapeName = L"NOMODULE";
    RegisteredDll = L"missing.dll";
    LoadFails = TRUE;
    CHECK(IntGetIcdData(ESCAPE_DC, NULL, NULL) == NULL);
    LoadFails = FALSE;
    CHECK(LoadCalls == Loads + 1);
    CHECK(FreeCalls == Frees);
    CHECK(LockDepth == 0);

    EscapeName = L"NOENTRY";
    RegisteredDll = L"testicd.dll";
    MissingEntryPoint = "DrvShareLists";
    CHECK(IntGetIcdData(ESCAPE_DC, NULL, NULL) == NULL);
    MissingEntryPoint = NULL;
    CHECK(LoadCalls == Loads + 2);
    CHECK(FreeCalls == Frees + 1);
    CHECK(LockDepth == 0);
}

static VOID
TestWddmDriver(VOID)
{
    struct ICD_Data *Data;
    LUID Luid = { 0, 0 };
    BOOL LuidValid = FALSE;
    ULONG Loads = LoadCalls;

    RegisteredDll = NULL;
    Data = IntGetIcdData(WDDM_DC, &Luid, &LuidValid);
    CHECK(Data != NULL);
    CHECK(LoadCalls == Loads + 1);
    CHECK(_wcsicmp(LoadedDll, L"wddmicd.dll") == 0);
    CHECK(LuidValid);
    CHECK(Luid.LowPart == 0x77 && Luid.HighPart == 0);
    CHECK(ValidatedVersion == 2);
    CHECK(CloseCalls == 1);
    CHECK(LockDepth == 0);
    if (Data != NULL)
        CHECK(_wcsicmp(Data->DriverName, L"wddmicd.dll") == 0);
}

static VOID
TestDeleteAll(VOID)
{
    ULONG Loads, Frees = FreeCalls;

    IntDeleteAllICDs();
    CHECK(LockDepth == 0);
    CHECK(FreeCalls >= Frees + 2);

    LockDepth = 0;
    Loads = LoadCalls;
    EscapeName = L"TESTICD";
    RegisteredDll = L"testicd.dll";
    CHECK(IntGetIcdData(ESCAPE_DC, NULL, NULL) != NULL);
    CHECK(LoadCalls == Loads + 1);
    IntDeleteAllICDs();
    CHECK(LockDepth == 0);
}

int main(void)
{
    TestEscapeDriver();
    TestLongDriverName();
    TestRefusedDrivers();
    TestWddmDriver();
    TestDeleteAll();
    CHECK(MaxLockDepth == 1);

    printf("%s: %d checks, %d failures\n", __FILE__, Checks, Failures);
    return Failures != 0;
}
