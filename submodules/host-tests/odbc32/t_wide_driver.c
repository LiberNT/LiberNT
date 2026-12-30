/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Programs and drivers work together when one has only wide and the other only ANSI functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/odbc32/proxyodbc.c"
#include <hostcheck.h>
#include "modules/rostests/apitests/odbc32/driver.h"

#define SOURCES_KEY ((HKEY)1)
#define DRIVERS_KEY ((HKEY)2)
#define DRIVER_KEY ((HKEY)3)
#define USER_SOURCES_KEY ((HKEY)4)

DRIVER_CALL *WINAPI GetDriverCall(void);
DRIVER_CALL *WINAPI AnsiGetDriverCall(void);
FARPROC FindDriverFunction(const char *Name);
FARPROC FindAnsiDriverFunction(const char *Name);
void func_AnsiDriver(void);
void func_ConnectString(void);
void func_PassedText(void);
void func_WideDriver(void);

static BOOL AnsiDriver;

static WCHAR Upper(WCHAR Character)
{
    return Character >= 'a' && Character <= 'z' ? Character - 'a' + 'A' : Character;
}

size_t TestLength(const WCHAR *Text)
{
    size_t Length = 0;

    while (Text[Length])
        Length++;
    return Length;
}

size_t TestLengthLimited(const WCHAR *Text, size_t Limit)
{
    size_t Length = 0;

    while (Length < Limit && Text[Length])
        Length++;
    return Length;
}

WCHAR *TestCopy(WCHAR *Target, const WCHAR *Source)
{
    return memcpy(Target, Source, (TestLength(Source) + 1) * sizeof(WCHAR));
}

WCHAR *TestFind(const WCHAR *Text, WCHAR Character)
{
    for (; *Text != Character; Text++)
    {
        if (!*Text)
            return NULL;
    }
    return (WCHAR *)Text;
}

int TestCompare(const WCHAR *First, const WCHAR *Second)
{
    for (; *First && *First == *Second; First++, Second++);
    return *First - *Second;
}

int TestCompareLimited(const WCHAR *First, const WCHAR *Second, size_t Count)
{
    for (; Count && *First && *First == *Second; First++, Second++, Count--);
    return Count ? *First - *Second : 0;
}

int TestCompareNoCaseLimited(const WCHAR *First, const WCHAR *Second, size_t Count)
{
    for (; Count && *First && Upper(*First) == Upper(*Second); First++, Second++, Count--);
    return Count ? Upper(*First) - Upper(*Second) : 0;
}

int TestCompareNoCase(const WCHAR *First, const WCHAR *Second)
{
    return TestCompareNoCaseLimited(First, Second, (size_t)-1);
}

int _wtoi(const WCHAR *Text)
{
    int Number = 0;

    for (; *Text >= '0' && *Text <= '9'; Text++)
        Number = Number * 10 + *Text - '0';
    return Number;
}

WCHAR *WINAPI lstrcpynW(WCHAR *Target, const WCHAR *Source, int Count)
{
    int Index;

    for (Index = 0; Index < Count - 1 && Source[Index]; Index++)
        Target[Index] = Source[Index];
    if (Count > 0)
        Target[Index] = 0;
    return Target;
}

char *WINAPI lstrcpynA(char *Target, const char *Source, int Count)
{
    snprintf(Target, Count, "%s", Source);
    return Target;
}

INT WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCSTR Source, INT SourceLength, LPWSTR Target, INT TargetLength)
{
    INT Length = SourceLength < 0 ? (INT)strlen(Source) + 1 : SourceLength, Index;

    if (!Source || !SourceLength || SourceLength < -1 || (!Target && TargetLength))
        return 0;
    if (!TargetLength)
        return Length;
    for (Index = 0; Index < Length && Index < TargetLength; Index++)
        Target[Index] = (BYTE)Source[Index];
    return Length <= TargetLength ? Length : 0;
}

INT WINAPI WideCharToMultiByte(UINT CodePage, DWORD Flags, LPCWCH Source, INT SourceLength, LPSTR Target, INT TargetLength,
                               LPCCH DefaultChar, LPBOOL UsedDefaultChar)
{
    INT Length = SourceLength < 0 ? (INT)TestLength(Source) + 1 : SourceLength, Index;

    if (!Target && TargetLength)
        return 0;
    if (!TargetLength)
        return Length;
    for (Index = 0; Index < Length && Index < TargetLength; Index++)
        Target[Index] = (char)Source[Index];
    return Length <= TargetLength ? Length : 0;
}

LSTATUS WINAPI RegCreateKeyExW(HKEY Root, LPCWSTR Path, DWORD Reserved, LPWSTR Class, DWORD Options, REGSAM Access,
                               const LPSECURITY_ATTRIBUTES Security, PHKEY Key, LPDWORD Disposition)
{
    if (!TestCompare(Path, L"Software\\ODBC\\ODBCINST.INI"))
        *Key = DRIVERS_KEY;
    else
        *Key = Root == HKEY_LOCAL_MACHINE ? SOURCES_KEY : USER_SOURCES_KEY;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegOpenKeyExW(HKEY Root, LPCWSTR Path, DWORD Options, REGSAM Access, PHKEY Key)
{
    if (Root != DRIVERS_KEY || TestCompareNoCase(Path, L"LiberNT wide test"))
        return ERROR_FILE_NOT_FOUND;
    *Key = DRIVER_KEY;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegGetValueW(HKEY Key, LPCWSTR Path, LPCWSTR Name, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    const WCHAR *Value;

    if (Key == SOURCES_KEY && !TestCompareNoCase(Name, L"lntwide"))
        Value = L"LiberNT wide test";
    else if (Key == DRIVER_KEY && !TestCompareNoCase(Name, L"Driver"))
        Value = AnsiDriver ? L"ansi.dll" : L"wide.dll";
    else
        return ERROR_FILE_NOT_FOUND;
    if (Data)
        TestCopy(Data, Value);
    *Size = (TestLength(Value) + 1) * sizeof(WCHAR);
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegCloseKey(HKEY Key)
{
    return ERROR_SUCCESS;
}

HMODULE WINAPI LoadLibraryExW(LPCWSTR Name, HANDLE File, DWORD Flags)
{
    return TestCompare(Name, L"ansi.dll") ? (HMODULE)1 : (HMODULE)2;
}

FARPROC WINAPI GetProcAddress(HMODULE Module, LPCSTR Name)
{
    return Module == (HMODULE)1 ? FindDriverFunction(Name) : FindAnsiDriverFunction(Name);
}

BOOL WINAPI InitializeCriticalSectionEx(LPCRITICAL_SECTION Section, DWORD SpinCount, DWORD Flags)
{
    static RTL_CRITICAL_SECTION_DEBUG Debug;

    Section->DebugInfo = &Debug;
    return TRUE;
}

void WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section)
{
}

void WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
}

void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section)
{
}

DRIVER_CALL *RegisterAnsiDriver(void)
{
    AnsiDriver = TRUE;
    return AnsiGetDriverCall();
}

DRIVER_CALL *RegisterDriver(void)
{
    AnsiDriver = FALSE;
    return GetDriverCall();
}

void UnregisterDriver(void)
{
}

int main(void)
{
    func_AnsiDriver();
    func_ConnectString();
    func_PassedText();
    func_WideDriver();
    return HOST_CHECK_DONE();
}
