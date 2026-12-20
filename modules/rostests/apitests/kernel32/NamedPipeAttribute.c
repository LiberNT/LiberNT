/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test GetNamedPipeAttribute and SetNamedPipeAttribute
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef enum { TestPipeAttribute, TestPipeConnectionAttribute, TestPipeHandleAttribute } TEST_PIPE_ATTRIBUTE_TYPE;
typedef BOOL (WINAPI *PFN_GET_PIPE_ATTRIBUTE)(HANDLE, TEST_PIPE_ATTRIBUTE_TYPE, PSTR, PVOID, PSIZE_T);
typedef BOOL (WINAPI *PFN_SET_PIPE_ATTRIBUTE)(HANDLE, TEST_PIPE_ATTRIBUTE_TYPE, PSTR, PVOID, SIZE_T);

static PFN_GET_PIPE_ATTRIBUTE pGet;
static PFN_SET_PIPE_ATTRIBUTE pSet;

static void
CheckUlong(HANDLE Pipe, PSTR Name, ULONG Expected)
{
    ULONG Value = 0xdeadbeef;
    SIZE_T Length = sizeof(Value);
    BOOL Ret;

    Ret = pGet(Pipe, TestPipeConnectionAttribute, Name, &Value, &Length);
    ok(Ret, "%s: GetNamedPipeAttribute failed: %lu\n", Name, GetLastError());
    ok(Value == Expected, "%s: %lu, expected %lu\n", Name, Value, Expected);
    ok(Length == sizeof(Value), "%s: length %Iu\n", Name, (size_t)Length);
}

START_TEST(NamedPipeAttribute)
{
    static const WCHAR PipeName[] = L"\\\\.\\pipe\\LiberNTPipeAttributeTest";
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    HANDLE Server, Client;
    ULONG Session = 0, Value;
    SIZE_T Length;
    CHAR Text[32];
    BOOL Ret;

    pGet = (PFN_GET_PIPE_ATTRIBUTE)GetProcAddress(Kernel32, "GetNamedPipeAttribute");
    pSet = (PFN_SET_PIPE_ATTRIBUTE)GetProcAddress(Kernel32, "SetNamedPipeAttribute");
    ok(pGet != NULL && pSet != NULL, "kernel32 does not export Get/SetNamedPipeAttribute\n");
    if (!pGet || !pSet)
        return;

    Server = CreateNamedPipeW(PipeName, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT, 1, 512, 512, 0, NULL);
    ok(Server != INVALID_HANDLE_VALUE, "CreateNamedPipeW failed: %lu\n", GetLastError());
    if (Server == INVALID_HANDLE_VALUE)
        return;
    Client = CreateFileW(PipeName, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Client != INVALID_HANDLE_VALUE, "connecting to the pipe failed: %lu\n", GetLastError());
    if (Client == INVALID_HANDLE_VALUE)
    {
        CloseHandle(Server);
        return;
    }

    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    CheckUlong(Server, "ClientProcessId", GetCurrentProcessId());
    CheckUlong(Server, "ClientSessionId", Session);
    Value = 0xdeadbeef;
    Length = sizeof(Value);
    SetLastError(0xdeadbeef);
    Ret = pGet(Client, TestPipeConnectionAttribute, "ServerProcessId", &Value, &Length);
    ok(!Ret && GetLastError() == ERROR_NOT_FOUND, "ServerProcessId as a connection attribute: %d, %lu\n", Ret, GetLastError());
    Value = 0xdeadbeef;
    Length = sizeof(Value);
    Ret = pGet(Client, TestPipeAttribute, "ServerProcessId", &Value, &Length);
    trace("ServerProcessId as a pipe attribute from the client: %d, %lu, %lu (pid %lu)\n", Ret, GetLastError(), Value, GetCurrentProcessId());
    Value = 0xdeadbeef;
    Length = sizeof(Value);
    Ret = pGet(Server, TestPipeAttribute, "ServerProcessId", &Value, &Length);
    trace("ServerProcessId as a pipe attribute from the server: %d, %lu, %lu\n", Ret, GetLastError(), Value);
    Value = 0xdeadbeef;
    ok(GetNamedPipeServerProcessId(Client, &Value) && Value == GetCurrentProcessId(), "GetNamedPipeServerProcessId: %lu\n", Value);

    Value = 0xdeadbeef;
    Length = sizeof(Value);
    SetLastError(0xdeadbeef);
    Ret = pGet(Server, (TEST_PIPE_ATTRIBUTE_TYPE)3, "ClientProcessId", &Value, &Length);
    ok(!Ret && GetLastError() == ERROR_INVALID_PARAMETER, "unknown attribute type: %d, %lu\n", Ret, GetLastError());

    Length = sizeof(Value);
    SetLastError(0xdeadbeef);
    Ret = pGet(Server, TestPipeConnectionAttribute, "LiberNTNoSuchAttribute", &Value, &Length);
    ok(!Ret && GetLastError() == ERROR_NOT_FOUND, "unknown attribute name: %d, %lu\n", Ret, GetLastError());

    Length = 2;
    SetLastError(0xdeadbeef);
    Ret = pGet(Server, TestPipeConnectionAttribute, "ClientProcessId", &Value, &Length);
    ok(!Ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "short buffer: %d, %lu\n", Ret, GetLastError());

    lstrcpyA(Text, "attribute value");
    ok(pSet(Server, TestPipeHandleAttribute, "LiberNTTest", Text, lstrlenA(Text) + 1), "setting a handle attribute failed: %lu\n", GetLastError());
    ZeroMemory(Text, sizeof(Text));
    Length = sizeof(Text);
    Ret = pGet(Server, TestPipeHandleAttribute, "LiberNTTest", Text, &Length);
    ok(Ret, "getting the handle attribute failed: %lu\n", GetLastError());
    ok(Ret && Length == sizeof("attribute value") && !lstrcmpA(Text, "attribute value"), "handle attribute %s, length %Iu\n", Text, (size_t)Length);
    Length = sizeof(Text);
    SetLastError(0xdeadbeef);
    Ret = pGet(Client, TestPipeHandleAttribute, "LiberNTTest", Text, &Length);
    ok(!Ret && GetLastError() == ERROR_NOT_FOUND, "handle attribute on the other end: %d, %lu\n", Ret, GetLastError());

    Value = 0x12345678;
    ok(pSet(Server, TestPipeAttribute, "LiberNTTest", &Value, sizeof(Value)), "setting a pipe attribute failed: %lu\n", GetLastError());
    Value = 0;
    Length = sizeof(Value);
    Ret = pGet(Client, TestPipeAttribute, "LiberNTTest", &Value, &Length);
    ok(Ret && Value == 0x12345678, "pipe attribute from the client: %d, 0x%lx\n", Ret, Value);

    SetLastError(0xdeadbeef);
    Ret = pSet(Server, TestPipeConnectionAttribute, "ClientProcessId", &Value, sizeof(Value));
    ok(!Ret, "overwriting ClientProcessId succeeded\n");

    CloseHandle(Client);
    CloseHandle(Server);
}
