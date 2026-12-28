/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test counter names and indexes of a named computer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <strsafe.h>

#define MEMORY_INDEX 4
#define MEMORY_NAME  "Memory"
#define NAME_SIZE    256
#define NO_INDEX     99

static void
TestName(const WCHAR *Machine, const char *MachineA, PDH_STATUS Expected)
{
    const char *Name = MachineA ? MachineA : "no computer";
    WCHAR Text[NAME_SIZE] = L"";
    char TextA[NAME_SIZE] = "";
    DWORD Size = NAME_SIZE;
    PDH_STATUS Status;

    Status = PdhLookupPerfNameByIndexW(Machine, MEMORY_INDEX, Text, &Size);
    ok(Status == Expected, "%s: status 0x%lx, expected 0x%lx\n", Name, Status, Expected);
    ok(Size == (Expected ? NAME_SIZE : sizeof(MEMORY_NAME)), "%s: size %lu\n", Name, Size);
    ok(!wcscmp(Text, Expected ? L"" : L"" MEMORY_NAME), "%s: name %ls\n", Name, Text);
    Size = NAME_SIZE;
    Status = PdhLookupPerfNameByIndexA(MachineA, MEMORY_INDEX, TextA, &Size);
    ok(Status == Expected, "%s: status 0x%lx, expected 0x%lx\n", Name, Status, Expected);
    ok(Size == (Expected ? NAME_SIZE : sizeof(MEMORY_NAME)), "%s: size %lu\n", Name, Size);
    ok(!strcmp(TextA, Expected ? "" : MEMORY_NAME), "%s: name %s\n", Name, TextA);
}

static void
TestIndex(const WCHAR *Machine, const char *MachineA, PDH_STATUS Expected)
{
    const char *Name = MachineA ? MachineA : "no computer";
    const DWORD ExpectedIndex = Expected ? 0 : MEMORY_INDEX;
    DWORD Index = NO_INDEX;
    PDH_STATUS Status;

    Status = PdhLookupPerfIndexByNameW(Machine, L"" MEMORY_NAME, &Index);
    ok(Status == Expected, "%s: status 0x%lx, expected 0x%lx\n", Name, Status, Expected);
    ok(Index == ExpectedIndex, "%s: index %lu, expected %lu\n", Name, Index, ExpectedIndex);
    Index = NO_INDEX;
    Status = PdhLookupPerfIndexByNameA(MachineA, MEMORY_NAME, &Index);
    ok(Status == Expected, "%s: status 0x%lx, expected 0x%lx\n", Name, Status, Expected);
    ok(Index == ExpectedIndex, "%s: index %lu, expected %lu\n", Name, Index, ExpectedIndex);
}

static void
TestMachine(const WCHAR *Machine, PDH_STATUS Expected)
{
    char MachineA[NAME_SIZE];

    if (Machine)
        WideCharToMultiByte(CP_ACP, 0, Machine, -1, MachineA, sizeof(MachineA), NULL, NULL);
    TestName(Machine, Machine ? MachineA : NULL, Expected);
    TestIndex(Machine, Machine ? MachineA : NULL, Expected);
}

static void
TestSizes(const WCHAR *Machine)
{
    WCHAR Text[NAME_SIZE];
    DWORD Size = 0, Index = NO_INDEX;
    PDH_STATUS Status;

    Status = PdhLookupPerfNameByIndexW(Machine, MEMORY_INDEX, NULL, &Size);
    ok(Status == PDH_MORE_DATA, "status 0x%lx\n", Status);
    ok(Size == sizeof(MEMORY_NAME), "size %lu\n", Size);
    Size = sizeof(MEMORY_NAME) - 1;
    Status = PdhLookupPerfNameByIndexW(Machine, MEMORY_INDEX, Text, &Size);
    ok(Status == PDH_MORE_DATA, "status 0x%lx\n", Status);
    ok(Size == sizeof(MEMORY_NAME), "size %lu\n", Size);
    Size = NAME_SIZE;
    Status = PdhLookupPerfNameByIndexW(Machine, 999999, Text, &Size);
    ok(Status == PDH_INVALID_ARGUMENT, "status 0x%lx\n", Status);
    ok(Size == NAME_SIZE, "size %lu\n", Size);
    Status = PdhLookupPerfIndexByNameW(Machine, L"LntNoSuchCounter", &Index);
    ok(Status == PDH_STRING_NOT_FOUND, "status 0x%lx\n", Status);
    ok(Index == 0, "index %lu\n", Index);
}

START_TEST(NameLookup)
{
    WCHAR Host[MAX_COMPUTERNAME_LENGTH + 1], Path[NAME_SIZE];
    DWORD Length = ARRAYSIZE(Host);

    ok(GetComputerNameW(Host, &Length), "GetComputerNameW failed, error %lu\n", GetLastError());
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"\\\\%ls", Host);
    TestMachine(NULL, ERROR_SUCCESS);
    TestMachine(Host, ERROR_SUCCESS);
    TestMachine(Path, ERROR_SUCCESS);
    TestSizes(Path);
    _wcslwr(Path);
    TestMachine(Path, ERROR_SUCCESS);
    TestMachine(Path + 1, PDH_CSTATUS_NO_MACHINE);
    TestMachine(L".", PDH_CSTATUS_NO_MACHINE);
    TestMachine(L"\\\\.", PDH_CSTATUS_NO_MACHINE);
    TestMachine(L"", PDH_INVALID_ARGUMENT);
}
