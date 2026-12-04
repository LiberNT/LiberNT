/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for PdhParseCounterPath and PdhParseInstanceName
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <pdh.h>
#include <pdhmsg.h>

#define NONE ((DWORD)-1)

static WCHAR LocalMachine[MAX_COMPUTERNAME_LENGTH + 3];

static SIZE_T Bytes(PCWSTR Text)
{
    return Text ? (wcslen(Text) + 1) * sizeof(WCHAR) : 0;
}

static VOID CheckString(PCSTR What, PCSTR Field, PCWSTR Got, PCWSTR Expected, SIZE_T *Offset, const BYTE *Base)
{
    if (!Expected)
    {
        ok(Got == NULL, "%s: %s [%ls]\n", What, Field, Got);
        return;
    }
    ok(Got && !wcscmp(Got, Expected) && (const BYTE *)Got == Base + *Offset, "%s: %s [%ls] at %Id, %Iu expected\n",
       What, Field, Got ? Got : L"-", Got ? (const BYTE *)Got - Base : -1, (UINT_PTR)*Offset);
    *Offset += Bytes(Expected);
}

static VOID CheckPath(PCWSTR Path, PCWSTR Machine, PCWSTR Object, PCWSTR Instance, PCWSTR Parent, DWORD Index,
                      PCWSTR Counter)
{
    BYTE Buffer[1024];
    PDH_COUNTER_PATH_ELEMENTS_W *Elements = (PDH_COUNTER_PATH_ELEMENTS_W *)Buffer;
    SIZE_T Offset, Needed;
    DWORD Size = 0, Short;
    PDH_STATUS Status;
    char What[128];

    sprintf(What, "%ls", Path);
    if (!Machine)
        Machine = LocalMachine;
    Needed = sizeof(*Elements) + Bytes(Machine);
    Needed = ((Needed + 3) & ~(SIZE_T)3) + Bytes(Object) + Bytes(Instance) + Bytes(Parent) + Bytes(Counter);
    Status = PdhParseCounterPathW(Path, NULL, &Size, 0);
    ok(Status == PDH_MORE_DATA && Size == Needed, "%s: size %lx %lu, %Iu expected\n", What, Status, Size, (UINT_PTR)Needed);
    Short = (DWORD)Needed - 2;
    ok(PdhParseCounterPathW(Path, Elements, &Short, 0) == PDH_MORE_DATA && Short == Needed, "%s: short buffer %lu\n",
       What, Short);
    memset(Buffer, 0xcc, sizeof(Buffer));
    Size = sizeof(Buffer);
    Status = PdhParseCounterPathW(Path, Elements, &Size, 0);
    ok(Status == ERROR_SUCCESS && Size == Needed, "%s: %lx %lu\n", What, Status, Size);
    if (Status != ERROR_SUCCESS)
        return;
    Offset = sizeof(*Elements);
    CheckString(What, "machine", Elements->szMachineName, Machine, &Offset, Buffer);
    Offset = (Offset + 3) & ~(SIZE_T)3;
    CheckString(What, "object", Elements->szObjectName, Object, &Offset, Buffer);
    CheckString(What, "instance", Elements->szInstanceName, Instance, &Offset, Buffer);
    CheckString(What, "parent", Elements->szParentInstance, Parent, &Offset, Buffer);
    CheckString(What, "counter", Elements->szCounterName, Counter, &Offset, Buffer);
    ok(Elements->dwInstanceIndex == Index, "%s: index %lu\n", What, Elements->dwInstanceIndex);
}

static VOID CheckInvalid(PCWSTR Path, PDH_STATUS Expected)
{
    BYTE Buffer[256];
    DWORD Size = sizeof(Buffer);

    ok(PdhParseCounterPathW(Path, (PDH_COUNTER_PATH_ELEMENTS_W *)Buffer, &Size, 0) == Expected, "[%ls] accepted\n",
       Path);
}

static VOID CheckInstance(PCWSTR Text, PCWSTR Instance, PCWSTR Parent, DWORD Index)
{
    WCHAR Name[64], ParentName[64];
    DWORD NameLength = 0, ParentLength = 0, Found = 77;
    PDH_STATUS Status;

    Status = PdhParseInstanceNameW(Text, NULL, &NameLength, NULL, &ParentLength, &Found);
    ok(Status == PDH_MORE_DATA && NameLength == wcslen(Instance) + 1 && ParentLength == wcslen(Parent) + 1 &&
       Found == Index, "%ls: sizes %lx %lu %lu %lu\n", Text, Status, NameLength, ParentLength, Found);
    NameLength = ARRAYSIZE(Name);
    ParentLength = ARRAYSIZE(ParentName);
    Found = 77;
    Status = PdhParseInstanceNameW(Text, Name, &NameLength, ParentName, &ParentLength, &Found);
    ok(Status == ERROR_SUCCESS && !wcscmp(Name, Instance) && !wcscmp(ParentName, Parent) &&
       NameLength == wcslen(Instance) + 1 && ParentLength == wcslen(Parent) + 1 && Found == Index,
       "%ls: %lx [%ls] [%ls] %lu\n", Text, Status, Name, ParentName, Found);
}

START_TEST(ParsePath)
{
    DWORD Length = ARRAYSIZE(LocalMachine) - 2, Size;
    BYTE Buffer[512];
    PDH_COUNTER_PATH_ELEMENTS_A *Ansi = (PDH_COUNTER_PATH_ELEMENTS_A *)Buffer;
    char InstanceA[32], ParentA[32];
    DWORD InstanceLength, ParentLength, Index;

    LocalMachine[0] = LocalMachine[1] = L'\\';
    GetComputerNameW(LocalMachine + 2, &Length);

    CheckPath(L"\\Processor(_Total)\\% Processor Time", NULL, L"Processor", L"_Total", NULL, 0, L"% Processor Time");
    CheckPath(L"\\\\MACHINE\\Processor(_Total)\\% Processor Time", L"\\\\MACHINE", L"Processor", L"_Total", NULL, 0,
              L"% Processor Time");
    CheckPath(L"\\Memory\\Available Bytes", NULL, L"Memory", NULL, NULL, NONE, L"Available Bytes");
    CheckPath(L"\\Thread(explorer/3#2)\\Context Switches/sec", NULL, L"Thread", L"3", L"explorer", 2,
              L"Context Switches/sec");
    CheckPath(L"\\Process(svchost#1)\\Handle Count", NULL, L"Process", L"svchost", NULL, 1, L"Handle Count");
    CheckPath(L"\\Process(*)\\Handle Count", NULL, L"Process", L"*", NULL, 0, L"Handle Count");
    CheckPath(L"\\Process(svc(host))\\Handle Count", NULL, L"Process", L"svc(host)", NULL, 0, L"Handle Count");
    CheckPath(L"\\Process(a\\b)\\Handle Count", NULL, L"Process", L"a\\b", NULL, 0, L"Handle Count");
    CheckPath(L"\\Object()\\Counter", NULL, L"Object", NULL, NULL, NONE, L"Counter");
    CheckPath(L"\\Object(parent/child#x)\\Counter", NULL, L"Object", L"child#x", L"parent", 0, L"Counter");
    CheckPath(L"\\Object(parent/)\\Counter", NULL, L"Object", NULL, NULL, NONE, L"Counter");
    CheckPath(L"\\Object(#5)\\Counter", NULL, L"Object", L"#5", NULL, 0, L"Counter");
    CheckPath(L"\\Object(inst#)\\Counter", NULL, L"Object", L"inst#", NULL, 0, L"Counter");
    CheckPath(L"\\\\M\\O\\C\\extra", L"\\\\M\\O", L"C", NULL, NULL, NONE, L"extra");

    CheckInvalid(L"\\Object(inst)", PDH_INVALID_PATH);
    CheckInvalid(L"Memory\\Available Bytes", PDH_INVALID_PATH);
    CheckInvalid(L"\\Memory", PDH_INVALID_PATH);
    CheckInvalid(L"\\\\MACHINE", PDH_INVALID_PATH);
    CheckInvalid(L"", PDH_INVALID_ARGUMENT);
    Size = sizeof(Buffer);
    ok(PdhParseCounterPathW(NULL, (PDH_COUNTER_PATH_ELEMENTS_W *)Buffer, &Size, 0) == PDH_INVALID_ARGUMENT, "no path\n");
    ok(PdhParseCounterPathW(L"\\Memory\\Available Bytes", (PDH_COUNTER_PATH_ELEMENTS_W *)Buffer, NULL, 0) ==
       PDH_INVALID_ARGUMENT, "no size\n");
    Size = 0;
    ok(PdhParseCounterPathW(L"\\Memory\\Available Bytes", (PDH_COUNTER_PATH_ELEMENTS_W *)Buffer, &Size, 0) ==
       PDH_INVALID_ARGUMENT && Size == 0, "buffer without size\n");
    Size = sizeof(Buffer);
    ok(PdhParseCounterPathW(L"\\Memory\\Available Bytes", (PDH_COUNTER_PATH_ELEMENTS_W *)Buffer, &Size, 1) ==
       ERROR_SUCCESS, "flags\n");

    Size = sizeof(Buffer);
    ok(PdhParseCounterPathA("\\\\MACHINE\\Process(svchost#4)\\Handle Count", Ansi, &Size, 0) == ERROR_SUCCESS &&
       !strcmp(Ansi->szMachineName, "\\\\MACHINE") && !strcmp(Ansi->szObjectName, "Process") &&
       !strcmp(Ansi->szInstanceName, "svchost") && Ansi->dwInstanceIndex == 4 &&
       !strcmp(Ansi->szCounterName, "Handle Count"), "ANSI path\n");
    ok(Size == ((sizeof(*Ansi) + sizeof("\\\\MACHINE") + 3) & ~3u) + sizeof("Process") + sizeof("svchost") +
       sizeof("Handle Count") && (BYTE *)Ansi->szMachineName == Buffer + sizeof(*Ansi), "ANSI layout %lu\n", Size);

    CheckInstance(L"svchost#3", L"svchost", L"", 3);
    CheckInstance(L"svchost", L"svchost", L"", 0);
    CheckInstance(L"parent/child#2", L"child", L"parent", 2);
    CheckInstance(L"parent/child", L"child", L"parent", 0);
    CheckInstance(L"a#b", L"a#b", L"", 0);
    CheckInstance(L"#4", L"#4", L"", 0);
    CheckInstance(L"x#", L"x#", L"", 0);
    InstanceLength = ParentLength = 0;
    ok(PdhParseInstanceNameW(L"", NULL, &InstanceLength, NULL, &ParentLength, &Index) == PDH_INVALID_ARGUMENT,
       "empty instance\n");
    InstanceLength = sizeof(InstanceA);
    ParentLength = sizeof(ParentA);
    ok(PdhParseInstanceNameA("par/inst#7", InstanceA, &InstanceLength, ParentA, &ParentLength, &Index) ==
       ERROR_SUCCESS && !strcmp(InstanceA, "inst") && !strcmp(ParentA, "par") && Index == 7 && InstanceLength == 5 &&
       ParentLength == 4, "ANSI instance\n");
}
