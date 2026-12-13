/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test FtpGetFileEx/FtpPutFileEx argument handling, InternetSecurityProtocolToString and InternetDebugGetLocalTime
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <wininet.h>

#ifndef SP_PROT_TLS1_2_CLIENT
#define SP_PROT_SSL3_CLIENT    0x00000020
#define SP_PROT_TLS1_CLIENT    0x00000080
#define SP_PROT_TLS1_1_CLIENT  0x00000200
#define SP_PROT_TLS1_2_CLIENT  0x00000800
#endif
#ifndef SP_PROT_TLS1_3_CLIENT
#define SP_PROT_TLS1_3_CLIENT  0x00002000
#endif

typedef BOOL (WINAPI *PFTPGETFILEEX)(HINTERNET, LPCSTR, LPCWSTR, BOOL, DWORD, DWORD, DWORD_PTR);
typedef BOOL (WINAPI *PFTPPUTFILEEX)(HINTERNET, LPCWSTR, LPCSTR, DWORD, DWORD_PTR);
typedef BOOL (WINAPI *PPROTOW)(DWORD, LPWSTR, LPDWORD, DWORD);
typedef BOOL (WINAPI *PPROTOA)(DWORD, LPSTR, LPDWORD, DWORD);
typedef BOOL (WINAPI *PDEBUGTIME)(SYSTEMTIME *, DWORD *);

static HMODULE Wininet;

static FARPROC
Get(const char *Name)
{
    FARPROC Proc = GetProcAddress(Wininet, Name);

    ok(Proc != NULL, "%s is not exported\n", Name);
    return Proc;
}

static FARPROC
GetOptional(const char *Name)
{
    FARPROC Proc = GetProcAddress(Wininet, Name);

    if (!Proc)
        trace("%s is not exported\n", Name);
    return Proc;
}

static void
TestProtocolNames(void)
{
    static const struct { DWORD Protocol; const WCHAR *Name; } Names[] =
    {
        { SP_PROT_SSL3_CLIENT, L"SSL 3.0" },
        { SP_PROT_TLS1_CLIENT, L"TLS 1.0" },
        { SP_PROT_TLS1_1_CLIENT, L"TLS 1.1" },
        { SP_PROT_TLS1_2_CLIENT, L"TLS 1.2" },
        { SP_PROT_TLS1_3_CLIENT, L"TLS 1.3" },
    };
    PPROTOW ToStringW = (PPROTOW)Get("InternetSecurityProtocolToStringW");
    PPROTOA ToStringA = (PPROTOA)Get("InternetSecurityProtocolToStringA");
    WCHAR BufferW[64];
    CHAR BufferA[64];
    DWORD Length, i;
    BOOL Ret;

    if (!ToStringW || !ToStringA) return;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        Length = ARRAYSIZE(BufferW);
        memset(BufferW, 0xcc, sizeof(BufferW));
        Ret = ToStringW(Names[i].Protocol, BufferW, &Length, 0);
        trace("protocol %#lx: %d %ls (%lu)\n", Names[i].Protocol, Ret, Ret ? BufferW : L"", Length);
        ok(Ret && !wcscmp(BufferW, Names[i].Name), "protocol %#lx: %ls\n", Names[i].Protocol, Ret ? BufferW : L"(failed)");
        ok(!Ret || Length == (DWORD)wcslen(Names[i].Name), "protocol %#lx: returned length %lu\n", Names[i].Protocol, Length);
    }

    Length = 2;
    SetLastError(0xdeadbeef);
    Ret = ToStringW(SP_PROT_TLS1_2_CLIENT, BufferW, &Length, 0);
    ok(!Ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "small buffer: %d, %lu\n", Ret, GetLastError());
    ok(Length == 8, "required length %lu\n", Length);
    Length = 0;
    Ret = ToStringW(SP_PROT_TLS1_2_CLIENT, NULL, &Length, 0);
    ok(!Ret && Length == 8, "NULL buffer: %d, %lu\n", Ret, Length);

    Length = ARRAYSIZE(BufferW);
    SetLastError(0xdeadbeef);
    Ret = ToStringW(0, BufferW, &Length, 0);
    ok(!Ret, "protocol 0 has a name\n");
    trace("protocol 0: error %lu\n", GetLastError());

    Length = ARRAYSIZE(BufferA);
    Ret = ToStringA(SP_PROT_TLS1_1_CLIENT, BufferA, &Length, 0);
    ok(Ret && !strcmp(BufferA, "TLS 1.1") && Length == 7, "ANSI: %d %s %lu\n", Ret, Ret ? BufferA : "", Length);
}

static void
TestFtpArguments(void)
{
    PFTPGETFILEEX GetFileEx = (PFTPGETFILEEX)Get("FtpGetFileEx");
    PFTPPUTFILEEX PutFileEx = (PFTPPUTFILEEX)Get("FtpPutFileEx");
    HINTERNET Internet;
    BOOL Ret;

    if (!GetFileEx || !PutFileEx) return;

    SetLastError(0xdeadbeef);
    Ret = GetFileEx(NULL, "remote.txt", L"local.txt", FALSE, FILE_ATTRIBUTE_NORMAL, FTP_TRANSFER_TYPE_BINARY, 0);
    ok(!Ret && GetLastError() == ERROR_INTERNET_NOT_INITIALIZED, "FtpGetFileEx(NULL) before InternetOpen: %d, %lu\n", Ret, GetLastError());
    SetLastError(0xdeadbeef);
    Ret = PutFileEx(NULL, L"local.txt", "remote.txt", FTP_TRANSFER_TYPE_BINARY, 0);
    ok(!Ret && GetLastError() == ERROR_INTERNET_NOT_INITIALIZED, "FtpPutFileEx(NULL) before InternetOpen: %d, %lu\n", Ret, GetLastError());

    Internet = InternetOpenW(L"LiberNT test", INTERNET_OPEN_TYPE_DIRECT, NULL, NULL, 0);
    ok(Internet != NULL, "InternetOpenW failed: %lu\n", GetLastError());
    if (!Internet) return;
    SetLastError(0xdeadbeef);
    Ret = GetFileEx(Internet, "remote.txt", L"local.txt", FALSE, FILE_ATTRIBUTE_NORMAL, FTP_TRANSFER_TYPE_BINARY, 0);
    ok(!Ret && GetLastError() == ERROR_INTERNET_INCORRECT_HANDLE_TYPE, "FtpGetFileEx on a session handle: %d, %lu\n", Ret, GetLastError());
    SetLastError(0xdeadbeef);
    Ret = PutFileEx(Internet, L"local.txt", "remote.txt", FTP_TRANSFER_TYPE_BINARY, 0);
    ok(!Ret && GetLastError() == ERROR_INTERNET_INCORRECT_HANDLE_TYPE, "FtpPutFileEx on a session handle: %d, %lu\n", Ret, GetLastError());
    InternetCloseHandle(Internet);
}

static void
TestDebugTime(void)
{
    PDEBUGTIME DebugTime = (PDEBUGTIME)GetOptional("InternetDebugGetLocalTime");
    SYSTEMTIME Before, Time;
    DWORD Reserved = 0xdeadbeef;

    if (!DebugTime) return;
    GetLocalTime(&Before);
    memset(&Time, 0, sizeof(Time));
    ok(DebugTime(&Time, &Reserved), "InternetDebugGetLocalTime failed: %lu\n", GetLastError());
    ok(Time.wYear == Before.wYear || Time.wYear == Before.wYear + 1, "year %u\n", Time.wYear);
    ok(Time.wMonth >= 1 && Time.wMonth <= 12 && Time.wDay >= 1 && Time.wDay <= 31, "date %u-%u\n", Time.wMonth, Time.wDay);
    trace("reserved value %#lx\n", Reserved);
    ok(DebugTime(&Time, NULL), "InternetDebugGetLocalTime without the reserved pointer failed\n");
}

START_TEST(MiscExports)
{
    Wininet = LoadLibraryW(L"wininet.dll");
    TestProtocolNames();
    TestFtpArguments();
    TestDebugTime();
}
