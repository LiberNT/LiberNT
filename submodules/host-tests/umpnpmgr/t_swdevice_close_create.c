/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A software device made while another with its name is closed stays present
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/services/umpnpmgr/swdevice.c"

#include <stdio.h>
#include <stdlib.h>

static int checks, failures;

#define CHECK(condition) do { checks++; if (!(condition)) { failures++; \
    printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

HKEY hEnumKey = (HKEY)(ULONG_PTR)0x10;

static WCHAR Enumerator[] = L"Enum", Parent[] = L"HTREE\\ROOT\\0", Instance[] = L"One", Description[] = L"Device";
static WCHAR Hardware[] = L"HardwareId\0";
static BOOL Locked, Reported, Present, CreateNext;
static PNP_SWDEVICE_HANDLE Second;
static WCHAR SecondId[PNPSW_MAX_DEVICE_ID_LEN];
static HRESULT SecondResult;

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)(ULONG_PTR)0x12; }
LPVOID WINAPI HeapAlloc(HANDLE heap, DWORD flags, SIZE_T size) { (void)heap; (void)flags; return calloc(1, size); }
BOOL WINAPI HeapFree(HANDLE heap, DWORD flags, LPVOID block) { (void)heap; (void)flags; free(block); return TRUE; }

VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK lock) { CHECK(lock == &SwDeviceLock && !Locked); Locked = TRUE; }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK lock) { CHECK(lock == &SwDeviceLock && Locked); Locked = FALSE; }
VOID WINAPI AcquireSRWLockShared(PSRWLOCK lock) { AcquireSRWLockExclusive(lock); }
VOID WINAPI ReleaseSRWLockShared(PSRWLOCK lock) { ReleaseSRWLockExclusive(lock); }

static HRESULT Create(PNP_SWDEVICE_HANDLE *device, WCHAR *id)
{
    return PNP_SwDeviceCreate(NULL, Enumerator, Parent, Instance, Hardware, ARRAYSIZE(Hardware), NULL, 0,
                              SWDeviceCapabilitiesDriverRequired, Description, NULL, id, device);
}

static void CreateFromAnotherCaller(void)
{
    if (!CreateNext || Locked) return;
    CreateNext = FALSE;
    SecondResult = Create(&Second, SecondId);
}

LONG WINAPI RegCreateKeyExW(HKEY key, LPCWSTR name, DWORD reserved, LPWSTR class, DWORD options, REGSAM access,
                            LPSECURITY_ATTRIBUTES security, PHKEY result, LPDWORD disposition)
{
    (void)name; (void)reserved; (void)class; (void)options; (void)access; (void)security; (void)disposition;
    CHECK(key == hEnumKey);
    *result = (HKEY)(ULONG_PTR)0x11;
    return ERROR_SUCCESS;
}

LONG WINAPI RegOpenKeyExW(HKEY key, LPCWSTR name, DWORD options, REGSAM access, PHKEY result)
{
    (void)name; (void)options; (void)access;
    CHECK(key == hEnumKey);
    CreateFromAnotherCaller();
    *result = (HKEY)(ULONG_PTR)0x11;
    return ERROR_SUCCESS;
}

LONG WINAPI RegQueryValueExW(HKEY key, LPCWSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size)
{
    (void)key; (void)name; (void)reserved; (void)type; (void)data; (void)size;
    return ERROR_FILE_NOT_FOUND;
}

LONG WINAPI RegSetValueExW(HKEY key, LPCWSTR name, DWORD reserved, DWORD type, CONST BYTE *data, DWORD size)
{
    (void)key; (void)reserved; (void)type; (void)data; (void)size;
    if (!_wcsicmp(name, L"DeviceReported")) Reported = TRUE;
    return ERROR_SUCCESS;
}

LONG WINAPI RegDeleteValueW(HKEY key, LPCWSTR name)
{
    (void)key;
    if (!_wcsicmp(name, L"DeviceReported")) Reported = FALSE;
    return ERROR_SUCCESS;
}

LONG WINAPI RegCloseKey(HKEY key) { (void)key; return ERROR_SUCCESS; }

NTSTATUS NTAPI NtPlugPlayControl(PLUGPLAY_CONTROL_CLASS class, PVOID buffer, ULONG length)
{
    (void)buffer; (void)length;
    CHECK(class == PlugPlayControlEnumerateDevice);
    CreateFromAnotherCaller();
    Present = Reported;
    return STATUS_SUCCESS;
}

BOOL IsPresentDeviceInstanceID(LPWSTR id) { (void)id; return Present; }
BOOL IsRootDeviceInstanceID(LPWSTR id) { return !_wcsicmp(id, Parent); }
VOID SetDeviceDoNotInstall(PCWSTR id, BOOL doNotInstall) { (void)id; (void)doNotInstall; }

int main(void)
{
    PNP_SWDEVICE_HANDLE first = NULL;
    WCHAR id[PNPSW_MAX_DEVICE_ID_LEN];

    CHECK(Create(&first, id) == S_OK);
    CHECK(Present);
    CHECK(Create(&Second, SecondId) == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS));

    CreateNext = TRUE;
    CHECK(PNP_SwDeviceClose(&first) == S_OK);
    CHECK(first == NULL);
    CreateFromAnotherCaller();
    CHECK(!CreateNext);
    CHECK(SecondResult == S_OK);
    CHECK(Present);

    CHECK(PNP_SwDeviceClose(&Second) == S_OK);
    CHECK(!Present);
    CHECK(IsListEmpty(&SwDeviceListHead));

    printf("umpnpmgr.swdevice_close_create: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
